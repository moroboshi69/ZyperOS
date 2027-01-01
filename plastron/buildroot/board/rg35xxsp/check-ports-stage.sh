#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Final staging receipt, after the common post-build script and before the image.
set -eu
exec python3 "$BR2_EXTERNAL_PX2_PATH/board/rg35xxsp/check-ports-stage.py" --target-root "${1:?target root required}" --seal
