CHECKS += check-appcat
#| the app store's signed list as the handheld reads it (`src/appcat.h`, with no allocation: the
#| caller's one block holds a list, and no read goes past the bytes given): the contract's own
#| example made whole and signed with a key made in the check's folder, verified, every field
#| compared; the signature (`src/signed/listsign.c`, which System Update's lists share): a bit turned in
#| each byte in turn, a key the image lacks, another key's signature, a key file that holds another
#| key, the same signature spelled another way, text after the sign line, and System Update's
#| folder of keys refused by its name; what it refuses, each signed and each with its reason (a
#| later format or a higher API level as "needs a newer ZyperOS", a lower level's list, an id
#| twice, an `end` count one off, an http:// address, a hash that is not 64 hex digits, a record
#| with no `end-app`, a `stop` line inside a record, an app that left and is offered, a runtime the
#| list lacks) and what it reads past (a later level's key in a record, a later level's line);
#| every limit at its edge (2048 apps, 2 MiB, a line of 1023 bytes) and a step over; an app by its
#| id, an update, what fits a handheld, and a `stop` that names a build above, below and equal;
#| the kept copy in `Apps/.store`: kept only when it verified, read whole and its `seq` is not
#| lower than the kept one's, read back with its signature checked again, a kept file changed on
#| the card refused; 4000 changed copies of the signed list, by the same steps every run, none
#| verified, none kept, each read within every rule or refused, under AddressSanitizer and UBSan
#| where the compiler has them; the same program as the catalog's reader (`tools/appcat-check.c`,
#| whose first lines say what it prints): a list as a handheld takes it (`FILE KEYS`), with a line
#| for each app (offered, or stopped with the reason), each `left` and each `stop`; a list's lines
#| before it is signed (`--lines`), which says UNSIGNED and never OK, on a list with no sign line
#| and on one whose signature is wrong; whether a handheld keeps a new list over the kept one
#| (`--keep`, through `appcat_keep` on a scratch card that is removed after): a newer one kept, an
#| older one refused with both numbers, a kept file that no longer verifies no floor, a card with
#| none; and a wrong use; and the store's key tool, `tools/catalog-key.sh` (`new`, `id`,
#| `sign`, `verify`): what it signs the reader takes, it signs with no key of System Update's,
#| no private key is under `res/`, and every image gets `res/apps/keys` in
#| `/etc/zyperos/catalog-keys` (`tools/catalog-key-check.sh`). Says it skipped without libcrypto
#| or OpenSSL 3

check-appcat: build-native/appcat-check
	@./build-native/appcat-check
	@sh tools/catalog-key-check.sh

# Links OpenSSL's libcrypto for the signature (src/signed), as System
# Update's program does; without it on this computer the check says so and
# passes, as check-update does
APPCAT_SRC := src/appcat.c src/signed/appcat_kept.c src/signed/listsign.c src/zypack.c src/atomic.c
build-native/appcat-check: tools/appcat-check.c $(APPCAT_SRC) src/appcat.h src/signed/listsign.h \
                           src/zypack.h src/atomic.h FORCE
	@mkdir -p build-native
	@if pkg-config --exists libcrypto 2>/dev/null; then \
		$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g $(CHECK_SAN) -Isrc \
		      $$(pkg-config --cflags libcrypto) -o $@ tools/appcat-check.c $(APPCAT_SRC) \
		      $$(pkg-config --libs libcrypto); \
	else printf '#!/bin/sh\necho "skipped: no libcrypto here"\nexit 0\n' > $@; chmod +x $@; fi
