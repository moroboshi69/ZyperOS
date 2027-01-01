#!/bin/bash
# A ZyperOS release, from this Mac.
#
#   tools/release.sh            build the card image of every device in
#                               config/devices from this commit and check
#                               them; nothing leaves this computer
#                               (out/release/v<VERSION>/)
#   tools/release.sh --publish  the same, then a draft GitHub release
#                               v<VERSION> with each device's image, its
#                               sources, its System Update packs and signed
#                               lists, and SHA256SUMS, and the tag pushed. A
#                               sources tar of 2 GiB or more, which GitHub
#                               takes in no release file, goes up in parts,
#                               each a tar of its own (tar_parts, below)
#   tools/release.sh --publish-built
#                               publish what the first form built, without
#                               building again: the files tested on a device
#                               are the files released. Refused unless they
#                               were built from main as GitHub has it now (or
#                               from a commit before it that only lacked the
#                               notes' Tested on lines) and still match their
#                               SHA256SUMS. If main has gone on since the
#                               build (build tooling, say), run it on a branch
#                               of the built commit whose only change is the
#                               Tested on lines: that branch is the release,
#                               and it goes into main after
#
# The notes need no "Tested on <id>:" lines (docs/releases/README.md):
# neither --publish form asks for them.
#
#   tools/release.sh --kit IDS [--publish | --publish-built]
#                               a test kit instead: the same, for the devices
#                               IDS only ("brick", or "brick pixel2"), at a
#                               pre-release version like 1.0.6-kit.2. GitHub
#                               never makes a pre-release the latest, so
#                               System Update, zyperos.com and every
#                               installer but the kit's own pass it by: the
#                               kit's installer offers its own kit
#                               (installer/src-tauri/src/release.rs). A kit is
#                               the device test, so its notes need no Tested
#                               on lines; it is made from a commit whose only
#                               change from main is the version (tools/
#                               set-version.sh) and its notes, and it carries
#                               no System Update files, as System Update
#                               only reads the latest. Nothing goes to
#                               Discord's #releases: a kit's testers get it
#                               in its own thread.
#
#   tools/release.sh --rc [IDS] [--publish | --publish-built]
#                               a release candidate: every device in
#                               config/devices, or of those only IDS
#                               ("brick smartpro"), at a version like
#                               1.1.1-rc.8, from a commit whose only change
#                               from main is the version and its notes, as a
#                               kit's. A GitHub pre-release, so the latest
#                               stays the last release, but with System
#                               Update's packs and signed lists as a release
#                               has them: System Update's Test channel offers
#                               it (docs/updates.md, "Channels"), and a
#                               candidate without them is passed by: a
#                               device that IDS leaves out stays with the
#                               newest one that has its files. No
#                               Tested on lines (the candidate is what is
#                               tested), no QEMU image (fetch reads the
#                               latest), nothing to #releases (its testers
#                               get it in the device channels).
#
#   tools/release.sh --rc --join DIR
#                               a candidate from builds that are done, where
#                               a fix changed some handhelds' images alone:
#                               DIR has each handheld's files and its two
#                               logs (join_parts, below). It builds nothing.
#                               It reads each one's commit from its log, and
#                               stops where the newest of them would build
#                               another image, where the later commits up to
#                               this one change more than the installer, the
#                               workflows, the docs or this script, or where
#                               the handhelds' shared files differ. Then it
#                               checks and signs as after a build. BUILT-FROM
#                               has each handheld's commit, and
#                               --publish-built checks them again
#
# A release (not a kit) also carries QEMU's image of it,
# ZyperOS-v<VERSION>-qemu.tar.xz (plastron's make release-qemu, built after
# the devices' images, from empty, with no SSH key in it), and
# ZyperOS-v<VERSION>-qemu-sources.tar, the sources of what only the QEMU
# image has (px2sim, the kernel's and U-Boot's QEMU configuration; the rest
# are the Pixel 2's sources tar's, which tools/qemu-sources-check.sh makes
# sure of), their sha256 in SHA256SUMS: tools/qemu-run.sh fetch downloads the latest release's, so the
# Simulator runs without plastron's build (docs/qemu.md). --no-qemu leaves
# it out, and fetch then finds none in that release. Before publishing,
# ZYPEROS_QEMU_RELEASE_URL=file://$PWD/out/release/v<VERSION>
# tools/qemu-run.sh fetch takes it as it would the release's.
#
# A release also carries the handhelds' C compiler for apps as one file,
# zyperos-sdk-toolchain-<VERSION>-linux-<cpu>.tar.xz (plastron's make
# sdk-toolchain, cut from the Pixel 2's release build after the devices'
# images, <cpu> this computer's under Docker), its sha256 in SHA256SUMS:
# the app catalog builds every app with it, and a maker builds for the
# handhelds with it (sdk/docs/commands.md). A release with no such file
# stops: no app could be built for it. A candidate has none unless
# --sdk-toolchain asks for it (one the catalog is tried against), and what
# a candidate was built with is what --publish-built publishes. A kit never
# has one.
#
# Both --publish forms end by waiting for GitHub to publish the release, then
# post its notes in the Discord's #releases channel (tools/discord-release.py,
# with Zyper's token from ~/.config/zyperos/discord-bot.token). Ctrl-C stops
# the wait; tools/discord-release.py v<VERSION> posts them later.
#
# (make release, and make release PUBLISH=1.) The tag starts GitHub's
# .github/workflows/release.yml, which builds ZyperOS Installer for macOS,
# Windows and Linux, adds the apps to the same release, puts them in its
# SHA256SUMS, and publishes it: every version has its image and its
# installer in one place.
#
# The version is the Makefile's VERSION (tools/set-version.sh sets it with the
# installer's). The release notes are docs/releases/v<VERSION>.md, committed.
#
# The image is built here, not on GitHub, because its inputs are here: the
# cores in the main checkout's vendor/ (ZYPEROS_VENDOR), which
# mk/fetch-vendor.sh can no longer fetch exactly as they are, and plastron's
# Docker volume. plastron's release build of a device (make release-<id>)
# starts from an empty output folder of its own, so it builds everything
# again, with the shared download cache and the releases' compile cache
# (plastron's board/zyperos/release-ccache.config). The devices build in two
# lanes side by side, one a chip (below). It takes a while, and this holds
# /tmp/plastron-build-lock all the time it runs.
#
# The devices are config/devices: a device joins it with its first release
# and stays, as System Update and the installer read releases/latest. The
# TrimUI Brick joined it with 1.0.6; before that, its test kits carried it
# (--kit brick). Its release-brick builds its kernel and modules first (plastron's make
# brick-kernel), and needs the builder's own copy of its closed files
# (plastron's make brick-fetch, into ~/brick-runtime), which build it and are
# never released: each player's installer gets them (installer/README.md).
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
REPO=tarikbc/ZyperOS
# The cores: vendor/ of the main checkout (git's first worktree), which a
# worktree like this one may not be
VENDOR=${ZYPEROS_VENDOR:-$(git worktree list --porcelain | sed -n '1s/^worktree //p')/vendor}
VERSION=$(sed -n 's/^VERSION ?= //p' Makefile)
TAG=v$VERSION
OUT=$ROOT/out/release/$TAG
NOTES=docs/releases/$TAG.md
LOCK=/tmp/plastron-build-lock
# Every released device, in config/devices' order
DEVICES=$(sh tools/release-devices.sh list) || exit 1
DEVICES=$(echo $DEVICES)
# A device's files, as plastron's scripts/release.sh names them
image() { echo "ZyperOS-$TAG-$1.img.xz"; }
sources() { echo "ZyperOS-$TAG-$1-sources.tar"; }
# System Update (docs/updates.md): plastron packs the image's own ZyperOS
# folder and writes the list unsigned; it is signed here, on the Mac that
# holds the key (tools/update-key.sh), never in the container or on GitHub.
# The list's name has no version, so releases/latest/download/ finds it.
# Then the system's (root, kernel, device tree) for a card with two system
# slots (docs/updates.md, layer 2), signed the same way: pack, list, pack,
# list
update_files() { echo "ZyperOS-$TAG-$1-update.zpk ZyperOS-$1-update.txt ZyperOS-$TAG-$1-system.zpk ZyperOS-$1-system.txt"; }
# Every device's image and sources, for the release
RELEASE_FILES=
for d in $DEVICES; do RELEASE_FILES="$RELEASE_FILES $(image $d) $(sources $d)"; done
UPDATE_KEY=${ZYPEROS_UPDATE_KEY:-$HOME/.config/zyperos/update-signing-key.pem}

PUBLISH=0
BUILT=0
KIT=
RC=0
# A release candidate's devices, when it is not for all of config/devices
RC_IDS=
# The folder of the parts a candidate is joined from (--join)
JOIN=
QEMU=1
SDKTC=
usage() { echo "usage: tools/release.sh [--kit IDS | --rc [IDS] [--sdk-toolchain]] [--no-qemu] [--publish | --publish-built | --join DIR]" >&2; exit 2; }
while [ $# -gt 0 ]; do
	case $1 in
	--publish) PUBLISH=1 ;;
	--publish-built) PUBLISH=1; BUILT=1 ;;
	--no-qemu) QEMU=0 ;;
	--kit) [ $# -ge 2 ] && [ -n "$2" ] || usage; KIT=$2; shift ;;
	--rc)
		RC=1
		case ${2---} in
		--*) ;;
		*[a-z0-9]*) RC_IDS=$2; shift ;;
		*) usage ;;
		esac
		;;
	--sdk-toolchain) SDKTC=1 ;;
	--join) [ $# -ge 2 ] && [ -d "$2" ] || usage; JOIN=$(cd "$2" && pwd); shift ;;
	*) usage ;;
	esac
	shift
done
[ -z "$KIT" ] || [ $RC = 0 ] || usage
[ -z "$JOIN" ] || { [ $RC = 1 ] && [ $PUBLISH = 0 ]; } || usage
if [ -n "$KIT$RC_IDS" ]; then
	# The devices asked for, checked as config/devices is: each one id, once
	RELEASED=$DEVICES
	IDS_LIST=$(mktemp)
	echo "$KIT$RC_IDS" | tr ' ' '\n' > "$IDS_LIST"
	DEVICES=$(sh tools/release-devices.sh list "$IDS_LIST") || { rm -f "$IDS_LIST"; exit 1; }
	rm -f "$IDS_LIST"
	DEVICES=$(echo $DEVICES)
	for d in $DEVICES; do
		# A kit goes before a device joins config/devices, a candidate never
		[ -n "$KIT" ] || case " $RELEASED " in
		*" $d "*) ;;
		*) echo "release.sh: a release candidate is for devices in config/devices, which has no $d" >&2; exit 1 ;;
		esac
		[ -f "src/device/${d}_profile.c" ] || { echo "release.sh: no device $d (src/device/${d}_profile.c)" >&2; exit 1; }
	done
	RELEASE_FILES=
	for d in $DEVICES; do RELEASE_FILES="$RELEASE_FILES $(image $d) $(sources $d)"; done
fi
# QEMU's image of the release (see the top): none in a kit, which fetch never
# takes (it reads the latest release)
qemu_image() { echo "ZyperOS-$TAG-qemu.tar.xz"; }
qemu_sources() { echo "ZyperOS-$TAG-qemu-sources.tar"; }
QEMU_FILES="Image sdcard.img u-boot.bin "
[ -z "$KIT" ] || QEMU=0
[ $RC = 0 ] || QEMU=0
[ $QEMU = 0 ] || RELEASE_FILES="$RELEASE_FILES $(qemu_image) $(qemu_sources)"
# The handhelds' compiler for apps (see the top): in every release, in a
# candidate only when asked for, never in a kit. Its name has this
# computer's CPU under Docker in it, so the file itself says its name
if [ -n "$KIT" ]; then
	[ -z "$SDKTC" ] || usage
	SDKTC=0
elif [ $RC = 0 ]; then
	SDKTC=1
fi
sdk_toolchain_file() { # the one such file of this version in this folder, in SDKTC_FILE
	set -- zyperos-sdk-toolchain-"$VERSION"-linux-*.tar.xz
	[ $# = 1 ] && [ -s "$1" ] ||
		stop "no zyperos-sdk-toolchain-$VERSION-linux-<cpu>.tar.xz in $PWD (or more than one): a release carries the handhelds' compiler for apps, and a candidate does with --sdk-toolchain"
	SDKTC_FILE=$1
}
# Its sources and the Pixel 2's together hold every package's (in $OUT)
qemu_sources_check() {
	[ -s "$(qemu_sources)" ] || stop "no $(qemu_sources)"
	[ -s "$(sources pixel2)" ] || stop "the QEMU image's sources go with the Pixel 2's, and there is no $(sources pixel2)"
	sh "$ROOT/tools/qemu-sources-check.sh" "$(qemu_sources)" "$(sources pixel2)" ||
		stop "$(qemu_image)'s packages lack sources (tools/qemu-sources-check.sh)"
}

say() { printf '\n== %s\n' "$*"; }
stop() { echo "release.sh: $*" >&2; exit 1; }

# GitHub takes no release file of 2 GiB or more: the upload answers "size must
# be less than 2147483648" (HTTP 422), with the draft made. Since the 32-bit
# libraries (#870, legal-info/lib32) an RK3326 device's sources tar is over it
# (2.5 GB in 1.1.2-rc.3). A tar that big goes up as parts (tar_parts), and any
# other file that big stops the release before the draft (release_assets)
ASSET_MAX=2147483648
# tar_parts TAR DIR: TAR as tars of their own in DIR, <name>-1.tar,
# <name>-2.tar..., each under $ASSET_MAX bytes, and their names printed. A part
# is cut only where a member starts, and holds a folder whole when it fits in
# one: in a sources tar, each of legal-info's folders, or else each package's.
# Its members are TAR's own bytes, but a hard link to a file in an earlier part
# is that file again, so each part lists and extracts alone. Then each part is
# read back: its members are TAR's, in order, each with the same bytes (a hard
# link made a file holds its file's)
tar_parts() {
	python3 -I - "$1" "$2" "$ASSET_MAX" <<'EOF'
import copy, hashlib, os, sys, tarfile
src, out, limit = sys.argv[1], sys.argv[2], int(sys.argv[3])
NAME = os.path.basename(src)
BLOCK, RECORD = tarfile.BLOCKSIZE, tarfile.RECORDSIZE
def fail(why):
    print(f"release.sh: {NAME}: {why}", file=sys.stderr)
    sys.exit(1)
def pad(n):
    return -n % BLOCK
# The most a part's members may take: its end (two zero blocks, then zeros to
# a whole record, as tar ends a tar) keeps it under the limit
room = limit - 2 * BLOCK - RECORD
# Each member from its first header (a long name's) to the end of its data,
# one right after the other, and only zeros after the last
tf = tarfile.open(src, "r:")
members, starts, ends = [], [], []
while True:
    m = tf.next()
    if m is None:
        break
    if m.offset != (ends[-1] if ends else 0):
        fail(f"{m.name} does not start where the member before it ends")
    members.append(m)
    starts.append(m.offset)
    ends.append(tf.offset)
if not members:
    fail("has no members")
with open(src, "rb") as f:
    f.seek(ends[-1])
    while True:
        b = f.read(1 << 20)
        if not b:
            break
        if b.count(0) != len(b):
            fail("has more than zeros after its last member")
# A hard link names a file written before it
target, seen = {}, {}
for i, m in enumerate(members):
    if m.islnk():
        t = seen.get(m.linkname)
        t = target.get(t, t)
        if t is None or not members[t].isreg() or members[t].issparse():
            fail(f"{m.name} links to {m.linkname}, which is no plain file before it")
        target[i] = t
    seen[m.name] = i
def kept(i, first):
    """Member i as it is in the part that starts at member first"""
    return i not in target or target[i] >= first
def as_file(i):
    """Hard link i's header as the file it links to"""
    f = copy.copy(members[i])
    f.type, f.linkname, f.size = tarfile.REGTYPE, "", members[target[i]].size
    return f.tobuf(tarfile.GNU_FORMAT, tf.encoding, tf.errors)
def cost(i, first):
    if kept(i, first):
        return ends[i] - starts[i]
    size = members[target[i]].size
    return len(as_file(i)) + size + pad(size)
# A member goes with the outermost folder over it that fits in a part
under = {}
for i, m in enumerate(members):
    p = m.name.split("/")
    for k in range(1, len(p) + 1):
        d = "/".join(p[:k])
        under[d] = under.get(d, 0) + ends[i] - starts[i]
def unit(i):
    p = members[i].name.split("/")
    for k in range(1, len(p) + 1):
        d = "/".join(p[:k])
        if under[d] <= room:
            return d
    return members[i].name
# macOS's tar writes a file's extended attributes as "._<name>" right before
# it, and reads the two as one: they stay together
atoms = []
for i, m in enumerate(members):
    if atoms and len(atoms[-1]) == 1:
        a = members[atoms[-1][0]].name.rpartition("/")
        if a[2].startswith("._") and m.name == a[0] + a[1] + a[2][2:]:
            atoms[-1].append(i)
            continue
    atoms.append([i])
groups = []
for atom in atoms:
    u = unit(atom[-1])
    if groups and groups[-1][0] == u:
        groups[-1][1].append(atom)
    else:
        groups.append((u, [atom]))
# The parts: each group in the open part when it fits, or in the next; a
# group too big for a part of its own (hard links made files) a member (with
# its "._") at a time
parts, used = [[]], 0
def put(group):
    global used
    c = sum(cost(i, (parts[-1] or group)[0]) for i in group)
    if parts[-1] and used + c > room:
        parts.append([])
        used = 0
        c = sum(cost(i, group[0]) for i in group)
    if c > room:
        return False
    parts[-1].extend(group)
    used += c
    return True
for u, group in groups:
    if not put([i for atom in group for i in atom]):
        for atom in group:
            if not put(atom):
                fail(f"{members[atom[-1]].name} alone is too big for a part")
parts = [g for g in parts if g]
def copy_range(f, o, a, b):
    f.seek(a)
    while a < b:
        chunk = f.read(min(1 << 23, b - a))
        if not chunk:
            fail("ends early")
        o.write(chunk)
        a += len(chunk)
stem = NAME[:-len(".tar")]
names = []
with open(src, "rb") as f:
    for n, group in enumerate(parts, 1):
        name = f"{stem}-{n}.tar"
        first = group[0]
        with open(os.path.join(out, name), "wb") as o:
            run = None
            for i in group:
                if kept(i, first):
                    if run is None:
                        run = i
                    continue
                if run is not None:
                    copy_range(f, o, starts[run], starts[i])
                    run = None
                t = members[target[i]]
                o.write(as_file(i))
                copy_range(f, o, t.offset_data, t.offset_data + t.size)
                o.write(b"\0" * pad(t.size))
            if run is not None:
                copy_range(f, o, starts[run], ends[group[-1]])
            end = o.tell() + 2 * BLOCK
            o.write(b"\0" * (end + (-end % RECORD) - o.tell()))
            if o.tell() >= limit:
                fail(f"{name} came out {o.tell()} bytes")
        names.append(name)
# Read back
def sha(f, a, b):
    h = hashlib.sha256()
    f.seek(a)
    while a < b:
        chunk = f.read(min(1 << 23, b - a))
        if not chunk:
            break
        h.update(chunk)
        a += len(chunk)
    return h.digest()
i = 0
with open(src, "rb") as f:
    for name, group in zip(names, parts):
        path = os.path.join(out, name)
        with tarfile.open(path, "r:") as pt, open(path, "rb") as p:
            while True:
                pm = pt.next()
                if pm is None:
                    break
                if i >= len(members) or pm.name != members[i].name:
                    fail(f"{name} holds {pm.name} where the tar has {members[i].name if i < len(members) else 'no more'}")
                if kept(i, group[0]):
                    same = sha(p, pm.offset, pt.offset) == sha(f, starts[i], ends[i])
                else:
                    t = members[target[i]]
                    same = (pm.isreg() and pm.size == t.size and
                            sha(p, pm.offset_data, pm.offset_data + pm.size) == sha(f, t.offset_data, t.offset_data + t.size))
                if not same:
                    fail(f"{name}'s {pm.name} is not the tar's")
                i += 1
        if i != group[-1] + 1:
            fail(f"{name} does not end with {members[group[-1]].name}")
if i != len(members):
    fail(f"the parts hold {i} of its {len(members)} members")
print("\n".join(names))
EOF
}
# The files the release gets, in $ASSETS (from $OUT): the built files, but a
# tar of $ASSET_MAX bytes or more as its parts, which upload/ holds with the
# SHA256SUMS GitHub gets: the build's, with the parts' lines in their tar's
# place. upload/ is made again each time, and the build's files stay as they
# are, so --publish-built checks them as built
release_assets() {
	local f n parts p sums
	rm -rf upload
	mkdir upload
	cp SHA256SUMS upload/SHA256SUMS
	ASSETS=
	for f in $RELEASE_FILES $UPDATE_FILES; do
		n=$(wc -c < "$f" | tr -d ' ')
		if [ "$n" -lt $ASSET_MAX ]; then
			ASSETS="$ASSETS $f"
			continue
		fi
		case $f in
		*.tar) ;;
		*) stop "$f is $n bytes, and GitHub takes no release file of $ASSET_MAX bytes or more: only a tar goes up in parts" ;;
		esac
		echo "$f is $n bytes, more than GitHub takes in one file: it goes up in parts"
		parts=$(tar_parts "$f" upload) || stop "$f could not be cut into parts"
		# And this computer's tar reads each part alone, and lists the tar's
		# members in them, in order
		[ "$(for p in $parts; do tar -tf "upload/$p" 2>&1 || echo "upload/$p: unreadable"; done)" = "$(tar -tf "$f")" ] ||
			stop "tar does not read $f's parts as $f"
		sums=$(cd upload && shasum -a 256 $parts) || stop "no sums of $f's parts"
		SUMS=$sums awk -v f="$f" '$2 == f { print ENVIRON["SUMS"]; next } { print }' \
			upload/SHA256SUMS > upload/SHA256SUMS.new
		mv upload/SHA256SUMS.new upload/SHA256SUMS
		for p in $parts; do
			ASSETS="$ASSETS upload/$p"
			echo "  $p: $(wc -c < "upload/$p" | tr -d ' ') bytes"
		done
	done
	ASSETS="$ASSETS upload/SHA256SUMS"
	# Each file the release gets has its line in that SHA256SUMS, and nothing else
	[ "$(awk '{ print $2 }' upload/SHA256SUMS | LC_ALL=C sort)" = \
		"$(for f in $ASSETS; do basename "$f"; done | grep -vx SHA256SUMS | LC_ALL=C sort)" ] ||
		stop "upload/SHA256SUMS does not name exactly the files the release gets"
}

# A device's system pack is its image's own system: its kernel and boot files
# are the image's, its root is too, and fits a card's slot (tools/
# system-pack.py). System Update gives it to every card in use, and only the
# image is what was tried
system_pack() { # system_pack DEVICE LIST: in $OUT
	python3 "$ROOT/tools/system-pack.py" "$1" "$VERSION" "$(image $1)" "ZyperOS-$TAG-$1-system.zpk" "$2" ||
		stop "$1's system pack is not its image's system (tools/system-pack.py): nothing is published"
}

# A candidate's images can come from two builds: a fix that goes into some
# handhelds' images alone leaves the others' as they were built (--join, and
# --publish-built again). BUILT-FROM's first line names the newest of their
# commits, and a line for each handheld its own, with its image's sum.
#
# free_path PATH: whether PATH is in no handheld's files. A candidate's notes
# are: its update lists have their points (What's New, tools/update-pack.py
# --notes)
free_path() {
	case $1 in
	"$NOTES") return 1 ;;
	installer/* | .github/* | docs/* | tools/release.sh) return 0 ;;
	*) return 1 ;;
	esac
}
# path_devices PATH: the handhelds whose files are made from PATH. Everything
# goes into all of them, but for the free paths and those named here, which
# only the boards beside them read
HEADERS49=plastron/buildroot/board/brick/patches-headers-4.9
path_devices() {
	case $1 in
	plastron/buildroot/configs/brick_defconfig) echo brick ;;
	plastron/buildroot/configs/smartpro_defconfig) echo smartpro ;;
	$HEADERS49/*) echo brick smartpro ;;
	*) free_path "$1" || echo "$DEVICES" ;;
	esac
}
# parts_newest "DEVICE COMMIT" LINES: the newest of their commits, in NEWEST,
# once each image is what that commit would build too
parts_newest() {
	local d c f changed
	NEWEST=
	[ "$(echo "$1" | awk 'NF { print $1 }' | LC_ALL=C sort)" = "$(echo "$DEVICES" | tr ' ' '\n' | LC_ALL=C sort)" ] ||
		stop "the parts are not one of each of $DEVICES: $(echo "$1" | awk '{ print $1 }' | tr '\n' ' ')"
	for c in $(echo "$1" | awk '{ print $2 }' | sort -u); do
		git rev-parse -q --verify "$c^{commit}" > /dev/null || stop "no commit $c here, which a part names"
		if [ -z "$NEWEST" ] || git merge-base --is-ancestor "$NEWEST" "$c"; then NEWEST=$c; fi
	done
	for d in $DEVICES; do
		c=$(echo "$1" | awk -v d="$d" '$1 == d { print $2 }')
		[ "$c" != "$NEWEST" ] || continue
		git merge-base --is-ancestor "$c" "$NEWEST" || stop "$d is from $c, which is not below $NEWEST"
		changed=$(git diff --no-renames --name-only "$c" "$NEWEST") || stop "git can't compare $c with $NEWEST"
		for f in $changed; do
			case " $(path_devices "$f") " in
			*" $d "*) stop "$d is from $c; since then $f changed, which goes into its image, so build $d again" ;;
			esac
		done
		# The patches' folder is for the boards path_devices says while no
		# other file of the tree names it
		f=$(git grep -lF "$(basename "$HEADERS49")" "$NEWEST" -- . ':!tools/release.sh' ":!$HEADERS49" | sed 's/^[^:]*://' | LC_ALL=C sort | tr '\n' ' ')
		[ -z "$f" ] || [ "$f" = "plastron/buildroot/configs/brick_defconfig plastron/buildroot/configs/smartpro_defconfig " ] ||
			stop "$HEADERS49 is named in $f: path_devices says it is the Brick's and the Smart Pro's alone"
	done
}
# since_built COMMIT WHAT: a candidate's later commits changed nothing that
# goes into its files
since_built() {
	local f
	git merge-base --is-ancestor "$1" HEAD || stop "$2 is from $1, which is not below $(git rev-parse --short HEAD)"
	for f in $(git diff --no-renames --name-only "$1" HEAD 2>/dev/null || echo unreadable); do
		free_path "$f" || stop "$2 is from $1; since then $f changed, which goes into its files, so build again"
	done
}
# lists_agree LIST...: a file of the ZyperOS folder has the same bytes on
# every handheld that has it, but for the programs, notes and cores built for
# each: so the parts were built beside one vendor/ and one source
lists_agree() {
	python3 -I - "$VERSION" "$@" <<'EOF' || stop "the parts do not go together"
import sys
OWN = set("""zyperos.elf zyperos-update zyperos-tests zyhome zyrec zycap zycast zystream
btplayer device.sh diatom mp4d p2d zypernet portkeys portmaster/device.txt MIN-SYSTEM
.card/Licenses/plastron-packages.md cores/ppsspp_libretro.so""".split())
seen, bad, both = {}, [], 0
for path in sys.argv[2:]:
    device = version = None
    files = 0
    for line in open(path, encoding="utf-8"):
        key, _, rest = line.rstrip("\n").partition(" ")
        if key == "device": device = rest
        if key == "version": version = rest
        if key != "file": continue
        files += 1
        # file SUM SIZE OFFSET PACKED KIND NAME
        part = rest.split(" ", 5)
        was = seen.setdefault(part[5], (part[0], device))
        both += was[1] != device
        if was[0] != part[0] and part[5] not in OWN:
            bad.append(f"{part[5]} differs: {was[1]} and {device}")
    if version != sys.argv[1] or not device or not files:
        bad.append(f"{path} is not a list of {sys.argv[1]}")
for line in bad[:20]:
    print("release.sh:", line, file=sys.stderr)
if bad: sys.exit(1)
print(f"release.sh: {len(sys.argv) - 2} handhelds' lists agree on the files they share ({both} looks)")
EOF
}
# join_parts: $JOIN's parts into $OUT, and their commits in PARTS. $JOIN has a
# folder for each handheld, with what plastron's release build made (the lists
# unsigned) and the two logs that say from what: lane.log, with the docker run
# that built it, and build.log, plastron's own. The commit is read there, not
# taken from anyone's word. sdk-toolchain/ has the compiler file, its sum and
# its build's plastron-commit
join_parts() {
	local d run stamp commit vendor vendors f lists p2
	PARTS=
	vendors=
	lists=
	for d in $DEVICES; do
		cd "$JOIN/$d" 2>/dev/null || stop "no part $JOIN/$d"
		run=$(tr -d '\r' < lane.log | grep -F "scripts/release.sh $VERSION $d > ") || stop "$d's lane.log has no build of $VERSION"
		[ "$(echo "$run" | wc -l | tr -d ' ')" = 1 ] || stop "$d's lane.log has more than one build of $VERSION"
		stamp=$(echo "$run" | sed -n 's/.* -e PLASTRON_COMMIT=\([^ ]*\) .*/\1/p')
		echo "$stamp" | grep -Eq -- '-g[0-9a-f]{12}$' || stop "$d was not built from a commit as it is: '$stamp'"
		commit=$(cd "$ROOT" && git rev-parse -q --verify "${stamp##*-g}^{commit}") || stop "no commit $stamp here, which $d was built from"
		vendor=$(echo "$run" | sed -n 's/.* -v \([^ ]*\):\/zyperos-vendor:ro .*/\1/p')
		[ -n "$vendor" ] || stop "$d's lane.log names no vendor/"
		vendors="$vendors$vendor
"
		# The image is the one that build wrote: its size is in plastron's log
		tr -d '\r' < build.log | awk -v f="/work/release/v$VERSION/$(image $d)" -v n="$(wc -c < "$(image $d)" | tr -d ' ')" \
			'$NF == f { size = $5 } END { exit size == "" || size != n }' || stop "$d's image is not the one its build.log ends with"
		[ "$d" != pixel2 ] || p2=$stamp
		PARTS="$PARTS$d $commit
"
	done
	[ "$(printf %s "$vendors" | sort -u | wc -l | tr -d ' ')" = 1 ] || stop "the parts are from more than one vendor/"
	cd "$ROOT"
	parts_newest "$PARTS"
	since_built "$NEWEST" "$JOIN"
	TCDIR=$JOIN/sdk-toolchain
	if [ "${SDKTC:-0}" = 1 ]; then
		[ "$(cat "$TCDIR/plastron-commit")" = "$p2" ] || stop "the compiler for apps is not from the Pixel 2's build"
	fi
	rm -rf "$OUT"
	mkdir -p "$OUT"
	for d in $DEVICES; do
		set -- $(image $d) $(sources $d)
		if [ $UPDATES = 1 ]; then
			set -- "$@" $(update_files $d)
			set -- "$1" "$2" "$3" "$4.unsigned" "$5" "$6.unsigned"
			lists="$lists $JOIN/$d/$4"
		fi
		for f in "$@"; do cp "$JOIN/$d/$f" "$OUT/$f" || stop "$d has no $f"; done
	done
	[ -z "$lists" ] || lists_agree $lists
	[ "${SDKTC:-0}" != 1 ] || cp "$TCDIR"/zyperos-sdk-toolchain-"$VERSION"-linux-*.tar.xz "$OUT/"
	echo "release.sh: joined from $(echo "$PARTS" | awk 'NF { print $2 }' | sort -u | wc -l | tr -d ' ') builds, the newest of $NEWEST"
}

# The draft and the tag, from the files in $OUT
publish() {
	say "Publishing $TAG"
	# A draft first, with the image on it: the tag's workflow adds the installer
	# to this release and publishes it, and refuses a tag with no draft waiting
	[ $UPDATES = 0 ] || [ -n "$UPDATE_FILES" ] || stop "the update list is not signed"
	# The last look at the packs, whichever form built them
	if [ $UPDATES = 1 ]; then
		for d in $DEVICES; do system_pack $d "ZyperOS-$d-system.txt"; done
	fi
	release_assets
	# A kit's commit, or a branch of the built commit with its Tested on lines,
	# is on no branch GitHub has: the draft names main, and the tag, pushed
	# before the workflow publishes it, is what it is made from
	TARGET=$HEAD
	git merge-base --is-ancestor "$HEAD" origin/main 2>/dev/null || TARGET=main
	# The page's notes: which file to download first (tools/release-labels.py,
	# from ZyperOS Installer's table), then the release's own
	PAGE_NOTES=$(mktemp)
	{ python3 "$ROOT/tools/release-labels.py" "$VERSION" --which-file $DEVICES && echo && cat "$ROOT/$NOTES"; } > "$PAGE_NOTES" ||
		stop "the release page's notes could not be written"
	gh release create "$TAG" --repo $REPO --draft $PRERELEASE --target "$TARGET" --title "ZyperOS $VERSION" \
		--notes-file "$PAGE_NOTES" $ASSETS
	# The names GitHub shows for its card images (the workflow labels the
	# Installers it adds): tools/release-labels.py, the files keep their names
	python3 "$ROOT/tools/release-labels.py" "$VERSION" --apply "$TAG" --repo $REPO ||
		stop "the card images' labels did not go on the draft"
	cd "$ROOT"
	git tag -a "$TAG" -m "ZyperOS $VERSION" "$HEAD"
	git -c credential.helper= -c "credential.helper=!gh auth git-credential" push origin "refs/tags/$TAG"
	echo
	echo "The draft is up and $TAG is pushed. GitHub now builds ZyperOS Installer and publishes the release:"
	echo "  https://github.com/$REPO/actions/workflows/release.yml"
	[ -n "$KIT" ] || [ $RC = 1 ] || [ "$TARGET" = "$HEAD" ] ||
		echo "$TAG is $(git rev-parse --short HEAD), which main doesn't have yet: push its branch and merge it into main, for its Tested on lines"
	if [ -n "$KIT" ]; then
		echo "A test kit: nothing goes to #releases. Its page, for the kit's thread: https://github.com/$REPO/releases/tag/$TAG"
		return 0
	fi
	if [ $RC = 1 ]; then
		echo "A release candidate: nothing goes to #releases. System Update's Test channel offers it once GitHub publishes it: https://github.com/$REPO/releases/tag/$TAG"
		return 0
	fi
	say "Discord"
	if [ -f "$HOME/.config/zyperos/discord-bot.token" ]; then
		echo "Waiting for GitHub to publish $TAG; then its notes go to #releases (Ctrl-C stops the wait)"
		python3 tools/discord-release.py --wait "$TAG" ||
			echo "release.sh: the notes did not go to Discord; run tools/discord-release.py $TAG once $TAG is published" >&2
	else
		echo "No Discord bot token here: run tools/discord-release.py $TAG once $TAG is published"
	fi
}

# A release rests on whole gates only: with this set, no gate goes on from
# one that stopped, and no kept gate that went on counts (tools/merge-train.py,
# tools/check-run.py), in whatever this script or a program under it runs
export CHECK_RELEASE_GATE=1
# ... and it draws every language picture: no kept pass of tools/i18n-shots.py
export ZYPEROS_SHOTS_CACHE=0

say "Checks"
sh tools/check-version.sh
# A version with a hyphen (0.2.0-beta.1) is a pre-release, which the
# installer never offers
case $VERSION in *-*) PRERELEASE=--prerelease ;; *) PRERELEASE= ;; esac
[ -z "$KIT" ] || [ -n "$PRERELEASE" ] ||
	stop "a kit's version is a pre-release, like 1.0.6-kit.2, not $VERSION: tools/set-version.sh sets it, on a branch of its own"
# A release candidate's version is v<a.b.c>-rc.<n> exactly: the Test channel
# takes no other tag (update/channel.c, up_tag_kind)
[ $RC = 0 ] || echo "$VERSION" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+-rc\.[0-9]+$' ||
	stop "a release candidate's version is like 1.1.1-rc.8, not $VERSION: tools/set-version.sh sets it, on a branch of its own"
# And a version like that is only ever a release candidate's
[ $RC = 1 ] || [ -n "$KIT" ] || ! echo "$VERSION" | grep -Eq -- '-rc\.[0-9]+$' ||
	stop "$VERSION is a release candidate's version: tools/release.sh --rc makes one"
# Share Screen to a TV is on so that test versions reach real TVs (src/device/
# build.h, DEV_SHARE_TV): a release has it once a real one showed the picture
[ -n "$PRERELEASE" ] || python3 "$ROOT/tools/screenshare-tv-check.py" --release ||
	stop "Share Screen to a TV is on and no real TV has shown it: DEV_SHARE_TV in src/device/build.h to 0, then make device-files"
# A recording that nobody measured on a handheld is for test versions alone
# (src/recsys.h): a release has it off there by itself, and it is said here. The
# one mistake left is a profile that says measured of the list to be measured
# (src/device/try_rec.h)
if [ -z "$PRERELEASE" ]; then
	for f in src/device/*_profile.c; do
		d=$(basename "$f" _profile.c)
		[ "$d" != desktop ] || continue
		OFF=
		grep -Eq 'rec_measured = [^,]*REC_GAMES' "$f" || OFF="its games"
		grep -Eq 'rec_measured = [^,]*REC_SCREEN' "$f" || OFF="${OFF:+$OFF and }the whole screen"
		[ -z "$OFF" ] || echo "release.sh: $d records no video of $OFF in this release: not measured there"
		if grep -Eq 'rec_systems = try_rec' "$f" && grep -Eq 'rec_measured = [^,]*REC_GAMES' "$f"; then
			stop "$d says its recording is measured, with the list of what is not (src/device/try_rec.h): give it a list of its own"
		fi
	done
fi
[ -z "$(git status --porcelain)" ] || stop "the working tree has changes: commit them first"
HEAD=$(git rev-parse HEAD)
# A kit: main as GitHub has it at some commit, with only its version and its
# notes changed. Each version file's change is its version line alone
# version_blank FILE REV: FILE at REV with ZyperOS's version line blanked, as
# tools/set-version.sh finds it: the Makefile's VERSION, the installer's
# package version, its entry's in Cargo.lock (not a dependency's), and the
# Android installer's versionName
version_blank() {
	git show "$2:$1" | case $1 in
	Makefile) sed 's/^VERSION ?= .*/VERSION ?= -/' ;;
	installer/src-tauri/Cargo.toml) awk '!done && /^version = "/ { $0 = "version = -"; done = 1 } { print }' ;;
	android/app/build.gradle.kts) sed 's/^\( *versionName = \)".*"$/\1-/' ;;
	*) awk 'prev == "name = \"zyperos-installer\"" && /^version = "/ { $0 = "version = -" } { print; prev = $0 }' ;;
	esac
}
kit_change() {
	BASE=$(git merge-base HEAD origin/main) || stop "$(git rev-parse --short HEAD) shares no commit with origin/main"
	CHANGED=$(git diff --name-only "$BASE" HEAD) || stop "git can't compare $(git rev-parse --short HEAD) with main"
	for f in $CHANGED; do
		case $f in
		Makefile | installer/src-tauri/Cargo.toml | installer/src-tauri/Cargo.lock | android/app/build.gradle.kts)
			[ "$(version_blank "$f" "$BASE")" = "$(version_blank "$f" HEAD)" ] ||
				stop "a kit changes only the version line of $f; this commit changes more of it" ;;
		"$NOTES") ;;
		*) stop "a kit changes only the version and $NOTES from main; this commit changes $f too (main at $(git rev-parse --short "$BASE"))" ;;
		esac
	done
	echo "release.sh: a kit of main at $(git rev-parse --short "$BASE"), with its version and notes"
}
if [ $PUBLISH = 1 ]; then
	# Main as GitHub has it now, which says what a published release is made
	# from. Nothing else here reads origin/main, so a build that publishes
	# nothing needs no network for it (tools/release-offline-check.sh)
	git fetch -q origin
	if [ -n "$KIT" ] || [ $RC = 1 ]; then
		kit_change
	else
		# --publish-built checks a branch of the built commit below, once it
		# knows that commit
		[ "$HEAD" = "$(git rev-parse origin/main)" ] || [ $BUILT = 1 ] ||
			stop "a release is made from main as GitHub has it: this is $(git rev-parse --short HEAD), origin/main is $(git rev-parse --short origin/main)"
	fi
	[ -f "$NOTES" ] || stop "write the release notes in $NOTES and commit them first"
	gh auth status >/dev/null 2>&1 || stop "gh isn't signed in"
	! git ls-remote --exit-code --tags origin "refs/tags/$TAG" >/dev/null 2>&1 || stop "$TAG is already tagged on GitHub"
	! gh release view "$TAG" --repo $REPO >/dev/null 2>&1 || stop "$REPO already has a $TAG release (a draft counts)"
fi
[ -d "$VENDOR/cores" ] || stop "no cores in $VENDOR/cores (ZYPEROS_VENDOR)"
# A new card's free games, which an image lays out at its very end
# (post-image-slots.sh): asked for now, not hours in
[ $BUILT = 1 ] || VENDOR_DIR="$VENDOR" sh mk/starter.sh --have || stop "a new card's free games are not all in $VENDOR/starter"
# The small cores ZyperOS builds rather than fetches (mk/build-small-cores.sh):
# one that systems.cfg names and $VENDOR lacks is built into it now, not left
# for mk/payload.sh to refuse an hour in; with none missing this only looks.
# --publish-built builds nothing, so it needs none
[ $BUILT = 1 ] || ZYPEROS_VENDOR="$VENDOR" sh mk/build-small-cores.sh --missing ||
	stop "mk/build-small-cores.sh could not build the small cores $VENDOR lacks"
# The patched cores against their stamps now, not an hour into the build,
# where mk/payload.sh asks the same (mk/core-stamp.sh)
sh mk/core-stamp.sh check "$VENDOR" || stop "a patched core in $VENDOR is stale or unstamped"
# ...and libco's old aarch64 co_switch in no core, as mk/payload.sh asks too
# (mk/libco-aarch64.sh)
sh mk/libco-aarch64.sh scan $(ls "$VENDOR"/cores/*.so "$VENDOR"/cores-*/*.so 2>/dev/null) || stop "a core in $VENDOR has libco's old co_switch"
# With no public key in res/update/keys the image has System Update off, and
# the release has no update files. With one, a published release must carry a
# signed list: the private key is checked for now, before the long build.
UPDATES=0
ls res/update/keys/*.pem > /dev/null 2>&1 && UPDATES=1
# A kit carries none: System Update only reads the latest release
[ -z "$KIT" ] || UPDATES=0
if [ $UPDATES = 1 ]; then
	if [ -f "$UPDATE_KEY" ]; then
		KEY_ID=$(sh tools/update-key.sh id "$UPDATE_KEY")
		[ -f "res/update/keys/$KEY_ID.pem" ] ||
			stop "$UPDATE_KEY is key $KEY_ID, which res/update/keys does not have: no image would trust its list"
	elif [ $PUBLISH = 1 ]; then
		stop "no System Update signing key at $UPDATE_KEY (ZYPEROS_UPDATE_KEY): a release needs its list signed"
	else
		echo "release.sh: no signing key at $UPDATE_KEY; the update list stays unsigned (not publishable)"
	fi
elif [ -n "$KIT" ]; then
	echo "release.sh: a kit has no System Update files"
else
	echo "release.sh: no key in res/update/keys: System Update is off in this image, and the release has no update files"
fi
echo "ZyperOS $VERSION from $(git rev-parse --short HEAD), plastron/ with it, for $DEVICES${KIT:+ (a test kit)}$([ $RC = 0 ] || echo ' (a release candidate)')"

# --publish-built: the files of an earlier build, as they are
if [ $BUILT = 1 ]; then
	[ -f "$OUT/BUILT-FROM" ] || stop "nothing built in $OUT: run tools/release.sh first"
	BUILT_HEAD=$(sed -n 's/^ZyperOS .* (\([0-9a-f]*\)), plastron.*/\1/p' "$OUT/BUILT-FROM")
	[ -n "$BUILT_HEAD" ] || stop "$OUT/BUILT-FROM names no commit: $(cat "$OUT/BUILT-FROM")"
	if [ -n "$KIT" ] && [ "$BUILT_HEAD" != "$HEAD" ]; then
		# A kit carries no System Update files, so its notes are in none of
		# its files, and plastron builds no image from the installer, the
		# workflows or the docs: what else changed since it was built (its
		# notes, a fix to the installer) leaves the image as it is
		for f in $(git diff --name-only "$BUILT_HEAD" HEAD 2>/dev/null || echo unreadable); do
			case $f in
			installer/* | .github/* | docs/* | tools/release.sh) ;;
			*) stop "$OUT is from $(cat "$OUT/BUILT-FROM"); since then $f changed, which goes into the image, so build again" ;;
			esac
		done
		echo "release.sh: built from $(git rev-parse --short "$BUILT_HEAD"); since then only the installer, the workflows, the docs or this script changed"
	elif [ $RC = 1 ] && [ "$BUILT_HEAD" != "$HEAD" ]; then
		since_built "$BUILT_HEAD" "$OUT"
		echo "release.sh: built from $(git rev-parse --short "$BUILT_HEAD"); since then only the installer, the workflows, the docs (not its notes) or this script changed"
	elif [ "$BUILT_HEAD" != "$HEAD" ]; then
		# The device tests come after the build, so their Tested on lines
		# may land after it: main may be the built commit and one that adds
		# them, and nothing else. The image and the update lists are the
		# same then (the lists' What's New comes from the notes' points,
		# which a Tested on line is not)
		untested() { git show "$1:$NOTES" 2>/dev/null | grep -v -e '^Tested on ' -e '^## Tested$' -e '^[[:space:]]*$' || true; }
		git merge-base --is-ancestor "$BUILT_HEAD" "$HEAD" 2>/dev/null &&
			[ "$(git diff --name-only "$BUILT_HEAD" "$HEAD")" = "$NOTES" ] &&
			[ "$(untested "$BUILT_HEAD")" = "$(untested "$HEAD")" ] ||
			stop "$OUT is from another commit: $(cat "$OUT/BUILT-FROM"); since then more changed than $NOTES's Tested on lines, so build again, or run this on a branch of $(git rev-parse --short "$BUILT_HEAD") that adds only them"
		echo "release.sh: built from $(git rev-parse --short "$BUILT_HEAD"); since then only $NOTES's Tested on lines"
	fi
	# Main may have gone on since the build (build tooling, say): the release
	# is then a branch of the built commit, which must be main's, as GitHub has
	# it, and the branch goes into main after
	if [ -z "$KIT" ] && [ $RC = 0 ] && [ "$HEAD" != "$(git rev-parse origin/main)" ]; then
		git merge-base --is-ancestor "$BUILT_HEAD" origin/main 2>/dev/null ||
			stop "a release is made from main as GitHub has it: $(git rev-parse --short "$BUILT_HEAD"), which $OUT was built from, is not on origin/main"
		echo "release.sh: main has gone on to $(git rev-parse --short origin/main); this release is $(git rev-parse --short "$BUILT_HEAD") as built, on its own branch"
	fi
	cd "$OUT"
	shasum -a 256 -c SHA256SUMS > /dev/null || stop "a file in $OUT no longer matches SHA256SUMS"
	UPDATE_FILES=
	for d in $DEVICES; do
		for f in $(image $d) $(sources $d); do
			awk -v f="$f" '$2 == f { found = 1 } END { exit !found }' SHA256SUMS || stop "$OUT's SHA256SUMS has no $f"
		done
		xz -t "$(image $d)"
		[ $UPDATES = 1 ] || continue
		for f in $(update_files $d); do
			[ -s "$f" ] || stop "$OUT has no signed $f"
			UPDATE_FILES="$UPDATE_FILES $f"
		done
	done
	# Each handheld's own commit and image: a candidate of every handheld says
	# them, so files put together by hand are not published
	if [ "$(wc -l < BUILT-FROM | tr -d ' ')" != 1 ] || { [ $RC = 1 ] && [ -z "$RC_IDS" ]; }; then
		cd "$ROOT"
		parts_newest "$(sed 1d "$OUT/BUILT-FROM" | awk '{ print $1, $2 }')"
		[ "$NEWEST" = "$BUILT_HEAD" ] || stop "$OUT/BUILT-FROM names $BUILT_HEAD, and its newest image is from $NEWEST"
		cd "$OUT"
		for d in $DEVICES; do
			[ "$(awk -v d="$d" 'NR > 1 && $1 == d { print $3 }' BUILT-FROM)" = "$(awk -v f="$(image $d)" '$2 == f { print $1 }' SHA256SUMS)" ] ||
				stop "$OUT/BUILT-FROM is not about this $(image $d)"
		done
		[ $UPDATES = 0 ] || lists_agree $(for d in $DEVICES; do echo "ZyperOS-$d-update.txt"; done)
	fi
	if [ $QEMU = 1 ]; then
		for f in $(qemu_image) $(qemu_sources); do
			awk -v f="$f" '$2 == f { found = 1 } END { exit !found }' SHA256SUMS ||
				stop "$OUT's SHA256SUMS has no $f (--no-qemu publishes without it)"
		done
		xz -t "$(qemu_image)"
		qemu_sources_check
	fi
	# A candidate is published with what it was built with
	[ -n "$SDKTC" ] || { SDKTC=0; ! grep -q ' zyperos-sdk-toolchain-' SHA256SUMS || SDKTC=1; }
	if [ $SDKTC = 1 ]; then
		sdk_toolchain_file
		awk -v f="$SDKTC_FILE" '$2 == f { found = 1 } END { exit !found }' SHA256SUMS ||
			stop "$OUT's SHA256SUMS has no $SDKTC_FILE"
		xz -t "$SDKTC_FILE"
		RELEASE_FILES="$RELEASE_FILES $SDKTC_FILE"
	fi
	publish
	exit 0
fi

# A candidate without the handhelds' compiler for apps says so now, not
# after hours of building: the app catalog cannot build an app against it
[ $RC = 0 ] || [ "${SDKTC:-0}" = 1 ] ||
	echo "release.sh: this candidate carries no compiler for apps (--sdk-toolchain adds it): the app catalog cannot be tried against it"

# The parts of builds that are done, or a build of every device from here on
if [ -n "$JOIN" ]; then
	say "Joining $JOIN"
	join_parts
else
# The source as committed, never the working tree: a clean worktree of HEAD
SRC=$(mktemp -d)/zyperos
HAVE_LOCK=0
# The lanes' shells (below), while they build
LANE_PIDS=
# A process and everything it started, the deepest first
stop_tree() {
	local c
	for c in $(pgrep -P "$1" 2>/dev/null); do stop_tree "$c"; done
	kill "$1" 2>/dev/null || true
}
cleanup() {
	exit_rc=$?
	# A lane still building (this stopped before the lanes ended): stopped,
	# before its source goes. Its container ends with its docker run
	# (plastron's Makefile runs them with --init)
	for p in $LANE_PIDS; do stop_tree "$p"; done
	for p in $LANE_PIDS; do wait "$p" 2>/dev/null || true; done
	git worktree remove --force "$SRC" 2>/dev/null || true
	if [ $HAVE_LOCK = 1 ]; then rm -rf $LOCK; echo "release.sh: $LOCK released"; fi
	# Ends 1 unless it reached DONE=1, also where bash 3.2 ends 0 (tools/exit-trap-check.py)
	[ "$exit_rc" != 0 ] || [ "${DONE-}" = 1 ] || { echo "$0: stopped before its end" >&2; exit_rc=1; }
	exit "$exit_rc"
}
trap cleanup EXIT
git worktree add -q --detach "$SRC" "$HEAD"
# plastron/, the system, from the same commit
PLASTRON=$SRC/plastron
TCDIR=$PLASTRON/out/sdk-toolchain
NEWEST=$HEAD
PARTS=$(for d in $DEVICES; do echo "$d $HEAD"; done)

say "Waiting for $LOCK"
until mkdir $LOCK 2>/dev/null; do
	echo "  held by $(cat $LOCK/owner 2>/dev/null || echo '?'); trying again in 30 s"
	sleep 30
done
HAVE_LOCK=1
echo "ZyperOS release $TAG (tools/release.sh)" > $LOCK/owner

make -C "$PLASTRON" builder volume
# This version's folder alone (plastron/scripts/release.sh): another version's
# build beside this one keeps its files
docker run --rm -v plastron-work:/work --user root plastron-builder rm -rf "/work/release/v$VERSION"
# What comes out of the container: each device's image and sources, and its
# packs with their lists unsigned
GET=
# Each device's facts from its plastron flavor (plastron/scripts/flavor.sh)
PLASTRON_BOARDS=$PLASTRON/buildroot/board
. "$PLASTRON/scripts/flavor.sh"
# The devices build in lanes, side by side: one lane a chip, its devices one
# after the other in config/devices' order. A Buildroot build makes one
# package at a time, much of it on one core, so one build leaves most of the
# Mac idle; and a chip's second device takes most of its objects from the
# first one's in the releases' compile cache (plastron's
# board/zyperos/release-ccache.config), which a device of another chip cannot
# use. Today three lanes: the RK3326's (Pixel 2, then R36S and G350), the
# A133's (Brick, then Smart Pro) and the A523's (Smart Pro S); only the
# RK3326's builds a host LLVM, so no two lanes build one at once
SOCS=
for d in $DEVICES; do
	flavor=$(flavor_of_device "$d")
	[ -n "$flavor" ] || stop "plastron has no flavor for $d (plastron/buildroot/board/*/*.flavor with DEVICE=$d)"
	soc=$(flavor_get "$flavor" SOC)
	[ -n "$soc" ] || stop "$flavor says no SOC, which picks the device's lane"
	case " $SOCS " in *" $soc "*) ;; *) SOCS="$SOCS $soc" ;; esac
	GET="$GET $(image $d) $(sources $d)"
	if [ $UPDATES = 1 ]; then
		set -- $(update_files $d)
		GET="$GET $1 $2.unsigned $3 $4.unsigned"
	fi
done
lane_devices() { # lane_devices SOC: the chip's devices, in config/devices' order
	local d
	for d in $DEVICES; do
		[ "$(flavor_get "$(flavor_of_device "$d")" SOC)" != "$1" ] || echo "$d"
	done
}
build_lane() { # build_lane SOC: each of the chip's devices, one after the other
	local d
	for d in $(lane_devices "$1"); do
		if [ "$1" = a133 ] || [ "$1" = a523 ]; then
			# The A133's and the A523's kernels and modules first, from
			# this commit's patches, as plastron's make release builds
			# them (board/brick/post-image.sh stops without them): built
			# outside Buildroot, by make <id>-kernel (the Smart Pro's is
			# the Brick's with its own; the Smart Pro S's, the A523's, its
			# own)
			say "The $d's kernel and modules"
			date
			make -C "$PLASTRON" "$d-kernel" || return 1
		fi
		say "The $d image: plastron's release build (everything, from empty; this takes a while)"
		date
		make -C "$PLASTRON" "release-$d" VERSION="$VERSION" ZYPEROS_SRC="$SRC" ZYPEROS_VENDOR="$VENDOR" || return 1
		echo "The $d image is built"
		date
	done
}
# (The small cores are in $VENDOR already, made at the start: each lane's
# make release-<id> only looks for them, so two lanes never make one at once.)
# Each lane's log beside $OUT, as QEMU's (a device's make release-<id> shows
# the end of its own build log there when it fails)
mkdir -p "$ROOT/out/release"
for soc in $SOCS; do
	log=$ROOT/out/release/$TAG-$soc.log
	say "The $soc lane: $(echo $(lane_devices "$soc")) (its log: $log)"
	build_lane "$soc" < /dev/null > "$log" 2>&1 &
	LANE_PIDS="$LANE_PIDS $!"
done
FAILED=
set -- $LANE_PIDS
for soc in $SOCS; do
	wait "$1" || FAILED="$FAILED $soc"
	shift
done
LANE_PIDS=
date
for soc in $FAILED; do
	echo
	echo "== The $soc lane stopped. The end of its log ($ROOT/out/release/$TAG-$soc.log):"
	tail -40 "$ROOT/out/release/$TAG-$soc.log"
done
[ -z "$FAILED" ] || stop "the$FAILED lane did not build"
# QEMU's image after the devices', never beside them: since Mesa 26 the
# Pixel 2's build and QEMU's each build the host's LLVM and clang, and the
# two at once run Docker's 16 GB VM out of memory. Its log beside $OUT
QEMU_LOG=$ROOT/out/release/$TAG-qemu.log
if [ $QEMU = 1 ]; then
	mkdir -p "$ROOT/out/release"
	say "QEMU's image: plastron's release build, from empty (its log: $QEMU_LOG)"
	date
	make -C "$PLASTRON" release-qemu VERSION="$VERSION" ZYPEROS_SRC="$SRC" ZYPEROS_VENDOR="$VENDOR" \
		> "$QEMU_LOG" 2>&1 ||
		{ tail -30 "$QEMU_LOG"; stop "QEMU's image did not build (its log: $QEMU_LOG); --no-qemu releases without it"; }
	GET="$GET $(qemu_image) $(qemu_sources)"
fi
# The handhelds' compiler for apps, cut from the Pixel 2's release build,
# which is whole by now: a read of the volume, and one xz. Its log beside $OUT
SDKTC=${SDKTC:-0}
SDKTC_LOG=$ROOT/out/release/$TAG-sdk-toolchain.log
if [ $SDKTC = 1 ]; then
	mkdir -p "$ROOT/out/release"
	say "The handhelds' compiler for apps: plastron's sdk-toolchain (its log: $SDKTC_LOG)"
	date
	rm -rf "$PLASTRON/out/sdk-toolchain"
	make -C "$PLASTRON" sdk-toolchain VERSION="$VERSION" ZYPEROS_SRC="$SRC" > "$SDKTC_LOG" 2>&1 ||
		{ tail -30 "$SDKTC_LOG"; stop "the handhelds' compiler for apps was not made (its log: $SDKTC_LOG)"; }
	date
fi
rm -rf "$OUT"
mkdir -p "$OUT"
docker run --rm -v plastron-work:/work -v "$OUT":/out --user root plastron-builder \
	sh -c "cd /work/release/v$VERSION && cp $GET /out/ && chown -R $(id -u):$(id -g) /out"
[ $SDKTC = 0 ] || cp "$PLASTRON"/out/sdk-toolchain/zyperos-sdk-toolchain-"$VERSION"-linux-*.tar.xz "$OUT/" ||
	stop "plastron's sdk-toolchain left no zyperos-sdk-toolchain-$VERSION-linux-<cpu>.tar.xz"
rm -rf $LOCK
HAVE_LOCK=0
echo "release.sh: $LOCK released"
date
fi

say "Checking the images"
cd "$OUT"
UPDATE_FILES=
# A pack and its list: the list describes this pack and this version, and is
# signed here with the release key
sign_list() { # sign_list PACK LIST
	[ -s "$1" ] && [ -s "$2.unsigned" ] || stop "plastron's release didn't make $1 and $2.unsigned"
	PACK_LINE=$(sed -n 's/^pack //p' "$2.unsigned")
	[ "$PACK_LINE" = "$1 $(wc -c < "$1" | tr -d ' ') $(shasum -a 256 "$1" | cut -c1-64)" ] ||
		stop "$2.unsigned does not describe $1"
	grep -qx "version $VERSION" "$2.unsigned" || stop "$2.unsigned is not for $VERSION"
	if [ -f "$UPDATE_KEY" ]; then
		sh "$ROOT/tools/update-key.sh" sign "$2.unsigned" "$2" "$UPDATE_KEY"
		rm -f "$2.unsigned"
		UPDATE_FILES="$UPDATE_FILES $1 $2"
	fi
}
for d in $DEVICES; do
	[ -s "$(image $d)" ] && [ -s "$(sources $d)" ] || stop "plastron's release didn't make $(image $d) and $(sources $d)"
	xz -t "$(image $d)"
	if [ $UPDATES = 1 ]; then
		set -- $(update_files $d)
		sign_list "$1" "$2"
		# Before its list is signed: an unsigned one no handheld takes
		system_pack $d "$4.unsigned"
		sign_list "$3" "$4"
	fi
done
# QEMU's image: exactly what tools/qemu-run.sh fetch takes
if [ $QEMU = 1 ]; then
	[ -s "$(qemu_image)" ] || stop "plastron's release-qemu didn't make $(qemu_image)"
	xz -t "$(qemu_image)"
	[ "$(tar -tf "$(qemu_image)" | LC_ALL=C sort | tr '\n' ' ')" = "$QEMU_FILES" ] ||
		stop "$(qemu_image) holds other files than $QEMU_FILES, which fetch takes"
	qemu_sources_check
	# ...and its home on QEMU's screen: the image started once, as fetch's
	# is (tools/qemu-screen-check.sh; skips where there is no QEMU)
	QEMU_TRY=$(mktemp -d)
	tar -xf "$(qemu_image)" -C "$QEMU_TRY"
	sh "$ROOT/tools/qemu-screen-check.sh" "$QEMU_TRY" || { rm -rf "$QEMU_TRY"; stop "QEMU's image shows no home on its screen"; }
	rm -rf "$QEMU_TRY"
fi
# The handhelds' compiler for apps: one file, whole, with the sum its own
# build wrote beside it
if [ $SDKTC = 1 ]; then
	sdk_toolchain_file
	xz -t "$SDKTC_FILE"
	[ "$(shasum -a 256 "$SDKTC_FILE" | cut -c1-64)" = "$(cut -c1-64 "$TCDIR/$SDKTC_FILE.sha256")" ] ||
		stop "$SDKTC_FILE is not the file plastron's sdk-toolchain summed"
	RELEASE_FILES="$RELEASE_FILES $SDKTC_FILE"
fi
shasum -a 256 $RELEASE_FILES $UPDATE_FILES > SHA256SUMS
# The commit, then each handheld's own and its image's sum (parts_newest)
{
	printf 'ZyperOS %s (%s), plastron/ included\n' "$VERSION" "$NEWEST"
	for d in $DEVICES; do
		echo "$d $(echo "$PARTS" | awk -v d="$d" '$1 == d { print $2 }') $(awk -v f="$(image $d)" '$2 == f { print $1 }' SHA256SUMS)"
	done
} > BUILT-FROM
cat BUILT-FROM
cat SHA256SUMS
ls -l

if [ $PUBLISH = 0 ]; then
	echo
	# A final release says which handhelds it gives no apps, for its notes
	# shellcheck disable=SC2086
	[ $RC != 0 ] || [ -n "$KIT" ] || sh "$ROOT/tools/appslevel-check.sh" --closed $DEVICES
	echo "Built in $OUT. Nothing was published: tools/release.sh ${KIT:+--kit \"$KIT\" }$([ $RC = 0 ] || echo '--rc ')${RC_IDS:+\"$RC_IDS\" }--publish does that."
	[ $QEMU = 0 ] || echo "QEMU's image as fetch takes it: ZYPEROS_QEMU_RELEASE_URL=file://$OUT tools/qemu-run.sh fetch"
	DONE=1
	exit 0
fi
publish
DONE=1
