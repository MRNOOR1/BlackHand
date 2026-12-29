# Tier 9 host test: the GPS screen in the real UI, next to tier 8's screens,
# on the real storage and modem daemons, with tier 8's fake modem (ui.sh).
# Never touches a real /data or /run.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
IPC = ../../tier3-plumbing/blackhand-ipc/src
MODEM = ../../tier7-phone/blackhand-modem/src
UI = ../../tier4-ui/blackhand-ui/src
PHONE = ../../tier8-phone-apps/ui
LIB = $(IPC)/ipc.c $(IPC)/country_codes.c $(IPC)/cJSON.c
B = $(abspath build)
BUILD_DIR = build
# The UI's sources as CMakeLists.txt lists them, plus tier 8's and 9's (module.cmake).
UI_SRCS = $(addprefix $(UI)/,$(shell sed -n '/add_executable(blackhand-ui/,/)/p' $(UI)/CMakeLists.txt | grep -o '[A-Za-z0-9_/.-]*\.c')) \
	$(addprefix $(PHONE)/,$(shell grep -o '[a-z_]*\.c' $(PHONE)/module.cmake)) ../ui/screen_gps.c
RUN = -DIPC_RUN_DIR='"$(B)"'

.PHONY: check clean
check: build/storage build/modem build/bh-ipc build/ui/blackhand-ui
	sh ui.sh $(B)

$(BUILD_DIR):
	mkdir -p $@
build/storage: ../../tier3-plumbing/blackhand-storage/src/storage_service.c $(LIB) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(IPC) -DDATA_DIR='"$(B)/data"' $(RUN) $^ -o $@
build/modem: $(addprefix $(MODEM)/,main.c at.c modem.c parse.c pdu.c modem_storage.c) $(LIB) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(IPC) $(RUN) $^ -o $@
build/bh-ipc: $(IPC)/bh_ipc.c $(LIB) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(IPC) $(RUN) $^ -o $@
build/ui/blackhand-ui: $(UI_SRCS) $(LIB)
	mkdir -p build/ui
	$(CC) $(CFLAGS) -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -I$(UI) -I$(IPC) -I$(PHONE) $(RUN) -DLOCALTIME='"$(B)/localtime"' \
		$^ $(shell pkg-config --libs notcurses libcrypto) -lm -o $@

clean:
	rm -rf $(BUILD_DIR)
