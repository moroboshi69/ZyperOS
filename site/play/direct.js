/* SPDX-License-Identifier: GPL-3.0-only */
/* The page's way to the handheld: WebRTC, straight over the local network.
 * No server helps the two to find each other. The code has all that the
 * handheld's half of the exchange would say (src/zypernet/direct.c), and the
 * handheld needs nothing of ours: it answers a check that the key signed. The
 * browser compares the certificate with the code's before it sends a byte.
 *
 * Also how the page is kept on the phone (sw.js) and how it gets newer. */
'use strict';
(() => {
	// A handheld beside the phone answers in well under NEAR ms.
	const NEAR = 3000, TRY = 5000, TRIES = 9;
	const d = window.DSDirect, workers = navigator.serviceWorker;
	const wait = ms => new Promise(done => setTimeout(done, ms));
	let pc = null, moving = false;

	/* `take` gets the channel, for the worker, in the same turn that makes it.
	 * `lost` is told once when the handheld is out of reach or gone. */
	d.open = (take, lost, moves) => {
		start(take, lost);
		if (d.way === 'hotspot') join(take, lost, moves);
	};
	function start(take, lost) {
		const mine = new RTCPeerConnection({ iceServers: [] }), was = pc;
		const end = () => { if (pc === mine && !moving) { d.close(); lost(); } };
		pc = mine;
		mine.onconnectionstatechange = () => {
			if (mine.connectionState === 'connected') moving = false;
			else if (mine.connectionState === 'failed' || mine.connectionState === 'closed') end();
		};
		take(mine.createDataChannel('zypernet', { negotiated: true, id: 0 }));
		connect(mine).catch(end);
		if (was) was.close();
	}

	/* The handheld's own hotspot has no internet. So an iPhone keeps mobile
	 * data as its way out, and Safari gives WebRTC that network alone. An
	 * address of the hotspot itself still goes there, so the page asks for
	 * one: the handheld answers 204, which leaves this page as it is, and lets
	 * the phone join again, now with a yes to its check for the internet
	 * (src/zypernet/phone.c, "kept"). Not before the page is on the phone to
	 * stay: after that the phone has no internet. No event tells a page that
	 * the phone's network changed. Only a new connection finds it, for as long
	 * as a phone may take. */
	async function join(take, lost, moves) {
		moving = true;
		await d.kept;
		await wait(NEAR);
		if (pc && moving) {
			moves();
			location.href = 'http://' + d.ip + (d.web === 80 ? '' : ':' + d.web) + '/ds/kept/' + d.print.slice(0, 8);
			await wait(NEAR);
			window.stop();      // no answer: else the browser's own page comes in place of this one
		}
		for (let i = 0; i < TRIES && pc && moving; i++) {
			start(take, lost);
			await wait(TRY);
		}
		if (pc && moving) { moving = false; d.close(); lost(); }
	}
	d.close = () => {
		const was = pc;
		pc = null;
		if (was) was.close();
	};
	addEventListener('pagehide', d.close);

	async function connect(mine) {
		await mine.setLocalDescription();
		const mid = /^a=mid:(\S+)/m.exec(mine.localDescription.sdp)[1];
		await mine.setRemoteDescription({ type: 'answer', sdp: [
			'v=0', 'o=- 1 1 IN IP4 ' + d.ip, 's=-', 't=0 0', 'a=ice-lite', 'a=group:BUNDLE ' + mid,
			'm=application ' + d.port + ' UDP/DTLS/SCTP webrtc-datachannel', 'c=IN IP4 ' + d.ip, 'a=mid:' + mid,
			'a=ice-ufrag:' + d.print.slice(0, 8), 'a=ice-pwd:' + d.key,
			'a=fingerprint:sha-256 ' + d.print.toUpperCase().match(/../g).join(':'),
			'a=setup:passive', 'a=sctp-port:5000', 'a=max-message-size:2065',
			'a=candidate:1 1 udp 2130706431 ' + d.ip + ' ' + d.port + ' typ host', 'a=end-of-candidates', '',
		].join('\r\n') });
	}

	/* For a code that this page is too old to read: get the newer page, and
	 * open it in this one's place, with the code. False when there is none. */
	d.update = async () => {
		const reg = workers && await workers.getRegistration();
		try {
			if (reg) await reg.update();
		} catch (e) { /* no internet: the page says what to do */ }
		const next = reg && (reg.installing || reg.waiting);
		if (!next) return false;
		while (next.state === 'installing') await new Promise(done => next.addEventListener('statechange', done, { once: true }));
		if (next.state !== 'installed') return false;
		workers.addEventListener('controllerchange', () => location.reload());
		next.postMessage('now');
		return true;
	};

	/* Kept on the phone for a handheld's own hotspot, which has no internet.
	 * Called once this page has loaded all its files, or has failed: from
	 * then on a newer set can take the old one's place, for the next visit.
	 * Done when the page is kept, or cannot be. */
	d.keep = () => d.kept = keep().catch(() => {});
	async function keep() {
		if (!workers) return;
		const reg = await workers.register('sw.js', { updateViaCache: 'none' });
		const next = () => { if (reg.waiting) reg.waiting.postMessage('now'); };
		next();
		reg.addEventListener('updatefound', () => reg.installing.addEventListener('statechange', next));
		const first = !reg.active && (reg.installing || reg.waiting);
		while (first && first.state !== 'activated' && first.state !== 'redundant')
			await new Promise(done => first.addEventListener('statechange', done, { once: true }));
	}
})();
