CHECKS += check-share-private
#| Share Games' screens that show the Wi-Fi network's name or the four digits of Receive's own network hide them
#| from a recording once the recorder (`src/private.h`) is in the tree, and a new place that touches either one
#| fails with it or without it until its line says what it shows. Reads the source, builds nothing

check-share-private:
	@python3 -B tools/share-private-check.py
