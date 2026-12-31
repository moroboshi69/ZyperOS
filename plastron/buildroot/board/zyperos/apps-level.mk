# What a kernel Buildroot builds states about apps, as a word of its version
# text (uname -v, /proc/version): "#1 zyapps=1 SMP ...", from the number in
# its board's linux/apps-level. ZyperOS starts an app from the store only where
# the kernel that runs states at least the level its card folder asks
# (ZyperOS's src/zyrun.h, "What a kernel states about apps"). Not in the
# release (uname -r), which the modules carry. No file, no word, and no apps
# there. The TrimUI kernels, built outside Buildroot, have a script each.
#
# The board is the last of the kernel's config files': a fragment over the
# Pixel 2's config is that board's own kernel. The number goes in through the
# kernel build's own KBUILD_BUILD_VERSION, no patch, and the finished kernel is
# read for the word, so none leaves the build without it. Before that the
# config it was made with is held to what the level promises
# (board/zyperos/apps-level.needs): with one option missing the build stops.
# scripts/build.sh builds the kernel again when either file changes.
ifeq ($(BR2_LINUX_KERNEL),y)
PLASTRON_KERNEL_CONFIG := $(lastword $(call qstrip,$(BR2_LINUX_KERNEL_CUSTOM_CONFIG_FILE)) \
	$(call qstrip,$(BR2_LINUX_KERNEL_CONFIG_FRAGMENT_FILES)))
PLASTRON_APPS_LEVEL_FILE := $(wildcard $(dir $(PLASTRON_KERNEL_CONFIG))linux/apps-level)
ifneq ($(PLASTRON_APPS_LEVEL_FILE),)
PLASTRON_APPS_LEVEL := $(shell sh $(BR2_EXTERNAL_PX2_PATH)/../scripts/apps-level.sh $(PLASTRON_APPS_LEVEL_FILE))
ifeq ($(PLASTRON_APPS_LEVEL),)
$(error $(PLASTRON_APPS_LEVEL_FILE) has no number from 1 to 9999)
endif
LINUX_MAKE_ENV += KBUILD_BUILD_VERSION="1 zyapps=$(PLASTRON_APPS_LEVEL)"
LINUX_PLASTRON_INPUTS += $(PLASTRON_APPS_LEVEL_FILE) $(BR2_EXTERNAL_PX2_PATH)/board/zyperos/apps-level.needs
define PLASTRON_APPS_LEVEL_STATED
	sh $(BR2_EXTERNAL_PX2_PATH)/../scripts/apps-level.sh $(PLASTRON_APPS_LEVEL_FILE) $(@D)/.config > /dev/null
	[ -n "$$(strings $(@D)/arch/arm64/boot/Image | sed -n '/^Linux version .* zyapps=$(PLASTRON_APPS_LEVEL) /p')" ] || \
		{ echo "linux: the kernel does not state zyapps=$(PLASTRON_APPS_LEVEL)" >&2; exit 1; }
endef
LINUX_POST_BUILD_HOOKS += PLASTRON_APPS_LEVEL_STATED
endif
endif
