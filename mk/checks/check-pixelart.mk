CHECKS += check-pixelart
#| the launcher's pixel art (src/ds/pixel.c, DESIGN.md 10.1): `src/pixelart.h` is what
#| `design/tools/pixelart.py` writes from `design/pixel/` (what an app asks for, the store's states
#| and the parts that move on them, each sprite with its cell of outline, the parts as drawn, and
#| within its set's cells, 14, 22 and 22), and
#| `apps/files/src/art_made.h`, the small pictures of the app Files' lists, what it writes from
#| `design/pixel/files/` and from no other folder (those drawings are the app's own, under its MIT
#| license; a link out of the folder or a copy of another folder's sprite stops it); and every sprite drawn at
#| each handheld's scale is whole pixels a cell, each cell its letter's color, three pixels a cell on a
#| 640 x 480 panel for what an app asks for and two for a state in a row's box, the same pixels when
#| drawn again, a sprite drawn a row at a time is the sprite, and one stood beside Zyper has its
#| left and its foot on the pixels asked (the drawn
#| half needs SDL2)
