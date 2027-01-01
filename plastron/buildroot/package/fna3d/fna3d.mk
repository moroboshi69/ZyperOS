################################################################################
#
# fna3d: FNA3D with a Vulkan path that works on Mali-G31, for FNA ports
#
################################################################################

FNA3D_VERSION = 22.03
FNA3D_SITE = $(call github,FNA-XNA,FNA3D,$(FNA3D_VERSION))
FNA3D_LICENSE = Zlib (FNA3D, MojoShader), Apache-2.0 or MIT (Vulkan-Headers)
FNA3D_LICENSE_FILES = LICENSE MojoShader/LICENSE.txt Vulkan-Headers/LICENSE.txt
FNA3D_DEPENDENCIES = sdl2

# The release tarball is the repository without its two submodules: the
# commits tag 22.03 names for them
FNA3D_MOJOSHADER_VERSION = 76293ed6d5c4bb33875abb92979309e2797cc6ed
FNA3D_VULKAN_HEADERS_VERSION = 85470b32ad5d0d7d67fdf411b6e7b502c09c9c52
FNA3D_MOJOSHADER_TARBALL = mojoshader-$(FNA3D_MOJOSHADER_VERSION).tar.gz
FNA3D_VULKAN_HEADERS_TARBALL = Vulkan-Headers-$(FNA3D_VULKAN_HEADERS_VERSION).tar.gz
FNA3D_EXTRA_DOWNLOADS = \
	https://github.com/icculus/mojoshader/archive/$(FNA3D_MOJOSHADER_VERSION)/$(FNA3D_MOJOSHADER_TARBALL) \
	https://github.com/KhronosGroup/Vulkan-Headers/archive/$(FNA3D_VULKAN_HEADERS_VERSION)/$(FNA3D_VULKAN_HEADERS_TARBALL)

define FNA3D_EXTRACT_SUBMODULES
	$(call suitable-extractor,$(FNA3D_MOJOSHADER_TARBALL)) $(FNA3D_DL_DIR)/$(FNA3D_MOJOSHADER_TARBALL) | \
		$(TAR) --strip-components=1 -C $(@D)/MojoShader $(TAR_OPTIONS) -
	$(call suitable-extractor,$(FNA3D_VULKAN_HEADERS_TARBALL)) $(FNA3D_DL_DIR)/$(FNA3D_VULKAN_HEADERS_TARBALL) | \
		$(TAR) --strip-components=1 -C $(@D)/Vulkan-Headers $(TAR_OPTIONS) -
endef
FNA3D_POST_EXTRACT_HOOKS += FNA3D_EXTRACT_SUBMODULES

FNA3D_CONF_OPTS = -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5

# The library alone, outside the library path: a port runs with its own
# copy unless the port start covers that one with this for it
# (sd/zyperos/launch.sh, run_port). No header and nothing in staging
define FNA3D_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/libFNA3D.so.0 $(TARGET_DIR)/usr/lib/fna3d/libFNA3D.so.0
endef

$(eval $(cmake-package))
