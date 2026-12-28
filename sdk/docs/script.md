# A script for the buttons

An app is driven with no hand on it and no change to its code: a text file
says which button goes down at which frame, and the library gives those
presses to the app as a player's. It is how a maker takes the same pictures
of an app every time, how a check holds a screen to what it showed
yesterday, and how the catalog tries an app before it is listed.

```sh
zyper run --headless --keys walk.keys --shots shots
zyper run --headless --press "A, DOWN x3, wait 10, shot list, B"
```

## The file

One step a line: when, then what. A line that starts with `#` is a note,
and so is what follows a `#` after a step.

```
# the list, three rows down, and its picture
30 DOWN press        # at frame 30: DOWN goes down, and comes up a frame later
+2 DOWN press        # 2 frames after the step over it
+2 DOWN press
+10 shot list        # that frame, as list.bmp
+1 A down            # a button held...
+40 A up             # ...for 40 frames
+5 quit              # the app is told to leave
```

**When** is a frame's number, or `+` and a wait.

- A number is the frame the step is for. The first frame is 1, as
  `--shot`'s `--frame` counts them. A handheld shows 60 frames a second.
- `+N` is N frames after the step over it, and for the first step N frames
  after the start. `+0` is the same frame.
- A step is never earlier than the one over it: a script reads from its
  top to its foot, as it runs.

**What** is a button's move, a shot, a quit, the second card's, a pause
and a resume, a wait for the app, or a text for the keyboard.

| | |
|---|---|
| `BUTTON down`, `BUTTON up` | The button goes down, or comes up. |
| `BUTTON press` | Down at this frame and up at the next. A wait after it counts from the frame it went down. |
| `shot NAME` | This frame's picture, written as `NAME.bmp`. NAME is letters, digits, `-` and `_`, 40 at the most. |
| `quit` | The app gets `ZY_EV_QUIT`, as from the system. |
| `card2 in`, `card2 out` | On a computer, for an app that asks for the whole card: the second card of its stand-in goes into its slot or comes out, and the app gets `ZY_EV_CARD`, once each time that changes anything. On a handheld the card in the slot is the card, and the line does nothing. |
| `pause`, `resume` | The app gets `ZY_EV_PAUSE`, and `ZY_EV_RESUME`, as the system gives them when MENU's menu opens over an app and closes. A button held before the pause reads up after the resume, as on a handheld. The app goes on running between the two, as it does for the first 100 ms on a handheld: put the `resume` a few frames under the `pause`. |
| `until NAME`, `until NAME MOST` | Wait for the app: go on once it has called `zy_mark(app, "NAME")`. NAME is letters, digits, `-` and `_`, 40 at the most. MOST is the most the wait lasts, in frames of a panel (60 a second); a minute unless said. |
| `type TEXT` | For a frame the keyboard is open in (`zy_type`): its field becomes TEXT, however long it was. TEXT is the rest of the line, with its own spaces, so no note follows it; `type` alone empties the field. |

The buttons are `zyper.h`'s, in any case: `A B X Y L1 R1 L2 R2 L3 R3 START
SELECT UP DOWN LEFT RIGHT`. They are what a button is, not what a handheld
prints on it, so one script drives the app as any handheld. A button the
handheld of the run does not have (`L3` on one with no stick) is a mistake
in the script, and is said.

## Waiting for the app

What an app does on a thread of its own (a copy, a page set, a download)
takes the time it takes, and no count of frames knows how long: on a slow
day the frames are over before the copy is. So the app says when it is
done, and the script waits for that.

```c
/* in the app, where the copy's thread has ended and its result is taken */
zy_mark(app, "copied");
```

```
30 A press            # starts the copy
+1 until copied 600   # go on once it is done; ten seconds at the most
+2 shot copied
```

`zy_mark` does nothing without a script, so an app marks what a check will
want to wait for and thinks no more of it. Each mark is taken by one
`until`; a mark that came before its `until` did is taken at once.

A mark's name is the app's own: one or two short words in small letters,
with `-` or `_` between them, 40 characters at the most, for what ended
and not for what was pressed: `copied`, `found`, `page-set`. Names that
start with `zy` are the library's to give. It gives none today: what the
library does by itself (a question or the keyboard leaving the screen)
takes a number of frames that is the same in every run, so a script has
nothing of the library's to wait for.

While an `until` waits, the script's frames stand still. The app's loop
turns and shows its frames, at a panel's pace, and none of them is
counted: `zy_time` stands, and the step under the `until` is at the same
frame however long the work took. So a run that waited half a second and
one that waited five draw the same pictures after it. What moves by
`zy_time` in the app (a ring that turns) stands for the wait too.

An `until` may stand right under the press that answers a question or says
Done, with no frames between:

```
+20 type the
+0 START press        # Done
+0 until found        # the search the app starts when zy_type returns
+2 shot found
```

A question and the keyboard leave the screen by the script's clock, and
the app has no answer to work on until they have. So while one is open
an `until` does not yet wait: the frames go on, as many as the leaving
takes, which is the same number in every run, and the wait begins once
the screen is the app's again. The other way round, a clock that kept
moving through the wait for the library's own motion, would move for as
long as the app's work took, and the frames after it would differ from
run to run. What the app times with `zy_time` itself before it starts its
work still needs its frames: `+15 until found`.

The release of a `press` is not held by an `until` written under it:
nobody holds a button through a wait. A button you hold on purpose (`A
down`, the `until`, `A up`) stays down.

A wait has an end. Past its most frames, by the clock, the run ends there:
the library says the script's line on stderr and the app leaves with the
status 87, with no save asked of it.

```
libzyper: ZY_KEYS: walk.keys line 2: the app did not mark "copied" in 600 frames (zy_mark)
```

## Typing

`type TEXT` puts a text into the keyboard that is open: the field is
emptied by the delete key's own rule, a character at a time until none is
left, and TEXT is typed by the keys' own rules, all in one frame. A
character the keyboard refuses (a `/` in a name) is left out, as a press
of its key leaves it. So a script need not know how long a field's text
was, which is another length in every language.

```
30 X press            # Details opens
+10 A press           # its row Rename: the keyboard opens on the file's name
+20 type Holiday 2026
+2 START press        # Done
```

With no keyboard open at that frame the run ends as a wait past its end
does, with the line and the status 87. Open the keyboard a few frames
before.

## What a frame is

An app's loop is a round after a round: it reads its events until
`zy_poll` says there is none, and then does something with them. Under a
script every round is one frame, whatever the app does in it.

| The round | Its frame |
|---|---|
| It draws and calls `zy_present`. | Counted there. It is the picture shown. |
| It shows nothing: the screen stands still, it does a piece of work, it waits a moment of its own. | Counted as `zy_poll` is called again after it said there was no event. Its picture is the one last shown. |
| It opens a question or the keyboard (`zy_ask`, `zy_type`) in place of its own frame. | Each frame the library shows in there is one, and the round they were opened in is one more as it ends. |

So an app that draws only when something changes, which is how a still
screen should be, meets every step at the frame the script names, and
`zy_time` moves while its screen stands still. One that reads its events
with several calls in a round is counted once a round, not once a call.
A `shot` in a round that shows nothing writes the picture last shown.

**An app needs no code of its own for a script, and has no call that says
whether one runs.** No call of the library waits for an event: `zy_poll`
never waits, `zy_present` waits for the panel alone, and a question or the
keyboard shows a frame at each turn of its own loop. A wait of the app's
own between two rounds (`SDL_Delay`) takes the time it takes and counts as
no frame. (`zy_mark` is the one call an app may add for a script, and it
does not say whether one runs.)

With `--headless` there is no panel, and `zy_present` waits for none: the
frames are the same frames, counted as fast as the app makes them. A check
of an app's screens that took a minute and a half takes the seconds the
app's own work takes.

## What a step does, and when

A step for frame N is given to the `zy_poll` calls that make frame N, so
frame N is the first that shows what it did. A shot is frame N as it was
shown, the pop-up line in it.

The steps keep their order. A step waits for the ones over it: a press
written under a `shot` of the same frame is given after that frame is
shown, in the next. A question and the keyboard (`zy_ask`, `zy_type`) run
their own loop on `zy_poll`, so a script answers a question and types a
name as a player does:

```
30 X press           # Details opens
+10 A press          # its row Reset: the app asks first
+20 shot question
+1 RIGHT press       # to the other answer
+4 A press           # and takes it
```

Nothing is lost, however many steps one frame has: the ones the queue has
no room for wait for the app's next read.

## The same script, the same frames

With a script, time is the frames counted, 60 to the second, and not the
clock on the wall: `zy_time`, and every motion and repeat the library
times itself (a panel opening, a long line sliding, the pop-up line, a held
direction in `zy_scroll_hold`). Frame 120 is two seconds in on a fast
computer and on a slow one, so a picture of it is the same picture. The
pad and the keyboard are not read while a script is the buttons, and no
key somebody leans on changes a run.

For that to hold in your app too, time your own motion with `zy_time` and
never with `SDL_GetTicks`. What an app does on a thread of its own (a
copy, a download) still takes the time it takes: mark its end with
`zy_mark` and wait for it with `until`, above, and never with a count of
frames. For the status bar in a picture, `ZY_BATTERY=82` and
`ZY_TIME=10:08` stand in for the battery and the clock.

A script that ends with no `quit` leaves the app running, for whoever
started it to stop.

## A script with a mistake

A line that is no step ends the run before it starts. `zy_open` says NULL,
`zy_error` and stderr say the file and the line, and the app's own code
for a failed `zy_open` runs (the template leaves with 1):

```
libzyper: ZY_KEYS: walk.keys line 4: "DOWM" is no button, and not shot, quit, card2, until, pause, resume or type
```

So a script never runs half.

## zyper run

`--keys FILE` gives the app that script. `--shots DIR` says where its shots
go; unless said, beside the script. `--headless` runs it with no window,
which is what a script on a build machine wants; without it the app is in a
window, and the script still is the buttons.

`--press STEPS` is a script in one line, for a quick look. Its steps have
commas between them:

| | |
|---|---|
| `A` | A press of A. |
| `DOWN x3` | Three presses of DOWN. |
| `wait 10` | 10 frames more before the next step. |
| `shot list` | A picture, `list.bmp`. |
| `until copied`, `until copied 600` | Wait for the app's `zy_mark`. |
| `pause`, `resume` | The two events of MENU's menu. |
| `type New Name` | The open keyboard's field becomes that text: one with no comma in it. |

The first step is at frame 20 and each next one 4 frames after the one
before it; the app is told to leave 10 frames after the last. Its shots go
to the folder `zyper` was started in, or to `--shots DIR`. For a button
held, or for a step at a frame of your choosing, write the file.

Four frames are less than a panel takes to leave. A press while the
Details menu, a question or the keyboard leaves only ends that motion, and
the app never gets it: in `--press "X, A, DOWN"` the DOWN is lost. Put
`wait 20` after the press that closes one of them. A file has no `wait`:
there, write `+20` on the step after that press.

## Without zyper

The library reads two variables, whoever starts the app:

| | |
|---|---|
| `ZY_KEYS` | The script's file. |
| `ZY_SHOTS` | The folder its shots go to. Not set: the script's own folder. |

```sh
SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIODRIVER=dummy \
    ZY_FACTS=sdk/facts/pixel2.txt ZY_KEYS=walk.keys ZY_SHOTS=out sdk/build/hello-buttons
```

## On a handheld

On a computer, whoever starts the app may give it a script. On a handheld a
script is the system's to give, and never an app's: the library reads one
only from a file system the app has read only. An app's box gives it no
such place to write in (what it writes is its own folder, its cache, the
card's folders and `/tmp`), so a file an app wrote is refused wherever it
put it, and no app plays itself in front of its player. The pack is the
one read-only place whose files are an app's maker's, and a script in it is
refused too. The system gives one through `zyapp start --computer --keys FILE`, for
the catalog's start test of a pack and nothing else: the box then has the
file read only at `/run/zyperos/keys`, `ZY_KEYS` names it, and `ZY_SHOTS`
is `/cache/shots`, a folder of the app's cache made for its pictures. No
start from the Apps shelf gives an app a script.

A handheld is where the image keeps its own facts
(`/usr/share/zyperos/sdk/facts/default.txt`), which an app cannot take
away. A script refused there is said in words, and `zy_open` says NULL.
