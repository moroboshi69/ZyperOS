CHECKS += check-zycap-fbdev
#| zycap's picture on a panel that is a framebuffer of its own (the Brick, Brick Pro, Smart Pro:
#| `src/zycap/fb/fbread.h` on a framebuffer made here), under the address sanitizer: the page yoffset
#| names after a flip, padded rows and a picture further right, the other colour order as XRGB8888, a
#| half picture as `cpuread.c`'s rounded mean, a framebuffer on its side upright by a rule of the
#| check's own, even sizes, nothing for a page it does not read, and NV12 by Share Screen's to_i420
#| numbers (U and V by turns); and `src/zycap/fb/fbdev.c` read
#| for what it may do: fb0 opened and mapped to read alone, the two GET ioctls, the display engine asked
#| what its layer has and never told, its own copy given

check-zycap-fbdev: build-native/zycap-fbdev-check
	@./build-native/zycap-fbdev-check src/zycap/fb/fbdev.c

build-native/zycap-fbdev-check: tools/zycap-fbdev-check.c src/zycap/fb/fbread.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -fsanitize=address,undefined \
	      -o $@ tools/zycap-fbdev-check.c
