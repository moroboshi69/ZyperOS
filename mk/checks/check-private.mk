CHECKS += check-private
#| every screen with a password, a PIN, a way in as a QR code, typed text, or a name that tells who
#| and where the player is hides it from a recording of the system (src/private.h): a new one with
#| no mark fails, and so does each known mark when it is taken out (tools/private-check.py, source
#| only); a pose that writes a person's name past `src/posename.h` fails too; `check-private-gate` is what the marks do
.PHONY: check-private
check-private:
	@python3 tools/private-check.py
