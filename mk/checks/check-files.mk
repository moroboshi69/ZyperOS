CHECKS += check-files
#| Files' engine (`apps/files/src/fops.c`; `fops.h` says what it does: a copy gets its name only
#| when every byte of it is on the card, a move to the other card removes the original only after
#| that, and what a job leaves out is counted), on real files in a scratch folder, with the hooks of `fop_hooks` for a full
#| card, a write that fails, a stop and a move as between two cards
#| (`apps/files/check/fops-check.c`): a file and a folder copied (the same bytes, the time and the
#| bits, an empty folder, no part left, a link never gone through), the bits asked for once as the
#| copy is made and never set after, so a card that keeps none takes it; a name that is there refused
#| until told, kept beside as "name 2" or replaced, a folder's files put into the folder that is
#| there, a file and a folder of one name both kept, and the second of two items of one name
#| never landing on the first, and none on an item of the job that is still to be taken (three
#| folders of one name, one in the other); a move as one rename, and to another card as a copy whose original
#| goes only once what landed is all of it, each file whole in one place at every piece; after each
#| rename the entry itself put on the card by its new name, then the folder it went to, then the one
#| it left, in that order, with any of them not confirmed told as not done, nothing asked for after
#| it and nothing removed before it; a name
#| another program makes while a file is copied or moved never landed on, both kept; a place the
#| system keeps (a folder that may not be written, as the ones it runs files from are read only
#| to an app) told in its own word by the plan and by the first write refused, with a copy out of
#| it working and a file that may not be read still a plain failure; what the
#| plan refuses (the folder the items are in, a folder into itself, no folder to go to); room asked
#| for before the first byte and again at the run; a card that fills, is pulled, keeps fewer bytes
#| than it says or takes none, each in the middle of a file, and a stop in a copy, a move and a
#| delete and from another thread: what was done stays, the file in hand is as if never started,
#| the rest is untouched; what a move says it moved (only what
#| is wholly done: a folder that went whole once, else each file that went, the name each got, and
#| nothing of a file that failed); delete; rename (a name that is taken, one no card takes, other
#| capitals, read back from the folder also where the kernel says done and changes nothing, as
#| Linux does on FAT and exFAT: held on a disk that takes capitals as the same), new folder, a free name, the sweep of parts; a
#| part or a part folder's entry that can be a file's second name put aside as .name.zyperos-kept before a
#| sweep, a delete, a replace or a move to another card, and no such name removed, replaced or copied; a file or a folder whose kept name can be on its data put aside itself where it is deleted, replaced or moved to another card, and given its name again where the replace is refused, a name of that kind told by the launcher's own rule
#| (`src/leftover.h`, every number to past its highest, the engine's test and the launcher's saying the same of each name); names in the ten languages of ZyperOS,
#| an emoji and 250 bytes read back byte for byte; and 300 random jobs on random trees with a
#| random fault at a random byte, after each of which every file is whole where it was or where
#| it went. Under AddressSanitizer and UBSan where the compiler has them

check-files: build-native/files-fops-check
	@./build-native/files-fops-check

# The engine and its check alone: plain C and POSIX, no SDL and none of the
# SDK
build-native/files-fops-check: apps/files/check/fops-check.c apps/files/src/fops.c apps/files/src/fops.h src/leftover.h src/safemove.h FORCE
	@mkdir -p build-native
	@$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g $(CHECK_SAN) -pthread \
	      -o $@ apps/files/check/fops-check.c apps/files/src/fops.c
