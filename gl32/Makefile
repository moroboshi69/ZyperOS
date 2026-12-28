# gl32: the 32-bit library and the 64-bit server, each with its own compiler.
#
#   make client CC=<32-bit compiler> OUT=dir     dir/libgl32.so (libEGL.so.1 and libGLESv2.so.2 are links to it)
#   make server CC=<64-bit compiler> OUT=dir SDL_CFLAGS=... SDL_LIBS=... GLES_LIBS=...     dir/gl32-server
#   make check                                   both sides against each other, on this machine (Linux)
#
# plastron's package/gl32 calls the first two; nothing here knows a handheld.
OUT ?= build
PYTHON ?= python3
WARN := -Wall -Wextra -Werror
GEN := $(OUT)/gl32_api.h $(OUT)/gen_client.inc $(OUT)/gen_server.inc
SDL_CFLAGS ?= $(shell sdl2-config --cflags 2> /dev/null)
SDL_LIBS ?= $(shell sdl2-config --libs 2> /dev/null)
GLES_LIBS ?= -lGLESv2

.PHONY: client server check
client: $(OUT)/libgl32.so
server: $(OUT)/gl32-server

$(GEN) &: gen.py gles2.list
	mkdir -p $(OUT)
	$(PYTHON) gen.py gles2.list $(OUT)

# Only the GL and EGL names leave the library (GL32_API in client.c): a port
# carries libraries of its own, and no other name of ours may meet theirs
$(OUT)/libgl32.so: client.c client.h client_hand.inc client_own.inc egl.inc proto.h futex.h $(GEN)
	$(CC) -O2 $(CFLAGS) $(WARN) -std=gnu11 -fPIC -fvisibility=hidden -shared -Wl,-soname,libgl32.so \
	      -I$(OUT) -I. -o $@ client.c -ldl

$(OUT)/gl32-server: serve.c serve.h serve_hand.inc server_sdl.c proto.h futex.h $(GEN)
	$(CC) -O2 $(CFLAGS) $(WARN) -std=gnu11 -I$(OUT) -I. $(SDL_CFLAGS) -o $@ serve.c server_sdl.c $(SDL_LIBS) $(GLES_LIBS)

check:
	sh check.sh
