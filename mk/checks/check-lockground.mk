CHECKS += check-lockground
#| Compare the clock, date and landscape on the lock and screensaver on a simulated Pixel 2 and Brick.
#| Check two-line unlock instructions, hold progress, title and artist changes, video dimming,
#| button reminders, volume, blocked transport, subtitle clearance and sleep with a paused video.

check-lockground: native
	@python3 tools/lockground-check.py
