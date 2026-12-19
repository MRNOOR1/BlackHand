/*
 * blackhand-svc-mgr: starts every service in services.conf, in file order,
 * and restarts the ones marked `restart = always` when they exit, with the
 * backoff in restart_policy.h.
 *
 *   [name]
 *   exec    = /usr/bin/program --arg value     (split on spaces, no quoting)
 *   restart = always
 *
 * Each service's stdout and stderr are appended to LOG_DIR/<name>.log.
 * Started by blackhand-init, which restarts this program if it dies.
 */
#define _GNU_SOURCE
#include "restart_policy.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* Overridable so the host test can run it against its own files. */
#ifndef CONFIG_PATH
#define CONFIG_PATH "/etc/blackhand/services.conf"
#endif
#ifndef LOG_DIR
#define LOG_DIR "/var/log/blackhand"
#endif

#define MAX_SERVICES 16
#define MAX_ARGS     16
/* A service that ran this long before exiting starts its backoff again. */
#define STABLE_SEC   10

typedef struct {
	char name[32];
	char exec[256];
	char user[32];
	int restart;
	pid_t pid;            /* 0 while not running */
	int deaths;           /* recent quick exits; sets the backoff */
	int pending;          /* a restart is scheduled at restart_at */
	time_t started_at;
	time_t restart_at;
} Service;

static Service services[MAX_SERVICES];
static int n_services;

static void slog(const char *fmt, ...)
{
	static int kmsg = -2;
	char buf[320];
	int n = snprintf(buf, sizeof(buf), "<6>svc-mgr: ");
	va_list ap;

	va_start(ap, fmt);
	n += vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
	va_end(ap);
	if (n >= (int)sizeof(buf))
		n = sizeof(buf) - 1;
	if (kmsg == -2)
		kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (kmsg < 0 || write(kmsg, buf, n) < 0)
		(void)!write(STDERR_FILENO, buf + 3, n - 3);
}

static time_t now_sec(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec;
}

static char *trim(char *s)
{
	char *end;

	while (isspace((unsigned char)*s))
		s++;
	end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1]))
		*--end = '\0';
	return s;
}

/* "key = value" -> value, or NULL if the line is not for this key. */
static char *value_of(char *line, const char *key)
{
	size_t len = strlen(key);
	char *p;

	if (strncmp(line, key, len) != 0)
		return NULL;
	p = line + len;
	while (*p && isspace((unsigned char)*p))
		p++;
	if (*p != '=')
		return NULL;
	return trim(p + 1);
}

static int valid_service_name(const char *name)
{
	if (*name == '\0' || strlen(name) >= sizeof(services[0].name))
		return 0;
	if (strchr(name, '/') || strstr(name, ".."))
		return 0;
	return 1;
}

static int count_args(const char *exec)
{
	int n = 0;
	const char *p = exec;

	while (*p) {
		while (*p == ' ' || *p == '\t')
			p++;
		if (!*p)
			break;
		n++;
		while (*p && *p != ' ' && *p != '\t')
			p++;
	}
	return n;
}

static void load_config(void)
{
	FILE *f = fopen(CONFIG_PATH, "r");
	char buf[300];
	Service *s = NULL;

	if (!f) {
		slog("cannot open %s: %s\n", CONFIG_PATH, strerror(errno));
		return;
	}
	while (fgets(buf, sizeof(buf), f)) {
		size_t blen = strlen(buf);
		if (blen == sizeof(buf) - 1 && buf[blen - 1] != '\n') {
			int c = fgetc(f);
			if (c != EOF) {
				while (c != '\n' && c != EOF)
					c = fgetc(f);
				slog("config line too long (truncated): %.40s\n", buf);
				continue;
			}
		}

		char *line = trim(buf), *v;

		if (*line == '\0' || *line == '#')
			continue;
		if (*line == '[') {
			char *close = strchr(line + 1, ']');
			if (!close) {
				slog("ignoring malformed section header: %s\n", line);
				s = NULL;
				continue;
			}
			*close = '\0';
			char *name = trim(line + 1);
			if (!valid_service_name(name)) {
				slog("ignoring invalid service name: %s\n", name);
				s = NULL;
				continue;
			}
			if (n_services == MAX_SERVICES) {
				slog("more than %d services; ignoring the rest\n", MAX_SERVICES);
				s = NULL;
				break;
			}
			s = &services[n_services++];
			memset(s, 0, sizeof(*s));
			snprintf(s->name, sizeof(s->name), "%s", name);
		} else if (s && (v = value_of(line, "exec"))) {
			if (strlen(v) >= sizeof(s->exec))
				slog("%s: exec line truncated\n", s->name);
			snprintf(s->exec, sizeof(s->exec), "%s", v);
			if (count_args(s->exec) > MAX_ARGS)
				slog("%s: more than %d arguments; excess ignored\n",
				     s->name, MAX_ARGS);
		} else if (s && (v = value_of(line, "restart"))) {
			s->restart = strcmp(v, "always") == 0;
		} else if (s && (v = value_of(line, "user"))) {
			if (strlen(v) >= sizeof(s->user)) {
				slog("%s: user name too long; ignoring\n", s->name);
				s->user[0] = '\0';
			} else {
				snprintf(s->user, sizeof(s->user), "%s", v);
			}
		} else {
			slog("ignoring config line: %s\n", line);
		}
	}
	fclose(f);
}

static void start(Service *s)
{
	pid_t pid;

	if (s->exec[0] == '\0') {
		slog("%s has no exec line; not started\n", s->name);
		return;
	}
	pid = fork();
	if (pid < 0) {
		slog("fork for %s failed; retrying\n", s->name);
		s->pending = 1;
		s->restart_at = now_sec() + 1;
		return;
	}
	if (pid == 0) {
		char cmd[sizeof(s->exec)], *argv[MAX_ARGS + 1];
		char log[sizeof(LOG_DIR) + sizeof(s->name) + 8];
		int argc = 0, fd, log_n;

		snprintf(cmd, sizeof(cmd), "%s", s->exec);
		for (char *t = strtok(cmd, " \t"); t && argc < MAX_ARGS; t = strtok(NULL, " \t"))
			argv[argc++] = t;
		argv[argc] = NULL;
		if (argc == 0)
			_exit(127);

		log_n = snprintf(log, sizeof(log), LOG_DIR "/%s.log", s->name);
		if (log_n >= 0 && (size_t)log_n < sizeof(log)) {
			fd = open(log, O_WRONLY | O_CREAT | O_APPEND, 0640);
			if (fd >= 0) {
				dup2(fd, STDOUT_FILENO);
				dup2(fd, STDERR_FILENO);
				if (fd > 2)
					close(fd);
			}
		}
		fd = open("/dev/null", O_RDONLY);
		if (fd >= 0) {
			dup2(fd, STDIN_FILENO);
			if (fd > 2)
				close(fd);
		}
		if (s->user[0] != '\0') {
			struct passwd *pw = getpwnam(s->user);
			if (!pw) {
				fprintf(stderr, "svc-mgr: unknown user %s\n", s->user);
				_exit(127);
			}
			if (initgroups(pw->pw_name, pw->pw_gid) < 0) {
				fprintf(stderr, "svc-mgr: initgroups(%s) failed: %s\n",
					s->user, strerror(errno));
				_exit(127);
			}
			if (setgid(pw->pw_gid) < 0) {
				fprintf(stderr, "svc-mgr: setgid(%u) failed: %s\n",
					(unsigned)pw->pw_gid, strerror(errno));
				_exit(127);
			}
			if (setuid(pw->pw_uid) < 0) {
				fprintf(stderr, "svc-mgr: setuid(%u) failed: %s\n",
					(unsigned)pw->pw_uid, strerror(errno));
				_exit(127);
			}
			if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) < 0) {
				fprintf(stderr, "svc-mgr: PR_SET_NO_NEW_PRIVS failed: %s\n",
					strerror(errno));
				_exit(127);
			}
		}
		execv(argv[0], argv);
		fprintf(stderr, "svc-mgr: cannot run %s: %s\n", argv[0], strerror(errno));
		_exit(127);
	}
	s->pid = pid;
	s->pending = 0;
	s->started_at = now_sec();
	slog("started %s (pid %d)\n", s->name, pid);
}

static void exited(Service *s, int status, time_t now)
{
	char why[32];

	if (WIFSIGNALED(status))
		snprintf(why, sizeof(why), "killed by signal %d", WTERMSIG(status));
	else
		snprintf(why, sizeof(why), "exit code %d", WEXITSTATUS(status));
	s->pid = 0;
	if (!s->restart) {
		slog("%s stopped (%s)\n", s->name, why);
		return;
	}
	if (now - s->started_at >= STABLE_SEC)
		s->deaths = 0;
	int delay = backoff_delay(s->deaths);
	if (s->deaths < BACKOFF_MAX_COUNT)
		s->deaths++;
	s->pending = 1;
	s->restart_at = now + delay;
	slog("%s stopped (%s); restarting in %d s\n", s->name, why, delay);
}

int main(void)
{
	load_config();
	if (n_services == 0)
		slog("no services configured\n");
	for (int i = 0; i < n_services; i++)
		start(&services[i]);

	/* Polling once a second keeps this free of signal handlers. A restart
	 * is never more than a second late, which the backoff dwarfs anyway. */
	for (;;) {
		sleep(1);
		time_t now = now_sec();
		pid_t pid;
		int status;

		while ((pid = waitpid(-1, &status, WNOHANG)) > 0)
			for (int i = 0; i < n_services; i++)
				if (services[i].pid == pid)
					exited(&services[i], status, now);
		for (int i = 0; i < n_services; i++) {
			Service *s = &services[i];
			/* Retry both restart=always services and one-shot fork() failures. */
			if (restart_due(s->pid != 0, s->restart || s->pending,
					s->pending, s->restart_at, now))
				start(s);
		}
	}
}
