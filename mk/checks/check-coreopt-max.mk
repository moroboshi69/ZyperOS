CHECKS += check-coreopt-max
#| every core in vendor/cores declares no more options than Diatom and Core Settings hold
#| (`CORE_OPTIONS_MAX`, src/coreoptmax.h, whose copy check-diatom-copies compares): each opened in
#| `tools/p8fx-gl.Dockerfile`'s Linux and asked (`tools/coreopts-count.c`), the three that answer
#| only with a game (FBNeo, FCEUmm, MAME 2003-Plus) by the option names in their files, FBNeo with
#| 128 kept free for a game's switches, cheats and patches. Skips without the cores or Docker

check-coreopt-max:
	@python3 tools/coreopt-max-check.py $(CORES_DIR)
