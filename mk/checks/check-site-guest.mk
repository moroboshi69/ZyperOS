CHECKS += check-site-guest
#@ skips: mac linux
#| zyperos.com/play, the Nintendo DS guest's page for an iPhone that is slow on a plain http address
#| (`tools/site-guest-check.py`), in headless Chrome with the broker on loopback. The launcher's code is
#| read right. Each other phone goes on to the handheld's page, with no step for Back. The site gets
#| nothing of the code, and the page asks for no file but its own. The page opens with the site off,
#| takes a newer one for the next visit, and says so when it is too old for a handheld.
#| With usrsctp it also joins over WebRTC: the transfer, both answers of the host, the radio, a wrong
#| certificate and a handheld that is gone. On a hotspot it stays while the phone joins again, and it
#| says what to do if the phone does not come back (needs Chrome).

# What check-zypernet.mk sets is not read yet here, so make builds the broker
# in the recipe
check-site-guest:
	@$(if $(ZN_TLS),$(MAKE) -s $(ZN_OUT)/zypernet)
	@python3 -B tools/site-guest-check.py $(if $(ZN_TLS),--broker $(ZN_OUT)/zypernet)
