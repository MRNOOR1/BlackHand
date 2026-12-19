/* Host unit tests for init_supervisor.h (pgroup reap, fork retry, guard). */
#define _POSIX_C_SOURCE 200809L
#include "init_supervisor.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <unistd.h>

static pid_t g_reaped_pgid;
static int g_start_calls;
static int g_fail_remaining;
static pid_t g_next_pid = 1000;

static pid_t mock_start(void)
{
	g_start_calls++;
	if (g_reaped_pgid > 0) {
		assert(kill(-g_reaped_pgid, 0) == -1 && errno == ESRCH);
		assert(waitpid(-g_reaped_pgid, NULL, WNOHANG) == -1 && errno == ECHILD);
	}
	if (g_fail_remaining > 0) {
		g_fail_remaining--;
		return -1;
	}
	return ++g_next_pid;
}

static pid_t spawn_pgroup_with_grandchild(void)
{
	int pfd[2];
	assert(pipe(pfd) == 0);
	pid_t child = fork();
	assert(child >= 0);
	if (child == 0) {
		close(pfd[0]);
		assert(setpgid(0, 0) == 0);
		pid_t grand = fork();
		if (grand == 0) {
			assert(write(pfd[1], "g", 1) == 1);
			close(pfd[1]);
			for (;;) pause();
		}
		assert(grand > 0);
		assert(write(pfd[1], "c", 1) == 1);
		close(pfd[1]);
		for (;;) pause();
	}
	close(pfd[1]);
	char buf[2];
	ssize_t got = 0;
	while (got < 2) {
		ssize_t n = read(pfd[0], buf + got, (size_t)(2 - got));
		assert(n > 0);
		got += n;
	}
	close(pfd[0]);
	return child;
}

static pid_t spawn_exited_pgid(void)
{
	int pfd[2];
	assert(pipe(pfd) == 0);
	pid_t child = fork();
	assert(child >= 0);
	if (child == 0) {
		close(pfd[0]);
		assert(setpgid(0, 0) == 0);
		assert(write(pfd[1], "x", 1) == 1);
		close(pfd[1]);
		_exit(0);
	}
	close(pfd[1]);
	char b;
	assert(read(pfd[0], &b, 1) == 1);
	close(pfd[0]);
	return child;
}

int main(void)
{
	/* 1. Reap of entire process group -old happens before respawn. */
	InitSupervisor sup = {0};
	pid_t old = spawn_pgroup_with_grandchild();
	g_reaped_pgid = old;
	g_start_calls = 0;
	g_fail_remaining = 0;
	assert(init_on_svcmgr_exit(&sup, old, 50, mock_start) == 0);
	assert(g_start_calls == 1);
	assert(sup.svcmgr > 0);
	g_reaped_pgid = 0;

	/* 2. fork() == -1 in init_try_start schedules retry via init_on_tick. */
	InitSupervisor retry_sup = {0};
	g_start_calls = 0;
	g_fail_remaining = 2;
	init_try_start(&retry_sup, 100, mock_start);
	assert(g_start_calls == 1);
	assert(retry_sup.svcmgr == -1);
	assert(retry_sup.retry_pending == 1);
	assert(retry_sup.retry_at == 100 + SVCMGR_RETRY_SEC);

	/* Too early: no retry yet. */
	init_on_tick(&retry_sup, 100, mock_start);
	assert(g_start_calls == 1);
	assert(retry_sup.svcmgr == -1);

	/* First tick at retry_at: fails again, reschedules. */
	init_on_tick(&retry_sup, 100 + SVCMGR_RETRY_SEC, mock_start);
	assert(g_start_calls == 2);
	assert(retry_sup.svcmgr == -1);
	assert(retry_sup.retry_pending == 1);
	assert(retry_sup.retry_at == 100 + 2 * SVCMGR_RETRY_SEC);

	/* Second tick at new retry_at: succeeds. */
	init_on_tick(&retry_sup, 100 + 2 * SVCMGR_RETRY_SEC, mock_start);
	assert(g_start_calls == 3);
	assert(retry_sup.svcmgr > 0);
	assert(retry_sup.retry_pending == 0);

	/* 3. init_on_svcmgr_exit honors RestartGuard exhaustion. */
	InitSupervisor guard_sup = {0};
	g_start_calls = 0;
	g_fail_remaining = 0;
	for (int i = 0; i < SVCMGR_MAX_DEATHS; i++) {
		guard_sup.svcmgr = 0;
		pid_t dead = spawn_exited_pgid();
		assert(init_on_svcmgr_exit(&guard_sup, dead, 200 + i, mock_start) == 0);
		assert(guard_sup.gave_up == 0);
	}
	assert(g_start_calls == SVCMGR_MAX_DEATHS);
	guard_sup.svcmgr = 0;
	assert(init_on_svcmgr_exit(&guard_sup, spawn_exited_pgid(),
				   200 + SVCMGR_MAX_DEATHS, mock_start) == 1);
	assert(guard_sup.gave_up == 1);
	assert(guard_sup.retry_pending == 0);
	assert(g_start_calls == SVCMGR_MAX_DEATHS);

	/* Further start/tick attempts remain suppressed once gave_up is set. */
	init_try_start(&guard_sup, 300, mock_start);
	init_on_tick(&guard_sup, 300, mock_start);
	assert(g_start_calls == SVCMGR_MAX_DEATHS);

	puts("init_supervisor: OK");
	return 0;
}
