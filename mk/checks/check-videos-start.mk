CHECKS += check-videos-start
#@ slots: 1
#| the start shows the videos of the last read and reads Videos/ after its first frame: six headless
#| starts of the launcher, the first with no list, one from it, two new videos found in place, the
#| folder gone, and a folder filled again while the list was empty, which never shows as empty

check-videos-start: native
	@sh tools/videos-start-check.sh
