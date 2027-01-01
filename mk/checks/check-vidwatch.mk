CHECKS += check-vidwatch
#@ slots: 1
#| What is watched, which episode comes next, what Continue Watching holds and in what order, and when a video is
#| marked too big for the handheld before it is started (src/vidwatch.h)

check-vidwatch: build-native/vidwatch-check
	@./build-native/vidwatch-check
