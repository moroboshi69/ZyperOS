################################################################################
#
# zyper-tailscale: Private Network's Tailscale program (tailnet/README.md)
#
################################################################################

# Tailscale's version: the program is one more command of its source, so it
# is built with the modules of Tailscale's own go.sum and with nothing else
ZYPER_TAILSCALE_VERSION = 1.106.8
ZYPER_TAILSCALE_SITE = $(call github,tailscale,tailscale,v$(ZYPER_TAILSCALE_VERSION))
ZYPER_TAILSCALE_LICENSE = GPL-3.0-only (the program), BSD-3-Clause (Tailscale)
ZYPER_TAILSCALE_LICENSE_FILES = LICENSE
ZYPER_TAILSCALE_GOMOD = tailscale.com
ZYPER_TAILSCALE_BUILD_TARGETS = cmd/zyper-tailscale

# Its Go, for the vendoring at the download and for the build. The proxy has
# each module in one file; go.sum holds what is in it.
ZYPER_TAILSCALE_DOWNLOAD_DEPENDENCIES = host-tailscale-go
ZYPER_TAILSCALE_DEPENDENCIES = host-tailscale-go
ZYPER_TAILSCALE_GO_ENV = \
	GOROOT="$(HOST_TAILSCALE_GO_ROOT)" \
	GOTOOLDIR="$(HOST_TAILSCALE_GO_ROOT)/pkg/tool/linux_$(call qstrip,$(BR2_PACKAGE_HOST_GO_BIN_HOST_ARCH))" \
	GOCACHE="$(HOST_DIR)/share/tailscale-go-cache" \
	PATH="$(HOST_TAILSCALE_GO_ROOT)/bin":$(BR_PATH) \
	GOPROXY=https://proxy.golang.org \
	CGO_ENABLED=0

ZYPER_TAILSCALE_SRC = /zyperos/tailnet
ZYPER_TAILSCALE_PROGRAM = $(addprefix $(ZYPER_TAILSCALE_SRC)/,main.go lines.go run.go tunnel.go)
# What of this repository it is built from (plastron/scripts/build.sh)
ZYPER_TAILSCALE_PLASTRON_INPUTS = $(ZYPER_TAILSCALE_PROGRAM)
define ZYPER_TAILSCALE_ADD_PROGRAM
	mkdir -p $(@D)/cmd/zyper-tailscale
	cp $(ZYPER_TAILSCALE_PROGRAM) $(@D)/cmd/zyper-tailscale/
endef
ZYPER_TAILSCALE_POST_PATCH_HOOKS += ZYPER_TAILSCALE_ADD_PROGRAM

# What a handheld that only carries its player's devices has no use for, out:
# Tailscale's own list for the smallest build (go run ./cmd/featuretags --min)
# without what joins, finds the way and says so: ipnbus, netstack,
# nattraversal, portmapper, udptransport, health, bakedroots, cachenetmap.
# logtail out is the one that matters: nothing of the player's goes to
# Tailscale's log service. dns and osrouter out: the handheld's name server
# and routes stay as they are.
ZYPER_TAILSCALE_TAGS = tailnet \
	ts_omit_ace ts_omit_acme ts_omit_advertiseexitnode ts_omit_advertiseroutes \
	ts_omit_androidbin ts_omit_androiddns ts_omit_appconnectors ts_omit_aws \
	ts_omit_bird ts_omit_c2n ts_omit_captiveportal ts_omit_capture ts_omit_cliconndiag \
	ts_omit_clientmetrics ts_omit_clientupdate ts_omit_cloud ts_omit_colorable \
	ts_omit_completion ts_omit_completion_scripts ts_omit_conn25 ts_omit_connreject \
	ts_omit_dbus ts_omit_debug ts_omit_debugeventbus ts_omit_debugportmapper \
	ts_omit_desktop_sessions ts_omit_dns ts_omit_dnsresolvecache ts_omit_doctor \
	ts_omit_drive ts_omit_exitnodehealth ts_omit_favorites ts_omit_flashappliance \
	ts_omit_gro ts_omit_hujsonconf ts_omit_identityfederation ts_omit_iptables \
	ts_omit_kube ts_omit_linkspeed ts_omit_linuxdnsfight ts_omit_listenrawdisco \
	ts_omit_logtail ts_omit_netlog ts_omit_networkmanager ts_omit_oauthkey \
	ts_omit_osrouter ts_omit_outboundproxy ts_omit_peerapiclient ts_omit_peerapiserver \
	ts_omit_portlist ts_omit_posture ts_omit_qrcodes ts_omit_relayserver \
	ts_omit_remoteconfig ts_omit_resolved ts_omit_routecheck ts_omit_runtimemetrics \
	ts_omit_sdnotify ts_omit_serve ts_omit_serviceclientprefs ts_omit_ssh \
	ts_omit_synology ts_omit_syslog ts_omit_syspolicy ts_omit_systray ts_omit_taildrop \
	ts_omit_tailnetlock ts_omit_tap ts_omit_tpm ts_omit_tundevstats \
	ts_omit_unixsocketidentity ts_omit_useexitnode ts_omit_useproxy ts_omit_usermetrics \
	ts_omit_useroutes ts_omit_wakeonlan ts_omit_webbrowser ts_omit_webclient
ZYPER_TAILSCALE_LDFLAGS = -s -w -buildid= -X tailscale.com/version.shortStamp=$(ZYPER_TAILSCALE_VERSION)

define ZYPER_TAILSCALE_BUILD_CMDS
	cd $(@D); \
	$(HOST_GO_TARGET_ENV) $(ZYPER_TAILSCALE_GO_ENV) \
		$(HOST_TAILSCALE_GO_ROOT)/bin/go build $(ZYPER_TAILSCALE_BUILD_OPTS) \
		-o $(@D)/bin/zyper-tailscale ./cmd/zyper-tailscale
endef

$(eval $(golang-package))
