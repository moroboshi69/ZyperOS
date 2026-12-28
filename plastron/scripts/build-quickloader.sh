#!/bin/sh
# The R36S's quick loader (board/r36s/u-boot/quick): the U-Boot that
# build-bootloader.sh has just built, with zyquick in it, packed as the first
# loader wants it. Run after build-bootloader.sh, in the same container and on
# the same tree. Stops when today's U-Boot did not come out as it is in the
# repository: another compiler would give both loaders another build.
# pack-quickloader.sh packs it (an x86 tool).
set -eu
Q=/src/buildroot/board/r36s/u-boot/quick
S=/work/bootloader/u-boot-v2025.10
echo "$(sed -n 's/^u-boot-dtb.bin //p' "$Q/built.sums")  /work/bootloader/u-boot-dtb.bin" | sha256sum -c -
cd "$S"
python3 -I "$Q/hook.py" "$S" "$Q"
SOURCE_DATE_EPOCH=$(sed -n 's/^UBOOT_EPOCH=//p' /src/scripts/build-bootloader.sh) make -j"$(nproc)" u-boot-dtb.bin
cp u-boot-dtb.bin /work/bootloader/u-boot-quick-dtb.bin
echo "$(sed -n 's/^u-boot-quick-dtb.bin //p' "$Q/built.sums")  /work/bootloader/u-boot-quick-dtb.bin" | sha256sum -c -
