################################################################################
#
# libtatsu: asked for by libimobiledevice's configure, in staging alone
#
################################################################################

LIBTATSU_VERSION = 1.0.5
LIBTATSU_SITE = https://github.com/libimobiledevice/libtatsu/releases/download/$(LIBTATSU_VERSION)
LIBTATSU_SOURCE = libtatsu-$(LIBTATSU_VERSION).tar.bz2
LIBTATSU_LICENSE = LGPL-2.1+
LIBTATSU_LICENSE_FILES = COPYING
LIBTATSU_INSTALL_STAGING = YES
# Only libimobiledevice's tools load it, and the image has none of them
LIBTATSU_INSTALL_TARGET = NO
LIBTATSU_DEPENDENCIES = host-pkgconf libcurl libplist

$(eval $(autotools-package))
