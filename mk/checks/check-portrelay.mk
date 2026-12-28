CHECKS += check-portrelay
#| a port's sound let go for a save state and taken back (plastron's zyperos-eq, `zyrelay.c`, in the
#| chain `sd/zyperos/eq-port.sh` writes with `ZYPEROS_RELAY`), on Linux, over a stand-in for the
#| Pixel 2's dmix that plays by the clock and holds a file and SysV memory (`tools/pcm-dmixlike.c`):
#| the chain opens at every rate as it does without the relay; ports that play as programs do
#| (blocking, SDL 2's way, OpenAL Soft's, with a poll descriptor asked for once, with no underrun
#| ever wanted) hold nothing and play nothing while let go, three times each, and play at their rate
#| taken back, one underrun a time; a second stream opened meanwhile waits; no relay and nothing
#| registered for a port with no save states

check-portrelay:
	@sh tools/portrelay-check.sh
