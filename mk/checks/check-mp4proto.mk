CHECKS += check-mp4proto
#| each number of MP4's protocol has one meaning (src/mp4d/mp4d.c's READY, src/mp4c.c), the same in every
#| branch: a number taken twice, one left out, and a message sent to a player whose number is below its own

check-mp4proto:
	@python3 tools/mp4proto-check.py
