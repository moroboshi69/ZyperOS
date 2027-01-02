CHECKS += check-mesa-vulkan
#@ handhelds
#| the ports' second Mesa (plastron's `package/mesa3d-vulkan`), the parts that need no Mesa build:
#| the picture turned for a panel mounted turned (`rotate.h` of its patch 0003) with every pixel in
#| its place, padded rows and one-line pictures too; the note of a first picture (patch 0006) made
#| once and not by PortMaster's splash; the package's hook stopping a build that took another
#| Mesa's shader compilers; its folder the one that launch.sh and the launcher look in, and under no
#| variable name that Buildroot sets itself. And the Vulkan driver of a GPU's maker
#| (`package/mali-g57`): its image with the loader and ZyperOS's FNA3D, SDL2 built with Vulkan
#| whoever the driver is from, its file naming one of the library's own names, where launch.sh looks
#| and where no loader does by itself

check-mesa-vulkan:
	@python3 tools/mesa-vulkan-check.py
