CHECKS += check-sdk-zyper
#| `zyper`, the command an app's maker uses with the app SDK (`sdk/bin/zyper`, a POSIX shell script;
#| `make check-zyper` is Zyper the mascot's): each command has its help, each line of the first list
#| says what its command does, `version` and `help` too, and a wrong use is refused;
#| `new` makes an app from `sdk/template`, its id from its name, and refuses a name no id can be
#| made from; the new app builds with `-Werror`, `run` gives an app its handheld's facts, its
#| folders and what its manifest asks for, and the new app run with no window for two seconds leaves
#| with 0 on the QUIT sent to it, its save written; an app that asks for the whole card is given its stand-in (`ZY_CARDS_DIR`, its build folder) and with `--card2 in|out` its second card, and one that does not ask is given neither; `run --keys` gives the library a script for the
#| buttons and `--shots` the folder its pictures go to, `--press` writes that script from one line
#| (the first step at frame 20, each next one 4 frames on, a quit 10 after the last; `until NAME`, `pause`,
#| `resume` and `type TEXT` among its words, and five wrong uses of them said), the new app
#| driven by one moves, writes its picture and leaves by the script's quit, the same script draws
#| the same picture byte for byte, and a script with a line that is no step ends the run with the
#| line's number (skipped without SDL2); `check` passes the new app
#| with the template's placeholders as warnings, which `--strict` refuses, passes a finished one and,
#| with `--strict`, the SDK's own examples as they are in the repository (`sdk/examples/hello-buttons`,
#| `list-and-details`, `saves` and `network`, each with its two pictures at 640 x 480 and 1024 x 768), and
#| refuses one broken thing at a time with its reason: an icon off the grid by its size or by one
#| pixel, not square, with 40 colors, with corners of two colors, damaged, a manifest key the
#| handheld's reader does not know (`zypack-check`), a missing `LICENSE`, a license that is not an
#| open one's SPDX name (`sdk/licenses.txt`), a later API level, a picture of another size or name,
#| a program for another machine, with the setuid bit or looking for libraries outside the pack, a
#| link or a fifo among what goes into the pack (before any file is opened), and says a source file
#| that names `/mnt/SDCARD` with its file and line; an app with two libraries of its own as source
#| (`parts/<name>` and `parts/<name>.part`, `sdk/docs/libraries.md`) builds and runs, a function of
#| theirs with a name of SDL's is not what SDL2_ttf calls, a header changed in one builds that one
#| again, and for the handhelds they and the app are one object whose only name is `main`; ten
#| broken ones are refused (a key no part has, a path out of its folder, a define with a word for
#| the shell, no license text among them); an app that includes `curl/curl.h` is linked with
#| libcurl by itself (its run skipped without libcurl's development files); the reader it checks a PNG and an ELF with
#| (`sdk/bin/zyper-read.py`) reads back a picture written every way a PNG holds one, refuses a
#| damaged one in words, inflates no more of a picture's data than a byte past the length its
#| header gives (64 MB of it in a picture of 13 x 7: 281 bytes), refuses a picture larger than the
#| largest icon by its header alone, and opens no link and no fifo; a pack is held to its size
#| before `unsquashfs` runs and to its own list (`unsquashfs -lln`) before it is laid out: a setuid
#| file, a link, a device, a fifo, a socket, more than 1 GB once laid out or a line that is no entry
#| refused with a stand-in for `unsquashfs` that records it was never told to lay the pack out, and
#| where `mksquashfs` and `unsquashfs` are on packs made there (skipped without); `run --shot`
#| writes the frame the library shows as a BMP and passes the QUIT on; the handhelds' build with a
#| stand-in compiler puts the
#| program in `bin/aarch64` and `libzyper.so.1` in `lib/aarch64` with a search path inside the pack,
#| and runs in the image `ZYPER_DOCKER` names; `pack` makes the same bytes twice where `mksquashfs`
#| is (skipped without), and with a stand-in lays out the pack's files with fixed modes, times and
#| owners; it builds anew for every pack, so a build folder that was there, with another program
#| and a library of its own and every file newer than the source, is not what is packed,
#| `--no-build` packs the build that is there and says so, or stops with none, and a build folder
#| that is a link is refused with nothing behind it removed; `push` against a stand-in for `ssh` copies the pack to the card's `Apps/<id>/app.zyper`
#| whole, runs the handheld's `zyapp extract` into the app's folder (a stand-in held to
#| `tools/zyapp.c`'s: the folder there, 125 for a refusal), writes `allowed` one word a line and the
#| from-card mark, finds the handheld on the cable, and refuses in words a handheld with no `zyapp`,
#| a copy cut short, a pack `zyapp` refuses, a pack file whose list is refused and no answer
#| (`tools/sdk-zyper-check.sh`, `tools/sdk-zyper-check.py`)

check-sdk-zyper:
	@sh tools/sdk-zyper-check.sh
