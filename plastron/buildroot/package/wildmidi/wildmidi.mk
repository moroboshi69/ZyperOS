################################################################################
#
# wildmidi
#
################################################################################

WILDMIDI_VERSION = 0.5.2
WILDMIDI_SITE = https://github.com/Mindwerks/wildmidi/releases/download/wildmidi-$(WILDMIDI_VERSION)
WILDMIDI_LICENSE = LGPL-3.0+
WILDMIDI_LICENSE_FILES = COPYING docs/license/LGPLv3.txt docs/license/GPLv3.txt
# Build the legacy MIDI path used by the game, without the optional third-party
# synthesizers or the standalone player. No headers enter the SDK.
WILDMIDI_CONF_OPTS = \
	-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
	-DBUILD_SHARED_LIBS=ON \
	-DWANT_PLAYER=OFF \
	-DWANT_STATIC=OFF \
	-DWANT_SF2=OFF \
	-DWANT_MAFM=OFF \
	-DWANT_RPATH=OFF

$(eval $(cmake-package))
