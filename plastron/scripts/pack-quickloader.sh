#!/bin/sh
# Runs in an x86 container (loaderimage, as in pack-bootloader.sh): packs what
# build-quickloader.sh left into board/r36s/bootloader/quick.bin, which
# post-image.sh puts at the card's sector 26624. quick.sums has the sum of the
# whole place, 1 MiB, as the handheld reads it.
set -eu
cd /work/bootloader
D=/src/buildroot/board/r36s/bootloader
rkbin/loaderimage --pack --uboot u-boot-quick-dtb.bin quick.img 0x00200000 > /dev/null
head -c 1048576 quick.img > quick.copy
echo "$(sed -n 's/^quick //p' "$D/quick.sums")  quick.copy" | sha256sum -c -
# Without the zeros behind it, in whole sectors
size=$(sed '$!d' "$D/quick.size")
head -c "$size" quick.copy > "$D/quick.bin.new"
[ "$(tail -c +$((size + 1)) quick.copy | tr -d '\0' | wc -c)" -eq 0 ]
mv "$D/quick.bin.new" "$D/quick.bin"
ls -l "$D/quick.bin"
