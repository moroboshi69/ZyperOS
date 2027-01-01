CHECKS += check-lid-autooff
#| Auto Off does not count while the lid is shut (src/zyperdraw.c's idle_ask), which has its own time
#| and keeps a game that could not be saved: the real launcher in desk mode's dummy window, a lid of
#| files whose kernel refuses every sleep, shut for three times Auto Off's 5 s and still on, then opened
#| with nobody there and off at Auto Off's time

check-lid-autooff: native
	@python3 tools/lid-autooff-check.py
