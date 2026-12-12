# Tier 6 host tests: the WAV writer.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
AUDIO = ../blackhand-audio/src
CPPFLAGS += -I$(AUDIO)
BUILD_DIR = build
BINS = $(addprefix $(BUILD_DIR)/,wav.bin)

.PHONY: check clean
check: $(BINS)
	@set -e; for t in $(BINS); do "$$t"; done

$(BUILD_DIR):
	mkdir -p $@
$(BUILD_DIR)/wav.bin: test_wav_file.c $(AUDIO)/wav_file.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@

clean:
	rm -rf $(BUILD_DIR)
