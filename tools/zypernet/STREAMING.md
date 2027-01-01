# Phone as Player 2

ZyperNet uses the existing Player 2 page and the [p2d server](../../src/p2d/main.c).
Only the handheld runs the game. The phone receives the picture and sound that the player selects.
This mode needs no ROM on the phone.

| Picture | Sound | Traffic after setup |
|---|---|---|
| Off | Off | Buttons and connection checks |
| Off | On | Buttons, connection checks and audio |
| On | Off | Buttons, picture updates and acknowledgments |
| On | On | Buttons, picture updates, acknowledgments and audio |

Sound starts after a user gesture. A hidden tab releases the buttons and requests no media.
When the player returns, the page requests the selected media again.
Each player controls these settings independently.

## Protocol

The [page](../../res/web/play/play.js) connects to `/p2ws?zypernet=1`.
The server still checks the origin and the Game PIN when applicable.
The server sends no video on that connection until the guest requests it.
The playing status advertises `"zypernet":1`.
Older pages keep the original `/p2ws` behavior. A new page uses the old controls if the server lacks this capability.

- `V` and byte 0 stop video. Byte 1 starts it with a complete picture.
  The receiver acknowledges any picture already in transit. The sender finishes a partially transmitted WebSocket message.
- `U` and byte 0 or 1 control sound independently. Diatom skips the mono mix when no guest listens.
- `P` carries the two-byte little-endian controller mask. The page sends changes immediately.
  While a player holds buttons, it repeats the mask every 100 ms.
- `A` carries the four-byte little-endian picture number. The server allows two outstanding pictures per guest.
  A `K` requests a fresh picture after a decoder error.
- WebSocket ping and pong check idle connections. A lost controller releases its buttons.
  The server also drops a stalled video connection after five seconds without picture progress.

## Picture and input

The [stream policy](../../src/zypernet/stream.h) measures the time from a picture submission to the browser acknowledgment.
It includes network time, decoding and drawing.
Each guest gets an independent interval of half the smoothed time for its two picture slots.
The policy checks the clock before encoding. The server takes the newest available picture when the guest can accept it.
The emulator keeps its original speed. Audio and buttons do not wait for the video interval.

The [codec](../../src/p2d/codec.h) skips identical pictures.
It selects simple palette differences or 16 × 16 block motion according to the picture changes.
For a complete picture it can use the smaller of two lossless compression results.
It preserves the source dimensions, including high-resolution and interlaced SNES pictures.
It uses a palette, RGB565, 0RGB1555 or full RGB according to exact color matches.
A true-color picture that needs full RGB can cost more time and bandwidth.

The [decoder](../../res/web/play/decoder.js) processes frames in order in a Web Worker.
A browser that cannot run the worker uses the same decoder on the main thread.
The canvas keeps the source pixels. The page scales the display to fit the available screen.
The physical display can show fewer pixels than the source.

The server reads controller messages before sending pending media. Socket input wakes the server immediately.
The [shared memory](../../src/p2share.h) keeps short presses until the next game poll.
Multiple presses of the same button between two polls count as one.
Diatom still publishes its latest picture in shared memory, even with Picture off.
This lets a guest turn the picture back on while the game stays paused.

## Tests

Run the checks from the repository root.

```sh
make check-zypernet check-p2d check-play check-p2codec check-p2picture check-p2share check-p2sound check-p2pad
make -C diatom all stub
make -C diatom check-player2 check-samebuttons check-copies
P2CODEC_SIZES=1 make check-p2codec
```

The Chrome check compares the worker, canvas and fallback with original RGBA bytes.
It holds both video slots, sends a press and release, and checks both in shared memory before it releases the decoder.
It also checks recovery after a worker failure, picture changes, hidden tabs and independent sound.

The codec benchmark uses 600 synthetic frames per scene. These figures count video payload at 60 frames per second.
They exclude sound, protocol headers outside the codec, and network overhead.

| Scene | Previous kB/s | ZyperNet kB/s |
|---|---:|---:|
| NES still picture | 5.72 | 0.13 |
| NES moving box | 17.25 | 17.11 |
| NES scrolling layers | 1,052.53 | 54.91 |
| SNES scrolling layers | 57.95 | 54.91 |
| SNES RGB565 scroll | 191.12 | 162.51 |
| SNES 512 × 448 0RGB1555 | Different source resolution | 147.38 |

The last comparison has no equivalent baseline. The previous encoder reduced the resolution.
These tests do not measure touch-to-display latency or battery life on a handheld.

## Share Screen

[Share Screen](../../src/zystream/main.c) uses H.264, Opus and a browser video element.
[Capture](../../src/zycap/zycap.c) already skips repeated frames. Periodic refreshes keep the connection and privacy checks active.
The picture worker and RetroPad messages apply only to Player 2.

A future Share Screen change can use network feedback and suspend video for hidden viewers.
It must keep sound independent and request a fresh key frame on return.
Its shared encoder serves several viewers. One slow viewer must not reduce the frame rate for all viewers.
Keep the sharing indicator and private-screen controls active throughout.
