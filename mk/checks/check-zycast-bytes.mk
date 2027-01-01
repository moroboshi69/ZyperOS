CHECKS += check-zycast-bytes
#| Cast's control channel and discovery with no socket (`src/zycast/`), under the address and
#| undefined-behavior sanitizers: a message against bytes written out by hand, what a sender
#| says (only with plain names) and hears (a receiver's status, its errors, its goodbye), one
#| answer to all the PINGs of a receiver that does not read, a
#| receiver's answer on the network with its name, model, address and port, a name with bytes
#| that are no text, and every reader against cut, changed and random bytes. Then its stream
#| (`caststream`): the OFFER read back, a receiver's ANSWER, a frame's seal against bytes made
#| with `openssl enc`, a frame in packets and whole again, the report, the receiver's feedback
#| with its lost packets, and their readers against broken bytes (skips without libcrypto). Then the
#| frames kept until the receiver has them (`castsend`): a lost packet again but not within a
#| round trip, the checkpoint, one whole picture at a time, the last packet again when nothing
#| is asked for, and no frame with no room; and ten seconds of pictures with losses on a clock of
#| the check's own: each lost packet back within the 200 ms that a TV holds a picture, and on a
#| slow network or with a slow sender none lost for good.
#| Timed reports and checkpoints control video pacing. An untimed reply cannot erase a recent round trip.
