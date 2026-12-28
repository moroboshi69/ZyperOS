#!/bin/sh
# The word "store" in an image's "has" line (/etc/zyperos/system), which the
# launcher asks before it offers Get Apps (ZyperOS's docs/apps.md): added
# only to an image that has BOTH the store's engine, /usr/lib/zyperos/zystore,
# and at least one key of the store's in /etc/zyperos/catalog-keys. A build
# from a ZyperOS with no key in res/apps/keys carries the program and no
# store: nothing it could fetch would verify, so nothing offers it.
#
#   has-store.sh TARGET_DIR
#
# Run by the package's install after the system file, the keys and zystore
# are in TARGET_DIR (zyperos.mk, ZYPEROS_INSTALL_ZYSTORE). It looks at what
# is there, not at what the build meant to put there. Running it again
# changes nothing. ZyperOS's make check-zystore runs it on scratch folders.
set -eu
T=${1:?usage: has-store.sh TARGET_DIR}
SYS=$T/etc/zyperos/system

[ -f "$SYS" ] || { echo "has-store: no $SYS" >&2; exit 1; }
[ -x "$T/usr/lib/zyperos/zystore" ] || exit 0
ls "$T"/etc/zyperos/catalog-keys/*.pem > /dev/null 2>&1 || exit 0
grep -Eq '^has( .*)? store( |$)' "$SYS" && exit 0
grep -q '^has' "$SYS" || { echo "has-store: $SYS has no \"has\" line" >&2; exit 1; }
sed 's/^has\(.*\)$/has\1 store/' "$SYS" > "$SYS.new"
mv "$SYS.new" "$SYS"
