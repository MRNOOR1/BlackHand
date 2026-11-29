################################################################################
# blackhand-init
################################################################################

BLACKHAND_INIT_VERSION = 0.2
BLACKHAND_INIT_SITE = $(BR2_EXTERNAL_BLACKHAND_PATH)/tier1-boot/blackhand-init/src
BLACKHAND_INIT_SITE_METHOD = local

define BLACKHAND_INIT_BUILD_CMDS
	$(MAKE) $(TARGET_CONFIGURE_OPTS) CFLAGS="$(TARGET_CFLAGS) -Wall -Wextra" -C $(@D)
endef

define BLACKHAND_INIT_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/blackhand-init    $(TARGET_DIR)/sbin/blackhand-init
	$(INSTALL) -D -m 0755 $(@D)/blackhand-svc-mgr $(TARGET_DIR)/usr/bin/blackhand-svc-mgr
endef

$(eval $(generic-package))
