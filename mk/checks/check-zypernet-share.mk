CHECKS += check-zypernet-share
#| the shared file of a game with guests (`src/zypernet/gameshare.h`), Diatom's frames out and ZyperNet's pads in, the writer
#| and the reader on one block: a frame read back whole at its size, a pitch wider than its row,
#| 0RGB1555 and RGB565 widened so full is full, a torn slot skipped, nothing read before the magic
#| or into a short buffer, the three slots in turn, a frame too big refused; a reader that takes
#| 2 ms over each frame (an encoder with a heavy one) beside a writer that never pauses: all 3000
#| frames written, the reader skipping to the newest, never back and never a torn one; the header's offsets
#| the Python checks read it by, and SETGUEST's rule for a system's buttons (within the twelve
#| RetroPad bits B to R, the NES's 0x01FD when none is left) and players (2 to 4, else 2).
#| ZyperNet checks quick taps between polls, held buttons and release on disconnect.
