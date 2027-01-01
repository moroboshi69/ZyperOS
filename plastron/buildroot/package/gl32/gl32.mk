################################################################################
#
# gl32: OpenGL ES 2.0 for 32-bit ports where the GPU driver is 64-bit only
#
################################################################################

# ZyperOS's own gl32/, read where it is, as package/zyperos reads the tree
GL32_VERSION = local
GL32_SITE = /zyperos/gl32
GL32_SITE_METHOD = local
GL32_LICENSE = GPL-3.0
# gen.py makes both sides' code from gles2.list, on the build machine
GL32_DEPENDENCIES = host-python3
GL32_MAKE = $(TARGET_MAKE_ENV) $(MAKE) -C $(@D) OUT=$(@D)/out PYTHON=$(HOST_DIR)/bin/python3 \
	CC="$(TARGET_CC)" CFLAGS="$(TARGET_CFLAGS)"

ifeq ($(BR2_PACKAGE_GL32_SERVER),y)
# The window is SDL2's and the calls are the handheld's own driver's: its
# libGLESv2 and headers come from the package that carries the driver
GL32_DEPENDENCIES += sdl2 $(if $(BR2_PACKAGE_PVR_GE8300),pvr-ge8300) $(if $(BR2_PACKAGE_MALI_G57),mali-g57)
define GL32_BUILD_SERVER
	$(GL32_MAKE) server SDL_CFLAGS="$$($(STAGING_DIR)/usr/bin/sdl2-config --cflags)" \
		SDL_LIBS="$$($(STAGING_DIR)/usr/bin/sdl2-config --libs)" GLES_LIBS="-lGLESv2"
endef
define GL32_INSTALL_SERVER
	$(INSTALL) -D -m 0755 $(@D)/out/gl32-server $(TARGET_DIR)/usr/libexec/gl32-server
endef
endif

ifeq ($(BR2_PACKAGE_GL32_CLIENT),y)
# The 32-bit build's EGL and OpenGL ES, for the packages that ask for one
# (SDL2). It has no headers of its own to give: SDL2 builds against the
# Khronos headers in its own source, and the ports come built.
GL32_PROVIDES = libegl libgles
define GL32_BUILD_CLIENT
	$(GL32_MAKE) client
endef
# One file under the two names a port asks for: the loader takes both for
# the one library they are
define GL32_INSTALL_CLIENT
	$(INSTALL) -D -m 0755 $(@D)/out/libgl32.so $(TARGET_DIR)/usr/lib/libgl32.so
	ln -sf libgl32.so $(TARGET_DIR)/usr/lib/libEGL.so.1
	ln -sf libgl32.so $(TARGET_DIR)/usr/lib/libGLESv2.so.2
endef
endif

define GL32_BUILD_CMDS
	$(GL32_BUILD_SERVER)
	$(GL32_BUILD_CLIENT)
endef

define GL32_INSTALL_TARGET_CMDS
	$(GL32_INSTALL_SERVER)
	$(GL32_INSTALL_CLIENT)
endef

$(eval $(generic-package))
