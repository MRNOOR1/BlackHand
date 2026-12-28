# Builds the storage daemon against libblackhand-ipc from staging.
CC     ?= $(CROSS_COMPILE)gcc
override CFLAGS += -Wall -Wextra -I$(STAGING_DIR)/usr/include/blackhand
LIBS    = -L$(STAGING_DIR)/usr/lib -lblackhand-ipc

all:
	$(CC) $(CFLAGS) $(LDFLAGS) -o blackhand-storage storage_service.c $(LIBS)

clean:
	rm -f blackhand-storage
