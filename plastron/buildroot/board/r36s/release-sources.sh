# What a release's sources carry of this board that Buildroot's legal-info
# cannot: what is built outside it. Sourced by scripts/release.sh, with
# SOURCES (legal-info/sources), DEVICE, DEVICE_NAME and OUTPUT set.
#
# The R36S boots the Pixel 2's U-Boot (board/r36s/post-image.sh copies
# board/px2/bootloader/u-boot-px2.bin): built outside Buildroot (make
# bootloader) and committed, so its source goes in as the Pixel 2's does,
# from the Pixel 2's own file. Its kernel is built in Buildroot, so
# legal-info has it.
. /src/buildroot/board/px2/release-sources.sh
# The quick loader is that U-Boot with these files in it (make quickloader)
cp -R /src/buildroot/board/r36s/u-boot/quick "$UBOOT/plastron-quick"
