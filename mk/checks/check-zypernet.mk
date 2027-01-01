CHECKS += check-zypernet
#| ZyperNet protocol experiment. Two players use delayed inputs or rollback.
#| The tests check session setup, ROM transfer consent, checksums, controller ports,
#| late inputs, lost connections, state differences and video pacing for each guest.

ZN_SRC = src/zypernet/zypernet.c src/cableid.c
ZN_HEADERS = src/zypernet/zypernet.h src/zypernet/stream.h src/cableid.h
ZN_FLAGS = -std=gnu11 -Wall -Wextra -Werror -O2 -Isrc -Isrc/zypernet
ZN_LAB = tools/zypernet
ZN_OUT ?= build-native
ZN_DL = $(if $(filter Linux,$(shell uname -s)),-ldl,)

check-zypernet: $(ZN_OUT)/zypernet-check
	@$<

$(ZN_OUT)/zypernet-check: $(ZN_LAB)/test.c $(ZN_SRC) $(ZN_HEADERS) src/p2.c src/p2.h FORCE
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -o $@ $< $(ZN_SRC) src/p2.c

# Developer binaries only. No launcher, image or default Diatom build links these.
.PHONY: zypernet-lab zypernet-core-test
zypernet-lab: $(ZN_OUT)/zypernet-lab

$(ZN_OUT)/zypernet-lab: $(ZN_LAB)/lab.c $(ZN_LAB)/peer.c $(ZN_LAB)/peer.h $(ZN_LAB)/play.c \
                         $(ZN_LAB)/play.h $(ZN_SRC) $(ZN_HEADERS) diatom/src/zip.c FORCE
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -DZN_SDL -Idiatom/include -Idiatom/src -o $@ \
	      $< $(ZN_LAB)/peer.c $(ZN_LAB)/play.c $(ZN_SRC) diatom/src/zip.c \
	      $$(pkg-config --cflags --libs openssl liblzma sdl2) -lz -lm $(ZN_DL)

zypernet-core-test:
	@python3 $(ZN_LAB)/cores.py
