CHECKS += check-port-nostates
#| a port that is not on portstates.txt plays as before ports had save states, on an image with all
#| they need: the real launcher, with the list this tree ships and stand-ins for the helper and CRIU,
#| writes the request with no hand-over, makes nothing for states on the card (only an Auto state from
#| when the port was on the list is marked as used), and its in-game menu has Continue and Quit alone; launch.sh's run_port runs the script itself and never
#| starts the helper; then the port on the list, which brings each of them (the launcher's half of
#| that on Linux, for its /proc)

