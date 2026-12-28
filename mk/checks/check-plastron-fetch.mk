CHECKS += check-plastron-fetch
#| plastron's one download (`plastron/scripts/fetch.sh`) over a server of the check's own: a server
#| that refuses for a moment (403, 503) is asked again and the file is there, one that goes on
#| refusing ends the script after four with one line that names the address and the answer, a 404 is
#| asked for once, and nothing half is left; and the RG35XX SP's kernel, panels and release
#| sources download with it alone (needs GNU wget for the downloads; the rest runs anywhere)

check-plastron-fetch:
	@python3 tools/plastron-fetch-check.py
