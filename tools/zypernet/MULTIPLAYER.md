# Multiplayer

The launcher uses one menu. ZyperNet manages a session between two handhelds.
Diatom runs the game. The phone uses the Player 2 page.

| What the players have | Where to start | How the game runs |
|---|---|---|
| Two handhelds and one Wi-Fi network | Host and Join, then Nearby Games | Each runs its own copy. |
| Two handhelds and no router | Host starts a hotspot. Guest joins it in Wi-Fi settings. | The same nearby session uses that network. |
| Two handhelds and a USB data cable | Host and Join, then USB | USB power direction does not assign a player. |
| A guest without a selected game | MENU > Connections > Multiplayer | The guest checks its library after pairing. |
| A phone or a computer on NES, SNES, GB, GBC or GBA | Phone, then the Player 2 page | Browser controls P2. Wi-Fi, hotspot and USB network availability depend on the device. |
| One USB controller | Controller | P1 uses the handheld. P2 uses the controller. |
| One handheld and a game that takes turns | Take Turns on NES or SNES | Both ports read the same buttons. |
| Two existing saves or compatible GB and GBC editions | Link Cable in a supported game | The existing Gambatte link keeps separate saves. |
| Two handhelds with a Nintendo DS game | Two Handhelds, then Host and Join | Both players open local wireless in the game. |
| A handheld and a browser for Nintendo DS | Phone or Computer, then Wi-Fi, hotspot or USB | The host approves the game copy. A WebAssembly worker runs the guest DS. |
| Two handhelds on separate networks | Internet Room and a private relay | The host shares a single-use code. Both players verify a second code. |
| A spectator | Share Screen | The viewer has no input. |

## Starting a game

Open Multiplayer from game details or the Game tab. Choose the equipment first.
The note under the selected row explains the effect. B returns to the previous choice.
During solo play, the launcher keeps the running game paused while it checks the selected connection.
Two handhelds reach the code comparison stage before the launcher asks about a temporary match.
A DS phone guest must connect and request the game first.
**Continue** on that question never confirms a code or authorizes a transfer.
Canceling setup leaves the solo game in the game menu.

The launcher waits for a verified session before it requests a stop.
It keeps the same broker, network and temporary directory across the save.
A failed save or stop cancels the new start and releases the connection.
The launcher checks for a broker disconnect again after the save.

The streaming modes for GB, GBC and GBA need the linked core before a browser can join.
The launcher checks Wi-Fi, starts the selected hotspot or waits for the USB network before it asks about the match.
It passes that connection to Player 2 after the save. A USB controller must still be present at confirmation.
The separate Game Boy Link Cable route checks for its adapter or cable before it offers a core restart.
For NES and SNES, an extra controller or a phone can still join the running game.

For two handhelds, follow these steps.

1. The host selects a game. The guest selects a game or joins from Connections.
2. Follow the host’s guest instructions. From **MENU > Connections > Multiplayer**, choose **Nearby Games**, **USB Cable** or **Internet Room**.
   Compare the eight digits on both screens. Accept only if both screens match.
3. The broker checks the core and game. It can find identical bytes under another name.
4. If the guest needs a copy, the host and guest approve separately.
   Send only games that you have permission to share. No save, BIOS or core travels with the game.
5. The guest verifies the copy. Both sides must pass the checks before play.
   Hold MENU and START to leave a shared session.

## What runs on each side

NES and SNES map P1 and P2 to one console on each handheld.
GB, GBC and GBA use the linked mGBA core. Each handheld runs both machines
and presents its own side. A browser gets P2 video and sound from the host.
Both players use the same game in these fresh sessions.
No peer video travels between handhelds.

The broker stages the selected game in a private directory. A match uses temporary saves.
Normal saves and resume files stay separate. Cancellation and disconnect remove the session files.
The default single-player cores stay in place. The saved Game Boy Link Cable flow remains separate.

Nintendo DS runs one console on each device. Each player controls both screens and the stylus on their own handheld.
The broker sends the game's local wireless frames. The game runs its own multiplayer lobby.
The current room has two seats. This mode excludes Download Play and Nintendo online services.
The guest browser never asks for a local cartridge. The host approves the transfer before any cartridge bytes leave.
The DS lobby says **Devices Connected**. The game starts after two seconds.
Either handheld can press A to skip the wait. B cancels before launch.
Each player must still open local wireless in the game.
The handheld shows one reminder after the first visible frame. **MENU** retains the reminder.
The browser shows its reminder until the first input or the end of the display period. **Screens** retains it.
The first touch still reaches the game.
See [Rooms](ROOMS.md) for connection paths, pairing and timing limits.

## When A friend can play appears

The toast gives a way into **Multiplayer**. It never announces a connected player.
**MENU** selects the row while the toast shows. **A** opens the choices.

| Evidence | Systems | What the launcher accepts |
|---|---|---|
| Library | All six | The stored number of players permits two. Examples include `2`, `1-4` and `2+`. |
| Cartridge | SNES | The original Fetch filename and cartridge header check still works without metadata. |
| Live core | GBA | Ordinary mGBA starts a transfer in multiplayer serial mode. |
| Live core | Nintendo DS | Ordinary DSperate reports a local host beacon or an association. |

Diatom polls the optional `retro_zypernet_multiplayer` export on the emulation thread.
Only ordinary resident games can send the one-line `MULTIPLAYER` event.
A request can precede a connection. The event carries no game title, address or player data.
Generic pad reads, GB and GBC printer traffic, idle GBA serial modes and ordinary DS Wi-Fi traffic do not qualify.
Library metadata can be wrong. Some titles have no record. Keep the menu available in either case.

The launcher waits for a visible game frame and a free notice queue.
It allows one four-second toast per run and two per system on a handheld.
The device stores a count per system. SNES retains the original `p2.hint` setting.
Opening the game's Multiplayer menu stops reminders for its system.
The toast starts no session and never accepts a transfer.

Run `make -C diatom check-multiplayer` for the event tests.
Run `make check-resident check-db check-zypernet` for the launcher checks.

For a full desktop run, build the launcher with `make native`.
Run `make -C diatom check-multiplayer` and then `python3 -B tools/zypernet/hint-desk.py`.
The test starts the real launcher and Diatom on a temporary card with a test core.
It checks both event types, library hints, the Fetch fallback, MENU focus and suppression across launches.
Run `python3 -B tools/zypernet/pause-desk.py` to check cancellation and missing connections in the paused game.
The test checks that the original game continues without a reload.

## Checks

Run `make check-zypernet` for protocol, broker and launcher tests.
Run `make zypernet-core-test` with the ARM cores for the Diatom checks.
The tests use original test programs. Test actual games, USB role changes,
hotspot recovery and frame timing on two handhelds before release.
