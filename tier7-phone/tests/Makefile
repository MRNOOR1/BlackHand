# Tier 7 host tests: modem history writes, SMS draft, GPS parsing.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
IPC = ../../tier3-plumbing/blackhand-ipc/src
UI = ../../tier4-ui/blackhand-ui/src
PHONE = ../ui
MODEM = ../blackhand-modem/src
CPPFLAGS += -I$(IPC) -I$(UI) -I$(UI)/services -I$(PHONE)/services -I$(MODEM)
BUILD_DIR = build
BINS = $(addprefix $(BUILD_DIR)/,modem-storage.bin draft.bin gps.bin)

.PHONY: check clean
check: $(BINS)
	@set -e; for t in $(BINS); do "$$t"; done

$(BUILD_DIR):
	mkdir -p $@
$(BUILD_DIR)/modem-storage.bin: test_modem_storage.c $(MODEM)/modem_storage.c $(IPC)/cJSON.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@
$(BUILD_DIR)/draft.bin: test_draft.c $(PHONE)/services/draft_service.c $(PHONE)/services/file_store.c $(IPC)/cJSON.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) '-DSMS_DRAFT_PATH="draft.json"' $^ -o $@
$(BUILD_DIR)/gps.bin: test_gps.c $(MODEM)/gps_service.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@

clean:
	rm -rf $(BUILD_DIR)
