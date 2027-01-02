CHECKS += check-appsound
#| an app's sound beside MP4's (`tools/appsound.h`), on Linux, with the real worker of the shared
#| output over a stand-in device, the real keeper and real alsa-lib with the plugin an app has: an
#| app plays at each rate, on two lines at once, with the player's boost once, silent under a song at
#| Game Volume 0, and on after the output changes; and while a song plays, an app that says it is the
#| launcher, cuts its ring short, asks for a boost, writes a cursor past its ring, reads no answers,
#| opens more lines than it may, floods its keeper, writes anything at all into its ring or opens and
#| closes lines in a loop changes no sample of the song, and the next program is read at once; a line
#| used again has nothing of the one before it; a keeper held in the close of a connection that the
#| app sent is gone with the app; with its keeper killed a write fails and an open fails, and neither
#| waits

check-appsound:
	@sh tools/appsound-check.sh
