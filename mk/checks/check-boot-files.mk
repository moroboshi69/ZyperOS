CHECKS += check-boot-files
#@ handhelds
#| the boot partition's files a person edits (`r36s-boot.txt`, `g350-boot.txt`, `rg35xxsp-boot.txt`,
#| `brick-boot.txt`), read by each board's `boot-prelude.cmd` as U-Boot runs it
#| (`plastron/scripts/ubootsh.py`): Linux's line ends, Windows', the two mixed, and no line end behind
#| the last word give the same words. Host Python, no device

# The hand-edited boot files, however an editor saved them (plastron/scripts/boot-files-check.py)
check-boot-files:
	@python3 -I plastron/scripts/boot-files-check.py
