################################################################################
#
# libimobiledevice: what usbmuxd pairs with an iPhone through (package/usbmuxd)
#
################################################################################

LIBIMOBILEDEVICE_VERSION = 1.4.0
LIBIMOBILEDEVICE_SITE = https://github.com/libimobiledevice/libimobiledevice/releases/download/$(LIBIMOBILEDEVICE_VERSION)
LIBIMOBILEDEVICE_SOURCE = libimobiledevice-$(LIBIMOBILEDEVICE_VERSION).tar.bz2
LIBIMOBILEDEVICE_LICENSE = LGPL-2.1+
LIBIMOBILEDEVICE_LICENSE_FILES = COPYING COPYING.LESSER
LIBIMOBILEDEVICE_INSTALL_STAGING = YES
LIBIMOBILEDEVICE_DEPENDENCIES = host-pkgconf libimobiledevice-glue libplist \
	libtatsu libusbmuxd openssl
# OpenSSL, which the images have for curl. No pairing over Wi-Fi: the cable is
# the only way here
LIBIMOBILEDEVICE_CONF_OPTS = --with-openssl --without-gnutls \
	--without-mbedtls --without-cython --without-readline \
	--disable-wireless-pairing

# Its tools read an iPhone's files, backups and logs. The handheld wants the
# iPhone's internet and nothing else, so none of them is in the image
define LIBIMOBILEDEVICE_NO_TOOLS
	rm -f $(TARGET_DIR)/usr/bin/idevice* $(TARGET_DIR)/usr/bin/afcclient
endef
LIBIMOBILEDEVICE_POST_INSTALL_TARGET_HOOKS += LIBIMOBILEDEVICE_NO_TOOLS

$(eval $(autotools-package))
