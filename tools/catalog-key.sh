#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The app store's signing key: Ed25519, with OpenSSL 3 or newer. It signs the
# catalog's list (docs/apps.md, "The list" and "The key"), and it is never
# System Update's key (tools/update-key.sh): with this one, someone could
# offer apps, which run in the box, and never a system.
#
#   tools/catalog-key.sh new [KEY]            make the private key (once), and
#                                             its public half in res/apps/keys/
#   tools/catalog-key.sh id FILE              a key's id (public or private)
#   tools/catalog-key.sh sign LIST OUT [KEY]  sign a list: OUT is LIST with
#                                             the "sign" line added
#   tools/catalog-key.sh verify LIST [DIR]    a signed list against the public
#                                             keys in DIR, as a handheld's
#                                             reader checks it (src/appcat.h)
#
# KEY defaults to $ZYPEROS_CATALOG_KEY, else ~/.config/zyperos/catalog-signing-key.pem.
# The private key is never in this repository, in a container, or in a job
# that runs a pack's code: it lives in a protected environment of the
# catalog's repository and signs only what the Board approved. Keep a copy of
# it somewhere safe. A new key needs a new system image before handhelds
# trust it (the public keys are in the image, /etc/zyperos/catalog-keys), so
# the old key signs until those images are out.
#
# The key id is the first 16 hex digits of the SHA-256 of the raw 32-byte
# public key, as System Update's is: the list's sign line names it, and the
# public key's file is res/apps/keys/<id>.pem.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OPENSSL=${OPENSSL:-openssl}
KEY_DEFAULT=${ZYPEROS_CATALOG_KEY:-$HOME/.config/zyperos/catalog-signing-key.pem}
# Where the public keys are (the ones the image trusts); a test passes its own
PUBDIR=${ZYPEROS_CATALOG_KEYS:-$ROOT/res/apps/keys}
# System Update's public keys: none of them is ever the store's
UPDATE_PUBDIR=${ZYPEROS_UPDATE_KEYS:-$ROOT/res/update/keys}

die() { echo "catalog-key: $*" >&2; exit 1; }

need_openssl() {
	v=$("$OPENSSL" version 2>/dev/null || true)
	case $v in
	"OpenSSL "[3-9]*|"OpenSSL "[1-9][0-9]*) ;;
	*) die "needs OpenSSL 3 or newer for Ed25519 signing (found: ${v:-none}); set OPENSSL=" ;;
	esac
}

key_der() {
	"$OPENSSL" pkey -in "$1" -pubin -pubout -outform DER 2>/dev/null ||
		"$OPENSSL" pkey -in "$1" -pubout -outform DER
}

id_of() {
	key_der "$1" | tail -c 32 | shasum -a 256 | cut -c1-16
}

# The two keys stay two: a list signed with an update key would make that
# key's holder the store's too, and a handheld's reader refuses the update
# keys' folder for the same reason (src/appcat.h)
not_update_key() {
	[ ! -e "$UPDATE_PUBDIR/$1.pem" ] ||
		die "key $1 is one of System Update's ($UPDATE_PUBDIR): the store has a key of its own"
}

# The folder of a list's parts, once there is one. A TMP of the computer's own
# is none of this script's
TMP=
# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
finish() {
	exit_rc=$?
	[ -z "$TMP" ] || rm -rf "$TMP"
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap finish EXIT

case ${1:-} in
new)
	need_openssl
	KEY=${2:-$KEY_DEFAULT}
	[ ! -e "$KEY" ] || die "$KEY is there already: one key signs every list"
	mkdir -p "$(dirname "$KEY")"
	( umask 077; "$OPENSSL" genpkey -algorithm ed25519 -out "$KEY" )
	chmod 600 "$KEY"
	ID=$(id_of "$KEY")
	mkdir -p "$PUBDIR"
	"$OPENSSL" pkey -in "$KEY" -pubout -out "$PUBDIR/$ID.pem"
	echo "private key: $KEY (keep a copy somewhere safe)"
	echo "public key:  $PUBDIR/$ID.pem (commit it; the next system image trusts it)"
	;;
id)
	[ -f "${2:-}" ] || die "usage: catalog-key.sh id FILE"
	need_openssl
	id_of "$2"
	;;
sign)
	need_openssl
	LIST=${2:-}
	OUT=${3:-}
	KEY=${4:-$KEY_DEFAULT}
	[ -n "$LIST" ] && [ -n "$OUT" ] || die "usage: catalog-key.sh sign LIST OUT [KEY]"
	[ -f "$KEY" ] || die "no signing key at $KEY (tools/catalog-key.sh new makes one)"
	head -n 1 "$LIST" | grep -q '^zyper-catalog [0-9][0-9]*$' || die "$LIST is no list of the app store"
	[ -z "$(tail -c 1 "$LIST")" ] || die "$LIST does not end with a new line"
	tail -n 1 "$LIST" | grep -q '^end [0-9][0-9]*$' || die "$LIST does not end with its end line"
	ID=$(id_of "$KEY")
	not_update_key "$ID"
	PUB=$PUBDIR/$ID.pem
	[ -f "$PUB" ] || die "the key's public half is not in $PUB, so no system image trusts it"
	TMP=$(mktemp -d)
	"$OPENSSL" pkeyutl -sign -inkey "$KEY" -rawin -in "$LIST" -out "$TMP/sig"
	[ "$(wc -c < "$TMP/sig" | tr -d ' ')" = 64 ] || die "the signature is not 64 bytes"
	# Checked against the public file the image carries, not the private key
	"$OPENSSL" pkeyutl -verify -pubin -inkey "$PUB" -rawin -in "$LIST" -sigfile "$TMP/sig" > /dev/null ||
		die "the signature does not verify with $PUB"
	{ cat "$LIST"; printf 'sign %s %s\n' "$ID" "$("$OPENSSL" base64 -A -in "$TMP/sig")"; } > "$TMP/out"
	mv "$TMP/out" "$OUT"
	echo "signed $OUT with key $ID"
	;;
verify)
	need_openssl
	LIST=${2:-}
	DIR=${3:-$PUBDIR}
	[ -f "$LIST" ] || die "usage: catalog-key.sh verify LIST [DIR]"
	case ${DIR%/} in
	*/update-keys|update-keys|*/update/keys|update/keys)
		die "$DIR holds System Update's keys: the store's keys are never the update keys" ;;
	esac
	[ -z "$(tail -c 1 "$LIST")" ] || die "$LIST does not end with a new line: it is cut short"
	LAST=$(tail -n 1 "$LIST")
	echo "$LAST" | grep -Eq '^sign [0-9a-f]{16} [A-Za-z0-9+/]{85}[AQgw]==$' ||
		die "$LIST does not end with a sign line: it is not signed"
	ID=$(echo "$LAST" | cut -d' ' -f2)
	PUB=$DIR/$ID.pem
	[ -f "$PUB" ] || die "$LIST is signed with key $ID, which $DIR does not have"
	[ "$(id_of "$PUB")" = "$ID" ] || die "$PUB holds another key"
	TMP=$(mktemp -d)
	# What was signed is every byte before the sign line: the list up to and
	# including its end line
	BODY=$(($(wc -c < "$LIST") - ${#LAST} - 1))
	head -c "$BODY" "$LIST" > "$TMP/body"
	tail -n 1 "$TMP/body" | grep -q '^end [0-9][0-9]*$' || die "the line before the sign line is not the end line"
	echo "$LAST" | cut -d' ' -f3 | "$OPENSSL" base64 -d -A > "$TMP/sig"
	"$OPENSSL" pkeyutl -verify -pubin -inkey "$PUB" -rawin -in "$TMP/body" -sigfile "$TMP/sig" > /dev/null 2>&1 ||
		die "the signature does not match: $LIST was changed after key $ID signed it"
	echo "$LIST: signed by key $ID"
	;;
*)
	sed -n '3,27p' "$0" | sed 's/^# \{0,1\}//'
	exit 2
	;;
esac
DONE=1
