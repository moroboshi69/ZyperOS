#!/bin/sh
# Runs inside the build container for make sdk-toolchain, with the build
# volume mounted read-only at /work.
#
#   sdk-toolchain.sh /work/OUTPUT VERSION DEST         the archive, into DEST
#   sdk-toolchain.sh /work/OUTPUT VERSION DEST list    only say what it would
#                                                      hold, and how big
#
# The handhelds' C toolchain as one file, for a release to carry: for whoever
# builds an app for ZyperOS without building ZyperOS: the app catalog, and a
# maker who wants the catalog's bytes. It is cut from a release build's
# host/ folder, the compiler and the sysroot that built the image, and holds
# what `zyper build --device` runs and links, no more:
#
#   bin/                      Buildroot's compiler wrapper and the C
#                             compiler behind it (<target>-gcc, -cc, -cpp),
#                             binutils, mksquashfs and unsquashfs
#   libexec/gcc, lib/gcc      cc1, the linker's helpers, libgcc, the
#                             compiler's own headers
#   lib/                      the libraries those programs load from here
#                             (what their NEEDED lines name, and no other)
#   <target>/bin, lib, lib64  binutils as gcc looks for them, the linker's
#                             scripts, libgcc_s and libatomic
#   <target>/sysroot          glibc, the kernel's headers, SDL2, SDL2_ttf
#                             and libcurl as the image has them (each file
#                             their Buildroot package put under lib, usr/lib
#                             and usr/include), and the libraries those three
#                             load (freetype, libpng, zlib, bzip2, OpenSSL's
#                             two), so the linker finds them. OpenSSL's
#                             headers stay out: no API level promises it
#   licenses/                 each package's license texts, from the build's
#                             legal-info, and PACKAGES.txt, which names them
#   relocate-sdk.sh           Buildroot's own, with share/buildroot/sdk-relocs
#                             and sdk-location: run it once where the
#                             archive is unpacked
#   README.txt                what this is, and how to use it
#
# No C++ compiler, no sanitizer libraries, no compiler plugins' headers, no
# gcov, and nothing of the image an app does not link: `zyper` builds C. The
# Pixel 2's whole host/ is 2.9 GB; this is about 185 MB before xz.
#
# Three things keep the cut honest. Every file with bytes of its own has a
# package of the build that owns it (Buildroot's own lists), and that
# package's license texts go in: a file nobody owns stops it. The copy,
# with nothing of host/ behind it, builds a library and a program against
# SDL2, SDL2_ttf and libcurl before anything is written: a file left out stops it.
# And the version is the build's own (target/etc/zyperos/system), never a
# name given to it.
#
# The archive is zyperos-sdk-toolchain-<version>-linux-<cpu>.tar.xz, with
# <cpu> the CPU of the computer the release was built on. Its programs run
# on that CPU alone (a release built in Docker on an Apple Silicon Mac makes
# linux-aarch64, which no x86_64 computer runs), on a Linux with a glibc at
# least as new as the builder's Debian. One for x86_64 is the same target
# run where the release build itself ran on x86_64.
#
# The same build makes the same bytes: the names are sorted, every time is
# 0, every owner is root, and xz runs on one thread. The build volume is
# only read, under OUTPUT's shared lock (scripts/lock.sh).
set -eu

. /src/scripts/lock.sh

OUT=$1
VERSION=$2
DEST=$3
MODE=${4:-pack}
HOST=$OUT/host
LEGAL=$OUT/legal-info

die() {
	echo "sdk-toolchain: $*" >&2
	exit 1
}

[ -d "$HOST/bin" ] || die "no build in $OUT (no $HOST)"
plastron_lock "$OUT" -s

gcc=$(cd "$HOST/bin" && ls ./*-buildroot-linux-*-gcc 2>/dev/null | head -1)
[ -n "$gcc" ] || die "no cross-compiler in $HOST/bin"
T=$(basename "$gcc" -gcc)
ALIAS=${T%%-*}-linux
GCCV=$("$HOST/bin/$T-gcc" -dumpfullversion)
READELF=$HOST/bin/$T-readelf
SYS=$T/sysroot
# The Buildroot this output was made by, for its relocation script
br=$(sed -n 's|^MAKEARGS := -C \([^ ]*\).*|\1|p' "$OUT/Makefile")
[ -f "$br/support/misc/relocate-sdk.sh" ] || die "no Buildroot for $OUT (looked in '$br')"
for f in build/packages-file-list-staging.txt build/packages-file-list-host.txt legal-info/manifest.csv \
	legal-info/host-manifest.csv; do
	[ -f "$OUT/$f" ] || die "$OUT has no $f: it is cut from a release build (make release-<device>), which has legal-info"
done
# The version is the build's own, never a name given to it
built=$(sed -n 's/^version //p' "$OUT/target/etc/zyperos/system" 2>/dev/null | sed -n 1p)
DEVICE=$(sed -n 's/^device //p' "$OUT/target/etc/zyperos/system" 2>/dev/null | sed -n 1p)
[ -n "$DEVICE" ] || die "$OUT/target/etc/zyperos/system names no device: is it a ZyperOS image's build?"
[ "$built" = "$VERSION" ] ||
	die "$OUT holds ZyperOS ${built:-of no version}, and $VERSION was asked for: build that release first, or say VERSION=$built"
case $(uname -s) in Linux) ;; *) die "this runs in the build container" ;; esac
NAME=zyperos-sdk-toolchain-$VERSION-linux-$(uname -m)

W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
LIST=$W/list
: > "$LIST"

# A path of host/, and where it leads when it is a link. (A shell's
# variables are one set: these functions' own have names of their own.)
keep() {
	k_at=$1
	while :; do
		[ -e "$HOST/$k_at" ] || [ -L "$HOST/$k_at" ] || die "$HOST/$k_at is not there"
		echo "$k_at" >> "$LIST"
		[ -L "$HOST/$k_at" ] || break
		k_to=$(readlink "$HOST/$k_at")
		case $k_to in /*) die "$HOST/$k_at is a link to $k_to, outside the toolchain" ;; esac
		k_at=$(cd "$HOST/$(dirname "$k_at")" && realpath -s --relative-to="$HOST" "$k_to")
		case $k_at in ../*) die "$HOST/$1 leads out of the toolchain" ;; esac
	done
}
# The same when it is there: a second name for a program (<cpu>-linux-gcc)
keep_if() { if [ -e "$HOST/$1" ] || [ -L "$HOST/$1" ]; then keep "$1"; fi; }
# Every file and link under a folder of host/, but the names given
keep_tree() {
	t_dir=$1
	shift
	[ -d "$HOST/$t_dir" ] || die "$HOST/$t_dir is not there"
	t_prune=
	for t_name; do
		t_prune="$t_prune -name $t_name -prune -o"
	done
	# shellcheck disable=SC2086 # find's own words, and no name of this folder's
	(set -f && cd "$HOST" && find "$t_dir" $t_prune \( -type f -o -type l \) -print) >> "$LIST"
}
needed() { "$READELF" -d "$1" 2>/dev/null | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'; }

# ---- the compiler and binutils ----
keep bin/toolchain-wrapper
[ -x "$HOST/bin/$T-gcc.br_real" ] || die "$HOST/bin/$T-gcc is not Buildroot's wrapper over $T-gcc.br_real"
for p in gcc "gcc-$GCCV" cc cpp; do
	keep "bin/$T-$p"
	keep "bin/$T-$p.br_real"
	keep_if "bin/$ALIAS-$p"
	keep_if "bin/$ALIAS-$p.br_real"
done
for p in gcc-ar gcc-nm gcc-ranlib addr2line ar as c++filt elfedit ld ld.bfd nm objcopy objdump ranlib readelf \
	size strings strip; do
	keep "bin/$T-$p"
	keep_if "bin/$ALIAS-$p"
done
for p in cc1 collect2 lto1 lto-wrapper liblto_plugin.so; do
	keep "libexec/gcc/$T/$GCCV/$p"
done
keep_tree "lib/gcc/$T/$GCCV" plugin install-tools 'libgcov*'
keep_tree lib/bfd-plugins
keep_tree "$T/bin"
keep_tree "$T/lib"
for f in "$HOST/$T"/lib64/libgcc_s* "$HOST/$T"/lib64/libatomic*; do
	[ -e "$f" ] || die "no libgcc_s or libatomic in $HOST/$T/lib64"
	echo "${f#"$HOST"/}" >> "$LIST"
done
# ---- the pack's tools ----
keep bin/mksquashfs
keep bin/unsquashfs

# ---- the libraries those programs load from host/lib ----
# What a NEEDED line names and host/lib has; what it lacks is the computer's
# own C library, which README.txt names
: > "$W/computer"
: > "$W/seen"
sort -u "$LIST" > "$W/programs"
while [ -s "$W/programs" ]; do
	: > "$W/next"
	while IFS= read -r p; do
		[ -f "$HOST/$p" ] && [ ! -L "$HOST/$p" ] || continue
		[ "$(head -c 4 "$HOST/$p" | od -An -c | tr -d ' ')" = '177ELF' ] || continue
		# Programs of this computer only: a handheld's program is no host's
		case $p in "$T"/lib64/* | lib/gcc/*) continue ;; esac
		for n in $(needed "$HOST/$p"); do
			grep -qxF "$n" "$W/seen" && continue
			echo "$n" >> "$W/seen"
			if [ -e "$HOST/lib/$n" ]; then
				keep "lib/$n"
				(cd "$HOST" && readlink -f "lib/$n") | sed "s|^$HOST/||" >> "$W/next"
			else
				echo "$n" >> "$W/computer"
			fi
		done
	done < "$W/programs"
	sort -u "$W/next" > "$W/programs"
done

# ---- the sysroot ----
[ -f "$HOST/$SYS/usr/include/SDL2/SDL.h" ] && [ -f "$HOST/$SYS/usr/include/SDL2/SDL_ttf.h" ] ||
	die "no SDL2 and SDL2_ttf in $HOST/$SYS/usr/include/SDL2"
[ -f "$HOST/$SYS/usr/include/curl/curl.h" ] || die "no libcurl in $HOST/$SYS/usr/include/curl"
for l in lib64 usr/lib64; do
	[ -L "$HOST/$SYS/$l" ] && echo "$SYS/$l" >> "$LIST"
done
# What each of these packages put under lib, usr/lib and usr/include, as
# Buildroot wrote it down; libstdc++ is gcc's, and no C program's
PACKAGES="glibc linux-headers gcc-final sdl2 sdl2_ttf libcurl"
: > "$W/gone"
awk -F, -v want=" $PACKAGES " 'index(want, " " $1 " ") { sub(/^\.\//, "", $2); print $2 }' \
	"$OUT/build/packages-file-list-staging.txt" | while IFS= read -r f; do
	case $f in
	lib/* | usr/lib/* | usr/include/*) ;;
	*) continue ;;
	esac
	case $f in */libstdc++* | */libsupc++*) continue ;; esac
	if [ -e "$HOST/$SYS/$f" ] || [ -L "$HOST/$SYS/$f" ]; then
		echo "$SYS/$f" >> "$LIST"
	else
		echo "$f" >> "$W/gone"
	fi
done
# And the libraries SDL2, SDL2_ttf and libcurl load, and theirs: the linker reads
# each one a library names (-rpath-link)
: > "$W/seen"
echo "libSDL2-2.0.so.0 libSDL2_ttf-2.0.so.0 libcurl.so.4" | tr ' ' '\n' > "$W/next"
while [ -s "$W/next" ]; do
	mv "$W/next" "$W/now"
	: > "$W/next"
	while IFS= read -r n; do
		grep -qxF "$n" "$W/seen" && continue
		echo "$n" >> "$W/seen"
		at=
		for d in usr/lib lib; do
			[ -e "$HOST/$SYS/$d/$n" ] && at=$SYS/$d/$n && break
		done
		[ -n "$at" ] || die "$n, which SDL2, SDL2_ttf or libcurl loads, is not in the sysroot"
		keep "$at"
		needed "$HOST/$at" >> "$W/next"
	done < "$W/now"
done
[ -e "$HOST/$SYS/usr/lib/crt1.o" ] && grep -qxF "$SYS/usr/lib/crt1.o" "$LIST" ||
	die "glibc's files are not in $OUT/build/packages-file-list-staging.txt"

sort -u "$LIST" > "$W/files"

# ---- whose each file is, for its license ----
# Every file with bytes of its own has a package of the build that owns it;
# a link has none to license. host/'s list names a file once for each
# package that wrote it (gcc's first pass, then its second): each is named.
while IFS= read -r f; do
	[ -L "$HOST/$f" ] || echo "$f"
done < "$W/files" > "$W/regular"
owners() {
	# $1 the files, as the list at $2 names them: the packages, and to
	# stderr each file no package owns
	awk -F, 'NR == FNR { want[$0] = 1; next }
		{ f = $2; sub(/^\.\//, "", f); if (f in want) { print $1; had[f] = 1 } }
		END { for (f in want) if (!(f in had)) print f > "/dev/stderr" }' "$1" "$2" | sort -u
}
grep -v "^$SYS/" "$W/regular" > "$W/hostfiles"
sed -n "s|^$SYS/||p" "$W/regular" > "$W/sysfiles"
owners "$W/hostfiles" "$OUT/build/packages-file-list-host.txt" > "$W/host-packages" 2> "$W/unowned"
owners "$W/sysfiles" "$OUT/build/packages-file-list-staging.txt" > "$W/sys-packages" 2>> "$W/unowned"
[ ! -s "$W/unowned" ] ||
	die "no package of the build owns $(sed -n 1p "$W/unowned") ($(wc -l < "$W/unowned") such files): its license is not known, so nothing is packed"

bytes=$( (cd "$HOST" && tr '\n' '\0' < "$W/files" | du -c --files0-from=- 2>/dev/null | tail -1 | cut -f1) )
echo "sdk-toolchain: $NAME from $OUT"
echo "sdk-toolchain: $(wc -l < "$W/files") files and links, $((bytes / 1024)) MB before xz (host/ whole: $(du -sm "$HOST" | cut -f1) MB)"
echo "sdk-toolchain: $T-gcc $GCCV, glibc $(awk -F'","' '$1 == "\"glibc" { print $2 }' "$LEGAL/manifest.csv"), SDL2 $(awk -F'","' '$1 == "\"sdl2" { print $2 }' "$LEGAL/manifest.csv"), SDL2_ttf $(awk -F'","' '$1 == "\"sdl2_ttf" { print $2 }' "$LEGAL/manifest.csv")"
echo "sdk-toolchain: its programs load from the computer: $(sort -u "$W/computer" | tr '\n' ' ')"
echo "sdk-toolchain: packages: $(tr '\n' ' ' < "$W/host-packages")$(tr '\n' ' ' < "$W/sys-packages")"
[ ! -s "$W/gone" ] ||
	echo "sdk-toolchain: $(wc -l < "$W/gone") files those packages listed are no longer in the sysroot (the first: $(sed -n 1p "$W/gone"))"

# ---- the copy ----
S=$W/$NAME
mkdir "$S"
[ "$MODE" = list ] || (cd "$HOST" && tar -cf - --no-recursion -T "$W/files") | tar -xf - -C "$S"

# ---- what was cut works ----
# Before anything is written: the copy, with nothing of host/ behind it,
# compiles and links what `zyper build --device` does, a library and a
# program against SDL2, SDL2_ttf and libcurl with every name resolved. A file the
# lists above missed stops it here, and not in somebody's build.
if [ "$MODE" != list ]; then
	P=$W/proof
	mkdir "$P"
	printf '#include <SDL.h>\n#include <SDL_ttf.h>\nint proof(void) { return SDL_Init(0) + TTF_Init(); }\n' > "$P/lib.c"
	printf '#include <SDL.h>\n#include <curl/curl.h>\n#include <stdio.h>\nint proof(void);\nint main(void) { printf("%%d %%s\\n", proof(), curl_version()); SDL_Quit(); return 0; }\n' > "$P/main.c"
	"$S/bin/$T-gcc" -shared -fPIC -O2 -Wall -Wextra -Werror "-I$S/$SYS/usr/include/SDL2" -D_REENTRANT \
		"-L$S/$SYS/usr/lib" "-Wl,-rpath-link,$S/$SYS/usr/lib" -Wl,-z,defs -o "$P/libproof.so" "$P/lib.c" \
		-lSDL2_ttf -lSDL2 -lpthread -lm > "$P/log" 2>&1 &&
		"$S/bin/$T-gcc" -O2 -Wall -Wextra -Werror "-I$S/$SYS/usr/include/SDL2" -D_REENTRANT -o "$P/proof" "$P/main.c" \
			"$P/libproof.so" "-L$S/$SYS/usr/lib" "-Wl,-rpath-link,$S/$SYS/usr/lib" -lcurl -lSDL2 -lm >> "$P/log" 2>&1 || {
		cat "$P/log" >&2
		die "the toolchain as cut does not build a program against SDL2, SDL2_ttf and libcurl: a file it needs was left out"
	}
	[ "$("$S/bin/$T-gcc" -print-sysroot)" = "$S/$SYS" ] || die "the copy's compiler does not look in the copy's sysroot"
	"$S/bin/$T-readelf" -h "$P/proof" | grep -q 'Machine:.*AArch64' || die "the copy's compiler made no aarch64 program"
	# (unsquashfs 4.6 ends -version with 1: what it says is what is read)
	"$S/bin/mksquashfs" -version 2>&1 | grep -q '^mksquashfs version' &&
		"$S/bin/unsquashfs" -version 2>&1 | grep -q '^unsquashfs version' ||
		die "the copy's mksquashfs or unsquashfs does not start"
	echo "sdk-toolchain: the copy built a library and a program against SDL2, SDL2_ttf and libcurl"
fi

# ---- the licenses ----
# Each package's texts as legal-info saved them, and one line a package
mkdir -p "$S/licenses/host" "$S/licenses/handheld"
{
	echo "What this archive holds, by package: its version, its license as Buildroot"
	echo "names it, and the folder here with its license texts. \"on this computer\" is"
	echo "a program or a library the toolchain runs; \"for the handheld\" is what an app"
	echo "is compiled against and linked to."
	echo
} > "$S/licenses/PACKAGES.txt"
license_of() {
	# $1 the package, $2 host or handheld, $3 its manifest, $4 its licenses folder
	line=$(awk -F'","' -v p="\"$1" '$1 == p { print $2 "\t" $3; exit }' "$3")
	[ -n "$line" ] || die "legal-info has no line for the package $1 ($3)"
	ver=${line%%	*}
	lic=${line#*	}
	[ -d "$4/$1-$ver" ] || die "legal-info has no license texts for $1 $ver ($4/$1-$ver)"
	cp -R "$4/$1-$ver" "$S/licenses/$2/$1-$ver"
	if [ "$2" = host ]; then where="on this computer"; else where="for the handheld"; fi
	printf '%s %s, %s: %s (licenses/%s/%s-%s)\n' "$1" "$ver" "$where" "$lic" "$2" "$1" "$ver" >> "$S/licenses/PACKAGES.txt"
}
while IFS= read -r p; do
	license_of "${p#host-}" host "$LEGAL/host-manifest.csv" "$LEGAL/host-licenses"
done < "$W/host-packages"
while IFS= read -r p; do
	license_of "$p" handheld "$LEGAL/manifest.csv" "$LEGAL/licenses"
done < "$W/sys-packages"
# The compiler's own runtime (libgcc, the crt files) is linked into every
# program it makes, under the GCC Runtime Library Exception: its text is
# with gcc-final's, for the handheld
[ -f "$S/licenses/handheld/gcc-final-$GCCV/COPYING.RUNTIME" ] ||
	die "legal-info has no COPYING.RUNTIME for gcc-final: the GCC Runtime Library Exception goes with libgcc"
# relocate-sdk.sh is Buildroot's
[ -f "$LEGAL/host-licenses/buildroot/COPYING" ] || die "legal-info has no license text for Buildroot"
mkdir "$S/licenses/host/buildroot"
cp "$LEGAL/host-licenses/buildroot/COPYING" "$S/licenses/host/buildroot/"
brv=$(basename "$br" | sed 's/^buildroot-//')
printf 'buildroot %s, on this computer: GPL-2.0+ (licenses/host/buildroot), for relocate-sdk.sh\n' "$brv" \
	>> "$S/licenses/PACKAGES.txt"
if [ "$MODE" = list ]; then
	cat "$S/licenses/PACKAGES.txt" "$W/files"
	exit 0
fi

# ---- Buildroot's relocation, as its prepare-sdk leaves it ----
cd "$S"
mkdir -p share/buildroot share/plastron
export LC_ALL=C
grep -lrF "$HOST" . | while read -r f; do
	case $f in ./share/buildroot/sdk-*) continue ;; esac
	if file -b --mime-type "$f" | grep -q '^text/'; then echo "$f"; fi
done | sort > share/buildroot/sdk-relocs
echo "$HOST" > share/buildroot/sdk-location
install -m 755 "$br/support/misc/relocate-sdk.sh" relocate-sdk.sh

{
	echo "name=$NAME"
	echo "zyperos=$VERSION"
	echo "target=$T"
	echo "gcc=$GCCV"
	echo "buildroot=$brv"
	echo "plastron=$(cat "$OUT/plastron-commit" 2>/dev/null || echo unknown)"
	echo "from=$OUT"
	echo "host=linux-$(uname -m)"
	echo "host-glibc=$(getconf GNU_LIBC_VERSION | cut -d' ' -f2)"
} > share/plastron/sdk-toolchain

cat > README.txt <<EOF
The ZyperOS $VERSION toolchain for apps

The C compiler and the libraries ZyperOS $VERSION itself was built with, cut
down to what an app for it is built with: $T-gcc $GCCV and
binutils, glibc, the kernel's headers, SDL2, SDL2_ttf and libcurl as the
handhelds' images have them, and mksquashfs and unsquashfs for a pack. An app built
with it is compiled against the very headers, and linked to the very
libraries, it will run with.

It runs on Linux on $(uname -m), with glibc $(getconf GNU_LIBC_VERSION | cut -d' ' -f2) or later (it was built on
Debian $(sed -n 's/^VERSION_ID="\(.*\)"/\1/p' /etc/os-release)). Of the computer it asks for: $(sort -u "$W/computer" | tr '\n' ' ' | sed 's/ $//').

To use it:

    tar -xJf $NAME.tar.xz
    $NAME/relocate-sdk.sh

relocate-sdk.sh is Buildroot's: run it once, where the folder is to stay. It
writes that place into the text files that name one (share/buildroot/sdk-relocs).
Then, for the SDK's own command (sdk/bin/zyper in ZyperOS's repository):

    export ZYPER_CC=\$PWD/$NAME/bin/$T-gcc
    export ZYPER_SYSROOT=\$PWD/$NAME/$T/sysroot
    export ZYPER_MKSQUASHFS=\$PWD/$NAME/bin/mksquashfs
    export ZYPER_UNSQUASHFS=\$PWD/$NAME/bin/unsquashfs
    zyper pack

bin/$T-gcc is Buildroot's wrapper: it gives the compiler
behind it (the .br_real beside it) the sysroot and the flags every program of
the image was built with. Use it, not the .br_real.

What is not here: a C++ compiler, the sanitizers' libraries, and every
library of the image an app does not link.

Licenses: licenses/PACKAGES.txt names each package, its license and its
texts. What the compiler links into your app of its own (libgcc, crtbegin
and crtend) is under the GPL, version 3, with the GCC Runtime Library
Exception (licenses/handheld/gcc-final-$GCCV/COPYING.RUNTIME): your app
keeps its own license. glibc is under the LGPL, version 2.1 or later, and
its few start files that go into every program (crt1.o, crti.o, crtn.o)
say in their source that they may be linked into any program. SDL2 and
SDL2_ttf are under the zlib license, and libcurl under the curl license. An
app links to glibc, SDL2, SDL2_ttf and libcurl and does not carry them.

The sources: every package here was built from source by Buildroot $brv, and
its source is in the same release, in ZyperOS-v$VERSION-$DEVICE-sources.tar
(legal-info/host-sources for what runs on this computer, legal-info/sources
for the handheld's, legal-info/buildroot-source for Buildroot itself):
https://github.com/tarikbc/ZyperOS/releases
EOF

# ---- the archive ----
cd "$W"
mkdir -p "$DEST"
tar --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner -cf "$NAME.tar" "$NAME"
xz -9 -T1 "$NAME.tar"
(sha256sum "$NAME.tar.xz" > "$NAME.tar.xz.sha256")
cp "$NAME.tar.xz" "$NAME.tar.xz.sha256" "$DEST/"
echo "sdk-toolchain: $DEST/$NAME.tar.xz, $(wc -c < "$NAME.tar.xz") bytes"
echo "sdk-toolchain: sha256 $(cut -d' ' -f1 "$NAME.tar.xz.sha256")"
