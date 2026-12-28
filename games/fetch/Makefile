# SPDX-License-Identifier: GPL-3.0-only
# Fetch, for the Super Nintendo: build/Fetch.sfc.
#
#   make            the ROM (fetches PVSnesLib the first time: tools.sh)
#   make clean
PVSNESLIB_HOME ?= $(shell sh tools.sh)
FETCH_PYTHON ?= python3
T := $(PVSNESLIB_HOME)
B := $(T)/devkitsnes/bin
CFLAGS := -I$(T)/pvsneslib/include -I$(T)/devkitsnes/include -I.
LIB := $(T)/pvsneslib/lib/LoROM_FastROM
OBJ := build/main.obj build/engine.obj build/sound.obj build/art_data.obj
# The music is "Bop It Like You Mean It" by Sean B. Moore, CC BY 4.0 (README.md):
# his loop as a stereo WAV, which is not in the repository. Without it the ROM
# is made with the effects alone.
FETCH_MUSIC ?=
export FETCH_MUSIC
MUSIC_SUM := a58a7b265e4c7ad6c84a52a1ab88e6a15d06c7c572b30c322ae97baaf4a29912

.DELETE_ON_ERROR:
all: build/Fetch.sfc

art_data.asm art.h: art.py gen/music.from
	PYTHONDONTWRITEBYTECODE=1 $(FETCH_PYTHON) art.py gen

build/brr: tools/brr.c
	@mkdir -p build
	$(CC) -O2 -Wall -o $@ $< -lm
gen/sounds.h: sound.py build/brr
	PYTHONDONTWRITEBYTECODE=1 $(FETCH_PYTHON) sound.py gen build/brr
gen/effects.brr gen/sounds.inc gen/dir.inc: gen/sounds.h ;
# Made again when it is another file, or none
gen/music.from: FORCE
	@mkdir -p gen
	@echo "$(FETCH_MUSIC)" | cmp -s - $@ || echo "$(FETCH_MUSIC)" > $@
gen/music.bin: build/brr gen/music.from
	@[ -z "$(FETCH_MUSIC)" ] || [ "$$( (sha256sum "$(FETCH_MUSIC)" 2>/dev/null || shasum -a 256 "$(FETCH_MUSIC)") | cut -d' ' -f1)" = $(MUSIC_SUM) ] || { echo "FETCH_MUSIC is another file than the one chosen" >&2; exit 1; }
	$(if $(FETCH_MUSIC),build/brr music "$(FETCH_MUSIC)",build/brr silence) $@ gen/music.inc
gen/music.inc: gen/music.bin ;
gen/spc.bin: src/spc.asm gen/sounds.inc gen/dir.inc
	$(B)/wla-spc700 -s -x -o build/spc.obj $<
	printf '[objects]\nbuild/spc.obj\n' > build/spc.link
	$(B)/wlalink -b build/spc.link $@

build/hdr.asm: hdr.asm
	@mkdir -p build
	cp hdr.asm $@

build/main.ps: src/main.c src/engine.h art.h gen/sounds.h build/hdr.asm
	$(B)/816-tcc $(CFLAGS) -Wall -c src/main.c -F -o $@
build/main.asm: build/main.ps
	$(T)/devkitsnes/tools/816-opt -q -i $< -o build/main.asp
	$(T)/devkitsnes/tools/constify src/main.c build/main.asp $@
	@# 816-opt can lose the load between two reads of a table: the second index is then the first one doubled
	@! awk 'was == "tax" && $$0 == "asl a" { bad = 1 } { was = $$0 } END { exit !bad }' $@ || { echo "816-opt read a table at a doubled index: one read a line in src/main.c" >&2; rm -f $@; exit 1; }
build/main.obj: build/main.asm
	$(B)/wla-65816 -d -s -x -I build -o $@ $<
build/engine.obj: src/engine.asm build/hdr.asm
	$(B)/wla-65816 -d -s -x -I build -o $@ $<
build/sound.obj: src/sound.asm build/hdr.asm gen/spc.bin gen/effects.brr gen/music.bin gen/music.inc
	$(B)/wla-65816 -d -s -x -I build -o $@ $<
build/art_data.obj: art_data.asm build/hdr.asm
	$(B)/wla-65816 -d -s -x -I build -o $@ $<
build/Fetch.sfc: $(OBJ)
	printf '[objects]\n' > build/link
	printf '%s\n' $(OBJ) $(LIB)/*.obj >> build/link
	$(B)/wlalink -d -s -A -c -L $(LIB) build/link $@

# The ROM in a libretro core, without a window: test/play.c
build/play: test/play.c
	@mkdir -p build
	$(CC) -O2 -Wall -o $@ $< $(if $(filter Linux,$(shell uname)),-ldl)

clean:
	rm -rf build gen art_data.asm art.h
.PHONY: all clean FORCE
