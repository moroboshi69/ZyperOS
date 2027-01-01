################################################################################
#
# zyperos-oneclock: a saved program's clocks go on after a restart, on a
# kernel with no time namespaces
#
################################################################################

ZYPEROS_ONECLOCK_VERSION = 1.0
ZYPEROS_ONECLOCK_SITE = $(BR2_EXTERNAL_PX2_PATH)/package/zyperos-oneclock/src
ZYPEROS_ONECLOCK_SITE_METHOD = local
ZYPEROS_ONECLOCK_LICENSE = GPL-3.0

define ZYPEROS_ONECLOCK_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -Wall -Wextra -fPIC -shared \
		-o $(@D)/oneclock.so $(@D)/oneclock.c -ldl
endef

define ZYPEROS_ONECLOCK_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/oneclock.so $(TARGET_DIR)/usr/lib/zyperos/oneclock.so
endef

$(eval $(generic-package))
