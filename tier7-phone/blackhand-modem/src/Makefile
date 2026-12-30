# blackhand-modem: calls and SMS over the SIM7600.
CC     ?= $(CROSS_COMPILE)gcc
override CFLAGS += -Wall -Wextra -I$(STAGING_DIR)/usr/include/blackhand
LIBS    = -L$(STAGING_DIR)/usr/lib -lblackhand-ipc

SRCS = main.c at.c modem.c parse.c pdu.c modem_storage.c

all:
	$(CC) $(CFLAGS) -o blackhand-modem $(SRCS) $(LIBS)

clean:
	rm -f blackhand-modem
