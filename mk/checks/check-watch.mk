CHECKS += check-watch
#| Share Screen's page (`res/web/watch`) in a headless Chrome driven over its debugging port, with
#| zystream's test picture on the loopback: an address typed by hand meets the PIN's boxes, a
#| wrong PIN says so with the tries left, the right one shows the picture with the handheld's
#| name, the sound starts off, a code's address shows the picture at once, the sender gone makes
#| the page say the share ended under its bar, the sender back brings the picture again by
#| itself, and a key that is not this share's shows none. In an iPhone's sign-in
#| sheet the way to Safari stands at the top, with the handheld's name and no other site's, with the PIN's boxes and
#| the picture whole under it, and a finger's tap reaches each box. Skips without Chrome, without
#| zystream's libraries, or without the play page's frame.
#| Two browser tabs check independent video suspension, audio, lost replies, delayed requests and a new keyframe on return.
#| With usrsctp, a second run has a display of known pixels and a link that can be made slow (`tools/zystream-link.c`):
#| each approved pixel arrives exactly, an unsigned picture never, and a link too slow for exact pictures goes on
#| with H.264 and has exact ones again when it is good, with no black and no older picture between, a picture that
#| stands only once, and for less than two seconds, where the link is too slow for all of the H.264 too, and the privacy card at once in both.
