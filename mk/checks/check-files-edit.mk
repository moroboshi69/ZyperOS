CHECKS += check-files-edit
#| Files' text editor's engine (`apps/files/src/edit.c`) on real files in a scratch folder, with no
#| screen and none of the SDK: a file with Unix, Windows, old Mac or mixed line ends, UTF-8's mark,
#| no end after its last line, nothing in it, or a tab and letters of four bytes read as lines
#| and saved with the same bytes; a line changed, added and taken out with each line's end, the
#| mark and the last line's missing end kept; Undo a step at a time back to what the card has,
#| a new line and its text one step; a file with a zero byte, not UTF-8, or over 1 MB not opened;
#| the quick values (true and false, on and off, yes and no, enabled and disabled turned in the
#| case, the quotes and the spaces they have, a comment after them kept, and no other line
#| turned); the first save of an opening keeping the file as it was beside it as `name.old`, a
#| later one keeping that, the next opening's replacing it, and a `name.old` that the editor did
#| not write or that was changed since never overwritten (told apart by the ledger's size and
#| sum: the copy goes to `name.2.old`); Restore swapping the two; a card with no room said
#| before the first byte with nothing written, a read-only folder said as kept; a card that
#| fills at each write of a save said as no room, with the file whole and the part removed; each
#| rename of a restore and of a save refused in turn, after which every text is on the card under
#| a name of its own, the answer is what the file is, and the ledger knows the old file; the
#| fsync of the file's folder failed at each place in a save, a copy and a restore, none of which
#| then says it is done, with every text on the card and Save there to take again; after each
#| rename the file itself put on the card by its new name before a folder is, with each rename, each
#| folder's sync and each file's own refused in turn; the copy of lines that are not saved written
#| and read back byte for byte, whole as it was or as the new one wherever a write of it stops, and
#| refused where one byte is missing or another; a second name of the file, or of an old one, put
#| aside before a save or a restore writes over it, and the file too where a name put aside can be on its data; a
#| file that another program wrote while it was open told from the one that was opened, the
#| lines saved as a copy on a free name and never over a file, and a save over it keeping what
#| the other program wrote as an old file, also after the opening's first save and in a copy,
#| beside the old file that is there; and the power
#| gone at every step of a save and of a restore (a child that dies there), after each of which
#| the file is the old one or the new one, whole, a player's file beside it as it was, an old
#| file with its name whole, and the file opens. Under AddressSanitizer and UBSan where the
#| compiler has them

check-files-edit: build-native/files-edit-check
	@mkdir -p build-native/files-edit-scratch && ./build-native/files-edit-check build-native/files-edit-scratch

# The editor's engine, the files engine under it, and the check: plain C and POSIX
build-native/files-edit-check: apps/files/check/edit-check.c apps/files/src/edit.c apps/files/src/edit.h \
                               apps/files/src/fops.c apps/files/src/fops.h FORCE
	@mkdir -p build-native
	@$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g $(MEDIA_SAN) -pthread \
	      -o $@ apps/files/check/edit-check.c apps/files/src/edit.c apps/files/src/fops.c
