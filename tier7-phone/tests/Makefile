# Tier 7 host tests: SMS PDUs, modem replies, the software serial and history
# writes. The daemon itself is driven by tier 8's and 9's UI tests, with a fake modem.
CC ?= cc
CFLAGS ?= -Wall -Wextra -O2
IPC = ../../tier3-plumbing/blackhand-ipc/src
MODEM = ../blackhand-modem/src
CPPFLAGS += -I$(IPC) -I$(MODEM)
BUILD_DIR = build
BINS = $(addprefix $(BUILD_DIR)/,pdu.bin parse.bin modem-storage.bin softserial.bin)

# The PDU decoder reads what the network sends: checked for overruns.
SANITIZE ?= -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all

.PHONY: check clean
check: $(BINS)
	@set -e; for t in $(BINS); do "$$t"; done

$(BUILD_DIR):
	mkdir -p $@
$(BUILD_DIR)/modem-storage.bin: test_modem_storage.c $(MODEM)/modem_storage.c $(IPC)/cJSON.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@
$(BUILD_DIR)/pdu.bin: test_pdu.c $(MODEM)/pdu.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(SANITIZE) $(CPPFLAGS) $^ -o $@
$(BUILD_DIR)/parse.bin: test_parse.c $(MODEM)/parse.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) $^ -o $@
$(BUILD_DIR)/softserial.bin: test_softserial.c $(MODEM)/at.c $(MODEM)/parse.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(SANITIZE) $(CPPFLAGS) test_softserial.c $(MODEM)/parse.c -o $@

clean:
	rm -rf $(BUILD_DIR)
