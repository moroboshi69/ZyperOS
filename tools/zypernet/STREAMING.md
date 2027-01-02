# A second player in a browser

ZyperNet has one server and one page for a browser, for every system: [web.c](../../src/zypernet/web.c) and [the page](../../res/web/play/play.js).
For NES, SNES, N64, GB, GBC and GBA, [stream.c](../../src/zypernet/stream.c) sends the picture and the sound of the game.
Only the handheld runs the game. The phone receives the picture and sound that the player selects.
This mode needs no ROM on the phone.
NES, SNES and N64 share one console. GB, GBC and GBA send the linked second console's video and sound.
Nintendo DS uses the [radio adapter](ds/README.md). A [browser guest](ds/web/README.md) runs one DS locally.
The handheld sends the approved game once. During play the devices exchange wireless packets.
Share Screen remains a separate spectator session.

## Browser display

When video is available, the screen button opens one menu. Its first group applies to every system.
The game always keeps its aspect ratio.

| Display | Controls |
|---|---|
| Standard | The pad stays under or beside the picture. This is the default. |
| Overlay | The pad appears over the larger picture at 45% opacity. Pressed controls light up. |
| Screen Only | The virtual pad disappears. The header stays visible. Keyboard and available controller input still work. |

A touch that starts on a visible button controls the pad until release.
Other touches can use the lower DS screen. The second group selects the DS layout and swaps the screens.
Changing the DS layout releases the stylus without releasing a held pad button.
The MIC button sends simulated noise to the DS. It never records the player's voice.

## Nintendo 64 controls

A phone can join a running N64 game with hardware rendering.
Open **MENU > Game > Multiplayer > Phone or Computer**.
The phone can show the game and send controller input. The handheld keeps its current renderer.
**X > Details > Multiplayer > Phone or Computer** starts a separate ParallelN64 session.
The handheld uses Glide64 at 320 × 240 when GPU rendering is available.
Two-handheld matches keep their fixed software profile.

The [game capture worker](../../diatom/port/gles_stream.h) uses the [ZyperNet capture ring](../../src/zypernet/capture.h).
Diatom copies only the game texture into a free slot before it releases that texture to the core.
The worker owns a separate graphics context. It reads the newest complete picture and converts RGBA to XRGB.
No panel overlays enter the phone picture. A busy worker or full browser window can skip a picture.
The phone receives up to 30 pictures per second. Its controller messages do not wait for a picture.
A capture failure leaves controls and sound available.

| N64 control | Touch | Keyboard | Standard browser gamepad |
|---|---|---|---|
| Analog stick | Drag the stick. Release to center. | W, A, S, D. Hold Shift for fine movement. | Left stick |
| D-pad | Press a direction. | Arrow keys | D-pad |
| C up, left, down, right | Yellow arrows | I, J, K, L | Right stick |
| A, B | A, B | X, Z | Bottom, left face buttons |
| Z | Z | Space | Either trigger |
| L, R | L, R | Q, E | Left, right shoulder buttons |
| Start | START | Enter | Start |

The browser must expose a standard gamepad mapping. Some browsers restrict gamepad access on HTTP.
Players can steer and press buttons together. Release the virtual stick to return it to the center.

## Streaming settings

These settings apply to the six streamed systems when video is available.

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

The [page](../../res/web/play/play.js) connects to `/play/ws`.
The server accepts the page's own origin only. Then it asks for the code's key or the PIN, where the host's way has them ([door.c](../../src/zypernet/door.c)).
On Wi-Fi the QR code carries a 128-bit key, and the PIN for a person who types the address has four digits. Five wrong PINs in all close it until the next session.
The handheld's own hotspot and the USB cable ask for neither.
The server sends no video until the guest requests it.

- `V` and byte 0 stop video. Byte 1 starts it with a complete picture.
  The receiver acknowledges any picture already in transit. The sender finishes a partially transmitted WebSocket message.
- `U` and byte 0 or 1 control sound independently. Diatom skips the mono mix when no guest listens.
- `P` carries the two-byte little-endian controller mask for the five original systems. The page sends changes immediately.
  While a player holds buttons, it repeats the mask every 100 ms.
- The N64 status includes `"n64":1`. With `"picture":0`, the browser hides the picture switch and display modes.
  The browser loads [the N64 pad](../../res/web/play/n64.js) only for this profile.
  Its seven-byte `J` packet contains a 16-bit digital mask and signed 16-bit stick X and Y values, all little-endian.
  Each axis ranges from −32767 to 32767. Negative values mean left or up.
  The page sends changes immediately and repeats the visible controller state every 100 ms.
- `A` carries the four-byte little-endian picture number. The server allows two outstanding pictures per guest.
  A `K` requests a fresh picture after a decoder error.
- WebSocket ping and pong check idle connections. A lost controller releases its buttons.
  The server also drops a stalled video connection after five seconds without picture progress.

## Picture and input

The [pace](../../src/zypernet/framepace.h) measures the time from a picture submission to the browser acknowledgment.
It includes network time, decoding and drawing.
Each guest gets an independent interval of half the smoothed time for its two picture slots.
The policy checks the clock before encoding. The server takes the newest available picture when the guest can accept it.
The emulator keeps its original speed. Audio and buttons do not wait for the video interval.

The [codec](../../src/zypernet/codec.h) skips identical pictures.
It selects simple palette differences or 16 × 16 block motion according to the picture changes.
For a complete picture it can use the smaller of two lossless compression results.
It preserves the dimensions of the supplied frame, including high-resolution and interlaced SNES pictures.
Version 3 of the shared buffer holds 640 × 480 pixels.
A larger N64 mode switches to controls and sound only. Diatom never reduces the picture to fit.
The browser advertises video demand separately from sound and input.
A low-priority worker handles compression while the socket thread handles input.
It uses a palette, RGB565, 0RGB1555 or full RGB according to exact color matches.
A true-color picture that needs full RGB can cost more time and bandwidth.

The [decoder](../../res/web/play/decoder.js) processes frames in order in a Web Worker.
A browser that cannot run the worker uses the same decoder on the main thread.
The canvas keeps the source pixels. The page scales the display to fit the available screen.
The physical display can show fewer pixels than the source.

The server reads controller messages before sending pending media. Socket input wakes the server immediately.
The [shared memory](../../src/zypernet/gameshare.h) keeps short presses until the next game poll.
Multiple presses of the same button between two polls count as one.
Diatom still publishes its latest picture in shared memory, even with Picture off.
This lets a guest turn the picture back on while the game stays paused.

## Tests

Run the checks from the repository root.

```sh
make check-zypernet check-zypernet-stream check-play check-zypernet-codec check-zypernet-picture check-zypernet-share check-zypernet-sound check-zypernet-pad
make -C diatom all stub
make -C diatom check-guest check-samebuttons check-copies
ZN_CODEC_SIZES=1 make check-zypernet-codec
```

The N64 checks cover the button and stick mapping, both orientations, controller-only mode and video.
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

The [browser sender](../../src/zystream/main.c) negotiates an encrypted WebRTC data channel for lossless XRGB.
The handheld build links usrsctp. A host build uses it when pkg-config finds it.
The browser receives independent LZ4 blocks in ordered chunks of up to 16 KiB.
It acknowledges a complete image after drawing it. Each viewer can hold one image.
The next capture uses the latest approved picture. No image depends on an earlier one.

Each viewer starts with H.264 video on the ordinary WebRTC track.
It changes to lossless images only when its link carries nearly all the pictures of the capture.
The sender finds that out by a trial beside the video, [way.h](../../src/zystream/way.h).
A trial sends the first 16 KiB of an image, then twice as much each time, and then a whole one.
Each part must be acknowledged within one picture's period. The browser does not show a part.
Lossless images that take longer than 1.11 periods for one second bring the video back.
The next trial follows after 3 seconds. The wait doubles after each failure, up to 60 seconds.
Both kinds carry a time on the same 90 kHz clock, and the page shows the newest one.
The privacy card and the hidden page have the same rules in both kinds.

The fastest visible viewer sets the capture rate.
A heavy game reduces the requested rate without changing the pixel dimensions.
Hidden viewers stop video delivery. Audio still needs regular checks of the sharing indicator.

The DRM capture process uses the same ZyperNet ring as Diatom.
It polls native fences alongside privacy messages. A change of reader, sign or screen can invalidate a pending capture.
The existing CPU path supports framebuffer displays and drivers without native fences.
The browser only receives a signed picture or a privacy card. Audio uses Opus.
The phone controller page never requests the panel capture.

Browsers without a data channel or `requestVideoFrameCallback`, and direct TV casting, keep H.264 video.
This compatibility mode can change colors and reduce resolution.
The [ZyperNet rate policy](../../src/zypernet/rate.h) applies to the TV's stream.
A browser's H.264 has a bit rate of its own, [bits.h](../../src/zystream/bits.h).

### Network feedback

| Sender | Reduce video rate | Recover video rate |
|---|---|---|
| Browser | At least 10% of 20 packets or more lost, twice within a second, or a round trip 100 ms above its best | At most 2% lost and a round trip less than 50 ms above its best |
| TV | Round trip above 150 ms or more than 12 pictures waiting | Round trip below 100 ms and fewer than 6 pictures waiting |

These thresholds are initial tuning choices.
The browser sender reads the [RTCP receiver reports](https://www.rfc-editor.org/rfc/rfc3550#section-6.4.1) for each video stream after SRTCP authentication.
Reports must advance through packets that this viewer actually received or could receive.
The TV sender uses timed reports and picture acknowledgments.
When timing data expires, current TV acknowledgments can still show a full or empty queue.

For the TV, one second of sustained congestion selects half the requested frame rate, rounded up.
Three seconds of healthy feedback restore the requested rate.
A gap above three seconds clears the evidence for a rate change.
Neither sender waits for these intervals to send media.

For a browser the sender lowers the bits first, to 85% of what arrived.
One loss alone does not count, as a good link can break off for a moment.
After that it adds 8% each second, and 2% each second near the rate that was too much before.
A try that fails doubles the wait for the next one, from 3 up to 60 seconds.
Below half the whole rate every second picture is left out.
Three steps down by the round trip alone, with no shorter one between, mean a longer path: its time is the new best.

The browser sender shares one H.264 encoder among viewers at the same rate.
Two rates need two encoders and can increase CPU and memory use.
The sender selects the newest available source picture before compression.
It keeps the H.264 reference pictures for each rate independent.
When a viewer changes rate, the new stream starts for that viewer with a keyframe.
The TV uses one encoder through both rate changes.

### Visibility and latency

The [Watch page](../../res/web/watch/watch.js) receives a random token in the successful offer response.
A same-origin POST to `/picture` carries that token, a sequence number and 0 for hidden or 1 for visible.
The token controls only that viewer's video. It stays out of URLs and logs.
The server ignores stale visibility changes. The browser keeps the audio connection open.
On return, the viewer receives a fresh keyframe. An active viewer still gets the periodic refresh on a static screen.
The page and its control messages use the existing local HTTP service. Use a trusted network.

Both senders read the capture's privacy state before they process audio.
They handle sound before video. Each turn can send one RGB chunk per viewer and encode one H.264 picture.
A new privacy card takes priority over the video rate limit.
The browser sender stops both video encoders when no visible viewer needs them.
Capture can continue for audio and privacy checks.

### Checks

```sh
make check-zystream check-watch check-zycast check-zycast-bytes
make check-zycap check-zycap-sign check-share-private check-screenshare
```

The tests cover mixed viewer rates, stale reports, hidden tabs, independent sound, delayed visibility requests and privacy transitions.
The simulated TV holds acknowledgments and measures the resulting picture timestamps.
With usrsctp, `make check-watch` also compares all 307,200 pixels of a 640 × 480 frame in Chrome.
Linux with Mesa runs the offscreen capture checks in `make check-zypernet` and `make -C diatom check-zypernet`.
On a DRM handheld, `zycap-gpu-check --dma` tests native fences with synthetic DMA buffers.
Use `gpu-stream-test --measure` with `EGL_PLATFORM=surfaceless` to time game texture copies.
These checks do not measure touch-to-display latency or frame pacing in a real game.
