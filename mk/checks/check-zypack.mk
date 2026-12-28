CHECKS += check-zypack
#| an app pack's `zyper.manifest` as its reader takes it (`src/zypack.h`, with no allocation and no
#| read past the bytes it is given): the contract's own example and two more read with every field
#| compared (CRLF line ends, keys in any order, UTF-8 words, a key of a later level read past and
#| counted); every limit at its edge, a line of 255 bytes and a file of 8192, and each a step over;
#| what it refuses, each with its line and its reason (a key left out or there twice, an id with a
#| capital, an exec with "..", a card folder that is the card's own, a first line of another
#| format, a NUL, a tab, what is not UTF-8, a character that turns the text around); an id, a card
#| folder and a path on their own, what an app asks for, and what an update asks for that the
#| version on the card does not; the reason whole in its room or cut at a whole character; and
#| 6000 changed copies of a good manifest, the same every run, each read within every rule or
#| refused, under AddressSanitizer and UBSan where the compiler has them; and the same program on
#| a file, for a maker: `OK`, or the reason, a key it does not know among them
#| (`tools/zypack-check.c`)

check-zypack: build-native/zypack-check
	@./build-native/zypack-check

build-native/zypack-check: tools/zypack-check.c src/zypack.c src/zypack.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g $(MEDIA_SAN) -Isrc \
	      -o $@ tools/zypack-check.c src/zypack.c
