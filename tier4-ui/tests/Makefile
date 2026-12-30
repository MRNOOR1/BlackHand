# Tier 4 host tests. Never touches a real /data or /run.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
UI = ../blackhand-ui/src
IPC = ../../tier3-plumbing/blackhand-ipc/src
LIB = $(IPC)/ipc.c $(IPC)/country_codes.c $(IPC)/cJSON.c
B = $(abspath build)
CRYPTO = $(shell pkg-config --cflags --libs libcrypto)
NCURSES_LIBS = $(shell pkg-config --libs notcurses)
# The UI's sources, as CMakeLists.txt lists them (tier 4 only, no phone apps).
UI_SRCS = $(addprefix $(UI)/,$(shell sed -n '/add_executable(blackhand-ui/,/)/p' $(UI)/CMakeLists.txt | grep -o '[A-Za-z0-9_/.-]*\.c'))

.PHONY: check clean
check: build/test_pin build/test_ui_unit build/storage build/ui/blackhand-ui
	rm -rf build/data build/bh-storage.sock
	build/test_ui_unit
	build/test_pin build/storage
	sh ui.sh $(B)

# The real storage daemon, with its data and socket in build/.
build/storage: ../../tier3-plumbing/blackhand-storage/src/storage_service.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) -DDATA_DIR='"$(B)/data"' -DIPC_RUN_DIR='"$(B)"' $^ -o $@
build/test_pin: test_pin.c $(UI)/services/pin_service.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -I$(IPC) -I$(UI) -I$(UI)/services -DDATA_DIR='"$(B)/data"' -DIPC_RUN_DIR='"$(B)"' $^ $(CRYPTO) -o $@
build/test_ui_unit: test_ui_unit.c $(UI)/ui.c $(UI)/draw_utils.c $(UI)/bh_skin.c $(UI)/platform/hardware.c $(UI)/services/multitap_service.c $(UI)/services/theme_service.c $(UI)/services/settings_service.c $(UI)/services/wifi_service.c $(UI)/services/region_service.c $(UI)/screens/screen_region.c $(LIB)
	mkdir -p build
	$(CC) $(CFLAGS) -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -I$(UI) -I$(IPC) -DIPC_RUN_DIR='"$(B)"' \
		$^ $(NCURSES_LIBS) $(CRYPTO) -o $@
# The UI with the same defines as CMakeLists.txt, talking to build/'s storage.
build/ui/blackhand-ui: $(UI_SRCS) $(LIB)
	mkdir -p build/ui
	$(CC) $(CFLAGS) -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -I$(UI) -I$(IPC) -DIPC_RUN_DIR='"$(B)"' \
		-DBATTERY_DIR='"$(B)/batter[y]/"' -DBATTERY_POLL_MS=100 -DWPA_SOCK='"$(B)/wpa"' -DDATA_DIR='"$(B)/data"' -DLOCALTIME='"$(B)/localtime"' \
		$^ $(NCURSES_LIBS) $(CRYPTO) -o $@

clean:
	rm -rf build
