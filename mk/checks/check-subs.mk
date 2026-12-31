CHECKS += check-subs
#| A video's subtitles as words (src/subs.h): .srt files in UTF-8, UTF-16 and Windows-1252, their tags
#| and drawings dropped, a long one and one cut short, what is said at a second, the packets of each text format inside a video, and which files
#| beside a video are its own and in what language
.PHONY: check-subs
check-subs: build-native/subs-check
	@./build-native/subs-check

build-native/subs-check: tools/subs-check.c src/subs.c src/subs.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	      -o $@ tools/subs-check.c src/subs.c -lm
