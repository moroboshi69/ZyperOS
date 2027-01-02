CHECKS += check-zypernet-web
#@ skips: mac linux
#| ZyperNet's browser server, one for every system, over real sockets on loopback: the page, `/` and a phone's internet
#| check sent to it, its own address alone, `/i18n.js` in the handheld's language or English, the handheld's colors;
#| anything but a WebSocket request from the page's own address refused; the key and the four-digit PIN asked first
#| where there is a door, and nothing to or from a browser before one of them; the fifth wrong PIN in all closing it for
#| everybody, the right one too, while the key still plays; the same two and the count going on in the game's next
#| session, a closed PIN new; neither in the log; a browser silent at the door closed after 5 s; every newcomer told that
#| the game is full, in a burst too. `tools/zypernet/door-check.c` holds the door and the network that it answers with no
#| socket. Then a Nintendo DS in the browser: the cartridge only after the host's YES and its checksum, one that leaves
#| before that and the next in its place, the page shut from there on, and the radio both ways. With usrsctp, the
#| data channel of a page from a secure address meets phones that leave halfway, come back and send what they heard on
#| the air (`tools/zypernet/direct-check.c`).

check-zypernet-web: $(if $(ZN_TLS),$(ZN_OUT)/zypernet $(ZN_OUT)/zn-feed $(ZN_OUT)/zn-door-check) $(if $(ZN_SCTP),$(ZN_OUT)/zn-direct-check)
ifeq ($(ZN_TLS),yes)
	@$(ZN_OUT)/zn-door-check
	@python3 -B $(ZN_LAB)/web-check.py
	@python3 -B $(ZN_LAB)/ds-check.py $(ZN_OUT)/zypernet
else
	@echo "skipped: ZyperNet's browser server, OpenSSL and liblzma required"
endif
ifeq ($(ZN_SCTP),yes)
	@$(ZN_OUT)/zn-direct-check
else
	@echo "skipped: the data channel of a guest's page, OpenSSL and usrsctp required"
endif

ZN_WEB = src/zypernet/web.c src/zypernet/door.c src/zypernet/direct.c src/zypernet/ws.c src/httpd.c src/captive.c src/cardwork.c src/sha1.c
$(ZN_OUT)/zn-door-check: $(ZN_LAB)/door-check.c $(ZN_WEB) $(ZN_BROKER_HEADERS)
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE -o $@ $< $(filter-out src/zypernet/web.c,$(ZN_WEB)) \
	      $$(pkg-config --cflags --libs libcrypto) -lz

# It includes direct.c
$(ZN_OUT)/zn-direct-check: $(ZN_LAB)/direct-check.c src/zystream/channel.c src/zystream/stun.c src/sha1.c src/zypernet/direct.c \
                           src/zypernet/direct.h src/zystream/channel.h src/zystream/stun.h src/sha1.h
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE -DZS_SCTP -o $@ $(filter-out src/zypernet/direct.c,$(filter %.c,$^)) \
	      $$(pkg-config --cflags --libs openssl usrsctp) -lpthread
