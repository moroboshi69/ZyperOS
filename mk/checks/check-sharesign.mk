CHECKS += check-sharesign
#| whether somebody watches the screen live (src/sharesign.h, tools/sharesign-check.c): what the two
#| senders' files say, whole, cut and full of garbage, a number believed only where the program that
#| has it is the sender, one look a second while somebody watches and four while nobody does, a
#| TV's file not opened where the image has no `zycast`; a display that refuses the sign for five seconds
#| ending the share, and a sign that is only missing never; and the pill that says it, its mark, its count and its
#| right end, with a recording's pill to the byte what it was
.PHONY: check-sharesign
check-sharesign: build-native/sharesign-check
	@./build-native/sharesign-check

# A product and a sum are never one step here: the old drawing and the new one
# are compared to the byte, whatever the compiler does with each
build-native/sharesign-check: tools/sharesign-check.c src/sharesign.h src/recpill.c src/recpill.h src/hudglyphs.h src/design.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -ffp-contract=off -fsanitize=address,undefined \
	      -o $@ tools/sharesign-check.c -lm
