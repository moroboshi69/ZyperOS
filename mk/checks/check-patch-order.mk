CHECKS += check-patch-order
#| each folder of plastron's patches (the kernels', U-Boot's, Buildroot's packages') applies in the
#| order its numbers say: the build scripts take a folder by letter, where `00010-` comes before
#| `0002-`, so a number with another count of digits would meet a source the ones before it have
#| not changed yet

check-patch-order:
	@python3 -I tools/patch-order-check.py
