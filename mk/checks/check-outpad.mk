CHECKS += check-outpad
#@ handhelds
#| a pad or a keyboard plugged in, as the launcher's buttons (`src/outpad.h`): A by its letter on
#| an Xbox pad and on Nintendo's, the left stick, the hat and the triggers, one button on two pads,
#| an unplug, a queue that ran over, a keyboard's text for the on-screen keyboard; POWER from outside is nothing, and a guide button is MENU but
#| not the handheld's own MENU key

check-outpad: build-native/outpad-check
	@./build-native/outpad-check

build-native/outpad-check: tools/outpad-check.c src/outpad.c src/outpad.h src/inengine.c src/inengine.h \
                           src/inbutton.h src/stickpad.c src/stickpad.h src/kbtype.h src/device/evcode.h \
                           $(wildcard src/device/*_input.h) $(I18N_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -D_GNU_SOURCE -O1 -g -Isrc \
	      -DZYPEROS_PROFILE=device_profile_desktop -DZYPEROS_PROFILES_ALL \
	      -o $@ tools/outpad-check.c src/outpad.c src/inengine.c src/stickpad.c src/profile.c src/canvas.c \
	      src/thermal.c src/menubutton.c src/ds/button.c src/config.c src/db.c src/atomic.c src/powerhold.c \
	      $(I18N_SRC) $(DEVICE_PROFILES) $(DEVICE_BUILDS) -lsqlite3 -lm
