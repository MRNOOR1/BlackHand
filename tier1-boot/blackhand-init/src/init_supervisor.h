#ifndef BLACKHAND_INIT_SUPERVISOR_H
#define BLACKHAND_INIT_SUPERVISOR_H

#include "restart_policy.h"
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>

#define SVCMGR_REAP_MS   2000
#define SVCMGR_RETRY_SEC 1

/* Bounded wait/reap for all processes in process group `pgid`.
 * Returns 0 once no process remains in the group, -1 on timeout. */
static inline int reap_pgroup(pid_t pgid, int timeout_ms)
{
	struct timespec start, now, req = { 0, 10000000L }; /* 10 ms */

	if (pgid <= 0)
		return 0;
	clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		pid_t r;

		while ((r = waitpid(-pgid, NULL, WNOHANG)) > 0 ||
		       (r < 0 && errno == EINTR))
			;
		if (r < 0 && errno == ECHILD && kill(-pgid, 0) < 0)
			return 0;
		clock_gettime(CLOCK_MONOTONIC, &now);
		long long elapsed_ms =
		    (long long)(now.tv_sec - start.tv_sec) * 1000LL +
		    (now.tv_nsec - start.tv_nsec) / 1000000LL;
		if (elapsed_ms >= timeout_ms)
			return -1;
		nanosleep(&req, NULL);
	}
}

typedef struct {
	pid_t svcmgr;
	int gave_up;
	int retry_pending;
	time_t retry_at;
	RestartGuard guard;
} InitSupervisor;

typedef pid_t (*svcmgr_start_fn)(void);

/* Attempt to start/restart svcmgr; schedule a retry on fork() failure (-1). */
static inline void init_try_start(InitSupervisor *sup, time_t now,
				  svcmgr_start_fn start_fn)
{
	if (sup->gave_up || sup->svcmgr > 0)
		return;
	pid_t pid = start_fn();
	if (pid > 0) {
		sup->svcmgr = pid;
		sup->retry_pending = 0;
	} else {
		sup->svcmgr = -1;
		sup->retry_pending = 1;
		sup->retry_at = now + SVCMGR_RETRY_SEC;
	}
}

/* Kill and bounded-reap the old svcmgr process group, then check restart guard.
 * Returns 1 if exhausted (caller must not restart), 0 if restart is allowed. */
static inline int init_prepare_restart(InitSupervisor *sup, pid_t old,
				       time_t now)
{
	if (old <= 0 || sup->svcmgr != 0)
		return sup->gave_up;
	kill(-old, SIGKILL);
	reap_pgroup(old, SVCMGR_REAP_MS);
	if (restart_guard_exhausted(&sup->guard, now)) {
		sup->gave_up = 1;
		sup->retry_pending = 0;
		return 1;
	}
	return 0;
}

static inline int init_on_svcmgr_exit(InitSupervisor *sup, pid_t old,
				      time_t now, svcmgr_start_fn start_fn)
{
	if (old <= 0 || sup->svcmgr != 0)
		return 0;
	if (init_prepare_restart(sup, old, now))
		return 1;
	init_try_start(sup, now, start_fn);
	return 0;
}

static inline void init_on_tick(InitSupervisor *sup, time_t now,
				svcmgr_start_fn start_fn)
{
	if (sup->retry_pending && !sup->gave_up && sup->svcmgr <= 0 &&
	    now >= sup->retry_at)
		init_try_start(sup, now, start_fn);
}

#endif
