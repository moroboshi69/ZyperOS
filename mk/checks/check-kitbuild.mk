CHECKS += check-kitbuild
#@ handhelds
#| a test kit's code reaches a kit alone (`src/kit.h`): `mk/cross.mk` adds `ZYPEROS_KIT_BUILD` and
#| the device's kit file only for a VERSION with `-kit`, and nothing else; the files with a kit's
#| hooks have none of it compiled without the define and all of it with it; the host launcher,
#| never a kit, has none; no start script seeds a kit's files; and Diatom's present-time file,
#| where the kit seeds it and Diatom's Brick port reads it, is the handheld's own settings folder
#| (`USERDATA_PATH`, `.userdata/smartpro` on a Smart Pro), the Brick's with none
#| (`diatom/port/present_file.h`). And the address of a test's guest page (the Makefile's `PLAY_URL`)
#| builds in a test's version alone: never in a release's, a candidate's or a kit's; and each build
#| script's call of `mk/cross.mk` says the version, which is 0.0 there without it
