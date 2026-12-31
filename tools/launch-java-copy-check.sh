#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# A new Java app and runtime (J2ME) reach Bios/ whole, or the next start tries
# again: launch.sh's own copy step, run by sh against a card of the check's
# own, cut before each of its commands in turn as by a power cut, and with a
# copy that fails as on a full card. After each:
#
#   - the .pin says "done" only where the last sync saw both new files in
#     place: what came after a sync can be missing on the card after a cut;
#   - the app and the archive are each the old or the new one, never a part;
#   - the next start, uncut, leaves the new ones and no .part.
#
#   sh tools/launch-java-copy-check.sh [launch.sh]
LAUNCH=${1:-sd/zyperos/launch.sh}
D=$(mktemp -d "${TMPDIR:-/tmp}/zyperos-launch-java.XXXXXX") || exit 1
trap 'rm -rf "$D"' EXIT
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }
JAR=freej2me_plus-lr.jar RT=freej2me_plus_runtime_linux-arm64.tar.gz

{
	echo 'pin_new=; pin_old='
	sed -n '/^\[ -f "$ZYPEROS_DIR\/freej2me\/.pin" \]/,/^fi$/p' "$LAUNCH"
} > "$D/step.sh"
grep -q "$JAR" "$D/step.sh" && grep -q "$RT" "$D/step.sh" && grep -q 'freej2me_plus.pin' "$D/step.sh" ||
	{ echo "launch-java-copy-check: launch.sh's copy step not found"; exit 1; }

# Each command that writes, counted: the CUTth ends the step before it runs,
# the FULLth copy writes half and fails. sync writes down what is in place
mkdir "$D/bin"
cat > "$D/bin/cmd" <<'C'
#!/bin/sh
n=$(($(cat "$D/n") + 1)); echo $n > "$D/n"; c=${0##*/}
[ $n != "$CUT" ] || { kill -9 $PPID; exit 1; }
case $c in
sync) cat "$D/card/Bios/freej2me_plus-lr.jar" "$D/card/Bios/freej2me_plus_runtime_linux-arm64.tar.gz" > "$D/synced" 2> /dev/null; exit 0 ;;
cp) k=$(($(cat "$D/k") + 1)); echo $k > "$D/k"
	if [ $k = "$FULL" ]; then
		for to; do :; done
		[ ! -d "$to" ] || to=$to/${1##*/}
		printf half > "$to"; exit 1
	fi ;;
esac
exec /bin/$c "$@"
C
chmod +x "$D/bin/cmd"
for c in cp mv rm sync; do ln -s cmd "$D/bin/$c"; done

card() {
	rm -rf "$D/card"; mkdir -p "$D/card/ZyperOS/freej2me" "$D/card/Bios"
	echo "new app" > "$D/card/ZyperOS/freej2me/$JAR"
	echo "new runtime" > "$D/card/ZyperOS/freej2me/$RT"
	echo "new pin" > "$D/card/ZyperOS/freej2me/.pin"
	if [ "$1" = update ]; then
		echo "old app" > "$D/card/Bios/$JAR"
		echo "old runtime" > "$D/card/Bios/$RT"
		echo "old pin" > "$D/card/Bios/freej2me_plus.pin"
	fi
}
# start CUT FULL: launch.sh's step, as one start of the handheld
start() {
	echo 0 > "$D/n"; echo 0 > "$D/k"; : > "$D/synced"
	( D=$D CUT=$1 FULL=$2 PATH=$D/bin:$PATH ZYPEROS_DIR=$D/card/ZyperOS BIOS_PATH=$D/card/Bios \
		sh "$D/step.sh"; : ) > /dev/null 2>&1      # in one of its own: a shell says that a program was killed
}
both=$(printf 'new app\nnew runtime')
holds() {
	b=$D/card/Bios
	if [ "$(cat "$b/freej2me_plus.pin" 2> /dev/null)" = "new pin" ]; then
		[ "$(cat "$D/synced")" = "$both" ] || { bad "$1: the .pin is there before both were on the card"; return; }
	fi
	for f in "$JAR:app" "$RT:runtime"; do
		case $(cat "$b/${f%%:*}" 2> /dev/null) in
		"old ${f#*:}"|"new ${f#*:}") ;;
		"") [ "$2" = fresh ] || { bad "$1: no ${f%%:*}"; return; } ;;
		*) bad "$1: a part of ${f%%:*} in its place"; return ;;
		esac
	done
	start 0 0
	[ "$(cat "$b/$JAR" "$b/$RT")" = "$both" ] && [ "$(cat "$b/freej2me_plus.pin")" = "new pin" ] &&
		[ -z "$(ls "$b" | grep part)" ] && ok "$1" || bad "$1: the next start did not finish it"
}

echo "launch.sh's copy of the Java app and its runtime:"
for kind in fresh update; do
	card $kind; start 0 0; steps=$(cat "$D/n")
	holds "$kind: whole, in $steps steps" $kind
	start 0 0
	[ "$(cat "$D/n")" = 0 ] && ok "$kind: a start after it copies nothing" || bad "$kind: copied again"
	i=1
	while [ $i -le "$steps" ]; do
		card $kind; start $i 0; holds "$kind: power cut before step $i" $kind; i=$((i + 1))
	done
	for i in 1 2; do
		card $kind; start 0 $i
		[ -z "$(ls "$D/card/Bios" | grep part)" ] || bad "$kind: a full card keeps a .part"
		holds "$kind: card full at copy $i" $kind
	done
done
[ $fails = 0 ] && echo "launch-java-copy-check: all hold" || { echo "launch-java-copy-check: $fails FAILED"; exit 1; }
