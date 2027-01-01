CHECKS += check-rg35xxsp-ports-ready
#| SP ports runtime gate: the complete staged receipt, the actual payload and the model must agree; rejects truncated and changed receipts.

check-rg35xxsp-ports-ready:
	@python3 -B tools/rg35xxsp-ports-ready-check.py
