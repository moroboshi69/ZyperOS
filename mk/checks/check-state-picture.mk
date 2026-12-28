CHECKS += check-state-picture
#| the picture after a save state is loaded (mk/state-picture.sh, tools/state-picture.c), in the
#| shipped cores that a program of the check's own plays (tools/state-picture-roms.py: Game Gear,
#| Master System in its two chips' modes and with 224 lines, Mark III, SG-1000, Genesis, 32X,
#| Game Boy, Game Boy Advance, NES, SNES, PC Engine, PICO-8): every picture of the 300 frames after a load is the one
#| the run that saved drew itself, with the state loaded in a new process before its first frame, in
#| the process that saved, and twice, and a reset after a load gives a start's picture; saved with
#| the display on and with it off. The cores are the devices', from vendor/, so it needs Docker on
#| arm64, and skips without it, without the image or without the cores
