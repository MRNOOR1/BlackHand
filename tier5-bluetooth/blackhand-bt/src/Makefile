# blackhand-bt. Buildroot passes CC, CFLAGS and PKG_CONFIG (TARGET_CONFIGURE_OPTS).
override CFLAGS += -Wall -Wextra -I$(STAGING_DIR)/usr/include/blackhand $(shell $(PKG_CONFIG) --cflags gio-2.0)
LIBS = -L$(STAGING_DIR)/usr/lib -lblackhand-ipc $(shell $(PKG_CONFIG) --libs gio-2.0)

all:
	$(CC) $(CFLAGS) $(LDFLAGS) -o blackhand-bt main.c $(LIBS)

clean:
	rm -f blackhand-bt
