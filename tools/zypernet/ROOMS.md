# Nearby Games and Internet Room

The launcher uses the same Host and Join controls on six systems.
The current room has two seats. The host takes seat zero. The guest takes seat one.
The USB power role has no effect on those seats.

## Nearby Games

1. Select a game. Open **Details > Multiplayer**.
2. Choose **Two Handhelds** if the equipment list opens.
3. Choose **Host** on the first device. Choose **Join** on the second.
4. Select **Nearby Games** on both. Select the host's four digits on the guest.
5. Compare the separate eight-digit codes on both devices. Cancel if the codes differ.

For a hotspot, select **Hotspot** on the host. Join the network in the guest's Wi-Fi settings.
Then open **Nearby Games** on the guest. For a data cable, select **USB Cable** on both.

The guest sends one UDP probe each second on the local subnet.
The host replies with the nonce, its room number and its system ID.
The launcher lists up to four hosts. A missed refresh removes a room after about four seconds.
A one-time local ID binds each choice to the displayed host. An expired row cannot select another player.
The broker accepts a single TCP connection on port 56396. It checks the selected subnet.
The cable uses the known peer address on the USB network.

## Private internet test

The supplied [relay](relay.py) uses Python 3.9 or later. It starts on loopback by default.

```sh
python3 -B tools/zypernet/relay.py
```

Use `--bind` with the server's private IPv4 address for a network test.
The default TCP port is 56397. Restrict access to the test devices.
The relay has no public directory, accounts, operator authentication or abuse controls for a public deployment.
Run it on a trusted private network or VPN. The project does not supply a hosted service.

1. Choose **Internet Room** on both devices.
2. Enter the same server IPv4 address. Use `address:port` for a custom port.
   A test launcher can read the address from `ZYPERNET_RELAY`.
3. Give the guest the host's eight-digit room code. It expires after 90 seconds.
4. Enter that code on the guest.
5. Compare the new pairing codes over a separate trusted channel. Reject a mismatch.

The relay sees addresses, traffic size, timing and the initial room request in clear text.
It matches a single host to a single guest. It removes the room on use or expiry.
After `GO`, the two brokers establish their own TLS 1.3 channel and compare a channel-specific code.
The room number alone never authorizes a transfer. The launcher passes the invite through a private socket.
The relay forwards bytes with bounded buffers. It has no command to open an outgoing connection.
Neither device sends a library list. A host sends the game title only after both players confirm the channel.

## Nintendo DS

The [DS adapter](ds/README.md) uses DSperate's existing local wireless engine.
Both sides check the SHA-256 of the adapter and the cartridge.
The broker holds a matching raw file open on Linux. It processes ZIP files and transfers in 64 KiB blocks.
The cartridge limit is 512 MiB. Temporary RAM storage requires a further 192 MiB of available memory.
Both players approve a transfer. The guest verifies the staged bytes before starting.
Press **A** on both devices. Open the local wireless menu inside the game.
The game handles its own association, host selection and timing.

The two brokers wait for both local Diatom sockets before forwarding packets.
One Unix sequence packet carries one wireless record. TLS adds a two-byte length.
The radio transport keeps one pending frame in each direction. It uses no per-packet heap allocation.
An idle sender sends a zero length every five seconds. The core never receives this heartbeat.
Fifteen seconds without a complete record ends the link.
Each instance uses temporary saves, generated firmware and a separate virtual MAC address.
**MENU** opens Continue and Quit. A pause on one device can interrupt a time-sensitive game on the other.

A future core can supply its own packet validation and size limits through `zn_radio_profile`.
Reuse pairing, room selection, transfer approval and cleanup. Implement the console's own wireless semantics in its adapter.
The existing DS packet rules apply only to DSperate. PSP support needs its own adapter.

## Evidence and remaining tests

`make check-zypernet` covers room selection, expiry, the private relay, both transfer decisions, disconnect and packet validation.
`make zypernet-core-test` checks all six systems in an offline ARM64 Linux container.
The DS tests run two real emulator processes. They read peer button values from emulated ARM7 memory.
They cover direct discovery, the relay, a missing cartridge, disconnect and cleanup.
`sh tools/zypernet/ds/check.sh` checks ordinary frames and command, reply and acknowledgement traffic.

The tests use original test programs. They do not establish commercial game compatibility.
A separate paced socket-pair trial completed 579 of 580 command slots.
The missed slot occurred with a 13 ms start offset. The offset measures when the two processes started.
It does not measure network latency.

Test two physical handhelds with Wi-Fi, USB and a hotspot. Check the game lobby, stylus, audio, power and disconnection.
Measure delay and packet loss over a private wide-area connection before enabling an internet service.
DS games can miss their own reply deadlines even when a relay delivers every byte.
