CHECKS += check-outmode
#| the mode a display is driven at (src/outmode.h), as the launcher and Diatom both ask for it: a
#| panel's one mode, a TV's preferred one up to 1920x1080 at 60 Hz, the biggest inside that for a
#| 4K or a 120 Hz set, never an interlaced one; and the RG35XX SP's HDMI port
#| (src/device/rg35xxsp_hdmi.c): the kernel's DRM hotplug told from every other uevent, and the
#| port's connector and the panel's found and read in a stub /sys/class/drm; the full-raster still read in SDL software mode (skipped without SDL2); the SP still is published only after capture and restoration, and atomic writer failures leave no new still
check-outmode: build-native/outmode-check build-native/rg35xxsp-still-write-check
	@./build-native/outmode-check
	@python3 tools/hdmi-route-check.py
	@./build-native/rg35xxsp-still-write-check
	@if pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory build-native/rg35xxsp-still-check && \
		SDL_VIDEODRIVER=dummy ./build-native/rg35xxsp-still-check; \
	else echo 'rg35xxsp-still: skipped, no SDL2'; fi

build-native/outmode-check: tools/outmode-check.c src/outmode.h src/device/rg35xxsp_hdmi.c \
                            src/device/rg35xxsp_hdmi.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g \
	      -DRG35XXSP_DRM_SYSFS='"build-native/outmode-sys"' -DRG35XXSP_PROBED=outmode_check_probed -Isrc \
	      -o $@ tools/outmode-check.c src/device/rg35xxsp_hdmi.c

build-native/rg35xxsp-still-check: tools/rg35xxsp-still-check.c src/device/rg35xxsp_still.h \
                                  src/device/rg35xxsp_hdmi.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -O1 -g -Isrc $$(pkg-config --cflags sdl2) \
	      -o $@ tools/rg35xxsp-still-check.c $$(pkg-config --libs sdl2)

build-native/rg35xxsp-still-write-check: tools/rg35xxsp-still-write-check.c \
                                        src/device/rg35xxsp_still_write.h src/atomic.c src/atomic.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -O1 -g -Isrc \
	      $(if $(filter Linux,$(shell uname -s)),-DSTILL_WRAP_IO -Xlinker --wrap=fwrite -Xlinker --wrap=fflush -Xlinker --wrap=fclose -Xlinker --wrap=rename) \
	      -o $@ tools/rg35xxsp-still-write-check.c src/atomic.c
