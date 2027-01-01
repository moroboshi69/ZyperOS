CHECKS += check-speakerquiet
#| the handheld's speaker silent while a TV plays its sound (`src/speakerquiet.h`): every combination of
#| level, mute, quiet, headphones, DAC and Bluetooth headset, only the speaker ever cut for a TV, and
#| headphones with it only where the jack cannot be read, and nothing where it should be and is not known; what
#| counts as a TV that plays (zycast's state, sound going out, its program alive and still a zycast,
#| its beat going up), one that takes no sound, was killed, hangs for five seconds, ended or is not
#| there letting the speaker play; looked at once a second; and the Brick's
#| "Headphone Switch" never written but on, in the launcher, Diatom and portkeys: with it and the
#| speaker's both off its codec takes no samples

check-speakerquiet: build-native/speakerquiet-check
	@./build-native/speakerquiet-check
	@grep -q 'ctl_set(HPSW_CTL, 1);' src/device/brick.c || \
		{ echo "  FAIL src/device/brick.c does not turn the headphone stage on at its start"; exit 1; }
	@if grep -nE 'ctl_(set|io|write)\([^;]*(HPSW_CTL|"Headphone Switch")' \
			src/device/brick.c diatom/port/brick.c tools/pkdev_brick.c | grep -v 'ctl_set(HPSW_CTL, 1);'; then \
		echo "  FAIL the headphone stage is written: off with the speaker cut, the Brick's codec stops"; exit 1; \
	fi

build-native/speakerquiet-check: tools/speakerquiet-check.c src/speakerquiet.h src/sharetv.h src/screenshare.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/speakerquiet-check.c
