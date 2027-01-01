CHECKS += check-site-guest
#@ skips: mac linux
#| zyperos.com/play, the Nintendo DS guest's page for an iPhone that is slow on a plain http address
#| (`tools/site-guest-check.py`), in headless Chrome with the broker on loopback. The launcher's code is
#| read right. Each other phone goes on to the handheld's page, with no step for Back. The site gets
#| nothing of the code, and the page asks for no file but its own. The page opens with the site off,
#| takes a newer one for the next visit, and says so when it is too old for a handheld. Half a deployment
#| is not kept, another rule of _headers is a newer page, and a page that was kept broken gets the next
#| one. A code for an address that no handheld takes for its own opens nothing.
#| With usrsctp it also joins over WebRTC: the transfer, both answers of the host, the radio, a wrong
#| certificate and a handheld that is gone. On a hotspot it stays while the phone joins again, and it
#| says what to do if the phone does not come back (needs Chrome).

# check-zypernet.mk, which is read after this file, has the broker
check-site-guest:
	@python3 -B tools/site-guest-check.py $(if $(ZN_TLS),--broker $(ZN_OUT)/zypernet)
