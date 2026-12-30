################################################################################
# blackhand-bt
################################################################################

BLACKHAND_BT_VERSION = 0.1
BLACKHAND_BT_SITE = $(BR2_EXTERNAL_BLACKHAND_PATH)/tier5-bluetooth/blackhand-bt/src
BLACKHAND_BT_SITE_METHOD = local
BLACKHAND_BT_DEPENDENCIES = blackhand-ipc libglib2 host-pkgconf

define BLACKHAND_BT_BUILD_CMDS
	$(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)
endef

define BLACKHAND_BT_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/blackhand-bt $(TARGET_DIR)/usr/bin/blackhand-bt
endef

$(eval $(generic-package))
