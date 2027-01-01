CHECKS += check-recplane
#| the pill of a recording of the whole screen on the display's cursor window (src/recplane.h,
#| tools/recplane-check.c), against a display made there: each point where the frame has it on a panel
#| held on its side and on one that is not, its colors as the window takes them, never painted into
#| the picture that shows, a share's mark behind its last row and none on a recording's, taken down, and what each
#| refusal comes to; and on a display with no such window, on the last free overlay plane of the panel's CRTC,
#| in framebuffers of just its size with the mark in the same place, and on none that the display does not
#| say is over all that shows
.PHONY: check-recplane
check-recplane: build-native/recplane-check
	@./build-native/recplane-check
	@./build-native/recplane-check plane

build-native/recplane-check: tools/recplane-check.c src/recplane.c src/recplane.h src/design.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -fsanitize=address,undefined \
	      -o $@ tools/recplane-check.c src/recplane.c
