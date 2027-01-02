CHECKS += check-clipkeep
#| Clips after an update that brought another emulator (tools/clipkeep-check.py): the real launcher in
#| desk mode's dummy window as the Pixel 2 with Diatom's desktop build, two builds of its stub core the
#| NES's before and after. Album says once that the clip still plays, as its emulator was kept; Save
#| Videos makes a video of it; A plays it; a save in it is refused, as the game's own emulator could not
#| load one; and with the clip gone the emulator goes (builds the host launcher). Skipped without SDL2
.PHONY: check-clipkeep
check-clipkeep: native
	@if pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) PORT=desktop all build/desktop/stub-old.so build/desktop/stub-new.so build/desktop/fakerec >/dev/null && \
		'$(PYIMG)' tools/clipkeep-check.py; \
	else echo "check-clipkeep: skipped, no SDL2"; fi
