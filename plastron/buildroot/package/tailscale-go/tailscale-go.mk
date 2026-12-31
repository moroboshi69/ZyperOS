################################################################################
#
# tailscale-go: the Go that package/zyper-tailscale is built with
#
################################################################################

# The go line of Tailscale's go.mod. Once Buildroot's Go (package/go) is this
# or newer, this package goes.
TAILSCALE_GO_VERSION = 1.27.4
TAILSCALE_GO_SITE = https://go.dev/dl
TAILSCALE_GO_SOURCE = go$(TAILSCALE_GO_VERSION).linux-$(call qstrip,$(BR2_PACKAGE_HOST_GO_BIN_HOST_ARCH)).tar.gz
TAILSCALE_GO_DL_SUBDIR = go
HOST_TAILSCALE_GO_ACTUAL_SOURCE_TARBALL = go$(TAILSCALE_GO_VERSION).src.tar.gz
TAILSCALE_GO_LICENSE = BSD-3-Clause
TAILSCALE_GO_LICENSE_FILES = LICENSE

HOST_TAILSCALE_GO_ROOT = $(HOST_DIR)/lib/tailscale-go

# As it is unpacked, beside Buildroot's own and not in the PATH
define HOST_TAILSCALE_GO_INSTALL_CMDS
	rm -rf $(HOST_TAILSCALE_GO_ROOT)
	mkdir -p $(HOST_TAILSCALE_GO_ROOT)
	cp -a $(addprefix $(@D)/,bin go.env lib pkg src VERSION) $(HOST_TAILSCALE_GO_ROOT)/
endef

$(eval $(host-generic-package))
