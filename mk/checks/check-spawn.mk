CHECKS += check-spawn
#| `spawn_detached` (`src/spawn.h`), the start of a program that outlives the launcher (MP4, a
#| resident Diatom started again), with real processes: its own pid back (alive, in a session of
#| its own, not this process's child), a program that cannot be exec'd refused with the exec's
#| errno rather than a pid that names nothing, the environment, folder and descriptors it gets, and
#| the one descriptor a program can be told to keep: a pipe's read end, on which it reads the end
#| once this process lets go of the other, with no other open in it; then those rows on a start that
#| leaves the write end open in the program, where they must come out red;
#| and `spawn_own`, the same as the launcher's own child (Syncthing): its pid is nobody
#| else's until its end is seen
