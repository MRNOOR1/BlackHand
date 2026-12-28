################################################################################
# blackhand-ipc: a static library linked into every daemon and the UI, so
# only its headers go to staging. On the device there is just bh-ipc.
################################################################################

BLACKHAND_IPC_VERSION = 0.2
BLACKHAND_IPC_SITE = $(BR2_EXTERNAL_BLACKHAND_PATH)/tier3-plumbing/blackhand-ipc/src
BLACKHAND_IPC_SITE_METHOD = local
BLACKHAND_IPC_INSTALL_STAGING = YES

define BLACKHAND_IPC_BUILD_CMDS
	$(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)
endef

define BLACKHAND_IPC_INSTALL_STAGING_CMDS
	$(INSTALL) -D -m 0644 $(@D)/libblackhand-ipc.a $(STAGING_DIR)/usr/lib/libblackhand-ipc.a
	$(INSTALL) -D -m 0644 -t $(STAGING_DIR)/usr/include/blackhand \
		$(@D)/ipc.h $(@D)/cJSON.h $(@D)/country_codes.h $(@D)/ipc_dispatch.h
endef

define BLACKHAND_IPC_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/bh-ipc $(TARGET_DIR)/usr/bin/bh-ipc
endef

define BLACKHAND_IPC_USERS
	- - bh-ipc - * - - - BlackHand IPC
endef

$(eval $(generic-package))
