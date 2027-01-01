CHECKS += check-tour-start
#@ quiet
#@ handhelds
#| the launcher's first start shows the tutorial on a fresh database, before the shelf, and not
#| after `--set tour.done=1` (`tools/tour-start-check.py`; builds the host launcher; skips without
#| SDL2)
