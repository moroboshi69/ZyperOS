################################################################################
#
# libusbmuxd: the library that speaks to usbmuxd (package/usbmuxd)
#
################################################################################

LIBUSBMUXD_VERSION = 2.1.1
LIBUSBMUXD_SITE = https://github.com/libimobiledevice/libusbmuxd/releases/download/$(LIBUSBMUXD_VERSION)
LIBUSBMUXD_SOURCE = libusbmuxd-$(LIBUSBMUXD_VERSION).tar.bz2
LIBUSBMUXD_LICENSE = LGPL-2.1+ (library), GPL-2.0+ (tools, not in the image)
LIBUSBMUXD_LICENSE_FILES = COPYING
LIBUSBMUXD_INSTALL_STAGING = YES
LIBUSBMUXD_DEPENDENCIES = host-pkgconf libimobiledevice-glue libplist

# Its tools forward a port to an iPhone's: nothing here asks for one
define LIBUSBMUXD_NO_TOOLS
	rm -f $(TARGET_DIR)/usr/bin/iproxy $(TARGET_DIR)/usr/bin/inetcat
endef
LIBUSBMUXD_POST_INSTALL_TARGET_HOOKS += LIBUSBMUXD_NO_TOOLS

$(eval $(autotools-package))
