# Nintendo 64 multiplayer checks

Use the ARM64 ParallelN64 binary from `mk/build-parallel-n64.sh`.
The matching core uses Angrylion software video and the cxd4 RSP.
Both players use the same fixed options in `src/zypernet/n64.h`.
The session enables two controllers and disconnects ports 3 and 4.
N64 uses input delay. It does not allocate rollback snapshots.

Run `python3 tools/zypernet/roms.py /tmp/probes` to generate the test games.
The original `pads.z64` test uses the project's MIPS assembler.
It reads both controllers through SI DMA and writes the PIF replies to
RDRAM at offsets 0x10 and 0x14. The core stores each word in host byte
order. The high 16 bits hold the N64 buttons. The low two bytes hold
the signed horizontal and vertical stick values.

Set `ZYPERNET_IMAGE` to the local ARM64 test image.
Set `ZYPERNET_N64` if the pinned core is outside the vendor folder.
Run `make zypernet-core-test` with the other test cores installed.
The lab compares both players at each check and compares the final
RAM digest for big-endian, byte-swapped, little-endian, ZIP and
host-transferred copies. The Diatom test uses two real local brokers.
It checks both sticks, the C-button layer, Z and the D-pad.

In the desktop lab, use Z and A for N64 A and B. Use E for Z.
Q and W control the shoulders. I, J, K and L control the C buttons.
The arrow keys move the stick. Hold Shift for the N64 D-pad.
To leave the lab, press Escape.

These tests check a synthetic cartridge. Real games can depend on clock
hardware and require more CPU for software video. The checks do not
establish game compatibility or performance on a physical handheld.
