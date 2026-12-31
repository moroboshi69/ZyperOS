CHECKS += check-video-next
#@ slots: 1
#| where the next episode begins and a video that does not play, on the real launcher in desk mode's dummy window
#| against check-pico8-mp4's stand-in daemon: at an episode's end the next goes on from its kept place and says
#| from where, a place past a file's end marks nothing watched, and one that does not open stops the queue there,
#| says which, and starts no other in its place; MENU in the player's Episodes closes them alone, and Down opens
#| them again

check-video-next: native
	@python3 tools/video-next-check.py
