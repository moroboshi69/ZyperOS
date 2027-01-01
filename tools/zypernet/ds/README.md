# Nintendo DS local wireless

Each handheld runs one Nintendo DS. The local game controls its own pad,
touchscreen, microphone, clock and two displays. The broker carries emulated
wireless frames only between paired players in the same room.

Use the game's local multiplayer menu after both games start.
This adapter direct-boots a cartridge on each console. It uses DSperate's
built-in FreeBIOS and generated firmware. It assigns each seat a different
virtual MAC address and player name. It does not use existing saves or states.
It does not boot the DS menu for Download Play or connect to internet game services.

## Build and test

Run the build from the repository root.

```sh
sh mk/build-dsperate-zypernet.sh --missing
sh tools/zypernet/ds/check.sh vendor/cores/dsperate_zypernet_libretro.so
```

The builder uses the local Linux ARM64 Ubuntu CI image if available.
Otherwise it builds an ARM64 Ubuntu image with GCC 13.3.
Set `ZYPERNET_DS_IMAGE` to select another local image for both commands.
The build checks the source archives, build tools and output by SHA-256.
The broker and adapter need no ENet, libslirp or global multiplayer server.

The build runs `radio-check.cpp` against DSperate's actual `MpTransport` interface.
It checks commands, both reply directions, empty replies, acknowledgements, invalid packets and disconnection.
The separate `check.sh` runs two independent DS consoles on a private socket pair.
It tests both the interpreter and the ARM64 JIT.
The original ARM7 program in `probe.s` transmits button changes and reads the other console's reply from the emulated receive FIFO.
The check reads the received value, count and local value at addresses
`0x02100000`, `0x02100004` and `0x02100008`.
A second program in `association.s` starts a client on association ID 1.
The two ARM7 programs run concurrently during each frame.
The parent counts successful commands. The client counts commands and acknowledgements.
These tests do not measure hardware performance or compatibility with commercial games.

## Core interface

After `retro_init`, call `bool retro_zypernet_radio(int fd, unsigned player)` before `retro_load_game`.
Use a connected Unix `SOCK_SEQPACKET` descriptor and a zero-based player number.
The core owns the descriptor only after success.
It closes the descriptor on unload or deinitialization.
Check `bool retro_zypernet_radio_alive(void)` during play and pauses.
It does not consume packets. The core requires the full path to an uncompressed `.nds` cartridge.

Each socket message contains one 16-byte header and an optional DS frame.
Integers in the header use network byte order.

| Bytes | Field |
|---|---|
| 0–1 | ASCII `DS` |
| 2 | Version 1 |
| 3 | 0 data, 1 command, 2 reply, 3 acknowledgement, 4 radio on, 5 radio off |
| 4 | Sender seat |
| 5 | Destination seat for a reply, 255 for the room |
| 6–7 | Association ID, 1 to 15 for a nonempty reply, otherwise zero |
| 8–15 | Emulated DS radio time in microseconds, zero for radio on and off |

The current room supports two seats. The header reserves seat numbers 0 to 15.
The sender of a command can be either player. Only that sender gets the reply.
A zero-length reply with association ID zero means the client has no slot in this command.
The broker forwards timestamps unchanged. Zero is valid.
The Wi-Fi engine synchronizes the client's clock during association.

A DS frame includes its original 12-byte transmit header.
The maximum size is 2048 bytes, or 1024 for a reply.
Ordinary receives and early checks never block.
Command waits share one frame deadline.
Each command discards old replies. The radio still checks for available replies after the deadline without waiting.
Diatom controls presentation speed. The core checks the radio between 1 ms slices of emulated time while the radio runs.
