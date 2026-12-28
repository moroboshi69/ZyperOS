################################################################################
#
# powerkey: a press of the power button shuts down cleanly
#
################################################################################

POWERKEY_VERSION = 1.0
POWERKEY_SITE = $(BR2_EXTERNAL_PX2_PATH)/package/powerkey/src
POWERKEY_SITE_METHOD = local
POWERKEY_LICENSE = GPL-3.0+
POWERKEY_LICENSE_FILES = LICENSE
# Which input devices are the handheld's own, ZyperOS's src/device/evown.h,
# outside this folder, so plastron's build.sh is told to watch it
POWERKEY_PLASTRON_INPUTS = /zyperos/src/device/evown.h

define POWERKEY_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -Wall -Wextra -iquote /zyperos/src \
		-o $(@D)/powerkey $(@D)/powerkey.c
endef

define POWERKEY_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/powerkey $(TARGET_DIR)/usr/sbin/powerkey
endef

$(eval $(generic-package))
