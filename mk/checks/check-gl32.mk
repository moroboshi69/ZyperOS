CHECKS += check-gl32
#@ handhelds
#| gl32 (`gl32/`), OpenGL ES 2.0 for 32-bit ports where the GPU driver is 64-bit only: both sides built for this
#| machine and run against each other on a GL that only writes down its calls (`gl32/test/fake.c`): one script of
#| every kind of call gives the same calls and the same answers directly and through the ring; then the forwarder's
#| own rules: sizes from the 32-bit side that do not fit are never read or written (a block longer than its record,
#| shorter than its call, an answer too large, a picture of an unknown format or with a side over 16384),
#| `glPixelStorei` passes the two alignments alone, the port reads OpenGL ES 2.0 as the version, a draw over fewer
#| vertices than it uses is not made by either side, the largest record the ring takes goes and four bytes more
#| do not, a 2048 x 2048 RGBA picture goes in one call, the ring goes round 300000 calls; and each side ends
#| when the other does (Linux only; elsewhere it says it skipped)

check-gl32:
	@sh gl32/check.sh
