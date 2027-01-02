# DS browser core

The phone runs one DS in a Web Worker. The handheld runs a separate DS.
Each DS has a different MAC address. The two DS consoles exchange emulated
radio frames. They do not synchronize controller input or share save files.

## Build and verify

Run these commands in the project root.

```sh
sh mk/build-dsperate-wasm.sh
sh mk/build-dsperate-wasm.sh --missing
```

The default output directory is `vendor/zypernet`. Use `ZYPEROS_VENDOR`
to change the vendor directory. You can also give a destination directory
as the last argument.

The website has the same two files in `site/play`, because its build has no
compiler. After a change of the sums, copy the new pair there. `mk/site_guest.py`
stops the site's build if a file does not match the script's sum.

The script checks the SHA-256 of the DSperate source and both output
files. With `--missing`, it accepts a matching pair before it checks for
build tools. A different toolchain can change the output. The script
rejects other hashes before it copies the files.

Three clean builds on Apple Silicon used the same tools and gave identical
output. The tools were Homebrew Emscripten 6.0.13 (`emcc` 6.0.13-git,
Clang 24.0.0git), CMake 4.4.4, Ninja 1.13.2, Python 3.15.2 and Node 16.17.0.
Use a writable Emscripten cache. The command below uses a local DSperate
source archive and an existing native core. It also runs the mixed test.

```sh
DSPERATE_ARCHIVE=/absolute/path/ds.tgz \
ZN_DS_NATIVE="$PWD/vendor/cores/dsperate_zypernet_libretro.so" \
sh mk/build-dsperate-wasm.sh
```

Each build runs the two original test programs from `display.py` and
`../rom.py`. A Node Worker checks both LCDs, pen contact and release,
audio rate, sample count, buttons, ROM checksum and radio frames.

The optional mixed test uses the local Linux ARM64 Docker image from
`mk/build-dsperate-zypernet.sh`. Set `ZYPERNET_DS_IMAGE` to select an
existing image with a C compiler. Docker has no network access in this
test. A local pipe connects a native DS to the browser core in Node.
Both run the test cartridge from `../association.s`. The native DS holds A.
The other DS joins as the wireless client. The test checks slot results
in native ARM7 memory and command and ACK counts in WebAssembly ARM7
memory. Only the test build exports `_ds_probe`.

The mixed test uses two slices per turn. It yields after a transmission.
Set `ZN_DS_DELAY_MS` to add delay in each direction. Set `ZN_DS_STALL_MS`
to add a fixed CPU load every 24 frames at frames 24 through 96.
Compare `ZN_DS_CATCHUP_MS=16.715` with `ZN_DS_CATCHUP_MS=128` after a
35 ms stall. The longer limit matches the radio packet lifetime.
The test accepts values from 0 to 128 ms.

The test reports successful and missed slots. It also measures time
from each command in Node to the reply callback. These service times
exclude the pipe and the native host. Timer accuracy, CPU load and link
delay can change the counts. This test cannot predict game compatibility
or speed on a phone.

### A match with a network between

```sh
sh tools/zypernet/ds/web/match.sh /path/to/ds.js vendor/cores/dsperate_zypernet_libretro.so
sh tools/zypernet/ds/web/match.sh /path/to/ds.js vendor/cores/dsperate_zypernet_libretro.so host=browser commands=3 delay=5 jitter=2
```

This test runs the page's own worker, `res/web/play/ds-worker.js`, against the native core.
Its cartridge, `../match.s`, sends up to seven commands in a frame and gives each reply a number.
The words set the host, the delay each way, its jitter and peaks, the two speeds and how long each console stands still.
`match.cjs` lists them. The test fails if one slot is missed or one number is absent.
It fails too if the page does not say that a native DS stands still for two seconds.
A slow network must make a game slow. It must not lose a command.

### Complete browser test

Use Linux with headless Chrome and a local `zypernet` broker. Set
`ZYPERNET_WASM_DIR` to the directory with the two generated files.

```sh
ZYPERNET_WASM_DIR=/path/to/dir python3 -B tools/zypernet/ds/web-check.py --broker /path/to/zypernet --native /path/to/test-host
```

Omit `--native` for the browser and broker checks alone. To include
wireless association, build the test host with the native core on Linux
ARM64. Use an empty test directory for the temporary library name.

```sh
d=$(mktemp -d)
cp vendor/cores/dsperate_zypernet_libretro.so "$d/dsperate_libretro.so"
cc -O2 -Idiatom/src tools/zypernet/ds/web/native.c "$d/dsperate_libretro.so" -pthread -Wl,-rpath,"$d" -o "$d/test-host"
```

The browser test uses the actual worker, browser socket and Linux
broker. Add `--stall-ms 35` with `--native` to simulate four 35 ms
delays at frames 24, 48, 72 and 96. The test changes only its temporary
copy of the worker. It reports the reply counts without a timing threshold.
The reverse test makes the browser the wireless parent. It checks the ACK failure mask and native receiving console.
Use `--shots /tmp/ds-screens` for the phone layouts.
The guest automatically requests the cartridge after it joins. The host
must approve the transfer. The test checks refusal and corrupt data.
It also checks all three layouts, both screen orders, touch and audio.
The test uses `ZYPERNET_WASM_DIR`, then `ZYPEROS_VENDOR/zypernet` if set.
Otherwise it looks in this worktree's `vendor/zypernet` and then in the
first worktree's vendor directory.

`gone-check.py` takes the network away in the middle of a match, for the handheld's page over its WebSocket and for the page from a
secure address. Chrome and the broker each have a network of their own, so it needs `ip` and `unshare` too.
Each side has to say that the other player paused, and then that the game ended.

```sh
python3 -B tools/zypernet/ds/gone-check.py --broker /path/to/zypernet --native /path/to/test-host
```

## Worker interface

Load `ds.js` and call `DSCore({onRadio})`. The factory loads `ds.wasm`.
Pass `wasmBinary` to supply the module bytes directly.

* Allocate the ROM with `_malloc`. Copy the bytes into `HEAPU8`.
  The limit is 512 MiB. The worker needs additional memory for the DS.
  Check `_cableid_sha256(ptr, length, digestPtr)` before the start.
* Call `_ds_start(ptr, length)` once. The core takes ownership of the
  allocation, even on failure. It reads the original bytes in place.
  The DS uses FreeBIOS, temporary firmware and a direct boot.
* Call `_ds_slice(pad, x, y, blow)` for at most one emulated millisecond.
  The result is 0 for another slice, 1 for a complete frame, 2 for a stop in the middle of a slice or -1 on failure.
  After 2, continue the same slice with the next call as soon as `_ds_holds()` is 0. A record from the other console ends the hold.
  Do not advance the frame count or sample another input during the hold. While `_ds_owes()` is 1, the other console stands still
  for this one: run without a pause. The first slice of each frame reads the inputs. The pad uses
  RetroPad bits. The bottom LCD uses x from 0 to 255 and y from 0 to 191.
  Use -1 for pen release. Blow generates noise without a microphone.
* Let the worker process socket messages between slices. Copy the
  `onRadio(ptr, length)` data before the callback returns. Pass each
  incoming record to `_ds_receive(ptr, length)`. The wire format from
  `../radio.h` uses 16 to 2064 bytes. The browser uses seat 1. Either seat can start the wireless game.
  The receive function returns 1 if it accepts the packet. It never waits.
* Read `_ds_picture()` after a complete frame. The two XRGB8888 images
  occupy 256 by 384 pixels. The top LCD comes first. Read `_ds_samples()`
  stereo frames from `_ds_audio()` as interleaved signed 16-bit samples.
  Use `_ds_rate()` and `_ds_fps()` for playback. Read heap views again
  after any allocation that can grow the heap.
* Use `_ds_stop()` to release the DS and ROM. The build has no file system,
  JIT, DSi fonts, cheat database, Slot-2 or physical network adapter.

## Source and licenses

The native adapter and browser use DSperate revision
`ecb27c96a80dd2c4bf31a0316f9eef9354d73e04`. The build script gives the
source URL and archive checksum. `prepare.py` adapts the source for one
worker. It uses the same packet checks as the native adapter.

DSperate and its radio adapter use GPL-3.0-or-later. The browser host
and ZyperOS SHA-256 code use GPL-3.0-only. DSperate credits melonDS
under GPLv3. The generated JavaScript includes the FreeBIOS copyright
and license from `src/core/bios/LICENSE.freebios` in the source archive.
Keep that notice with the module. Include the project license, source,
build scripts and exact DSperate source with a distribution.
