# ZyperNet 1

[A browser as a guest](STREAMING.md) uses streaming for six systems. N64 games can stream the GPU picture to the phone during play.
[Nintendo DS on a phone](ds/web/README.md) runs a second console in the browser.
[Multiplayer](MULTIPLAYER.md) describes the launcher, Diatom and broker.
[Rooms](ROOMS.md) covers nearby discovery, the private internet relay and the [DS radio](ds/README.md).
The standalone lab below exercises the shared-console protocol separately.

## Shared console

Two handhelds run the same game. The host controls P1 on both machines.
The guest controls P2 on both machines. Each machine draws its own video and plays its own audio.

**Status.** This experiment includes a [C library](../../src/zypernet/zypernet.h) and a [standalone lab](lab.c).
The launcher and Diatom do not start the shared-console lab. The lab needs an active IP link and two trusted peers.
It accepts FCEUmm, Snes9x 2010 and ParallelN64.
The normal build excludes the shared-console lab.

## What Cheetah contributes

The [PurrNet repository](https://github.com/PurrNet/PurrNet) describes Lion.
[Cheetah](https://purrnet.dev/docs/cheetah/how-it-works) runs the same simulation on each machine.
Each tick uses inputs from each player. A client can predict a missing input and replay a tick after a correction.
[Cheetah settings](https://purrnet.dev/docs/cheetah/multiplayer/settings) also allow input delay.

The [Cheetah runner](https://github.com/PurrNet/Cheetah-Unity/blob/193a1333e661e4f331215b88380768034d75d1ec/Runtime/PurrRunner.TickRate.cs)
sets the tick rate for the match.
Its [input adapter](https://github.com/PurrNet/Cheetah-Unity/blob/193a1333e661e4f331215b88380768034d75d1ec/Runtime/PurrRunner.Input.cs)
samples controls separately from the display.
Its [network adapter](https://github.com/PurrNet/Cheetah-Unity/blob/193a1333e661e4f331215b88380768034d75d1ec/Runtime/Transports/PurrManagerNetwork.cs)
can use unreliable messages. ZyperNet defines its own wire format. It uses no PurrNet code or service.

A ZyperNet tick means one emulated frame. The [libretro contract](../../diatom/src/libretro.h) defines this step as one `retro_run()` call.
The core decides how many CPU cycles belong to that frame. A dropped picture still counts.
The two physical CPUs can run at different speeds. Both cores must apply the same two controller masks to the same emulated frame.
The game must also start in the same state and produce the same results from the same inputs.

## How to run the tests

From the repository root, run the native check.

```sh
make check-zypernet
```

The [test peer](test.c) checks each byte of the hello, controller masks, input order, transfer errors, and lost connections.
It compares each mode with an independent simulation.
It also checks early, late and mixed delivery, failed snapshots, corrections across checkpoints, and different RAM values.

The [core test](cores.py) needs a local ARM64 Ubuntu CI image, FCEUmm, Snes9x 2010, ParallelN64 and two multiplayer adapters.
Build the browser module with `sh mk/build-dsperate-wasm.sh --missing`.
Build the adapters with `sh mk/build-mgba-zypernet.sh --missing` and `sh mk/build-dsperate-zypernet.sh --missing`.
Set `ZYPERNET_HINT_CORES` to the directory with the ordinary ARM64 mGBA and DSperate cores to include the multiplayer signal tests.
The test checks both file hashes before it runs Diatom. Without this option, Diatom uses a test core for those events.
Build ParallelN64 with `sh mk/build-parallel-n64.sh`. Set `ZYPERNET_N64` to select a specific build with the required checksum.
Use `ZYPERNET_MGBA` and `ZYPERNET_DS` to select individual adapter files for a test.
Build the single player's mGBA, which the Game Boy tests start before and after a match, with `sh mk/build-mgba-bridge.sh`.
Set `ZYPERNET_MGBA_ALONE` to select that file.
The script verifies both adapter checksums against the build scripts.
It reads the NES and SNES pins from [fetch-vendor.sh](../../mk/fetch-vendor.sh).
It uses the main worktree's `vendor/cores` by default. Set `ZYPEROS_VENDOR` to select another vendor directory.
Use your local image tag in the command below.

```sh
ZYPERNET_IMAGE=zyperos-ubuntu-ci:e1f89d9ab0ee make zypernet-core-test
```

The test uses Docker with no external network. It starts two processes on loopback.
[Original test cartridges](roms.py) read both controller ports.
The [N64 cartridge](n64/rom.py) reads both controllers through SI and PIF.
It checks independent stick positions, C buttons and digital controls in RAM.
The tests also compare equivalent byte orders, ZIP files and a transfer with approval.
The [session tests](check.py) compare both peers and both modes for 180 ticks.
They force two ticks of late input in rollback mode.
They also compare a ZIP with its raw game and check the original files after play.
Two 65-tick tests exercise SDL input, pacing, audio and rendering on a memory surface.
Four tests reject a host refusal, a guest refusal, a mode mismatch and a wrong certificate.

## Developer play session

Build the lab on each machine. The build needs a C compiler, pkg-config, OpenSSL 3 or later, SDL2, zlib and liblzma.

```sh
make zypernet-lab
```

Use identical local builds of the core. Each machine needs a compatible native library.
A Linux ARM64 core cannot run in the macOS lab.
Use a trusted test game that supports two controllers. The lab starts fresh and discards progress.

1. Connect both machines to the same Wi-Fi network or USB Ethernet link.
2. Make a temporary identity on each machine in a separate private directory.
3. Exchange only the public certificates over a trusted channel.
4. Check each certificate fingerprint on both machines.
5. Keep each private key on its own machine.

The following command makes a short test identity. Use different names for the two peers.

```sh
umask 077
openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj /CN=host -out host.pem -keyout host.key
openssl x509 -in host.pem -noout -fingerprint -sha256
```

Use `join` in place of `host` for the guest identity.
The example uses the host address `192.168.1.12` and a free TCP port.
Both commands use the same host address. The host binds only that address.
The guest uses `-` if it has no ROM.

```sh
# P1
build-native/zypernet-lab host 192.168.1.12 56410 host.pem host.key join.pem nes ./fceumm_libretro.so ./game.nes delay play
# P2
build-native/zypernet-lab join 192.168.1.12 56410 join.pem join.key host.pem nes ./fceumm_libretro.so - delay play
```

For SNES, use `snes`, `snes9x2010_libretro.so` and a matching cartridge.
The handheld launcher selects `delay` for all six systems that synchronize input.
The NES and SNES lab and the standalone Diatom interface also support `rollback`.
For a rollback test, select `rollback` on both machines. The two modes use the same controller mapping.

| Control | Keys |
|---|---|
| Direction | Arrow keys |
| A, B | X, Z |
| X, Y | S, A |
| L, R | Q, W |
| Start, Select | Enter, Backspace or right Shift |
| End the session | Escape |

For N64, use `n64`, `parallel_n64_libretro.so` and `delay`.
The lab maps Z and A to N64 A and B. E controls the Z trigger.
Use the arrows for the stick. Hold Shift to use the D-pad.
I, J, K and L control C up, left, down and right.

The lab also reads SDL controller 0. It does not use the handheld button maps.
If the ROMs differ, the host sees the local path, size and SHA-256.
The guest sees the size and SHA-256 after the host approves.
Both players must type `yes` before the transfer. Any other reply ends setup.
Send only a game that you can share. A guest with a modified program can keep any bytes it receives.

## Wire format

Each connection carries one session. All multibyte integers use big-endian encoding. Only the N64 axes use signed values.
The [transport](../../src/zypernet/peer.c) uses [TLS 1.3](https://www.rfc-editor.org/rfc/rfc8446) over TCP with `TCP_NODELAY`.
It checks the exact peer certificate on each side. It disables early data and session tickets.
It accepts loopback, private and link-local IPv4 addresses.
Each read takes exactly the specified number of bytes. TCP packet boundaries have no meaning here.

The connection has a 10-second deadline for each connect or TLS handshake.
The host waits up to 120 seconds for a guest. Each setup transfer allows 120 seconds.
Each play transfer allows five seconds. A local prompt reads standard input until a reply or end of input.
A timeout, disconnect, wrong message, core error or different checksum ends the session.
Neither peer continues alone. A new session starts with a new connection.

### Setup

Both peers first send 72 bytes. Then both read 72 bytes.
Every field must match except the port. The peer must own the opposite port.

| Offset | Bytes | Value |
|---|---:|---|
| 0 | 2 | ASCII `ZN` |
| 2 | 1 | Version 1 |
| 3 | 1 | Host 0 or guest 1 |
| 4 | 1 | NES 1, SNES 2, GBA 3, GB 4, GBC 5 or N64 7. DS uses ID 6 on its separate radio path. |
| 5 | 1 | Delay 1 or rollback 2 |
| 6 | 1 | Two ports |
| 7 | 1 | Two ticks of delay or prediction |
| 8 | 32 | SHA-256 of the local core binary |
| 40 | 32 | SHA-256 of the settings profile |

The lab hashes the ASCII string `zn-lab-1 defaults joypad joypad cold L N` without a final zero.
Replace `L` with 1 for SDL or 0 for a scripted run.
Replace `N` with the decimal frame count or 0 for open play.
The digital profiles use default core options, two standard controllers and no prior saves.
The N64 lab replaces `defaults` with `angrylion-cxd4-2` and draws in software.
Diatom hashes `diatom-zn-3 PROFILE joypad joypad cold W`, where `W` is the number of warm-up frames.
`PROFILE` is `defaults`, or for the N64 `glide64-hle-1` on a device with a GPU and `angrylion-cxd4-2` on one without.
Both players use the [same rendering and controller settings](../../src/zypernet/n64.h).
The N64 profile uses two controllers, no Controller Pak and a two-frame input delay.

The host next sends a four-byte ROM length and the 32-byte SHA-256 of the exact cartridge bytes.
The digital profiles accept up to 32 MiB.
N64 accepts 4 KiB through 64 MiB in complete 32-bit words.
The loader converts .z64, .v64 and .n64 data to big-endian format before hashing.
The conversion uses a private buffer. The original file stays unchanged.
The separate [Nintendo DS transport](ROOMS.md#nintendo-ds) accepts 4 KiB to 512 MiB.
The lab accepts local .nes, .sfc and .smc files.
For a local ZIP, [Diatom](../../diatom/src/zip.c) selects the largest member and checks its CRC.
Only the selected cartridge bytes enter the protocol. Neither peer sends a path, archive, save, BIOS, core or library index.

| Step | Sender | Content |
|---|---|---|
| 1 | Guest | One byte. `01` means match. `02` means missing or different. |
| 2 | Host | After `02`, send `03` to offer or `05` to decline. |
| 3 | Guest | After `03`, send `04` to accept or `05` to decline. |
| 4 | Host | Only after `04`, send exactly the advertised byte count. |
| 5 | Guest | After a local match or a successful recheck, send `06` and the 32-byte ROM hash. |
| 6 | Both | Load the game and send ASCII `R`, the four-byte frame rate and a 32-byte starting RAM digest. |

The host checks the returned hash. A failed transfer cannot replace an existing game.
The guest stores received bytes in memory. FCEUmm requests a path.
On Linux the lab supplies an anonymous RAM file through `/proc/self/fd`.
Other systems use a file in a private temporary directory until the core returns from loading.
An abnormal exit on those systems can leave that file. The lab reports cleanup failures on normal exit.

Each side rounds the core's frames per second times 1,000,000 to the nearest integer.
Both peers check the complete `R` message before frame zero.
In the lab the digest is SHA-256 of two consecutive 32-byte fields.
The first field is SHA-256 of system RAM. The second is SHA-256 of save RAM, or 32 zero bytes if absent.
Diatom's digest is the [32-byte sum](../../src/zypernet/compare.h) of both memories, whole before the first frame.
From then on it adds one sixtieth of each memory after each frame, so an interval covers every byte.
A byte that stays different shows at the next checkpoint or the one after it.
A whole pass over the 8.7 MB of a Nintendo 64 in one frame would stop the game each second.
Raw save states can contain process-specific values. They stay local.
Equal RAM digests cannot prove equal CPU registers, mapper state, video, audio or clocks.

### Gameplay

Each peer sends one input per new frame. The receiver knows the next target frame and message size in advance.

| Offset | Bytes | Value |
|---|---:|---|
| 0 | 1 | ASCII `I` |
| 1 | 1 | Sender port |
| 2 | 4 | Target frame, starting at 0 for rollback or 2 for delay |
| 6 | 2 | Complete RetroPad mask |
| 8 | 8 | N64 only. Four signed 16-bit axes in left X, left Y, right X, right Y order. |
| 8 or 16 | 32 | Only on target frames 62, 122, 182 and every 60 frames thereafter |

N64 uses the `0x3FFB` RetroPad mask. SELECT modifies the local mapping.
Each axis ranges from −32767 to 32767. Right and down use positive values.
The receiver rejects −32768. The right stick operates the C buttons.
The N64 record has 16 bytes, or 48 bytes with a digest.
Digital profiles retain the original 8 and 40 bytes.

The message `49 01 00 00 00 02 00 08` means P2 holds Start on frame 2.
The [existing controller profiles](../../src/zypernet/launcher/seats.c) allow `0x01FD` for NES and `0x0FFF` for SNES.
A zero mask releases all buttons. Reject unknown bits, duplicate frames, gaps and the wrong port.
All core polls during a frame read the same pair of masks. The counter stops before wraparound.

**Delay.** At frame F, send the local mask for F + 2.
Frames 0 and 1 use neutral controls. From frame 2, wait for both masks for F.
Run F exactly once. This adds about 33 ms of input delay at 60 Hz.

**Rollback.** At frame F, send the local mask for F.
Use all available inputs in order. Predict a missing remote mask from the last confirmed mask, initially zero.
Save the local state before each prediction. Allow at most two unconfirmed frames.
Wait for the oldest missing input before a third prediction.
On a wrong guess, restore the state before that frame. Run through the last predicted frame again.
Reuse the original local samples. Replace later predictions and snapshots.
Suppress sound and display output during replay. A player can still hear a sound from an earlier wrong guess.

**Checks.** Both peers calculate a digest after every 60 frames. Replay replaces a speculative digest.
Frame 62 carries the digest after frames 0 through 59. Both peers know the actual inputs for those frames by then.
This leaves time for correction without a separate network round trip.
At 60 frames per second, each player sends 480 bytes of digital input or 960 bytes of N64 input per second.
Checks add 32 bytes per second on average.
These counts exclude TCP, IP, TLS, link overhead, setup and any ROM transfer.
Rollback needs two local state buffers and extra CPU time for replay.

**End.** For a planned stop, both peers read all outstanding input messages.
Each sends ASCII `F`, the four-byte frame count and the final RAM digest.
Both compare all 37 bytes. A unilateral exit closes the connection immediately.

## Handheld integration and further tests

- Test real Wi-Fi, USB Ethernet, cable removal and stalled links. Measure input delay, audio gaps, battery use and frame time.
  Compare rollback cost with the frame budget on the slowest device.
  Validate each core and cartridge type separately, especially games with real-time clocks or extra hardware.
- For more players, negotiate a new version with an explicit port ownership table.
  Wait for each active port on a confirmed frame. Test the core's multitap support first.
- For internet play, measure jitter and TCP loss stalls before choosing a transport.
  Evaluate authenticated datagrams with recent input history and acknowledgments.
  Reconnection and late joins remain future work.

## Common module for all cores

The launcher and broker read [the same profiles](../../src/zypernet/profiles.h).
Each entry selects a wire ID, system tag, cartridge extensions, adapter and transport.
Diatom keeps the emulator-specific interfaces. The broker owns the connection and the room.

| Mode | What ZyperNet carries | What the core controls |
|---|---|---|
| Shared console | Ordered controller samples and periodic checks | One emulated machine per peer, with the same state and inputs |
| Linked consoles | Both inputs for the linked pair | Each peer simulates both linked consoles and draws one side. Two GBA consoles have [a thread each](MULTIPLAYER.md#two-gba-machines) |
| Remote controller | Guest input and optional audio and video from the host | Only the host runs the game |
| Native network | Packets between approved peers | The original console or game's network rules |

The launcher runs shared consoles, linked pairs and DS wireless through Diatom. The server of the browsers uses ZyperNet video pacing in the third mode.
For [Game Boy Link Cable](../../src/zypernet/launcher/link.h), a transfer can occur inside a frame.
Games can use different saves or compatible cartridge editions. A shared RAM check would reject a valid link.
With [a browser as the guest](../../src/zypernet/launcher/browser.h), a phone can control the host without a local ROM.
Apply exact content and RAM checks only where the mode requires them.

Keep Wi-Fi, hotspot and USB setup in the existing device services.
ZyperNet selects the connection and owns authentication, consent, connection loss and cleanup.
Core adapters report what each machine can do. The shared module selects the features that both peers support.
Use rollback only for cores that pass restore, replay and timing tests.
Keep player IDs, controller ports and USB roles separate.

The older saved Game Boy Link Cable flow still uses its own Gambatte adapter.
Keep its compatibility, pause, recovery and save tests during migration.
