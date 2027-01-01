CHECKS += check-idle-states
#| the Allwinner handhelds' cores idle as their firmware can (`tools/idle-states-check.py`, text only):
#| no device tree of the Brick, Brick Pro, Smart Pro, Smart Pro S or RG35XX SP offers a core a deeper
#| idle state, because their boot loaders' TF-A has no PSCI CPU_SUSPEND and refuses each try; the Smart
#| Pro S's takes the kernel's own out of all eight cores

# No idle state that the firmware refuses (tools/idle-states-check.py)
check-idle-states:
	@python3 -I tools/idle-states-check.py
