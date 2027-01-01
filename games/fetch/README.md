# Fetch

A Super Nintendo game for one or two players, made for ZyperOS. Zyper and
Shurastey pop bubbles and bring the toys home before the night comes. The last
toy of each day is gold, and it needs both dogs.

| Button | What it does |
|---|---|
| D-pad | Run |
| A or B | Jump; hold it to fly |
| X or Y | Bark, which also bursts a bubble that is near |
| Any button on controller 2 | A friend plays Shurastey, who otherwise plays by himself |

The best score stays when the console is off: eight bytes of the cartridge's
2 KB of battery memory (`src/main.c`, `best_read`).

## Building

`make` makes `build/Fetch.sfc` on macOS or Linux. It fetches PVSnesLib by its
sha256 the first time (`tools.sh`). The pictures come from the website game's
own drawings, `design/tools/genfetch.py` (`art.py`), and so does the box art
(`cover.py`). `sound.py` makes the effects.

The song is not in the repository. `make FETCH_MUSIC=<the WAV>` puts it in;
without it the ROM has the effects alone, and its title names nobody.

`make build/play` builds the test runner, which plays the ROM in a libretro
core without a window: `test/play.c` says how.

## Credits and licenses

- The game is by Tarik Caramanico, GPL-3.0-only, as the rest of ZyperOS.
- **"Bop It Like You Mean It"** by **Sean B. Moore** (moroboshi69), CC BY 4.0
  (https://creativecommons.org/licenses/by/4.0/),
  <https://opengameart.org/content/bop-it-like-you-mean-it>. Changed for the
  game: converted to the console's own sound format (BRR) at 24 kHz, and
  played softer while the dogs sleep.
- **PVSnesLib** 4.8.0 by **Alekmaul**, <https://github.com/alekmaul/pvsneslib>,
  zlib license, with parts under its repository's MIT license: the start of
  the ROM, the picture and pad routines and the C compiler's arithmetic.
  Copyright (C) 2012-2026 Alekmaul. `hdr.asm` is its template, changed.
