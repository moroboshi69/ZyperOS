# On a handheld

`zyper push` puts an app on your own handheld over the USB cable, to try
it where it will run. It needs a handheld that starts apps, with ZyperOS
1.1.3 or later; `zyper push` tells an older system apart before it copies
anything, and says so.

[What an app is](what-an-app-is.md#an-app-never-asks-which-handheld-it-is-on)
says which handhelds start apps.

The catalog builds your app's pack for the handhelds. On your computer you
build and try the app with `zyper run`, which works on every PC and Mac.
So no app needs this page to get into the store. It is for a maker whose
computer can build for a handheld.

## The compiler, one time

`zyper push` builds the app for the handheld, and that takes the
handhelds' own C compiler and their SDL2. A release of ZyperOS carries both
as one file, from 1.1.3 on: `zyperos-sdk-toolchain-<version>-linux-<cpu>.tar.xz`,
beside the images, with its sum in the release's `SHA256SUMS`. It has
`mksquashfs` and `unsquashfs` too, which pack the app.

The file runs on Linux, on the CPU in its name. Unpack it where it is to
stay, and say where it is:

```sh
tar -xJf zyperos-sdk-toolchain-1.1.3-linux-aarch64.tar.xz
T=$PWD/zyperos-sdk-toolchain-1.1.3-linux-aarch64
$T/relocate-sdk.sh
export ZYPER_CC=$T/bin/aarch64-buildroot-linux-gnu-gcc
export ZYPER_SYSROOT=$T/aarch64-buildroot-linux-gnu/sysroot
export ZYPER_MKSQUASHFS=$T/bin/mksquashfs
export ZYPER_UNSQUASHFS=$T/bin/unsquashfs
```

`relocate-sdk.sh` runs one time: it writes the folder's place into the
files that name one. Put the four `export` lines in your shell's start
file. The file's own `README.txt` has the same lines, and the C library
that it asks of your computer.

Then the whole way is four commands, in the app's folder:

```sh
zyper build --device    # the program and the SDK's library, in build/device
zyper check             # the rules, on your source
zyper pack              # one file, <id>-<build>.zyper
zyper push              # onto the handheld on the cable
```

`zyper pack` builds first and `zyper push` packs first, so the last one
alone does all of it.

**On a Mac, and on a Linux computer with an Intel or AMD CPU, that file
does not run.** A release has one file, for the CPU of the computer that
built the release: aarch64 today. There is no compiler file for a PC with
an Intel or AMD CPU, and no ready container for a Mac.
[The commands](commands.md#build) has
the two other ways: a toolchain of your own, or ZyperOS built from its
source.

## 1. Developer Mode

On the handheld, open **MENU > About > About ZyperOS** and hold **L2** and **R2**
together for five seconds on its first page. Developer Mode is now on, and
**MENU > System > Developer Mode**, the tab's last row, opens its page. The
same hold turns it off again. While it is on and the handheld is on a
computer's USB cable, the link stays up and SSH listens on the cable's
address. The plug's question still comes, and none of its answers ends SSH
but Flash Drive.

On the R36S and the handhelds of its family (the R36S Plus, the R36H, the
R46H and the RGB20S), also turn on **SSH over USB** on Developer Mode's
page. It is off as it ships, and without it the port does not wait for a
computer. While it is on, the port powers no adapter. Use a USB-A to USB-C
cable from the computer.

The [user guide](../../docs/guide.md) has the whole of it ("Plugging into
a computer").

## 2. Your key

There are two ways to sign in, and `zyper push` works with both:

- **A key.** Put your public key (`~/.ssh/id_ed25519.pub`, or any `.pub`
  file, or an `authorized_keys`) in the card's `Developer` folder, with
  Flash Drive or a card reader (File Transfer does not show that folder). Then nothing is asked. `ZYPER_KEY` names a key that is not
  your usual one.
- **The password** Developer Mode's page shows, new for each plug. ssh asks
  for it, once a push. It signs in with Wi-Fi off only. While Wi-Fi is on,
  SSH is off, unless the page's **SSH over Wi-Fi** is on, and that takes a
  key alone. Five wrong passwords lock it until the next plug.

The first time, ssh asks whether to trust the handheld's key, as it does
for any new machine.

While an app runs, SSH takes a key only and no password.

## 3. Push

Plug the handheld into the computer with a USB cable, then, in the app's
folder:

```sh
zyper push
```

It packs the app (`zyper pack`: the handhelds' build and `mksquashfs`,
[the commands](commands.md#pack)), finds the handheld, and copies the
pack. With the ZyperOS repository around the SDK, the handheld on the cable
is found by its address (`tools/cable-host`). Otherwise, or with two
handhelds plugged in, say which: the address is on the handheld's File
Transfer page.

```sh
zyper push --host 10.42.7.1
```

What it does on the handheld, by ssh as root:

1. Asks whether the system has `/usr/lib/zyperos/zyapp`, the program that
   reads packs. With none, it stops here and nothing is copied.
2. Makes `Apps/<id>/` on the card, marks it as from the card, and copies
   the pack to `Apps/<id>/app.zyper`, under another name
   (`app.zyper.part`) until every byte is there.
3. Runs `zyapp extract Apps/<id>/app.zyper Apps/<id>`: the handheld mounts
   the pack, reads its manifest as it will when it starts it, and copies
   `zyper.manifest`, `icon.png`, `about.txt` and `news.txt` out beside the
   pack, for the shelf. A pack it refuses ends it with 125 and its reason,
   and `zyper` says so.
4. Writes `Apps/<id>/allowed`: everything the manifest asks for. A pushed
   app is not asked about; you are its maker.

What is on the card then, beside the app's own `data/`:

| File | What is in it |
|---|---|
| `Apps/<id>/app.zyper` | The pack, byte for byte. |
| `Apps/<id>/zyper.manifest`, `icon.png`, `about.txt`, `news.txt` | Copies out of the pack, written by the handheld's `zyapp extract`. |
| `Apps/<id>/allowed` | What the app may use of what it asks for, one word a line: `rumble`, `lights`, `internet`, `card`, `folder` (`folder` for the card folder its manifest names). An app that asks for nothing has an empty file. The handheld gives the app only what is both in its manifest and here. |
| `Apps/<id>/from-card` | An empty file. That it is there says the pack came over the cable and not from the store; nothing is read out of it. The shelf says **From the card** under such an app's name, and its page says **Not checked by ZyperOS**. |

Then it says where to open it: the Apps shelf. Its page says Not checked
by ZyperOS, since no catalog built it. It runs in the same box as an app
from the store.

A second push of the same app replaces the pack and keeps
`Apps/<id>/data/`, its saves.

`zyper push --simulator` puts the app into the ZyperOS Simulator that runs on your computer, in place of a handheld: no cable and no Developer Mode. After the copy, the app starts in its box.

## When it does not work

| `zyper` says | |
|---|---|
| no handheld on a USB cable here | Developer Mode is off, the cable only charges, or the computer has not made the link yet. On the R36S and its family, **SSH over USB** is off. The handheld's File Transfer page shows its address when the link is up: try `--host` with it. |
| no answer from ... by ssh | The address is wrong, or SSH is off. With Wi-Fi off, SSH is on while a computer is on the cable. With Wi-Fi on, it is on only with Developer Mode's **SSH over Wi-Fi**, and then it takes a key alone. ssh's own words are above the line. |
| has no /usr/lib/zyperos/zyapp | This ZyperOS does not run apps yet. Update it. |
| the pack did not arrive whole | The cable dropped, or the card is full. Nothing was installed. |
| has no card at ... | The handheld answered, and its card is not where `zyper` looks for it. Nothing was copied. |
| the handheld's zyapp failed on the pack | It could not install the pack. What it said is above the line. |
| the handheld's zyapp refused the pack | Its reader refused it (125), and its reason is above the line: a manifest it does not take, an icon over 256 KB. `zyper check` on the pack says the same on the computer. The pack stays on the card and does not start; push a good one over it. |

## Its output

An app's output (what it prints) goes to `Apps/<id>/log.txt` on the card,
held to 256 KB: its start and its newest lines.
