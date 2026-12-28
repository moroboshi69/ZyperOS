CHECKS += check-ss
#@ handhelds
#| what a build does with ScreenScraper, against a stand-in for its server (tools/ss-check.c, no
#| network): with no developer pair nothing is asked of it; with one, made up, a sign-in and each
#| way it is refused, the account back after a restart, and a lookup by checksum and again by name.
#| Then that the made-up pair is in no other build (tools/ss-pair-check.sh)
