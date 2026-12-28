/*
 * blackhand-init: PID 1.
 *
 * 1. Mounts the virtual filesystems.
 * 2. Runs /etc/init.d/rcS and waits for it.
 * 3. Starts blackhand-svc-mgr, and restarts it if it dies.
 * 4. Shuts down on SIGTERM (reboot), SIGUSR1 (halt) or SIGUSR2 (power off),
 *    the signals BusyBox's reboot, halt and poweroff send, or on SIGHUP:
 *    reboot into the version bh-update put on trial.
 * 5. Feeds the hardware watchdog. When the kernel or PID 1 is stuck, nothing
 *    does, and the board restarts itself.
 *
 * Signals are blocked and taken with sigtimedwait(), so there are no signal
 * handlers and no window where a signal can arrive unnoticed.
 * Messages go to the kernel log (dmesg), which rcS streams to disk.
 */
#include "init_supervisor.h"
#include "kmsg_log.h"
#include "restart_policy.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/reboot.h>
#include <linux/watchdog.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SVCMGR     "/usr/bin/blackhand-svc-mgr"
#define CLOCK_FILE "/var/lib/blackhand/clock"
/* Independent 22-second client-drain budget: gives services blocked in
 * synchronous I/O or IPC calls time to handle SIGTERM before SIGKILL. */
#define SHUTDOWN_GRACE_SEC 22
/* PID 1 stuck this long restarts the board (a stuck kernel: 16 s, the
 * hardware's limit). Longer than a shutdown takes. */
#define WATCHDOG_SEC 60
/* rcS is fed this long: it may be making the filesystem on a new card. */
#define RCS_MAX_SEC 300

static int kmsg = -1;
#define klog(...) kmsg_log(&kmsg, "init", __VA_ARGS__)

static int watchdog = -1;

static void watchdog_start(void)
{
	int sec = WATCHDOG_SEC;

	watchdog = open("/dev/watchdog", O_WRONLY | O_CLOEXEC);
	if (watchdog < 0 || ioctl(watchdog, WDIOC_SETTIMEOUT, &sec) < 0)
		klog("no hardware watchdog\n");
}

static void watchdog_feed(void)
{
	if (watchdog >= 0)
		ioctl(watchdog, WDIOC_KEEPALIVE, 0);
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

	for (int i = 0; pid > 0 && waitpid(pid, NULL, WNOHANG) == 0; i++) {
		if (i < RCS_MAX_SEC * 10)
			watchdog_feed();
		usleep(100000);
	}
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
	watchdog_feed();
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
		if (sig == SIGHUP)   /* the firmware reads tryboot.txt, this once */
			syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
				LINUX_REBOOT_CMD_RESTART2, "0 tryboot");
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
	sigaddset(&sigs, SIGHUP);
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
	watchdog_start();
	setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
	setenv("HOME", "/root", 1);
	setenv("TERM", "linux", 1);

	run_rcs();
	clock_gettime(CLOCK_MONOTONIC, &now);
	init_try_start(&sup, now.tv_sec, start_svcmgr);

	for (;;) {
		struct timespec ts = { SVCMGR_RETRY_SEC, 0 };
		int sig = sigtimedwait(&sigs, NULL, &ts);

		watchdog_feed();
		if (sig == SIGTERM || sig == SIGHUP || sig == SIGUSR1 || sig == SIGUSR2)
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
