CHECKS += check-exfat-end
#@ handhelds
#| the card's check, fsck.exfat, finds an entry behind a folder's end mark, as exfatprogs 1.3.0's does:
#| each image that has it takes the patches (`board/zyperos/patches/exfatprogs`), and its build runs
#| the cases on the fsck.exfat it made (`plastron/scripts/exfat-end-check.py`, `ports-post-build.sh`)

check-exfat-end:
	@python3 plastron/scripts/exfat-end-check.py --tree
