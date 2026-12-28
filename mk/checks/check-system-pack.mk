CHECKS += check-system-pack
#@ handhelds
#| a release's system pack is its card image's own system (`tools/system-pack.py`): for each handheld in
#| `config/devices`, with its board's own boot files and partition table, a right pack passes, and one with
#| another kernel, or with a root too big for a card's 512 MiB slot, stops `tools/release.sh` before it
#| signs a list and before it publishes; a release candidate for some handhelds (`--rc "brick smartpro"`)
#| gets to its draft with their files alone
check-system-pack:
	@python3 tools/system-pack-check.py
