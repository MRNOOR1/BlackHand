################################################################################
# blackhand-ui
################################################################################

BLACKHAND_UI_VERSION = 0.2
BLACKHAND_UI_SITE = $(BR2_EXTERNAL_BLACKHAND_PATH)/tier4-ui/blackhand-ui/src
BLACKHAND_UI_SITE_METHOD = local
BLACKHAND_UI_DEPENDENCIES = notcurses blackhand-ipc openssl

BLACKHAND_UI_MODULE_DIRS =
ifeq ($(BR2_PACKAGE_BLACKHAND_BT),y)
BLACKHAND_UI_MODULE_DIRS += $(BR2_EXTERNAL_BLACKHAND_PATH)/tier5-bluetooth/ui
endif
ifeq ($(BR2_PACKAGE_BLACKHAND_AUDIO),y)
BLACKHAND_UI_MODULE_DIRS += $(BR2_EXTERNAL_BLACKHAND_PATH)/tier6-apps/ui
endif
ifeq ($(BR2_PACKAGE_BLACKHAND_PHONE_APPS),y)
BLACKHAND_UI_MODULE_DIRS += $(BR2_EXTERNAL_BLACKHAND_PATH)/tier8-phone-apps/ui
endif
ifeq ($(BR2_PACKAGE_BLACKHAND_GPS),y)
BLACKHAND_UI_MODULE_DIRS += $(BR2_EXTERNAL_BLACKHAND_PATH)/tier9-gps/ui
endif

BLACKHAND_UI_EMPTY :=
BLACKHAND_UI_SPACE := $(BLACKHAND_UI_EMPTY) $(BLACKHAND_UI_EMPTY)
ifneq ($(strip $(BLACKHAND_UI_MODULE_DIRS)),)
BLACKHAND_UI_CONF_OPTS += -DBLACKHAND_UI_MODULES="$(subst $(BLACKHAND_UI_SPACE),;,$(strip $(BLACKHAND_UI_MODULE_DIRS)))"
endif

$(eval $(cmake-package))
