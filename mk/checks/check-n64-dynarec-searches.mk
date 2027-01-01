CHECKS += check-n64-dynarec-searches
#| ParallelN64's translator with two searches of its pass 4 asked once
#| (`mk/patches/parallel-n64-dynarec-searches.patch`) makes the same code: the build script applies
#| the patch and the core is stamped with it, the patch fits the pin and changes pass 4 only, and
#| `tools/n64-dynarec-searches-check.c`, built with pass 4 as it was and as it is, leaves equal
#| tables on the same random states, stranger than a game's; the later passes read only these
#| tables. The fit and the comparison need the pin's source archive on the computer, and the
#| check says so when it skips them

check-n64-dynarec-searches:
	@sh tools/n64-dynarec-searches-check.sh
