CHECKS += check-ffmpeg-license
#@ handhelds
#| no image's FFmpeg has a part under the GPL or a nonfree one, which a port under another license could
#| not load: every config, fragment, select and configure option of plastron, and each released handheld's
#| package list; x264 as a program's own package is no fault

check-ffmpeg-license:
	@python3 tools/ffmpeg-license-check.py
