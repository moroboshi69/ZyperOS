/* SPDX-License-Identifier: GPL-3.0-only */
/* Browser-local DS. The existing play page handles the pad, keys, canvas,
 * Sound switch and audio permission. The worker owns the game and socket. */
'use strict';

window.DSGuest = function ({ canvas, game, t, stats, place, secret, keep, atDoor, start, held, end }) {
	const get = id => document.getElementById(id);
	const panel = get('dsjoin'), mic = get('blow');
	const view = DSView.create(canvas);
	const loader = DSLoading.create(panel, t);
	const direct = window.DSDirect;         // this page is from zyperos.com (site/play)
	let mode = 'stacked', swapped = false;
	let worker, running = false, audio = null, next = 0, drawing;
	let pad = 0, pen = null, blowing = null, key = false, x = -1, y = -1;

	function say(state, info) {
		FRAME.gate.down();
		loader.show(state, info);
	}

	function stop() {
		if (worker) worker.terminate();
		worker = null;
		if (direct) direct.close();
		if (running) {
			running = false;
			end();
		}
	}

	// One native stereo buffer per frame. Keep a short lead without accumulating
	// old audio after a tab suspension. No audio input device is requested.
	function play(pcm, rate) {
		if (!audio || audio.state !== 'running' || !pcm) return;
		stats.sound.got++;
		const now = audio.currentTime;
		if (next > now + 0.12) return;
		if (next < now + 0.003) next = now + 0.035;
		const buffer = audio.createBuffer(2, pcm.length / 2, rate);
		for (let c = 0; c < 2; c++) {
			const output = buffer.getChannelData(c);
			for (let i = 0; i < output.length; i++) output[i] = pcm[i * 2 + c] / 32768;
		}
		const source = audio.createBufferSource();
		source.buffer = buffer;
		source.connect(audio.destination);
		source.start(next);
		next += buffer.duration;
		stats.sound.played++;
	}

	function receive({ data: m }) {
		// The page has all its files, or it asks for no more of them: now a
		// newer one may come, also in place of one that was kept broken.
		if (direct && (m.state === 'ready' || m.state === 'error')) direct.keep();
		if (m.pixels) {
			if (!document.hidden) {
				view.draw(m.pixels);
				stats.frame = m.frame;
				play(m.pcm, m.rate);
			}
			worker.postMessage({ recycle: m.pixels }, [m.pixels.buffer]);
		} else if (m.state === 'playing') {
			panel.hidden = true;
			running = true;
			start();
		} else if (m.state === 'held') {
			held(m.on);
		} else if (m.state === 'ready') {
			if (direct && !secret()) return say('scan');
			say('connecting');
			join();
		} else if (m.state === 'in') {
			keep(m.key);
		} else if (m.state === 'pin' || m.state === 'wrong' || m.state === 'closed' ||
		           (m.state === 'lost' && FRAME.gate.busy())) {
			panel.hidden = true;
			atDoor(m.state, m.left);
		} else if (m.state === 'lost') {
			stop();
			say('error');
		} else if (m.state === 'ended' || m.state === 'error' || m.state === 'declined' || m.state === 'full' || m.state === 'unreachable') {
			const played = running;
			stop();
			if (!played) say(m.state, m);
		} else if (m.state === 'slow') {
			stop();
			slow();
		} else say(m.state, m);
	}

	/* An iPhone or iPad is fast on a page from a secure address (Safari on
	 * iOS 27, ds-worker.js). The handheld then shows the code for that page.
	 * Another device, or a handheld without that code, has to change. */
	function slow() {
		const phone = navigator.maxTouchPoints > 1 && /^Apple/.test(navigator.vendor);
		if (!phone || location.protocol !== 'http:') return say('slow');
		fetch('/play/slow', { method: 'POST' }).then(r => r.text()).then(way => say(way === 'scan' ? way : 'slow'), () => say('slow'));
	}

	/* With the code's key or the typed PIN, or with neither: where nobody is
	 * asked who comes, and where the gate asks next */
	function join() {
		const tell = (data, parts) => { if (worker) worker.postMessage(data, parts); };
		// A page from a secure address has its own way to the handheld.
		if (direct) direct.open(channel => tell({ join: secret(), channel }, [channel]), () => tell({ lost: true }), () => say('rejoin'));
		else tell({ join: secret() });
	}

	function input(release = false) {
		const blow = blowing !== null || key;
		if (mic.getAttribute('aria-pressed') !== String(blow)) mic.setAttribute('aria-pressed', String(blow));
		if (running) worker.postMessage({ pad, x, y, blow, release });
	}

	// Changing layout ends just the stylus. A thumb holding a direction
	// or a button stays down. Cancel any pen tap not polled yet too.
	function releasePen() {
		pen = null;
		x = y = -1;
		input(true);
	}
	function layout(button) {
		if (button.id === 'dsswap') swapped = !swapped;
		else mode = button.dataset.view;
		releasePen();
		for (const row of document.querySelectorAll('.dsgroup button'))
			row.setAttribute('aria-pressed', row.id === 'dsswap' ? swapped : row.dataset.view === mode);
		view.mode(mode, swapped);
		place();
	}
	window.addEventListener('resize', () => { if (running) releasePen(); });

	function point(p) {
		const u = p ? p.x : -1, v = p ? p.y : -1;
		if (x === u && y === v) return;
		x = u;
		y = v;
		input();
	}

	function lift(e) {
		if (pen === e.pointerId) {
			pen = null;
			x = y = -1;
			input();
		}
		if (blowing === e.pointerId) {
			blowing = null;
			input();
		}
	}

	document.addEventListener('pointermove', e => {
		if (e.pointerId === pen) point(view.point(e.clientX, e.clientY));
	});
	document.addEventListener('pointerup', lift);
	document.addEventListener('pointercancel', lift);
	game.addEventListener('lostpointercapture', lift);
	mic.hidden = false;
	mic.title = t('play.ds.blow');
	for (const kind of ['keydown', 'keyup']) document.addEventListener(kind, e => {
		const down = kind === 'keydown';
		if (!running || (e.code !== 'KeyM' && !(e.target === mic && e.code === 'Space'))) return;
		if (down && (e.altKey || e.metaKey || e.ctrlKey)) return;
		e.preventDefault();
		if (key !== down) { key = down; input(); }
	});

	say('preparing', { title: '' });
	try {
		worker = new Worker('ds-worker.js');
		worker.onmessage = receive;
		worker.onerror = () => receive({ data: { state: 'error' } });
	} catch (err) { receive({ data: { state: 'error' } }); }

	return {
		stop, layout, releasePen, join,
		output(context, visible) {
			if (audio === context && drawing === visible) return;
			drawing = visible;
			if (audio !== context) next = 0;
			audio = context;
			if (worker) worker.postMessage({ output: true, visible, sound: !!audio });
		},
		clear() {
			key = false;
			pen = blowing = null;
			x = y = -1;
			pad = 0;
			mic.setAttribute('aria-pressed', 'false');
			if (running) worker.postMessage({ clear: true });
		},
		pad(bits) { pad = bits; input(); },
		down(e) {
			if (!running) return true;
			if (e.target === mic) {
				if (blowing === null) { blowing = e.pointerId; input(); }
				return true;
			}
			const r = canvas.getBoundingClientRect();
			if (e.clientX < r.left || e.clientX >= r.right || e.clientY < r.top || e.clientY >= r.bottom) return false;
			const p = view.point(e.clientX, e.clientY);
			if (pen === null && p) {
				pen = e.pointerId;
				point(p);
			}
			return true;
		},
	};
};
