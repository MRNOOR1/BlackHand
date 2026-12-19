/*
 * blackhand-init: PID 1.
 *
 * 1. Mounts the virtual filesystems.
 * 2. Runs /etc/init.d/rcS and waits for it.
 * 3. Starts blackhand-svc-mgr, and restarts it if it dies.
 * 4. Shuts down on SIGTERM (reboot), SIGUSR1 (halt) or SIGUSR2 (power off),
 *    the signals BusyBox's reboot, halt and poweroff send.
 *
 * Signals are blocked and taken with sigwaitinfo(), so there are no signal
 * handlers and no window where a signal can arrive unnoticed.
 * Messages go to the kernel log (dmesg), which rcS streams to disk.
 */
#include "init_supervisor.h"
#include "restart_policy.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SVCMGR     "/usr/bin/blackhand-svc-mgr"
#define CLOCK_FILE "/var/lib/blackhand/clock"
/* At least IPC_TIMEOUT_SEC (tier 3) + 2: a client blocked in an IPC call
 * only gets to handle SIGTERM once that call times out. */
#define SHUTDOWN_GRACE_SEC 22

static int kmsg = -1;

static void klog(const char *fmt, ...)
{
	char buf[256];
	int n = snprintf(buf, sizeof(buf), "<6>init: ");
	va_list ap;

	va_start(ap, fmt);
	n += vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
	va_end(ap);
	if (n >= (int)sizeof(buf))
		n = sizeof(buf) - 1;
	if (kmsg < 0 || write(kmsg, buf, n) < 0)
		(void)!write(STDERR_FILENO, buf + 3, n - 3);
}

/* Without these mounts nothing else can run, so a failure stops boot here,
 * where the kernel panic message on the serial console says why. */
static void must_mount(const char *src, const char *dir, const char *type,
		       unsigned long flags, const char *opts)
{
	mkdir(dir, 0755);
	if (mount(src, dir, type, flags, opts) < 0) {
		perror(dir);
		exit(1);
	}
}

static void mount_virtual(void)
{
	must_mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
	must_mount("sysfs", "/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
	/* CONFIG_DEVTMPFS_MOUNT already mounted /dev. A second devtmpfs mount
	 * would hide every node in it, so only mount when it is missing. */
	if (access("/dev/null", F_OK) != 0)
		must_mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, "mode=755");
	must_mount("devpts", "/dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "gid=5,mode=620");
	must_mount("tmpfs", "/dev/shm", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=1777,size=16m");
	must_mount("tmpfs", "/run", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=755,size=8m");
	must_mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=1777,size=16m");
}

static pid_t spawn(char *const argv[])
{
	pid_t pid = fork();

	if (pid == 0) {
		sigset_t none;

		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		setsid(); /* own process group, so it can be killed as one */
		execv(argv[0], argv);
		_exit(127);
	}
	if (pid < 0)
		klog("fork for %s failed\n", argv[0]);
	return pid;
}

static void run_rcs(void)
{
	char *argv[] = { "/bin/sh", "/etc/init.d/rcS", NULL };
	pid_t pid = spawn(argv);

	if (pid > 0)
		waitpid(pid, NULL, 0);
	klog("rcS done\n");
}

static pid_t start_svcmgr(void)
{
	char *argv[] = { SVCMGR, NULL };
	pid_t pid = spawn(argv);

	klog(pid > 0 ? "started service manager\n" : "service manager failed to start\n");
	return pid;
}

/* Returns 1 once no process other than PID 1 is left: every user process
 * is a descendant of init, so having no children means none remain. */
static int reap_all(pid_t *svcmgr)
{
	pid_t pid;

	while ((pid = waitpid(-1, NULL, WNOHANG)) > 0)
		if (pid == *svcmgr)
			*svcmgr = 0;
	return pid < 0 && errno == ECHILD;
}

/* Wait up to `seconds` for every process to exit. */
static void wait_for_exit(pid_t *svcmgr, int seconds)
{
	for (int i = 0; i < seconds * 10 && !reap_all(svcmgr); i++)
		usleep(100000);
}

/* No RTC: rcS restores this at boot and saves it every 5 minutes. */
static void save_clock(void)
{
	FILE *f = fopen(CLOCK_FILE ".tmp", "w");
	int ok = 0;

	if (f) {
		int pf = fprintf(f, "%ld\n", (long)time(NULL));
		int cf = fclose(f);
		if (pf >= 0 && cf == 0 && rename(CLOCK_FILE ".tmp", CLOCK_FILE) == 0)
			ok = 1;
	}
	if (!ok) {
		unlink(CLOCK_FILE ".tmp");
		klog("could not save the clock\n");
	}
}

static void shut_down(int sig, pid_t svcmgr)
{
	int how = sig == SIGUSR1 ? RB_HALT_SYSTEM :
		  sig == SIGUSR2 ? RB_POWER_OFF : RB_AUTOBOOT;

	klog("shutting down\n");
	kill(-1, SIGTERM);
	wait_for_exit(&svcmgr, SHUTDOWN_GRACE_SEC);
	kill(-1, SIGKILL);
	wait_for_exit(&svcmgr, 2);

	save_clock();
	sync();
	if (umount("/boot") < 0 && errno != EINVAL)
		umount2("/boot", MNT_DETACH);
	/* PID 1 runs from /, so it can only be made read-only, not unmounted. */
	if (mount(NULL, "/", NULL, MS_REMOUNT | MS_RDONLY, NULL) < 0)
		klog("could not remount / read-only\n");
	sync();

	klog(how == RB_AUTOBOOT ? "rebooting\n" : "powering off\n");
	/* reboot() from PID 1 itself can panic on halt; BusyBox forks too. */
	pid_t rpid = fork();
	if (rpid == 0) {
		reboot(how);
		_exit(0);
	}
	if (rpid < 0)
		reboot(how);
	for (;;)
		pause();
}

int main(void)
{
	sigset_t sigs;
	InitSupervisor sup = { 0 };
	struct timespec now;
	int fd;

	if (getpid() != 1) {
		fprintf(stderr, "blackhand-init: must run as PID 1\n");
		return 1;
	}

	sigemptyset(&sigs);
	sigaddset(&sigs, SIGCHLD);
	sigaddset(&sigs, SIGTERM);
	sigaddset(&sigs, SIGUSR1);
	sigaddset(&sigs, SIGUSR2);
	sigprocmask(SIG_BLOCK, &sigs, NULL);

	mount_virtual();
	fd = open("/dev/console", O_RDWR | O_NOCTTY);
	if (fd >= 0) {
		dup2(fd, 0);
		dup2(fd, 1);
		dup2(fd, 2);
		if (fd > 2)
			close(fd);
	}
	kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
	setenv("HOME", "/root", 1);
	setenv("TERM", "linux", 1);

	run_rcs();
	clock_gettime(CLOCK_MONOTONIC, &now);
	init_try_start(&sup, now.tv_sec, start_svcmgr);

	for (;;) {
		int sig;

		if (sup.retry_pending && !sup.gave_up) {
			struct timespec ts = { SVCMGR_RETRY_SEC, 0 };
			sig = sigtimedwait(&sigs, NULL, &ts);
		} else {
			sig = sigwaitinfo(&sigs, NULL);
		}

		if (sig == SIGTERM || sig == SIGUSR1 || sig == SIGUSR2)
			shut_down(sig, sup.svcmgr);
		clock_gettime(CLOCK_MONOTONIC, &now);
		if (sig == SIGCHLD) {
			pid_t old = sup.svcmgr;
			reap_all(&sup.svcmgr);
			if (old > 0 && sup.svcmgr == 0) {
				/* Its services are still running in its process group. Kill
				 * and reap them, or the new manager would race or duplicate them. */
				if (init_prepare_restart(&sup, old, now.tv_sec)) {
					klog("service manager keeps dying; giving up until reboot\n");
					continue;
				}
				klog("service manager died; restarting it\n");
				init_try_start(&sup, now.tv_sec, start_svcmgr);
			}
		}
		init_on_tick(&sup, now.tv_sec, start_svcmgr);
	}
}
