# gl32

OpenGL ES 2.0 for 32-bit ports on a handheld whose GPU driver exists as
64-bit only (the TrimUI Brick, Brick Pro, Smart Pro and Smart Pro S).

A 32-bit `libGLESv2.so.2` and `libEGL.so.1` write each call into a ring in
shared memory. A 64-bit server, started by the library, reads the ring and
makes the call on the real driver. Written from Khronos's GLES 2.0 list.

| File | What it is |
|---|---|
| `proto.h` | What both sides agree on: the memory, a record, the sizes |
| `gles2.list` | Every GLES 2.0 call and how its pointers travel |
| `gen.py` | Makes both sides' code from the list |
| `client.c`, `client_hand.inc`, `client_own.inc` | The 32-bit side |
| `egl.inc` | EGL 1.4 for the 32-bit side: one display, one config, one context, one window |
| `serve.c`, `serve_hand.inc` | The server's reader of the ring |
| `server_sdl.c` | The real server: its window is SDL2's, on the handheld's own driver |
| `test/`, `check.sh` | Both sides against each other on a GL that only writes down its calls |

Limits: OpenGL ES 2.0 only; one drawing thread; one block of bytes may be
half the ring at most (16 MB); no extension that adds a function.

Limits of the EGL part: one context, no pbuffer.

The 32-bit SDL2's driver is in plastron's
`board/lib32gl/patches/sdl2/`, both sides' package in its `package/gl32/`,
and the 32-bit libraries around them in `configs/lib32gl_defconfig`.
