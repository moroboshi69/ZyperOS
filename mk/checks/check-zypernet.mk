CHECKS += check-zypernet
#@ skips: mac linux
#| ZyperNet multiplayer on NES, SNES, Nintendo 64, GB, GBC, GBA and Nintendo DS. Two launchers and their brokers pair over loopback.
#| Nearby selection and private relay tests cover room membership. DS checks cover cartridge streaming and radio packets.
#| Tests cover matching and missing games, confirmation on both devices, cancellation and private session cleanup.
#| A simulated resident checks the phone, USB controller and Take Turns paths.
#| The tests check session setup, ROM transfer consent, checksums, controller ports,
#| late inputs, lost connections, state differences and video pacing for each guest.
#| The launcher's one request for the DS guest's page meets a site that is there, is down, sends on to
#| another one, is silent or has a certificate that nobody signed.
#| With usrsctp, the DS guest's data channel meets phones that leave halfway, come back and send what
#| they heard on the air.

ZN_SRC = src/zypernet/zypernet.c src/cableid.c
ZN_HEADERS = src/zypernet/zypernet.h src/zypernet/stream.h src/zypernet/capture.h src/cableid.h
ZN_FLAGS = -std=gnu11 -Wall -Wextra -Werror -O2 -Isrc -Isrc/zypernet
ZN_LAB = tools/zypernet
ZN_OUT ?= build-native
ZN_DL = $(if $(filter Linux,$(shell uname -s)),-ldl,)

ZN_TLS := $(shell pkg-config --exists openssl liblzma 2>/dev/null && echo yes)
ZN_SCTP := $(shell pkg-config --exists openssl usrsctp 2>/dev/null && echo yes)
ZN_SDL := $(shell pkg-config --exists sdl2 SDL2_image SDL2_ttf 2>/dev/null && echo yes)
check-zypernet: $(ZN_OUT)/zypernet-check $(if $(ZN_TLS),$(ZN_OUT)/zypernet $(ZN_OUT)/zypernet-brief $(ZN_OUT)/zn-launcher-check $(ZN_OUT)/zn-page-check $(ZN_OUT)/zn-radio-check $(ZN_OUT)/zn-cartridge-check) \
                $(if $(ZN_SCTP),$(ZN_OUT)/zn-direct-check) $(if $(ZN_SDL),$(ZN_OUT)/zn-local-check)
	@$<
	@if command -v node >/dev/null; then node $(ZN_LAB)/ds/view-check.js; else echo "skipped: DS screen layouts, Node required"; fi
ifeq ($(ZN_TLS),yes)
	@$(ZN_OUT)/zn-radio-check
	@python3 -B $(ZN_LAB)/relay-check.py
	@python3 -B $(ZN_LAB)/cartridge-check.py $(ZN_OUT)/zn-cartridge-check
	@python3 $(ZN_LAB)/broker-check.py $(ZN_OUT)/zypernet
	@python3 -B $(ZN_LAB)/phone-check.py $(ZN_OUT)/zypernet --brief $(ZN_OUT)/zypernet-brief
	@python3 -B $(ZN_LAB)/rooms-check.py $(ZN_OUT)/zn-launcher-check $(abspath $(ZN_OUT)/zypernet)
	@python3 -B $(ZN_LAB)/page-check.py $(ZN_OUT)/zn-page-check
else
	@echo "skipped: ZyperNet broker tests, OpenSSL and liblzma required"
endif
ifeq ($(ZN_SCTP),yes)
	@$(ZN_OUT)/zn-direct-check
else
	@echo "skipped: DS data channel, OpenSSL and usrsctp required"
endif
ifeq ($(ZN_SDL),yes)
	@$(ZN_OUT)/zn-local-check
else
	@echo "skipped: local multiplayer controls, SDL2 headers required"
endif

$(ZN_OUT)/zn-cartridge-check: $(ZN_LAB)/cartridge-check.c src/zypernet/cartridge.c src/zypernet/cartridge.h
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -o $@ $(filter %.c,$^) $$(pkg-config --cflags --libs libcrypto) -lz

$(ZN_OUT)/zn-radio-check: $(ZN_LAB)/radio-check.c src/zypernet/peer.c src/zypernet/radio.c src/zypernet/radio.h src/zypernet/peer.h
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -DZN_RADIO_PULSE_MS=200 -o $@ $(filter %.c,$^) $$(pkg-config --cflags --libs openssl)

$(ZN_OUT)/zn-direct-check: $(ZN_LAB)/direct-check.c src/zystream/channel.c src/zystream/stun.c src/sha1.c src/zypernet/direct.c \
                           src/zypernet/direct.h src/zystream/channel.h src/zystream/stun.h src/sha1.h
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE -DZS_SCTP -o $@ $(filter-out src/zypernet/direct.c,$(filter %.c,$^)) \
	      $$(pkg-config --cflags --libs openssl usrsctp) -lpthread

$(ZN_OUT)/zn-launcher-check: $(ZN_LAB)/launcher-check.c src/multiplayer.c src/multiplayer.h src/design.h src/zypernet/profiles.h src/spawn.c src/spawn.h FORCE
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE -o $@ $(filter %.c,$^)

# The launcher's request for the guest's page, with the check as the site
$(ZN_OUT)/zn-page-check: $(ZN_LAB)/page-check.c src/multiplayer_page.c src/multiplayer_page.h src/multiplayer.h src/net.c src/net.h src/monoclock.h
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE -DZYPEROS_VERSION='"0.0.0"' -include stdlib.h -DMP_PAGE='getenv("ZN_TEST_PAGE")' -DMP_PAGE_WAIT_S=1 \
	      -o $@ $(filter %.c,$^)

$(ZN_OUT)/zn-local-check: $(ZN_LAB)/local-check.c src/multiplayer_local.c src/multiplayer.c src/multiplayer.h \
                          src/multiplayer_local.h src/zypernet/profiles.h src/rmtree.c src/spawn.c FORCE
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE -Wno-unused-parameter -o $@ $(filter %.c,$^) \
	      $$(pkg-config --cflags sdl2 SDL2_image SDL2_ttf)

$(ZN_OUT)/zypernet-check: $(ZN_LAB)/test.c $(ZN_SRC) $(ZN_HEADERS) src/p2.c src/p2.h FORCE
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -o $@ $< $(ZN_SRC) src/p2.c

ZN_BROKER = src/zypernet/broker.c src/zypernet/phone.c src/p2d/ws.c src/sha1.c src/httpd.c src/cardwork.c \
            src/zypernet/room.c src/zypernet/peer.c src/zypernet/radio.c src/zypernet/cartridge.c $(ZN_SRC) diatom/src/zip.c \
            src/zypernet/direct.c src/zystream/channel.c src/zystream/stun.c
# The page of check-site-guest joins this broker too (check-prep builds it
# before both)
check-site-guest: $(if $(ZN_TLS),$(ZN_OUT)/zypernet)

# The broker with two seconds for a guest to come
$(ZN_OUT)/zypernet-brief: ZN_FLAGS += -DZN_PHONE_SETUP_MS=2000
$(ZN_OUT)/zypernet $(ZN_OUT)/zypernet-brief: $(ZN_BROKER) $(ZN_HEADERS) $(wildcard src/zypernet/*.h) src/zystream/channel.h src/zystream/stun.h src/p2d/ws.h src/sha1.h src/httpd.h src/captive.h src/cardwork.h
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE -Idiatom/include -Idiatom/src -o $@ $(ZN_BROKER) \
	      $$(pkg-config --cflags --libs openssl liblzma) $(ZS_DATA) -lz -lm -lpthread

# No panel or window. Test the share shader against exact pixel values.
ifeq ($(shell uname -s),Linux)
ifeq ($(shell pkg-config --exists egl glesv2 gbm 2>/dev/null && test -f /usr/include/linux/udmabuf.h && echo yes),yes)
check-zypernet: check-zycap-gpu
.PHONY: check-zycap-gpu
check-zycap-gpu: $(ZN_OUT)/zycap-gpu-check
	@LIBGL_ALWAYS_SOFTWARE=1 $<
$(ZN_OUT)/zycap-gpu-check: tools/zycap-gpu-check.c src/zycap/gpu.c src/zycap/gpu.h src/zycap/source.h src/zycap/panel.h src/zypernet/capture.h
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE -o $@ $< $$(pkg-config --cflags --libs egl glesv2 gbm)
endif
endif

# Developer binaries only. No launcher, image or default Diatom build links these.
.PHONY: zypernet-lab zypernet-core-test
zypernet-lab: $(ZN_OUT)/zypernet-lab

$(ZN_OUT)/zypernet-lab: $(ZN_LAB)/lab.c src/zypernet/radio.c src/zypernet/peer.c src/zypernet/peer.h $(ZN_LAB)/play.c \
                         $(ZN_LAB)/play.h $(ZN_SRC) $(ZN_HEADERS) diatom/src/zip.c FORCE
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -DZN_SDL -Idiatom/include -Idiatom/src -o $@ \
	      $< src/zypernet/peer.c src/zypernet/radio.c $(ZN_LAB)/play.c $(ZN_SRC) diatom/src/zip.c \
	      $$(pkg-config --cflags --libs openssl liblzma sdl2) -lz -lm $(ZN_DL)

zypernet-core-test:
	@python3 $(ZN_LAB)/cores.py
