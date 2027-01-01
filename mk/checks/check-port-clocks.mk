CHECKS += check-port-clocks
#@ handhelds
#| The CPU's clock while a port runs: launch.sh's run_port with stand-ins on the device.sh of each
#| handheld that asks (`HAS_PORT_CLOCKS`), ondemand's two values changed for the port and as before
#| once the launcher is back, after a port that ended and after one that crashed; without the
#| give-back the same test sees them stay changed; nothing written on a handheld that does not ask
#| or whose system has no ondemand

check-port-clocks:
	@python3 tools/port-clocks-check.py
