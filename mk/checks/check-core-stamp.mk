CHECKS += check-core-stamp
#| the patched cores' stamps (mk/core-stamp.sh): a stamped core passes; a core built before a patch
#| changed, one changed after its stamp, one with no stamp and a patch no core claims each fail,
#| with what to run; a patch several cores are built with (SHARED: the libco one) is in each of
#| their stamps, and a change to it makes all of them stale and no other; a patch only some cores of
#| its prefix are built with (ONLY: the Saturn's two threads) is in their stamps alone; a tree whose
#| Diatom counts on a core's patch (NEEDS) and does not have that patch fails; and a core
#| with its patches the same that is not the one its build script pins now fails (a pin that moved)
