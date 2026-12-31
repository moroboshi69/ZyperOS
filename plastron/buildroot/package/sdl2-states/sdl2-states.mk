################################################################################
#
# sdl2-states: SDL2 for the ports that have save states, beside the system's
#
################################################################################

# The system's SDL2 again (package/sdl2): its version, source, options
# (external.mk's too) and patches, so the two are one library but for this
# package's own patch
SDL2_STATES_VERSION = $(SDL2_VERSION)
SDL2_STATES_SOURCE = $(SDL2_SOURCE)
SDL2_STATES_SITE = $(SDL2_SITE)
SDL2_STATES_DL_SUBDIR = sdl2
SDL2_STATES_LICENSE = $(SDL2_LICENSE)
SDL2_STATES_LICENSE_FILES = $(SDL2_LICENSE_FILES)
SDL2_STATES_CONF_ENV = $(SDL2_CONF_ENV)
SDL2_STATES_CONF_OPTS = $(SDL2_CONF_OPTS)
# After it, which has everything both build with in staging by then
SDL2_STATES_DEPENDENCIES = sdl2

# The boards' patches of sdl2 come first: this package's is made on them
define SDL2_STATES_SDL2_PATCHES
	$(foreach dir,$(wildcard $(addsuffix /sdl2,$(call qstrip,$(BR2_GLOBAL_PATCH_DIR)))),\
		$(APPLY_PATCHES) $(@D) $(dir) \*.patch$(sep))
endef
SDL2_STATES_PRE_PATCH_HOOKS += SDL2_STATES_SDL2_PATCHES

# The library alone, by the name a program asks for, in a folder no program
# looks in by itself
define SDL2_STATES_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/build/.libs/libSDL2-2.0.so.0 \
		$(TARGET_DIR)/usr/lib/zyperos/states/libSDL2-2.0.so.0
endef

$(eval $(autotools-package))
