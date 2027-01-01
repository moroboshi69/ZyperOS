CHECKS += check-portgfx
#| a port's Graphics row (`src/portgfx.h`), over made-up ports in /tmp: an FNA game is a port with a
#| libFNA3D.so.0 in its folder or one folder down, by its port.json or the folder its script names,
#| never PortMaster; a port on its handheld's own list (Celeste on the Pixel 2) starts with Vulkan and
#| every other with OpenGL, the player's pick over both; a system has the choice only with ZyperOS's FNA3D in it; the key of a port whose
#| start with Vulkan drew nothing, read from its file, and no other line taken for one; ZyperOS's
#| library stands in for a port's own only when it has every FNA3D function the port's has (small
#| ELF files made for the check: the same, fewer, one more, none, no ELF)

check-portgfx: build-native/portgfx-check
	@./build-native/portgfx-check

build-native/portgfx-check: tools/portgfx-check.c src/portgfx.c src/portgfx.h src/portinfo.c src/portinfo.h src/card2io.c src/card2io.h src/pathat.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/portgfx-check.c src/portgfx.c src/portinfo.c $(CARD2IO_SRC) -lpthread
