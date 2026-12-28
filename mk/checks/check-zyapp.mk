CHECKS += check-zyapp
#@ handhelds
#| an installed app's start (`tools/zyapp.c`, `src/zyapp.h`): the program launch.sh starts an app
#| through, which mounts its pack in a mount namespace of its own, reads its manifest and what the
#| player allowed, and becomes zyrun with the command line they give. The parts that need no
#| Linux: an app's paths made only from an id held to its rule (`..`, a path, a capital, a dot
#| folder: no path made); the allowed file's words (one a line, LF or CRLF, a later level's read
#| past); and the command line, each one read back by zyrun's own reader: nothing asked for,
#| internet asked for and allowed (`--net`), asked for and not allowed, allowed and not asked for,
#| the frame buffer's node handed on (`--fb`) for an app that asked for nothing,
#| a card folder the same three ways and one of two words, the whole card (`--card`) the same
#| ways, the motor's pipe (`--rumble`) only with rumble asked for and allowed and its folder given, everything at once with `ZY_ALLOWED` in its order; what a start
#| is given beyond the app: the cards' stage (`--cards`, never without the card permission, and
#| never the card's own top as a word of the box's command line), the equalizer's three files
#| (`--eq`), a script (`--keys`), the folders the player picked (a `--folder` each, none twice,
#| never one filled by hand outside its rule); the launcher's file of what the player set,
#| each name's value held to its rule (a path under the system's folder with no `..`, a word, 0 to
#| 100, 12 or 24) and every other line passed over (`LD_PRELOAD`, `PATH`, `ZY_ALLOWED`, a path on
#| the card); cardslot's state file as the second card's keeper reads it (mounted, with the serial
#| the launcher named, at a mount named from /); the folders file read and written (a name a line,
#| four at most, the newest last, never one of the card's own, and never a name the box's card
#| hides or keeps read only: each of those walked in three cases); the launcher's file as the
#| launcher writes it (`src/appenv.h`), every line one zyapp takes, a file named only where the
#| image has it, nothing said for UI Sounds Off; the folder picker's list on a card made there (the
#| player's folders by name, no link, none of the system's) and its choice kept in the app's
#| folders file, whole; and what does not start: a pack that is another app's, a runtime that is not native,
#| a later API level, and ids, programs and card folders outside their rules in a manifest filled
#| by hand, none of which reaches a path; and the manifest as the in-game menu's Controls pages
#| over the app (`src/appdoc.h`): its name, a row for each `control` line in the file's order,
#| the buttons as the pages print them, every button at once with 24 characters of three bytes
#| each and none cut, and a manifest read from a folder only when it is this app's
#| (`tools/zyapp-check.c`); and what an app with the card permission asks the system to change on a
#| card (`src/cardask.h`, `src/carddo.h`; `tools/zyapp-check.cards.c`), under the sanitizers: a
#| request as it comes out of the pipe (1024 bytes, each field wrong in turn dropped), a name at a
#| card's top (every name of the one table `src/cardown.h` in three cases never taken, every sign
#| no card takes, bytes that are no UTF-8, 255 bytes and 256, the short name FAT keeps beside each
#| of the system's long names), the BIOS names (each one `config/systems.cfg` lists, in any case,
#| and never one in a place of Bios the system runs programs from); the doer on a card made there,
#| with `openat2` and a part at a time: a folder made, renamed and removed at the top with its
#| layer put on and taken off in order, a name that is taken in any case, the system's folders
#| neither renamed nor removed nor a name to rename to, nothing ever replaced, a link neither
#| renamed nor removed, Developer asked for by its FAT short name naming nothing; a BIOS file put
#| from the app's view of the card alone (another app's save that only the card has: not read),
#| replaced only when asked, whole under the list's spelling with no part left, never through a
#| link at the file to copy, on the way to it, at Bios, at its folder there, at the name it takes
#| or under the part's own name, never a folder or a pipe, never 64 MB and a byte, never your
#| PICO-8; one request at a time (a second answered busy while a copy runs a piece at a call), how
#| far the copy is at each piece (never past the file's bytes, nothing once it has ended) and the
#| 16 bytes that say so in the answers' pipe, read back and refused with another mark; the
#| second card pulled in the middle of a copy (ended at once, its files closed, no part left); a
#| folder on the way swapped for a link 1500 requests long, none read through it; and 20000
#| records of changed and of random bytes through the reader and the doer, with nothing outside
#| the card written; `src/cardbios.h` what `tools/cardgen.py` writes. The keeper's one way to learn the app's end, read
#| from the source: the kernel's signal at its parent's end (`PR_SET_PDEATHSIG`), blocked, read
#| from a file and asked for before its parent is looked at, no pidfd and one fork. An image that starts apps builds it (its helper `apps`), carries it in
#| `/usr/lib/zyperos` and says `apps` in its "has" line; each handheld in config/handhelds says
#| `HAS_APPS=1` in its card folder exactly when its image carries it (it has the tools), and then
#| it has portkeys (an app's MENU, POWER and way home), and its box is given the frame buffer's
#| node (`APP_FB=1`) exactly where SDL's driver there asks it (pvrfb); whether it starts apps is
#| the running kernel's to say (`zyrun --probe` at each start), and the row says what its kernel
#| as built answers, from its config in so many words: yes with the system call filter, loop
#| devices, squashfs with xz and the limit on processes, no (and no Apps there) where it lacks
#| the filter, loop devices, squashfs or the limit, and a failure for a kernel that would pass the probe with no xz for squashfs, which
#| the probe cannot ask without a mount; and on Linux as root
#| (`sudo -n` where it may) with mksquashfs, zyapp itself on packs made there: `extract` copying
#| the manifest, the icon and the text out whole, leaving out an icon over its size and a text
#| that is a link (status 125, an older pack's files gone), giving nothing for a manifest that
#| breaks a rule or a file that is no pack; `start` running a program in the box through the
#| check's own zyrun with `ZY_ALLOWED` what it asks for and has, its folder, its cache and its
#| card folder made, refusing a folder that holds another app's pack and a name that is no id;
#| with the launcher's file (`--env`) each line inside its rule in the program's environment and
#| no other; with the motor asked for and allowed (`--rumble`), its pipe in the box, only written,
#| its wishes read outside, and no pipe for an app that was not allowed it; the picked folders that are still folders of the card's own in /media, one that is
#| gone or a link left out; with the card permission, the keeper's stage in the box with the
#| system card on it in its layers, and with `--card2` the second card too, taken off and its
#| filesystem let go of when the state file says the card left (a loop device, freed while the app
#| runs), back when it says mounted; what the app asks its keeper for through the stage's pipes: a
#| folder made, renamed and removed at the card's top, written in the box at once by its new name,
#| the system's names, a link, a taken name and a FAT short name refused, a BIOS file put,
#| replaced only when asked, and removed, never your PICO-8, never from a file the box hides or
#| through a link the app made, 1024 bytes that are no request dropped; a Bios with no room ("the
#| card is full", nothing of the copy left); the second card asked about while it is in and after
#| it left ("the card went away", its filesystem held by nothing of the keeper's); a script
#| (`--keys`) read only in the box with its pictures in the cache, none for a start without the
#| word, one under /tmp refused; the keeper a child of the app's own process in a session of its own, told
#| of the app's end by the kernel: ended with the app after a TERM and after a KILL, and at once
#| when the app's process ends while a child of it lives on; an app that closes every file it has
#| ending nothing early; one whose first thread ends while another goes on (`pthread_exit` in
#| main) left with no card for the rest of its run; in the box a wait for its children saying
#| nothing of a keeper that lives and a signal to the keeper refused; and after each no stage, no
#| mount, the second card's loop device free once it is taken out and the pack's own gone with
#| the app's last process; and no keeper, stage or mount left after the app, nor for an app
#| without the card; and after each no loop device, no mount and nothing in /tmp left
#| (`tools/zyapp-check.sh`; it says it skipped on a Mac, without mksquashfs or without the right
#| to mount). And `src/cardruns.h` what `tools/cardgen.py` writes from `config/systems.cfg`'s
#| `files` lines, every system saying whether its games are data or programs: a systems file with
#| a system that does not say, a line for no system, a third value, two lines for one system or a
#| folder that is not TOP/FOLDER stops the generator. In the root half: `zyapp sweep` removing a
#| segment and a held semaphore an app left under the sound mix's own key, after its own end and
#| after a kill, and taking one a process still has attached from its key with who made it said;
#| `zyapp log` with the app's id passing whole lines only, each marked, a line shaped like the
#| system's, a carriage return, an escape sequence and a line of 100 KB among them; and the
#| keeper making `Saves/openbor` where a card has none. An app's limit of 512 processes and
#| threads (the kernel's pids controller, `src/zyrun.h`): from the source, the one process that
#| becomes the app moved into the run's group last before zyrun and after its keeper, no process
#| written into the parent of the apps' groups or the root, `+pids` alone handed on, cgroup2
#| mounted once by the system's start and by nothing else; a kernel
#| without it is printed as closed to apps at every run, and one that states a level for apps
#| must have it (check-appslevel). In the root half, where the kernel has the
#| controller: an app that makes threads without end, and one that makes processes, refused the
#| next one (`EAGAIN`) at 512 with the count read from the group and from `/proc`; 50 processes
#| started outside meanwhile; the app's keeper, the shell that started it and a program beside it
#| left in their group; the parent holding no process; the group empty after the end launch.sh
#| gives an app, after the kernel's own kill of a group where it has one, and removed by the
#| sweep with the mount as it was; a group a run cut short left; on a kernel without the
#| controller, the line that says so; and a handheld's start (`start --kernel`, as launch.sh's
#| always is): refused (status 125, nothing of the app run) with no limit, on a kernel that states
#| no level for apps, one that states less than is asked, with an empty level asked, and with no
#| word for it at all; the word that asks nothing (`--computer`, the catalog's start test) in no
#| file of a handheld's and never beside a level

check-zyapp: build-native/zyapp-check
	@./build-native/zyapp-check
	@sh tools/zyapp-check.sh

build-native/zyapp-check: tools/zyapp-check.c tools/zyapp-check.cards.c src/zyapp.c src/zyapp.h src/zypack.c \
                          src/zypack.h src/zyrun.c src/zyrun.h src/cardown.h src/appenv.c src/appenv.h src/pickfolder.c \
                          src/pickfolder.h src/appdoc.c src/appdoc.h src/portdoc.h src/cardask.c src/cardask.h \
                          src/cardbios.h src/carddo.c src/carddo.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g $(MEDIA_SAN) -Isrc -pthread \
	      -o $@ tools/zyapp-check.c tools/zyapp-check.cards.c src/zyapp.c src/zypack.c src/zyrun.c src/appenv.c \
	      src/pickfolder.c src/appdoc.c src/cardask.c src/carddo.c
