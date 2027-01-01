################################################################################
#
# usbmuxd: pairs with an iPhone on the USB port, for its internet
#
################################################################################

# Its last release, 1.1.1, is from 2020: this is its main branch of 2026-11-25
USBMUXD_VERSION = 78a75a31a6c016782a7aeb82cc14b331a7adbc83
USBMUXD_SITE = $(call github,libimobiledevice,usbmuxd,$(USBMUXD_VERSION))
USBMUXD_LICENSE = GPL-2.0 or GPL-3.0
USBMUXD_LICENSE_FILES = COPYING.GPLv2 COPYING.GPLv3
USBMUXD_DEPENDENCIES = host-pkgconf libimobiledevice libimobiledevice-glue \
	libplist libusb
# Not a release's tarball: no configure in it, and its version is asked of git
# unless RELEASE_VERSION says it
USBMUXD_AUTORECONF = YES
USBMUXD_AUTORECONF_ENV = RELEASE_VERSION=1.1.1-git20261125
# No udev and no systemd here: the launcher starts it
USBMUXD_CONF_OPTS = --with-preflight --without-udev --without-systemd

$(eval $(autotools-package))
