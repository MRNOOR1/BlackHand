# Tier 4 host tests. Never touches a real /data or /run.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
UI = ../blackhand-ui/src
IPC = ../../tier3-plumbing/blackhand-ipc/src
LIB = $(IPC)/ipc.c $(IPC)/country_codes.c $(IPC)/cJSON.c
B = $(abspath build)
CRYPTO = $(shell pkg-config --cflags --libs libcrypto)
# The UI's sources, as CMakeLists.txt lists them (tier 4 only, no phone apps).
UI_SRCS = $(addprefix $(UI)/,$(shell sed -n '/add_executable(blackhand-ui/,/)/p' $(UI)/CMakeLists.txt | grep -o '[A-Za-z0-9_/.-]*\.c'))

.PHONY: check clean
check: build/test_pin build/storage build/ui/blackhand-ui
	rm -rf build/data build/bh-storage.sock
	build/test_pin build/storage
	sh ui.sh $(B)

# The real storage daemon, with its data and socket in build/.
build/storage: ../../tier3-plumbing/blackhand-storage/src/storage_service.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) -DDATA_DIR='"$(B)/data"' -DIPC_RUN_DIR='"$(B)"' $^ -o $@
build/test_pin: test_pin.c $(UI)/services/pin_service.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) -I$(UI)/services -DDATA_DIR='"$(B)/data"' -DIPC_RUN_DIR='"$(B)"' $^ $(CRYPTO) -o $@
# The UI with the same defines as CMakeLists.txt, talking to build/'s storage.
build/ui/blackhand-ui: $(UI_SRCS) $(LIB)
	mkdir -p build/ui
	$(CC) $(CFLAGS) -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -I$(UI) -I$(IPC) -DIPC_RUN_DIR='"$(B)"' \
		$^ $(shell pkg-config --libs notcurses) $(CRYPTO) -lm -o $@

clean:
	rm -rf build
