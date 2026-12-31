CHECKS += check-mp4home
#@ slots: 1
#| MP4 home on the Pixel 2 and Brick in the headless launcher. Check the episode position, Back focus,
#| the shuffled clip queue, the two Videos shortcuts, folder changes by path, and the original MP4 menu.
#| Check the PICO-8 follower with a locked or missing library. Check saved film positions after a folder
#| change and each failure to allocate the video state cache.
check-mp4home: build-native/mp4home-check build-native/vidstate-memory-check native
	@./build-native/mp4home-check
	@./build-native/vidstate-memory-check
	@python3 tools/mp4home-walk.py

build-native/vidstate-memory-check: tools/vidstate-memory-check.c src/vidstate.c src/vidwatch.c src/mp4lib.c src/vidname.c src/atomic.c $(I18N_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g $$(pkg-config --cflags sdl2 SDL2_ttf SDL2_image) \
	      -o $@ tools/vidstate-memory-check.c src/vidwatch.c src/mp4lib.c src/vidname.c src/atomic.c $(I18N_SRC) -lm
