CHECKS += check-sync-walk
#| MENU > Connections > Sync with no Wi-Fi adapter in and no other network (`src/sync_screen.c`), in the
#| real launcher in desk mode's dummy window: with Sync on, its row says Needs Wi-Fi and A opens the page,
#| where Status and Sync Now say so too and the first row turns Sync off, that one setting and no other;
#| with Sync off, the row stays and says Needs Wi-Fi, and the cursor passes over it
check-sync-walk: native
	@'$(PYIMG)' tools/sync-walk-check.py
