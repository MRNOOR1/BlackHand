# Two programs: blackhand-init (PID 1) and blackhand-svc-mgr, which init starts.
CC     ?= $(CROSS_COMPILE)gcc
CFLAGS ?= -O2 -Wall -Wextra

all: blackhand-init blackhand-svc-mgr

blackhand-init: init.c restart_policy.h init_supervisor.h
	$(CC) $(CFLAGS) -o $@ $<

blackhand-svc-mgr: service_manager.c restart_policy.h
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f blackhand-init blackhand-svc-mgr
