################################################################################
#
# quickload: the record for the quick loader (board/r36s/u-boot/quick)
#
################################################################################

QUICKLOAD_VERSION = 1.0
QUICKLOAD_SITE = $(BR2_EXTERNAL_PX2_PATH)/package/quickload/src
QUICKLOAD_SITE_METHOD = local
QUICKLOAD_LICENSE = GPL-3.0+
QUICKLOAD_LICENSE_FILES = LICENSE
# The record's form is one file for the loader and for the writer
QUICKLOAD_FORM = $(BR2_EXTERNAL_PX2_PATH)/board/r36s/u-boot/quick
QUICKLOAD_PLASTRON_INPUTS = $(QUICKLOAD_FORM)/zyquick.h

define QUICKLOAD_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -Wall -Wextra -Wno-unused-parameter \
		-iquote $(QUICKLOAD_FORM) -o $(@D)/zyquick-write $(@D)/zyquick-write.c
endef

# In /usr/lib/zyperos, with the other programs that only the system starts.
# The launcher runs quickload begin (ZyperOS's src/shelf_draw.c, quickload_tick), lastoff the
# record at the end
define QUICKLOAD_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/zyquick-write $(TARGET_DIR)/usr/lib/zyperos/zyquick-write
	$(INSTALL) -D -m 0755 $(@D)/zyquick.sh $(TARGET_DIR)/usr/lib/zyperos/zyquick
	$(INSTALL) -D -m 0755 $(@D)/quickload.sh $(TARGET_DIR)/usr/lib/zyperos/quickload
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_PX2_PATH)/board/r36s/bootloader/quick.sums $(TARGET_DIR)/usr/lib/zyperos/quick.sums
endef

$(eval $(generic-package))
