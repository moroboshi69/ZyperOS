CHECKS += check-sharecable
#| Share Games' USB-C cable (`src/sharecable.c`), each end finding its own job from its port with
#| nothing to choose, on two made-up handhelds and one cable with a fake for everything done on a
#| port: the end that gives power makes its port the host for the plug once and names the other
#| handheld as the other end of the lease it is given, the fed end binds its gadget once and names
#| the other as its own udhcpd's lease, the pages opened in either order and the plug either way
#| round; the fed end's address that comes late waited for at the look's pace, never failed and
#| never in a loop; the cable out while up (gone, what was done undone, up again when it is back
#| and the address there again, another when the plug makes the other end give; an R36S's port, a
#| host with nothing on it, waits with nothing more done), the other one's page closed and opened
#| again, and the cable out before the other one was on it; a handheld with no cable ends, and no
#| page open, doing nothing; leaving undoing exactly what was done on each end, once, and nothing
#| when nothing was; a port that powers something that is no handheld (an accessory, a phone that
#| shares its network, whose network is never asked for an address; on a port that is a host
#| already nothing done at all) and a fed end a computer feeds waiting and never up; two ends that
#| would both give (the one usbrole refuses takes the fed end's job, a join begun undone first; a
#| start the port refuses or a gadget that will not bind not tried again for that plug; two R36Ses
#| both waiting); and the port looked at five times a second at most

check-sharecable: build-native/sharecable-check
	@./build-native/sharecable-check

build-native/sharecable-check: tools/sharecable-check.c src/sharecable.c src/sharecable.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/sharecable-check.c src/sharecable.c
