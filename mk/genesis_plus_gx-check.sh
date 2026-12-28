#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# A built Genesis Plus GX: the picture after a state is loaded, on every
# console it plays here (mk/state-picture.sh). mk/build-small-cores.sh runs it
# on the core it builds, before installing it.
#
#   sh mk/genesis_plus_gx-check.sh [core.so]    default vendor/cores/genesis_plus_gx_libretro.so
exec env STATE_PICTURE_IMAGE=zyperos-flycast2021 sh "$(dirname "$0")/state-picture.sh" genesis_plus_gx "$@"
