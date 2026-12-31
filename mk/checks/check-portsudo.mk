CHECKS += check-portsudo
#| the sudo a port finds at the end of its PATH (`res/portmaster/sudo`; `launch.sh`'s run_port,
#| `mk/payload.sh`): a port that writes `ESUDO=${ESUDO:-sudo}`, which turns ZyperOS's empty `ESUDO`
#| into a sudo the system does not have, sets its clocks; without it the same line writes nothing.
#| Its command's words, input and result code stay as they are, the options ports use change
#| nothing, another user or a shell is refused with a line that says so, and a system's own sudo
#| comes first

check-portsudo:
	@sh tools/portsudo-check.sh
