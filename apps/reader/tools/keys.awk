# SPDX-License-Identifier: MIT
# A script for the reader's buttons (sdk/docs/script.md) from one line of
# letters, for the checks and the store's pictures:
#
#     l r u d   the d-pad          a b x y   the four
#     s START   e SELECT           1 2  L1 R1      3 4  L2 R2
#     .         one frame more before the next step
#     L R U D   that direction goes down and stays; the same letter again
#               lets it go
#     {STEP}    a step of the script's own, as written: {type white rabbit}
#               for the open keyboard's field, {until found} to wait for the
#               reader's mark
#
# A letter is a press two frames after the step before it, so a button is up
# again before its next press. The reader is told to leave two frames after
# the last step, and after the dots that follow it; with -v shot=NAME that
# frame is written as NAME.bmp first.
#
#     printf '%s' "a.d.a...." | awk -f keys.awk [-v shot=NAME] > FILE
BEGIN {
	n = split("l LEFT r RIGHT u UP d DOWN a A b B x X y Y s START e SELECT 1 L1 2 R1 3 L2 4 R2", w, " ")
	for (i = 1; i < n; i += 2)
		button[w[i]] = w[i + 1]
	more = 0
}
{
	for (i = 1; i <= length($0); i++) {
		c = substr($0, i, 1)
		if (c == ".") {
			more++
		} else if (c == "{") {
			end = index(substr($0, i + 1), "}")
			if (!end) {
				print "keys.awk: a { with no }" > "/dev/stderr"
				failed = 1
				exit 1
			}
			print "+" (2 + more) " " substr($0, i + 1, end - 1)
			more = 0
			i += end
		} else if (c in button) {
			print "+" (2 + more) " " button[c] " press"
			more = 0
		} else if (tolower(c) in button && index("LRUD", c)) {
			print "+" (2 + more) " " button[tolower(c)] (held[c] ? " up" : " down")
			held[c] = !held[c]
			more = 0
		} else {
			print "keys.awk: \"" c "\" is no button" > "/dev/stderr"
			failed = 1
			exit 1
		}
	}
}
END {
	if (failed)
		exit 1
	if (shot != "") {
		print "+" (2 + more) " shot " shot
		print "+1 quit"
	} else {
		print "+" (2 + more) " quit"
	}
}
