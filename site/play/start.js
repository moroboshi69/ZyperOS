/* SPDX-License-Identifier: GPL-3.0-only */
/* The code on a handheld's screen opens https://zyperos.com/play/ with the
 * way to that handheld after the #, which a browser sends to nobody. This
 * runs in the page's head, before anything is drawn (mk/site_guest.py puts
 * it there): it reads the code, and sends a phone that needs no secure page
 * on to the handheld's own, with no step for Back to return to.
 *
 * The code is base64url. Byte 0 is its version. Version 2 (src/zypernet/launcher/session.c):
 *   1 the system (src/zypernet/profiles.h)
 *   2 the way: 0 a network that both are on, 1 the handheld's hotspot, 2 its cable
 *   3..6 the handheld's address, 7..8 its web port, 9..10 its data channel's port
 *   11..26 the key, 27..58 the SHA-256 of its certificate
 * A released ZyperOS shows the version it was made with for ever, so this
 * page keeps every version that one ever showed. Version 1 was in none: the
 * same bytes, for a DS of the radio's second record (tools/zypernet/ds). */
'use strict';
window.DSDirect = (() => {
	const KNOWN = 2;
	// The systems that this page plays
	const DS = 6;
	/* Anybody can make a code, and none may take a person from here to a
	 * server on the internet. These are the addresses that a handheld takes
	 * for its own (src/zypernet/broker.c, local_ip), but for loopback. */
	const LOCAL = ['10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16', '169.254.0.0/16'];
	const number = ip => ip.split('.').reduce((n, part) => n * 256 + Number(part), 0);
	const local = ip => LOCAL.some(net => {
		const [first, bits] = net.split('/');
		return number(ip) >>> 32 - bits === number(first) >>> 32 - bits;
	});
	const hex = bytes => Array.from(bytes, b => b.toString(16).padStart(2, '0')).join('');
	let code;
	try {
		code = Uint8Array.from(atob(location.hash.slice(1).replace(/-/g, '+').replace(/_/g, '/')), c => c.charCodeAt(0));
	} catch (e) { code = []; }
	// The fragment stays for a page that is too old: a newer one reads it.
	if (code[0] > KNOWN || (code[0] === 2 && code.length === 59 && code[1] !== DS)) return { old: true };
	if (location.hash) history.replaceState(null, '', location.pathname);
	if (code[0] !== 2 || code.length !== 59) return {};
	const ip = code.slice(3, 7).join('.'), web = code[7] << 8 | code[8], key = hex(code.slice(11, 27));
	if (!local(ip)) return {};
	/* Safari on iOS 27 compiles no code on a page from a plain http address
	 * (res/web/play/ds-worker.js). Each browser of an iPhone is Safari
	 * inside, and most name no version. So an Apple browser stays, unless it
	 * says that it is older. Every other one is as fast there. */
	const older = /Version\/(\d+)/.exec(navigator.userAgent);
	if (!/^Apple/.test(navigator.vendor) || (older && older[1] < 27)) {
		document.documentElement.hidden = true;
		location.replace('http://' + ip + (web === 80 ? '' : ':' + web) + '/play/#' + key);
		return { gone: true };
	}
	return { ip, web, port: code[9] << 8 | code[10], key, print: hex(code.slice(27)), way: ['network', 'hotspot', 'cable'][code[2]] };
})();
