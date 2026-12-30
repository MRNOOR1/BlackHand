# Tier 6 host tests: the WAV writer, then the MUSIC and MEMOS screens in the
# real UI on the real audio and storage daemons, with made-up earphones
# (ui.sh). Never touches a real /data or /run.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
AUDIO = ../blackhand-audio/src
IPC = ../../tier3-plumbing/blackhand-ipc/src
UI = ../../tier4-ui/blackhand-ui/src
LIB = $(IPC)/ipc.c $(IPC)/country_codes.c $(IPC)/cJSON.c
B = $(abspath build)
BUILD_DIR = build
RUN = -DIPC_RUN_DIR='"$(B)"'
# The UI's sources as CMakeLists.txt lists them, plus tier 6's (module.cmake).
UI_SRCS = $(addprefix $(UI)/,$(shell sed -n '/add_executable(blackhand-ui/,/)/p' $(UI)/CMakeLists.txt | grep -o '[A-Za-z0-9_/.-]*\.c')) \
	$(addprefix ../ui/,$(shell grep -o '[a-z_]*\.c' ../ui/module.cmake))
WRAP = $(addprefix -Wl$(comma)--wrap=snd_pcm_,open writei readi wait)
comma = ,

.PHONY: check clean
check: build/wav.bin build/storage build/audio build/bh-ipc build/ui/blackhand-ui
	build/wav.bin
	sh ui.sh $(B)

$(BUILD_DIR):
	mkdir -p $@
build/wav.bin: test_wav_file.c $(AUDIO)/wav_file.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(AUDIO) $^ -o $@
build/storage: ../../tier3-plumbing/blackhand-storage/src/storage_service.c $(LIB) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(IPC) -DDATA_DIR='"$(B)/data"' $(RUN) $^ -o $@
build/audio: $(wildcard $(AUDIO)/*.c) fake_earphones.c $(LIB) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(IPC) -I$(AUDIO) $(RUN) -DMEDIA_DIR='"$(B)/data/media"' \
		-DEARPHONES_GONE='"$(B)/gone"' $^ $(WRAP) -lasound -lmpg123 -lpthread -o $@
build/bh-ipc: $(IPC)/bh_ipc.c $(LIB) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(IPC) $(RUN) $^ -o $@
build/ui/blackhand-ui: $(UI_SRCS) $(LIB)
	mkdir -p build/ui
	$(CC) $(CFLAGS) -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -I$(UI) -I$(IPC) -I../ui $(RUN) \
		-DLOCALTIME='"$(B)/localtime"' $^ $(shell pkg-config --libs notcurses libcrypto) -o $@

clean:
	rm -rf $(BUILD_DIR)
