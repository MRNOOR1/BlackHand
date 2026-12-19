# Tier 1 host tests: the restart policy, and the service manager run for real
# against a config in build/svc.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
INIT = ../blackhand-init/src
SVC = $(abspath build/svc)

.PHONY: check clean
check: build/restart-policy.bin build/test-init-supervisor.bin $(SVC)/svc-mgr
	build/restart-policy.bin
	build/test-init-supervisor.bin
	sh svc-mgr.sh $(SVC)
	sh rcs-logs.sh
	sh boot-scripts.sh

build/restart-policy.bin: $(INIT)/selftest.c $(INIT)/restart_policy.h
	mkdir -p build
	$(CC) $(CFLAGS) -Wno-unused-function $< -o $@

build/test-init-supervisor.bin: test_init_supervisor.c $(INIT)/init_supervisor.h $(INIT)/restart_policy.h
	mkdir -p build
	$(CC) $(CFLAGS) -I$(INIT) $< -o $@

$(SVC)/svc-mgr: $(INIT)/service_manager.c $(INIT)/restart_policy.h
	mkdir -p $(SVC)
	$(CC) $(CFLAGS) -DCONFIG_PATH='"$(SVC)/services.conf"' -DLOG_DIR='"$(SVC)/log"' $< -o $@

clean:
	rm -rf build
