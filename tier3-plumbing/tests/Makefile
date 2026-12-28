# Tier 3 host tests. Never touches a real /data or /run.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
IPC = ../blackhand-ipc/src
LIB = $(IPC)/ipc.c $(IPC)/country_codes.c $(IPC)/cJSON.c
STORE = $(abspath build/storage)

.PHONY: check clean
check: build/core.bin build/ipc-failure.bin build/ipc-transport.bin build/fsync.bin $(STORE)/storage $(STORE)/storage-fsync $(STORE)/bh-ipc
	build/core.bin
	build/ipc-failure.bin
	build/ipc-transport.bin
	rm -rf $(STORE)/fsync-data $(STORE)/fsync-run
	build/fsync.bin
	sh storage.sh $(STORE)

build/core.bin: test_blackhand.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) $^ -o $@
build/ipc-failure.bin: test_ipc_failure.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) $^ -o $@
# A 1 s timeout, so the timeout cases take seconds, not minutes.
build/ipc-transport.bin: test_ipc_transport.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) -DIPC_TIMEOUT_SEC=1 $^ -o $@ -lpthread
# The real daemon and bh-ipc, with their data and socket in build/storage.
$(STORE)/storage: ../blackhand-storage/src/storage_service.c $(LIB)
	mkdir -p $(STORE)
	$(CC) $(CFLAGS) -I$(IPC) -DDATA_DIR='"$(STORE)/data"' -DIPC_RUN_DIR='"$(STORE)"' $^ -o $@
$(STORE)/bh-ipc: $(IPC)/bh_ipc.c $(LIB)
	mkdir -p $(STORE)
	$(CC) $(CFLAGS) -I$(IPC) -DIPC_RUN_DIR='"$(STORE)"' $^ -o $@
$(STORE)/storage-fsync: ../blackhand-storage/src/storage_service.c fsync_wrap.c $(LIB)
	mkdir -p $(STORE)
	$(CC) $(CFLAGS) -I$(IPC) -DDATA_DIR='"$(STORE)/fsync-data"' -DIPC_RUN_DIR='"$(STORE)/fsync-run"' -Wl,--wrap=fsync $^ -o $@
build/fsync.bin: test_fsync.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) -DDATA_DIR='"$(STORE)/fsync-data"' -DIPC_RUN_DIR='"$(STORE)/fsync-run"' -DSTORAGE_BIN='"$(STORE)/storage-fsync"' $^ -o $@

clean:
	rm -rf build
