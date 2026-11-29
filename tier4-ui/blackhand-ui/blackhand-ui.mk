################################################################################
# blackhand-ui
################################################################################

BLACKHAND_UI_VERSION = 0.2
BLACKHAND_UI_SITE = $(BR2_EXTERNAL_BLACKHAND_PATH)/tier4-ui/blackhand-ui/src
BLACKHAND_UI_SITE_METHOD = local
BLACKHAND_UI_DEPENDENCIES = notcurses blackhand-ipc openssl

# Tier 5 in the build: compile its phone apps into the UI.
ifeq ($(BR2_PACKAGE_BLACKHAND_MODEM),y)
BLACKHAND_UI_CONF_OPTS += -DPHONE_UI_DIR=$(BR2_EXTERNAL_BLACKHAND_PATH)/tier5-phone/ui
endif

$(eval $(cmake-package))
