CHECKS += check-files-index
#@ handhelds
#| the index of an image's ZyperOS folder (`ZyperOS/.files`, `board/zyperos/files-index.sh`): written
#| after the programs are stripped, each line the sum and the size of the file that
#| ships, itself not in it, and every board's `post-build.sh` ends with it, so System Update downloads
#| only what changed and Diatom keeps the shipped cores open between games; Buildroot's strip and its
#| `fix-rpath` pass over the cores (`scripts/buildroot-keep.sh`), and one that is not the payload's file stops the
#| build, as Diatom knows a core that plays clips by its sum; and the release's look at the finished image
#| (`scripts/image-cores.sh`), red for a core changed, missing, added or another handheld's

check-files-index:
	@sh tools/files-index-check.sh
