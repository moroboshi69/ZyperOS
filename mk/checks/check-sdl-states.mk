CHECKS += check-sdl-states
#| SDL2's part of a port's save states (plastron's
#| `package/sdl2-states/0008-video-let-go-of-the-display-for-a-save-state.patch`) is in a second SDL2
#| that launch.sh gives a port with save states alone, never in the one every program loads, and does
#| nothing in a program no helper started:
#| from the patch alone, SDL's own files keep their lines, what they gain is behind two flags that
#| only a helper's open pipes set (`ZY_StateInit`, cut out and run), and an SDL without KMSDRM, the
#| Brick's and the Smart Pro's, has none of the code. In a program that has a helper: the save and
#| the load of GL's objects run over a stand-in for the driver (`tools/sdl-states-gl.c`), where a
#| refused save leaves the program's GL state as it was, every name is found above a hole of freed
#| ones, each kind of uniform goes back, and a texture of each format does or is refused at the
#| save (what the driver takes is Mesa's own table); a save is loaded once into a second context
#| before the port lets go of anything, so what a load would refuse is a refused save; two contexts at one address are two; no event thread
#| turns a picture while the display is let go
check-sdl-states:
	@python3 tools/sdl-states-check.py
