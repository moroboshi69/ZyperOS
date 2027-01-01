################################################################################
#
# hwdog: pets the hardware watchdog, from init's first step on
#
################################################################################

HWDOG_VERSION = 1.0
HWDOG_SITE = $(BR2_EXTERNAL_PX2_PATH)/package/hwdog/src
HWDOG_SITE_METHOD = local
HWDOG_LICENSE = GPL-3.0+
HWDOG_LICENSE_FILES = LICENSE
# Which input devices are the handheld's own, ZyperOS's src/device/evown.h,
# outside this folder, so plastron's build.sh is told to watch it
HWDOG_PLASTRON_INPUTS = /zyperos/src/device/evown.h

define HWDOG_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -Wall -Wextra -iquote /zyperos/src \
		-DHOLD_MS=$(or $(BR2_PACKAGE_HWDOG_POWER_MS),0) \
		-DHOLD_LATE_MS=$(or $(BR2_PACKAGE_HWDOG_POWER_LATE_MS),0) \
		-DHOLD_LOOK=$(if $(BR2_PACKAGE_HWDOG_POWER_LOOK),1,0) \
		-o $(@D)/hwdog $(@D)/hwdog.c
endef

define HWDOG_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/hwdog $(TARGET_DIR)/usr/sbin/hwdog
endef

$(eval $(generic-package))
