# Tier 4 host tests. Never touches a real /data or /run.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
UI = ../blackhand-ui/src
IPC = ../../tier3-plumbing/blackhand-ipc/src
LIB = $(IPC)/ipc.c $(IPC)/country_codes.c $(IPC)/cJSON.c
B = $(abspath build)
CRYPTO = $(shell pkg-config --cflags --libs libcrypto)

.PHONY: check clean
check: build/test_pin build/storage
	rm -rf build/data build/bh-storage.sock
	build/test_pin build/storage

# The real storage daemon, with its data and socket in build/.
build/storage: ../../tier3-plumbing/blackhand-storage/src/storage_service.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) -DDATA_DIR='"$(B)/data"' -DIPC_RUN_DIR='"$(B)"' $^ -o $@
build/test_pin: test_pin.c $(UI)/services/pin_service.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) -I$(UI)/services -DDATA_DIR='"$(B)/data"' -DIPC_RUN_DIR='"$(B)"' $^ $(CRYPTO) -o $@

clean:
	rm -rf build
