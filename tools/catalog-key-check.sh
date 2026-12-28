#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The second half of make check-appcat: the app store's key tool
# (tools/catalog-key.sh) against the handheld's reader of the list
# (src/appcat.h, as build-native/appcat-check FILE KEYS runs it), with a key
# made here, in the check's own folder: nobody's image trusts it.
#
# 1. new makes a key and its public half under its id; id says the same for
#    both halves; a second new never writes over the first.
# 2. A list the tool signs is one the tool verifies and the reader takes; a
#    byte changed after it, and both refuse it. And the reader's command as
#    the catalog's robot runs it, on the tool's own lists: the lines it
#    prints for a list, --lines before the list is signed, --keep for a
#    newer and an older list, and a wrong use.
# 3. The two keys stay two: the tool signs with no key of System Update's,
#    and verifies against no folder of them.
# 4. The repository: no private key under res/, and every image gets the
#    store's keys in a folder of their own.
#
# Needs OpenSSL 3 or newer (Ed25519 signing) and the libcrypto the reader
# links; says it skipped without them, as check-update does.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=$ROOT/build-native/appcat-check
T=$ROOT/build-native/catalog-key-check
TOOL="sh $ROOT/tools/catalog-key.sh"
fails=0

ok()   { echo "  ok   $*"; }
bad()  { echo "  FAIL $*"; fails=$((fails + 1)); }

echo "the store's key tool"
if ! pkg-config --exists libcrypto 2>/dev/null; then
	echo "  skipped: no libcrypto here"
	exit 0
fi
case $(openssl version 2>/dev/null) in
"OpenSSL "[3-9]*|"OpenSSL "[1-9][0-9]*) ;;
*) echo "  skipped: no OpenSSL 3 here for Ed25519"; exit 0 ;;
esac
[ -x "$BIN" ] || { echo "  FAIL no $BIN: make build-native/appcat-check first" >&2; exit 1; }

# Only this check's own files, by their names
if [ -d "$T" ]; then
	find "$T" -type f \( -name '*.pem' -o -name '*.txt' -o -name '*.unsigned' -o -name out \) -exec rm -f {} +
fi
mkdir -p "$T/keys" "$T/update-keys" "$T/none"
export ZYPEROS_CATALOG_KEYS="$T/keys"
export ZYPEROS_UPDATE_KEYS="$T/update-keys"
KEY=$T/key.pem

# 1.
$TOOL new "$KEY" > "$T/out" 2>&1 || { bad "new: $(cat "$T/out")"; exit 1; }
ID=$($TOOL id "$KEY")
if [ ${#ID} = 16 ] && [ -f "$T/keys/$ID.pem" ] && [ "$($TOOL id "$T/keys/$ID.pem")" = "$ID" ] &&
	[ "$(ls "$T/keys" | wc -l | tr -d ' ')" = 1 ]; then
	ok "new: a private key, and its public half as <key id>.pem, the same id from both"
else
	bad "new: the key's id is '$ID', and the keys folder holds: $(ls "$T/keys")"
fi
grep -q "PRIVATE KEY" "$T/keys/$ID.pem" && bad "the public file holds the private key" ||
	ok "the public file holds no private key"
if $TOOL new "$KEY" > "$T/out" 2>&1; then bad "a second new wrote over the key"; else
	grep -q "is there already" "$T/out" && [ "$($TOOL id "$KEY")" = "$ID" ] &&
		ok "a second new is refused, the key as it was" || bad "a second new: $(cat "$T/out")"
fi

# 2.
cat > "$T/apps-1.unsigned" <<'EOF'
zyper-catalog 1
seq 7
api 1
app block-drop 32 3.2.0
name Block Drop
by kaori
kind games
what Puzzle game
line Falling blocks, forty lines, one more try.
runtime native
size 1887436 2201000
sha256 9f2c7b1e9f2c7b1e9f2c7b1e9f2c7b1e9f2c7b1e9f2c7b1e9f2c7b1e9f2c7b1e
url https://apps.example.org/releases/download/c7/block-drop-32.zyper
end-app
stop moss-quest 9 It sent data it did not say it would.
end 1
EOF
if $TOOL sign "$T/apps-1.unsigned" "$T/apps-1.txt" "$KEY" > "$T/out" 2>&1 &&
	[ "$(tail -n 1 "$T/apps-1.txt" | cut -d' ' -f1-2)" = "sign $ID" ] &&
	[ "$(sed '$d' "$T/apps-1.txt" | cmp - "$T/apps-1.unsigned" 2>&1)" = "" ]; then
	ok "sign: the list as it was, then a sign line with the key's id"
else
	bad "sign: $(cat "$T/out")"
fi
$TOOL verify "$T/apps-1.txt" > "$T/out" 2>&1 && grep -q "signed by key $ID" "$T/out" &&
	ok "verify: the tool takes what it signed" || bad "verify: $(cat "$T/out")"
# The reader's command, as the catalog's robot runs it: the verdict, then a
# line for each thing the list holds (tools/appcat-check.c says their form)
HOLDS="app block-drop 32 offered
stop moss-quest 9 It sent data it did not say it would."
SAY=$("$BIN" "$T/apps-1.txt" "$T/keys" 2>&1)
[ "$SAY" = "OK: 1 apps, seq 7, API level 1, signed by key $ID
$HOLDS" ] &&
	ok "the handheld's reader takes what the tool signed, and says what it holds" || bad "the reader on the tool's list: $SAY"
SAY=$("$BIN" --lines "$T/apps-1.unsigned" 2>&1)
[ "$SAY" = "UNSIGNED: 1 apps, seq 7, API level 1, no signature checked
$HOLDS" ] &&
	ok "--lines reads the list before it is signed, and says UNSIGNED" || bad "--lines on the unsigned list: $SAY"
SAY=$("$BIN" --lines "$T/apps-1.txt" 2>&1)
case $SAY in
"UNSIGNED: 1 apps, seq 7, API level 1, no signature checked
$HOLDS") ok "--lines on the signed list says UNSIGNED too: it verified nothing" ;;
*) bad "--lines on the signed list: $SAY" ;;
esac
sed 's/^seq 7$/seq 8/' "$T/apps-1.unsigned" > "$T/apps-1-next.unsigned"
$TOOL sign "$T/apps-1-next.unsigned" "$T/apps-1-next.txt" "$KEY" > "$T/out" 2>&1 || bad "sign, the next list: $(cat "$T/out")"
SAY=$("$BIN" --keep "$T/apps-1.txt" "$T/apps-1-next.txt" "$T/keys" 2>&1)
[ "$SAY" = "KEPT: 1 apps, seq 8, API level 1, signed by key $ID
$HOLDS" ] &&
	ok "--keep: a handheld that keeps seq 7 keeps seq 8 in its place" || bad "--keep, 8 over 7: $SAY"
SAY=$("$BIN" --keep "$T/apps-1-next.txt" "$T/apps-1.txt" "$T/keys" 2>&1) && bad "--keep took seq 7 over seq 8" ||
	{ [ "$SAY" = "apps list: its seq 7 is lower than the kept list's 8: an old list is not taken" ] &&
		ok "--keep: and never seq 7 over seq 8, in the reader's own words, 1" || bad "--keep, 7 over 8: $SAY"; }
SAY=$("$BIN" --keep - "$T/apps-1.txt" "$T/keys" 2>&1)
[ "$SAY" = "KEPT: 1 apps, seq 7, API level 1, signed by key $ID
$HOLDS" ] &&
	ok "--keep on a card that keeps none" || bad "--keep, 7 over none: $SAY"
wrong=
for use in "--lines" "--keep $T/apps-1.txt" "--verify $T/apps-1.txt $T/keys" "$T/apps-1.txt"; do
	# shellcheck disable=SC2086 # the words of a command line
	SAY=$("$BIN" $use 2> "$T/out")
	rc=$?
	if [ $rc != 2 ] || [ -n "$SAY" ] || ! grep -q '^usage: ' "$T/out"; then
		bad "a wrong use ($use): status $rc, \"$SAY\""
		wrong=1
	fi
done
[ -n "$wrong" ] || ok "a wrong use: the usage on stderr, nothing on stdout, 2"

sed 's/^seq 7$/seq 8/' "$T/apps-1.txt" > "$T/changed.txt"
if $TOOL verify "$T/changed.txt" > "$T/out" 2>&1; then bad "verify took a list changed after it was signed"; else
	grep -q "does not match" "$T/out" && ok "a byte changed after the signature: verify refuses it" ||
		bad "verify on a changed list: $(cat "$T/out")"
fi
SAY=$("$BIN" "$T/changed.txt" "$T/keys" 2>&1) && bad "the reader took a changed list" ||
	{ echo "$SAY" | grep -q "does not match" && ok "...and so does the reader" || bad "the reader on a changed list: $SAY"; }
if $TOOL verify "$T/apps-1.unsigned" > "$T/out" 2>&1; then bad "verify took a list with no sign line"; else
	grep -q "not signed" "$T/out" && ok "a list with no sign line: not signed" || bad "verify on an unsigned list: $(cat "$T/out")"
fi
if $TOOL verify "$T/apps-1.txt" "$T/none" > "$T/out" 2>&1; then bad "verify took a list against a folder with no key"; else
	grep -q "does not have" "$T/out" && ok "against a folder that lacks the key: refused" || bad "verify with no key: $(cat "$T/out")"
fi
printf 'zyper-catalog 1\nseq 7\napi 1\n' > "$T/cut.unsigned"
if $TOOL sign "$T/cut.unsigned" "$T/cut.txt" "$KEY" > "$T/out" 2>&1; then bad "sign took a list with no end line"; else
	grep -q "does not end with its end line" "$T/out" && [ ! -e "$T/cut.txt" ] &&
		ok "sign refuses a list that does not end with its end line" || bad "sign on a cut list: $(cat "$T/out")"
fi

# 3.
if $TOOL verify "$T/apps-1.txt" "$T/update-keys" > "$T/out" 2>&1; then bad "verify took System Update's folder"; else
	grep -q "never the update keys" "$T/out" && ok "verify refuses System Update's folder of keys, by its name" ||
		bad "verify against update-keys: $(cat "$T/out")"
fi
SAY=$("$BIN" "$T/apps-1.txt" "$T/update-keys" 2>&1) && bad "the reader took System Update's folder" ||
	{ echo "$SAY" | grep -q "never the update keys" && ok "...and so does the reader" || bad "the reader against update-keys: $SAY"; }
cp "$T/keys/$ID.pem" "$T/update-keys/$ID.pem"
if $TOOL sign "$T/apps-1.unsigned" "$T/both.txt" "$KEY" > "$T/out" 2>&1; then bad "sign used a key that is System Update's too"; else
	grep -q "is one of System Update's" "$T/out" && [ ! -e "$T/both.txt" ] &&
		ok "sign refuses a key that is among System Update's: the store has a key of its own" ||
		bad "sign with an update key: $(cat "$T/out")"
fi

# 4.
cd "$ROOT" || exit 1
if grep -rl "PRIVATE KEY" res/apps res/update > /dev/null 2>&1; then
	bad "a private key is under res/: $(grep -rl "PRIVATE KEY" res/apps res/update | tr '\n' ' ')"
else
	ok "no private key under res/apps or res/update"
fi
same=
for k in res/apps/keys/*.pem; do
	[ -f "$k" ] && [ -f "res/update/keys/$(basename "$k")" ] && same="$same $(basename "$k")"
done
[ -z "$same" ] && ok "no key of the store's is one of System Update's" || bad "the same key in res/apps/keys and res/update/keys:$same"
grep -q '^	$(ZYPEROS_INSTALL_CATALOG_KEYS)$' plastron/buildroot/package/zyperos/zyperos.mk &&
	grep -q '$(INSTALL) -m 0644 "$$k" $(TARGET_DIR)/etc/zyperos/catalog-keys/' plastron/buildroot/package/zyperos/zyperos.mk &&
	grep -q 'for k in $(@D)/res/apps/keys/\*.pem; do' plastron/buildroot/package/zyperos/zyperos.mk &&
	ok "every image gets res/apps/keys in /etc/zyperos/catalog-keys (plastron's package/zyperos)" ||
	bad "plastron's package/zyperos does not put res/apps/keys in /etc/zyperos/catalog-keys"
grep -q '#define APPCAT_KEYS  *"/etc/zyperos/catalog-keys"' src/appcat.h &&
	ok "...which is where the reader looks (APPCAT_KEYS)" || bad "src/appcat.h's APPCAT_KEYS is not /etc/zyperos/catalog-keys"

echo "catalog-key: $fails failed"
[ "$fails" = 0 ]
