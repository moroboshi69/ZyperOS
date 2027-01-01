CHECKS += check-mp4file
#@ slots: 1
#| the albums straight in Music/ filed under their artists with one of them in MP4's queue: the real
#| launcher in desk mode's dummy window against check-mp4quit's stand-in daemon, which says who each
#| is by once a song of the first was played, paused and quit; the others filed and the shelf read
#| again, that one left where the queue has it and asked about a few times, not without a pause;
#| then a song of another album played, and the first filed too by the answer it had. Every wait is
#| for an event, never a time

# The queue's own album was asked about again at each answer (file_album)
check-mp4file: native
	@python3 tools/mp4file-check.py
