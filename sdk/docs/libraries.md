# A library of your own

An app may need of the system only what its API level promises: the C
library, SDL2, SDL2_ttf, `libzyper`, `libzyvideo` and libcurl. Any other
library it uses, a decoder, a protocol, a physics engine, it carries. This page
is about one it carries **as source**, which is what the catalog builds.

## libcurl

Nothing to do: an app that includes `<curl/curl.h>` in a `.c` or a `.h` of its
own is linked with the system's libcurl, on a handheld and on your computer.
Give it the system's certificates with `zy_ca_file`
(`curl_easy_setopt(c, CURLOPT_CAINFO, zy_ca_file(app))`). On a computer it
needs libcurl's development files: `brew install curl` on a Mac,
`libcurl4-openssl-dev` on Debian or Ubuntu.

## A folder and a file

```
parts/tally/          the library's source, as its makers gave it
parts/tally.part      how it is compiled
licenses/tally.txt    its license's text, which goes into the pack
```

The name is lower case letters, digits and dashes. `parts/tally.part` is
text, a key and a value a line, and a line that begins with `#` is a note:

```
zyper-part 1
license MIT
source https://git.example.org/tally
version 2.1

files src/*.c
files src/unix/*.c
without src/selftest.c
headers include
include src
define TALLY_THREADS=0
define TALLY_NAME="a tally"
needs chime
```

| Key | |
|---|---|
| `license` | Its license, an SPDX name from `sdk/licenses.txt`. Once. |
| `source` | Where its source comes from, an `https://` address. Once. |
| `version` | Which version this is. Once. |
| `files` | The `.c` files to compile, from `parts/<name>`. `*` is any letters of one name and never crosses a `/`. |
| `without` | Files that `files` named and that are not to be compiled: a test, another system's half. |
| `headers` | A folder of headers for your app, and for a part that needs this one. `.` is the part's own folder. |
| `include` | A folder of headers for the part alone. |
| `define` | `NAME`, `NAME=VALUE` or `NAME="VALUE"`, for the part alone. |
| `needs` | Another part, whose `headers` this one includes. |

`zyper build`, `run` and `pack` compile every part and make it a piece of your
program. There is nothing to add to a command line.

## What it does with them

- It compiles C, with `-O2` and no warnings: the code is its makers'. There
  is no assembler and no C++ (**planned**). A library that has both a C and an
  assembler way is built the C way, OpenSSL with what `no-asm` gives.
- It runs nothing of the library's. A library that is set up by a
  `configure` or a `cmake` first is set up by you, once, and the files that
  makes (`config.h`, a generated table) are committed in `parts/<name>` with
  the rest. The catalog builds your app with no network and with no tool but
  the compiler, and `zyper run` on somebody else's app runs no script of theirs.
- Each part is built from its own folder, so two files of one name in two
  folders are two files.
- **On a handheld no other library sees a part's names.** The system's libcurl
  has an OpenSSL behind it. An app with an OpenSSL of its own would, linked
  the plain way, show those names to every library it loads, and the system's
  libcurl would call into the wrong one. `zyper` joins your program and its parts
  into one object and hides every name of it but `main`.
- A part is built again when one of its files, its `.part` or the compiler
  changed. `zyper pack` always builds everything anew.

It needs `python3` and `make`. The objects are in `build/parts/`.

## What the check says

`zyper check` reads every `.part` file and refuses a key it does not know, a
path that leaves the part's folder, a line that names no file, a folder with
no `.part` file, a license that is not an open one, and a part with no text in
`licenses/`. The rule about [paths](rules.md#paths) is for your own
source and not for `parts/`: a TLS library names every system's random device.
The box an app runs in has the last word on what it can open.
