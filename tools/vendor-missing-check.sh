#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# make check-vendor-missing: `mk/build-small-cores.sh --missing`, which every
# card build runs first, on made-up vendor folders, with a docker that only
# writes down that it was started. With everything there nothing is built; with
# a Beehive core or the packer gone, the Saturn's core with its own script
# among them, or a packer of another build, that one is asked for by name.
# Before 1.1.3 the Saturn's was not, and a new vendor folder made no card.
set -u
cd "$(dirname "$0")/.."

D=$PWD/build-native/vendor-missing
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }

rm -rf "$D"
mkdir -p "$D/bin" "$D/root/mk" "$D/root/config" "$D/root/LICENSES" "$D/vendor/cores" || exit 1
cp mk/build-small-cores.sh mk/build-beehive.sh mk/build-yabasanshiro-beehive.sh "$D/root/mk/" || exit 1
cp config/systems.cfg "$D/root/config/" || exit 1
cp LICENSES/beehive-notices.txt "$D/root/LICENSES/" || exit 1
for c in docker curl; do
	printf '#!/bin/sh\necho "%s $*" >> "%s/started"\nexit 1\n' $c "$D" > "$D/bin/$c"
	chmod +x "$D/bin/$c"
done
# The made-up packer is the one its script pins
echo "made-up beehive" > "$D/vendor/beehive"
sum=$(shasum -a 256 "$D/vendor/beehive" | cut -d' ' -f1)
sed "s/^SHA=.*/SHA=$sum/" mk/build-beehive.sh > "$D/root/mk/build-beehive.sh"
# Give the two-board Game Boy core a known pin too. It is internal, so
# systems.cfg does not list it as a choice for ordinary games.
gba=$D/vendor/cores/mgba_zypernet_libretro.so
echo "made-up GBA link" > "$gba"
sum=$(shasum -a 256 "$gba" | cut -d' ' -f1)
sed "s/^SHA=.*/SHA=$sum/" mk/build-mgba-zypernet.sh > "$D/root/mk/build-mgba-zypernet.sh"
cores=$(awk -F'|' '$1 == "sys" { n = split($4, c, ","); for (i = 1; i <= n; i++)
	if (c[i] !~ /^run:/) print c[i] }' config/systems.cfg | sort -u)
for c in $cores; do echo "made-up $c" > "$D/vendor/cores/${c}_libretro.so"; done

run() {
	rm -f "$D/started"
	PATH="$D/bin:$PATH" ZYPEROS_VENDOR="$D/vendor" TMPDIR="$D" \
		sh "$D/root/mk/build-small-cores.sh" --missing "$D/work" > "$D/out" 2>&1
}

if run && [ ! -e "$D/started" ] && [ ! -s "$D/out" ]; then ok "with every core and the packer there, nothing is started"
else bad "a whole vendor folder: $(cat "$D/out" "$D/started" 2>/dev/null)"; fi

n=0
for c in $cores; do
	case $c in *_beehive) ;; *) continue ;; esac
	n=$((n + 1))
	mv "$D/vendor/cores/${c}_libretro.so" "$D/away"
	run && bad "without $c it says all is well"
	grep -q "lacks.* $c; building it now" "$D/out" && [ -e "$D/started" ] &&
		ok "without $c, $c is built" || bad "without $c: $(cat "$D/out")"
	mv "$D/away" "$D/vendor/cores/${c}_libretro.so"
done
[ $n -ge 4 ] || bad "config/systems.cfg names $n Beehive cores, not 4: the names this looks for changed"

sh mk/vendor-cores.sh --needs pixel2 | grep -qx mgba_zypernet &&
	ok "the card needs the internal Game Boy core" || bad "the card can omit the internal Game Boy core"
mv "$gba" "$D/away"
for state in missing stale; do
	if [ "$state" = stale ]; then echo "another build" > "$gba"; fi
	run && bad "the $state Game Boy link core passed"
	grep -q "lacks mgba_zypernet; building it now" "$D/out" && [ -e "$D/started" ] &&
		ok "the $state Game Boy link core is built" || bad "$state Game Boy link core: $(cat "$D/out")"
done
mv "$D/away" "$gba"

mv "$D/vendor/beehive" "$D/away"
run && bad "without the packer it says all is well"
grep -q "lacks beehive .*; building it now" "$D/out" && ok "without the packer, it is built" || bad "without the packer: $(cat "$D/out")"
echo "another build" > "$D/vendor/beehive"
run && bad "with another build of the packer it says all is well"
grep -q "lacks beehive .*; building it now" "$D/out" && ok "with another build of the packer, it is built again" ||
	bad "another build of the packer: $(cat "$D/out")"
mv "$D/away" "$D/vendor/beehive"

[ $fails = 0 ] || { echo "check-vendor-missing: $fails failed"; exit 1; }
echo "check-vendor-missing: every card build's --missing makes a vendor folder whole"
