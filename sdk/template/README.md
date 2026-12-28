# @NAME@

An app for [ZyperOS](https://zyperos.com), made with its app SDK.

```sh
zyper run              # in a window on this computer; the keyboard is the buttons
zyper run --headless --press "RIGHT x5, wait 10, shot moved"   # by a script, with a picture
zyper check            # what the catalog checks
zyper pack             # build/@ID@-1.zyper, for a handheld
zyper push             # onto a handheld in Developer Mode, over the USB cable
```

| File | What it is |
|---|---|
| `main.c` | The app. Every `.c` file here and in `src/` is built. |
| `zyper.manifest` | What the app is, what starts it and what it asks for. |
| `icon.png` | The shelf's icon, drawn by `make-icon.py`. |
| `data/` | Files the app reads, when it has some. They go into the pack. |
| `shots/` | One to five pictures of it, `1.png` to `5.png`, for the store. |
| `LICENSE` | The license's text. |

Before it goes to the catalog: put your name in `LICENSE` and in the
manifest's `by`, the address of its public repository in `source`, and pick
the license (`license` is its SPDX name, `LICENSE` its text).
