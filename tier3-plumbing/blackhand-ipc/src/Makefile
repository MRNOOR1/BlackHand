# libblackhand-ipc.a (framing, replies, cJSON, E.164) and the bh-ipc tool.
CC     ?= $(CROSS_COMPILE)gcc
AR     ?= $(CROSS_COMPILE)ar
CFLAGS ?= -O2
override CFLAGS += -Wall -Wextra
OBJS = ipc.o country_codes.o cJSON.o

all: libblackhand-ipc.a bh-ipc

libblackhand-ipc.a: $(OBJS)
	$(AR) rcs $@ $(OBJS)

bh-ipc: bh_ipc.c libblackhand-ipc.a
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ bh_ipc.c libblackhand-ipc.a

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) libblackhand-ipc.a bh-ipc
