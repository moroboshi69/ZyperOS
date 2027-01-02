# ZyperNet multiplayer

ZyperNet connects two players on seven systems. The game system and the second player's device determine where the game runs and what crosses the network.

## Choose a setup

In a build with **Multiplayer**, select a game and press **X** for **Details**. Select **Multiplayer**. During play, open **MENU > Game > Multiplayer**. The available choices depend on the game, core and hardware.

| System | Two Handhelds | Phone or Computer | USB Controller | Take Turns |
|---|---|---|---|---|
| NES · SNES | Each handheld runs the same console. The two exchange controller inputs. | The browser controls P2 and can receive the shared picture and sound. | The second controller operates P2. | Both players use the same buttons in turn. |
| Nintendo 64 | Both handhelds use ParallelN64 with software rendering. They exchange buttons and stick positions. | A running game can keep hardware rendering. If video stops, use the phone as a controller. | The second controller operates P2. | Unavailable |
| GB · GBC · GBA | Each handheld runs two linked consoles and shows its player's screen. | The handheld runs both consoles. The browser receives the second picture and sound. | The handheld shows both screens. The controller operates P2. | Unavailable |
| Nintendo DS | Each handheld runs one DS. The two exchange local wireless packets. | The browser runs a second DS in WebAssembly after the host approves a game copy. | Unavailable | Unavailable |

For a compatible GB or GBC game with existing saves, use **Link Cable**. This separate mode uses Gambatte, and both handhelds need the same ZyperOS version. Save in the game before you change cores.

## Connect two handhelds

1. On the host, choose **Two Handhelds** and **Host**.
2. On the guest, choose **Join**. Without a game selected, open **MENU > Connections > Multiplayer**.
3. Choose **Nearby Games** on the same Wi-Fi network. Match the title and four-digit room number. For a hotspot, join the host's network first.
4. Compare the separate eight-digit pairing codes on both screens. Cancel if they differ.
5. The broker checks the core and game content. If the guest needs a copy, both players must approve the transfer. Share only games you have permission to share.

For a wired match, select **USB Cable** on both handhelds. Use a data cable. The host controls P1 regardless of which device supplies power.

**Internet Room** needs a private relay. Both players enter the same server IPv4 address and optional port. The guest enters the host's single-use invitation within 90 seconds. Compare the new pairing codes separately. ZyperOS does not provide a public relay.

## Join from a browser

Choose **Phone or Computer**. Follow the connection steps on the host screen. Scan the QR code, or enter the address that the screen shows. On Wi-Fi the address also asks for the **Game PIN**, which has four digits. The handheld's hotspot and the USB cable ask for no PIN. If the screen shows a name, press **Y** for the IP address.

On Wi-Fi, the DS code opens `zyperos.com/play`. The handheld first asks for that page once, as it does for a download, and sends nothing about you, the game or the match. If the network has no internet, the code opens the handheld's own page. The address and the Game PIN under the code need no internet. Most phones go straight on to the handheld's page. An iPhone with iOS 27 stays there, because Safari runs a page from a plain HTTP address without its compiler. The page connects directly to the handheld with an encrypted WebRTC channel. The website receives neither the game nor the code. After the first visit, the page also opens without internet.

On the handheld's hotspot, this iPhone scans three codes: the network, the handheld's page and then the code for the other page. The phone must have mobile data for its first visit. After the last scan, the iPhone leaves the hotspot for a moment and joins it again. Until the match ends, the other apps on that iPhone have no internet. If the page cannot reach the handheld, turn off mobile data.

On the six streaming systems, the phone needs no game file. When available, the guest can switch **Picture** and **Sound** independently. **Share Screen** lets a spectator watch without controlling the game. On NES, SNES, N64, GB, GBC and GBA, a match between two handhelds stops any active screen share.

> [!WARNING]
> Use the DS browser guest only on a trusted network. The handheld's own page uses unencrypted HTTP and WebSocket. A guest can keep a copy of the game.

For DS, **Devices Connected** means the link is ready. After verification, the game starts in two seconds. **A** starts it immediately. **B** cancels. Open local wireless inside the game on both devices. Use a two-cartridge mode. Download Play and Nintendo online services are unavailable.

## Protect solo progress

A new ZyperNet match uses temporary saves. The launcher keeps a running solo game paused during setup. Cancel to return to the game menu. On NES, SNES and N64, a phone or controller can also join a running game.

In a two-handheld match, press **MENU** for **Continue** and **Quit**. On NES, SNES, N64, GB, GBC and GBA, a pause stops both games, because each one needs the buttons of both players. The other handheld shows **The other player paused** until you continue. Hold **MENU** and **START** for one second to leave at once. The broker removes temporary files when the session ends.

## Trace a session

- [ZyperNet](../../src/zypernet) owns every multiplayer connection: the rooms, the ways, the browser server, the PIN and the Link Cable's line. `make check-zypernet` fails when another file opens one.
- [System profiles](../../src/zypernet/profiles.h) map system tags to cores and transports. The [launcher](../../src/multiplayer_screen.c) selects a route and checks its requirements.
- The [broker](../../src/zypernet/broker.c) handles pairing, game checks and transfers. [Diatom](../../diatom/src/netplay.c) runs the game. The [standalone lab](../../tools/zypernet/README.md) runs separately.
- See the [mode map](../../tools/zypernet/MULTIPLAYER.md), [room lifecycle](../../tools/zypernet/ROOMS.md), [streaming protocol](../../tools/zypernet/STREAMING.md) and [DS browser adapter](../../tools/zypernet/ds/web/README.md).

## Test a change

Run the local checks from the repository root.

```sh
make check-zypernet
```

The DS screen test needs Node.js. Install OpenSSL and liblzma for the broker tests. The local controller checks need SDL2, SDL2_image and SDL2_ttf. Check the output for skipped tests.

Use `make zypernet-core-test` with the [test cores](../../tools/zypernet/cores.py). Test real games on two devices. Check cancellation, a missing game, a dropped connection and the original solo save.
