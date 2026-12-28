CHECKS += check-wifi-waits
#| no page asks Wi-Fi's state with a call that is waited for (`wifi_status`; `wifi_look` has it), but
#| for the few that wait anyhow (their own list in the tool), `src/hotspot.c` has no wait left in its end, and the
#| Link Cable's scan starts after a turn of Wi-Fi that is at work, not by waiting for it

check-wifi-waits:
	@python3 -I tools/wifiwaits-check.py
