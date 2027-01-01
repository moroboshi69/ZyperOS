CHECKS += check-battery-floor
#| a battery level that its own gauge's voltage rules out is no reading (`src/battempty.h`'s
#| `batt_level_holds`): the launcher's `plat_battery` (`src/device/pixel2.c`, every RK3326
#| handheld) and On-Screen Stats (`diatom/port/hud_host.h`), cut out of their files and run on
#| battery files of their own, with the numbers of an R36S's log (Board 652): 0% at 1.18, 1.23 and
#| 1.00 V, which turned it off at each start on the battery, is no level; 0, 2 and 55% at a voltage
#| a handheld runs on are as they were, and so is a level with no voltage to read; the cable is read
#| the same with and without a level; and the log says it once, not at each reading
check-battery-floor:
	@python3 tools/battery-floor-check.py
