/* SPDX-License-Identifier: GPL-3.0-only */
/* A guest player of the game on the handheld, the browser half: the game's
 * picture from the handheld, and the player's pad back to it (ZyperNet,
 * src/zypernet/stream.c). Player 2 on the NES; the handheld says which player.
 *
 * No framework and no build step, as the File Transfer page (res/web/app.js):
 * the handheld serves this file exactly as it is written. pad.js, loaded
 * before it, has where the pad's parts are and which buttons a finger holds,
 * as plain functions; this file draws what they say and sends the mask.
 *
 * host.js, loaded before it too, is the server's own word of what the handheld
 * plays: a Nintendo DS is no picture but a DS of the page's own (guest.js).
 *
 * One WebSocket, /play/ws. From the handheld, a frame as a binary message
 * (src/zypernet/codec.h: 'F', the flags, the size, the frame's number, a palette
 * when one changed, then the frame's palette indices, raw-deflated and XORed
 * with the frame before unless it is a KEY; a system after the NES has
 * frames with MOVES, each 16 by 16 block XORed with the frame before moved
 * as the game scrolled it, and WIDE ones, 5-6-5 pixels with no palette, for
 * a picture of more than 256 colors), and the status as text, "S" and
 * a line of JSON: {"state":"playing","player":N,"buttons":M}, this browser
 * is player N with the game's buttons M; "taken", every player's place
 * held; "stopped", the handheld turned multiplayer off with the game going
 * on (the page keeps trying, for when it is turned on again); "ended", the
 * game's end; and on the network the handheld has joined, "pin", the code's
 * key or the PIN asked for, "in" with the "key" that a right PIN stands for,
 * "wrong" with the tries "left", or "closed" (too many wrong PINs: a new one
 * on the handheld), the door, below.
 * To it, binary only: 'A' and a frame's number once that frame is drawn, 'P'
 * and the buttons held, 'V' and 1 or 0 for picture on or off,
 * 'K' for a KEY next when it has no frame to add a
 * delta to, 'U' and 1 or 0 for the game's sound too or no more of it, 'N' and
 * the key or the PIN when it is asked who comes. The sound comes as a binary
 * message of its own ('U', src/zypernet/sound.h) to a page that asked. A frame is sent only while fewer than two wait
 * for their ack, and drops a guest that holds one unacked and says nothing
 * for 5 s. The page acks any in-flight pictures even when it stops video.
 *
 * The first thing it asks is whether the browser can unpack a frame at all
 * (raw deflate: Safari 16.4, Chrome 103). Above that question only the words
 * are put in; everything else is set up in play(), after it, so a browser too
 * old for the game is told so before anything newer than it can stop the
 * page.
 */
'use strict';

/* The page's own DS meets the handheld's by radio, on the same socket */
const dsPage = window.ZYPERNET.ds;
let local = null;
/* zyperos.com has the DS's page too, for a phone that is fast only on a page
 * from a secure address (site/play). Its own script has read the code by then,
 * and no PIN opens its link, so it has no gate. */
const site = window.DSDirect;
// Another code in the same tab changes only the fragment, which loads no page.
addEventListener('hashchange', () => location.reload());

const $ = (id) => document.getElementById(id);

/* The words (t, tn) and the page's frame are frame.js's, loaded before this
 * file: the handheld's language from /i18n.js, the PIN's gate, a state that
 * takes the whole page, and the guards against a zoom. */
const { t, tn } = FRAME;
document.title = t('play.name');

/* What tools/play-check.py reads: the number of the frame last drawn and the
 * acks sent. The page itself never reads them back. */
const playStats = window.playStats = { frame: 0, acks: 0 };

const game = $('game');
const view = $('view');
const pad = $('pad');
const dpad = $('dpad');

/* ---- the status ------------------------------------------------------------ */

let state = '';                 /* connecting, playing, full, stopped or ended */

/* The status, and the tab: the player's number while it plays, the page's
 * name else */
function show(s, player) {
	state = s;
	if (s !== 'playing') openMenu(false);
	pollGamepads();
	game.dataset.state = s;
	const text = s === 'playing' ? t('play.state.player', player)
		: s === 'full' ? t('play.state.full')
		: s === 'stopped' ? t('play.state.stopped')
		: s === 'ended' ? t('play.state.ended')
		: t('play.state.connecting');
	$('state').textContent = text;
	/* A state the friend can do nothing in takes the whole page */
	const line = s === 'full' ? t('play.state.full_sub')
		: s === 'stopped' ? t('play.state.stopped_sub')
		: s === 'ended' ? t('play.state.ended_sub') : '';
	if (L) light();
	game.dataset.dot = s === 'playing' ? 'on' : s === 'connecting' ? 'wait' : s === 'stopped' ? 'off' : 'warn';
	if (line) FRAME.fullPage(text, line);
	else FRAME.clearPage();
	document.title = s === 'playing' ? text : t('play.name');
	keysLamp();
}

/* A DS match stands still for the other player. It is still the match. */
function held(on) {
	if (state !== 'playing') return;
	$('state').textContent = on ? t('play.ds.held') : document.title;
	game.dataset.dot = on ? 'wait' : 'on';
}

/* ---- the picture --------------------------------------------------------- */

const canvas = $('screen');
const ctx = canvas.getContext('2d', { alpha: false });
let pictureOn = true, controllerOnly = false;
const drawing = () => pictureOn && !controllerOnly && !document.hidden;

function paint({ w, h, pixels }, frame) {
	if (canvas.width !== w || canvas.height !== h) {
		canvas.width = w;
		canvas.height = h;
		place();
	}
	ctx.putImageData(new ImageData(new Uint8ClampedArray(pixels), w, h), 0, 0);
	playStats.frame = frame;
}

function ack(sock, n) {
	if (sock !== ws || sock.readyState !== WebSocket.OPEN) return;
	sock.send(Uint8Array.of(0x41, n & 255, n >>> 8 & 255, n >>> 16 & 255, n >>> 24));
	playStats.acks++;
}

/* A worker owns the delta chain for one continuous run of pictures. The
 * two-frame socket window bounds work queued here too. Closing the reader
 * retires any in-flight pictures in order, so a late result cannot paint
 * over a new session. */
function reader(sock) {
	const pending = [];
	let worker, fallback, closed = false;
	function done(result) {
		if (closed || sock !== ws) return;
		const n = pending.shift();
		if (!result) askKey(sock);
		else {
			if (drawing()) paint(result, n);
			const buf = result.pixels;
			if (worker) worker.postMessage({ recycle: buf }, [buf]);
			else fallback.recycle(buf);
		}
		ack(sock, n);
	}
	function drain() {
		if (worker) worker.terminate();
		worker = null;
		for (const n of pending) ack(sock, n);
		pending.length = 0;
	}
	if (!sock.workerFailed && typeof Worker === 'function') {
		try {
			worker = new Worker('decoder.js');
			worker.onmessage = e => { if (worker) done(e.data); };
			worker.onerror = e => {
				e.preventDefault();
				if (closed || sock !== ws || !worker) return;
				sock.workerFailed = true;
				drain();
				sock.keyAsked = false;
				askKey(sock);
				fallback = PlayDecoder();
				playStats.worker = false;
			};
		} catch (e) { sock.workerFailed = true; }
	}
	playStats.worker = !!worker;
	if (!worker) fallback = PlayDecoder();
	return {
		read(buf, n) {
			pending.push(n);
			if (worker) worker.postMessage({ frame: buf }, [buf]);
			else fallback.read(buf).then(done);
		},
		close() { closed = true; drain(); }
	};
}

function askKey(sock) {
	if (sock.keyAsked || sock.readyState !== WebSocket.OPEN) return;
	sock.keyAsked = true;
	sock.send(Uint8Array.of(0x4b));
}

/* Whether this page draws the picture now: 'V', and with a 1 a whole one comes
 * first. What was on its way at a 0 still wants its acks. */
function pictureAsk() {
	const sock = ws;
	if (!sock || state !== 'playing' || sock.readyState !== WebSocket.OPEN) return;
	const on = drawing();
	if (sock.picture === on) return;
	sock.picture = on;
	sock.keyAsked = false;
	if (sock.video) sock.video.close();
	sock.video = on ? reader(sock) : null;
	sock.keyAsked = on;
	sock.send(Uint8Array.of(0x56, on ? 1 : 0));
}

function frame(sock, buf) {
	if (buf.byteLength < 10) return;
	const v = new DataView(buf);
	if (v.getUint8(0) !== 0x46) return;
	const n = v.getUint32(6, true);
	if (v.getUint8(1) & PlayPicture.KEY) sock.keyAsked = false;
	if (!sock.video || sock.keyAsked) ack(sock, n);
	else sock.video.read(buf, n);
}

/* ---- the pad ------------------------------------------------------------ */

/* Every RetroPad button the page can draw: its libretro bit (the mask's, the
 * one ZyperNet puts in the share) and its label; a computer's keys for them are
 * pad.js's (KEYS). `dpad` is an arm of the d-pad;
 * `face` B and A, the right half's; `more` a game's other round buttons, in
 * a row over them, or, in a game that has Y, X, B and A, Y and X in a diamond
 * with those two and L and R as bars over the halves (pad.js says which);
 * `mid` the pills. A game draws, reads and sends only the
 * buttons in its mask (`has`): the NES's until the status names others.
 * Where each is, and which a finger holds, is pad.js's. */
const PAD = [
	{ bit: 4, dir: 'up', place: 'dpad' },
	{ bit: 5, dir: 'down', place: 'dpad' },
	{ bit: 6, dir: 'left', place: 'dpad' },
	{ bit: 7, dir: 'right', place: 'dpad' },
	{ bit: 10, id: 'l', label: 'L', place: 'more' },
	{ bit: 1, id: 'y', label: 'Y', place: 'more' },
	{ bit: 0, id: 'b', label: 'B', place: 'face' },
	{ bit: 9, id: 'x', label: 'X', place: 'more' },
	{ bit: 8, id: 'a', label: 'A', place: 'face' },
	{ bit: 11, id: 'r', label: 'R', place: 'more' },
	{ bit: 2, id: 'select', label: 'SELECT', place: 'mid' },
	{ bit: 3, id: 'start', label: 'START', place: 'mid' },
];
const NES = PlayPad.NES;          /* B SELECT START UP DOWN LEFT RIGHT A */
const ALL = PAD.reduce((m, b) => m | 1 << b.bit, 0);
const ARM = {};                 /* a d-pad direction: its bit */
for (const b of PAD) if (b.dir) ARM[b.dir] = 1 << b.bit;
const DPAD = PlayPad.DPAD, AB = PlayPad.AB;

/* The pad is pixel art (art.js, written by design/tools/genpad.py from
 * design/pixel/pad): one grid for every part, a cell as many whole device
 * pixels as pad.js's layout says, a cell of outline round each part. Two
 * sets of the same shapes: off-white keys on a light page and dark keys
 * on a dark one. A held part is the accent, sunk, and the d-pad leans to
 * the held side, as a real one tips on its pivot: the art has the leaned
 * d-pad for each of the eight directions, half way and all the way, and
 * the page plays them, out as the thumb comes down and back at the lift;
 * B and A go down into their wells in the same two steps. With Reduce
 * Motion nothing moves. The buttons answer at the touch
 * (pad.js); this only draws. */
const ART = window.PlayArt || { pal: {}, s: {} };
/* The bar's switch and dot are on a grid of their own: 2 CSS px a cell */
const BAR_CELL = 2;
/* A step of the lean: flat, half way, all the way, 55 ms apart, so the whole
 * lean takes a little over a tenth of a second (DESIGN.md's zyper-tilt is
 * 160 ms) */
const LEAN_STEP_MS = 55;
const lean = { dir: '', step: 0, timer: 0 };
/* B and A go down into their wells as a real key does: down at the touch
 * itself and all the way a moment after, quicker than they come up; each
 * its own, so the two held together go down together. A key that is down
 * moves a little with the finger that drags on it, by whole cells: this
 * part of the finger's distance from the key's middle, two cells at the
 * most, so it stays in its well. */
const PRESS_DOWN_MS = 24, PRESS_UP_MS = 45;
const KEY_SLIDE = 0.12, KEY_SLIDE_MAX = 2;
const FACE = ['a', 'b', 'x', 'y'];
const press = {};
for (const id of FACE) press[id] = { step: 0, timer: 0, ox: 0, oy: 0 };

/* How far each held key is moved by its finger, in cells; true when that
 * changed */
function keySlide() {
	let changed = false;
	for (const id of FACE) {
		const p = press[id], bit = PlayPad.BIT[id];
		let ox = 0, oy = 0;
		/* Y and X only where they are keys of a diamond */
		if (L && L[id] && !still.matches) {
			for (const f of fingers.fingers.values()) {
				if (f.place !== 'face' || !(f.bits & bit) || !f.p) continue;
				const cap = (v) => Math.max(-KEY_SLIDE_MAX, Math.min(KEY_SLIDE_MAX, Math.round(v * KEY_SLIDE / L.cell)));
				ox = cap(f.p.x - L[id].cx);
				oy = cap(f.p.y - L[id].cy);
			}
		}
		if (ox !== p.ox || oy !== p.oy) changed = true;
		p.ox = ox;
		p.oy = oy;
	}
	return changed;
}
const still = window.matchMedia ? window.matchMedia('(prefers-reduced-motion: reduce)') : { matches: false };

let L = null;                   /* where everything is now (pad.js's layout) */
let arms = [];                  /* the d-pad's arms (play) */
let buttons = [];               /* the buttons that are not the d-pad (play) */
const keys = new Map();         /* KeyboardEvent.code: bit */
let has = 0;                    /* the buttons this game has */
let mask = 0;                   /* the ones held, always within has */
let ws = null;
let retry = 0;                  /* the next try's timer */
/* Every finger down and what it holds (pad.js) */
const standardPad = PlayPad.pad(() => L, () => has);
let fingers = standardPad;
let n64 = null, stickX = 0, stickY = 0, padX = 0, padY = 0;
const stickNames = { start: t('play.key.enter'), z: t('play.n64.space') };

const screens = $('dsscreens'), menu = $('dsmenu');
let display = 'standard', physical = 0, polling = 0;

// The transport is ready at GO. The game still owns wireless association.
// Keep one copy of the instructions. The first input reaches the game.
let guideTimer = 0;
function tuckGuide() {
	if (!guideTimer) return;
	clearTimeout(guideTimer);
	guideTimer = 0;
	menu.append($('dsready'));
}

function openMenu(open) {
	if (open) tuckGuide();
	menu.hidden = !open;
	screens.setAttribute('aria-expanded', String(open));
}

// Touch browsers can retarget a near miss to a nearby button. Use the
// original contact in CSS pixels, including fractional layout coordinates.
function insideButton(e, element) {
	const r = element.getBoundingClientRect();
	return e.clientX >= r.left && e.clientX < r.right && e.clientY >= r.top && e.clientY < r.bottom;
}

function selectView(button) {
	if (button === screens) return openMenu(menu.hidden);
	openMenu(false);
	if (!button.dataset.display) {
		if (local) local.layout(button);
		return;
	}
	// A change of placement ends touches, never a keyboard or gamepad
	// button. A captured finger cannot land on the newly exposed LCD.
	fingers.clear();
	if (local) local.clear();
	display = game.dataset.display = button.dataset.display;
	for (const row of menu.querySelectorAll('[data-display]'))
		row.setAttribute('aria-pressed', row.dataset.display === display);
	setButtons(has);
	if (local && mask) local.pad(mask);
}

function pollGamepads() {
	cancelAnimationFrame(polling);
	polling = 0;
	let m = 0, x = 0, y = 0;
	// Some browsers do not expose Gamepad on HTTP. Never ask for access
	// or poll an empty list continuously.
	if (!document.hidden && reaches() && state === 'playing' && navigator.getGamepads) {
		try {
			for (const pad of navigator.getGamepads()) {
				if (!pad || pad.connected === false || pad.mapping !== 'standard') continue;
				if (n64) {
					const input = n64.gamepad(pad);
					m |= input.bits;
					const [sx, sy] = input.stick;
					if (sx*sx+sy*sy > x*x+y*y) { x = sx; y = sy; }
				} else m |= PlayPad.gamepad(pad);
				if (!polling) polling = requestAnimationFrame(pollGamepads);
			}
		} catch (err) { /* unavailable in this browser or frame */ }
	}
	if (physical !== m || padX !== x || padY !== y) {
		padX = x; padY = y;
		if (m) tuckGuide();
		physical = m;
		update();
	}
}

function sendPad() {
	if (local) return local.pad(mask);
	// The PIN exchange comes first. A new socket must name its
	// controller before the first packet, even across a reconnect.
	if (!ws || ws.readyState !== WebSocket.OPEN || ws.n64 === undefined) return;
	if (n64) ws.send(n64.packet(mask, stickX, stickY));
	else ws.send(Uint8Array.of(0x50, mask & 255, mask >> 8));
}

/* The screen's safe area, from the padding play.css gives #safe */
function safeArea() {
	const s = getComputedStyle($('safe'));
	return { top: parseFloat(s.paddingTop) || 0, right: parseFloat(s.paddingRight) || 0,
		bottom: parseFloat(s.paddingBottom) || 0, left: parseFloat(s.paddingLeft) || 0 };
}

function box(e, x, y, w, h) {
	e.style.left = x + 'px';
	e.style.top = y + 'px';
	e.style.width = w + 'px';
	e.style.height = h + 'px';
}

/* Every part where pad.js's layout has it, for the screen as it is now: at
 * the start, and when the screen turns or changes size, the game's buttons
 * or its picture's size change */
/* One high-resolution axis on SNES uses rectangular pixels. Give the
 * other axis two display cells, keeping every source sample on the canvas. */
function displayPixels(w, h) {
	if (dsPage || n64) return { w, h };
	if (w >= 480 && h < 400) return { w, h: h * 2 };
	if (h >= 400 && w < 480) return { w: w * 2, h };
	return { w, h };
}

function place() {
	const g = game.getBoundingClientRect();
	if (g.width <= 0 || g.height <= 0) return;
	const o = { inset: safeArea(), dpr: window.devicePixelRatio || 1,
		picture: displayPixels(canvas.width, canvas.height), has, display };
	/* A computer's keys beside the buttons, and the arrows under the d-pad;
	 * a page that shows them itself (the site's demo) has no button for them */
	guided = display === 'standard' && keyboard() && $('keysbtn').getAttribute('aria-pressed') === 'true';
	o.arrows = getComputedStyle($('keysbtn')).display !== 'none';
	if (n64) L = n64.layout(g.width, g.height, { ...o, noPicture: controllerOnly });
	else L = guided ? PlayPad.guide(g.width, g.height, o) : PlayPad.layout(g.width, g.height, o);
	game.classList.toggle('side', L.side);
	if (dsPage) game.classList.toggle('compact', L.side && (L.bar.w - L.pic.w) / 2 - L.gut < 192);
	game.classList.toggle('guide', guided);
	document.documentElement.style.setProperty('--gut', L.gut + 'px');
	box(document.querySelector('.bar'), L.bar.x, L.bar.y, L.bar.w, L.bar.h);
	box(view, L.view.x, L.view.y, L.view.w, Math.max(L.view.h, L.pic.h));
	canvas.style.width = L.pic.w + 'px';
	canvas.style.height = L.pic.h + 'px';
	const d = L.dpad;
	box(dpad, d.cx - d.d / 2, d.cy - d.d / 2, d.d, d.d);
	for (const e of buttons) {
		const id = e.id;
		if (L[id] && L[id].r) {
			/* B and A, and a diamond's Y and X */
			box(e, L[id].cx - L[id].r, L[id].cy - L[id].r, 2 * L[id].r, 2 * L[id].r);
			e.style.fontSize = Math.round(L[id].r * 0.66) + 'px';
		} else if (L[id]) {
			/* SELECT and START, and a diamond's L and R */
			box(e, L[id].x, L[id].y, L[id].w, L[id].h);
		} else {
			const m = L.more.find((x) => x.id === id);
			if (m) {
				box(e, m.x, m.y, m.w, m.h);
				e.style.fontSize = Math.round(m.w * 0.4) + 'px';
			}
		}
	}
	light();
}

/* ---- Picture off: Zyper asleep in the picture's frame --------------------- */

/* He is the launcher's own Zyper (art.js's frames and z's, from
 * src/zyperbody.c), on the canvas over the picture and in the picture's own
 * pixels, and he falls asleep as in Try It and on the clock: he lies down
 * (move), his head goes down onto his paws over zyper-doze (out), his eyes
 * shut at 60% of it, and at its end he curls up: a breath in and out over
 * zyper-sleep, his three z's each going up and fading in and out over
 * zyper-z, a third of it after the last, where the launcher has them
 * (zy_zee_at's lanes and steps). With Reduce Motion he is curled up at
 * once and lies still, a z in each lane. The picture's canvas under him is
 * not drawn on meanwhile. */
const nap = $('nap');
const token = (name, ms) => parseFloat(getComputedStyle(document.documentElement).getPropertyValue(name)) || ms;
let napFrom = 0, napAt = 0, napRaf = 0;

function drawNap(t) {
	const N = ART.nap, w = canvas.width, h = canvas.height;
	if (!N) return;
	if (nap.width !== w || nap.height !== h) {
		nap.width = w;
		nap.height = h;
	}
	const g = nap.getContext('2d'), moving = !still.matches;
	/* A cell of his in the picture's pixels: he is two fifths of its width */
	const c = Math.max(1, Math.round(Math.min(w / 85, h / 72)));
	const put = (rs, x0, y0) => {
		for (let y = 0; y < rs.length; y++) {
			const row = rs[y];
			for (let x = 0; x < row.length;) {
				const ch = row[x];
				let n = 1;
				while (x + n < row.length && row[x + n] === ch) n++;
				if (ch !== '.') {
					g.fillStyle = ART.pal[ch];
					g.fillRect(x0 + x * c, y0 + y * c, n * c, c);
				}
				x += n;
			}
		}
	};
	g.globalAlpha = 1;
	g.fillStyle = ART.pal.s;
	g.fillRect(0, 0, w, h);
	const layers = window.zyperNap(N, t, moving, (name, fallback) => token('--t-' + name, fallback));
	const body = sprite(layers[0][0]);
	const x0 = Math.round((w / c - body[0].length) / 2 - 3) * c;
	const y0 = Math.round((h / c - body.length) / 2 + 1) * c;
	for (const [key, dx, dy, alpha] of layers) {
		g.globalAlpha = alpha;
		put(sprite(key), x0 + dx * c, y0 + dy * c);
	}
	g.globalAlpha = 1;
}

/* Asleep from now (Picture switched off), or awake: show every settling pose, then sample the native breath
 * while the page shows, one when nothing may move */
function sleep() {
	if (napRaf) cancelAnimationFrame(napRaf);
	napRaf = 0;
	if (pictureOn) return;
	napFrom = performance.now();
	napAt = 0;
	const settling = token('--t-move', 160) + token('--t-zyper-doze', 600);
	const step = (now) => {
		napRaf = 0;
		if (pictureOn) return;
		if (!napAt || napAt - napFrom < settling || Math.floor((now-napFrom)/20) !== Math.floor((napAt-napFrom)/20)) {
			napAt = now;
			// The first frame timestamp can precede the toggle event.
			drawNap(Math.max(0, now - napFrom));
		}
		if (!still.matches) napRaf = requestAnimationFrame(step);
	};
	step(napFrom);
}

/* A sprite's rows from its runs ("w4.2k": w w w w . . k), made once */
const rows = {};
function sprite(name) {
	if (!rows[name] && ART.s[name])
		rows[name] = ART.s[name].map((r) => r.replace(/(\D)(\d+)/g, (m, ch, n) => ch.repeat(+n)));
	return rows[name];
}

/* The page's colors for the art: the palette's own, but the accent's two
 * letters, which are the handheld's accent (theme.css) and its shade; and
 * the set for the page's ground, which is the phone's light or dark: ink on
 * a dark one */
let colors = null, dark = false;
function palette() {
	const css = getComputedStyle(document.documentElement);
	const rgb = (v) => (v.match(/[\d.]+/g) || [0, 0, 0]).slice(0, 3).map(Number);
	const g = rgb(css.backgroundColor);
	dark = 0.2126 * g[0] + 0.7152 * g[1] + 0.0722 * g[2] < 128;
	const a = rgb(getComputedStyle($('a')).getPropertyValue('--accent-rgb') || '190, 242, 60');
	/* What is written on a held key (X in the art, the text's own color
	 * there) is the text that sits on the accent */
	colors = Object.assign({}, ART.pal, {
		l: 'rgb(' + a.join(',') + ')',
		L: 'rgb(' + a.map((v) => Math.round(v * 0.67)).join(',') + ')',
		X: getComputedStyle($('a')).getPropertyValue('--on-accent').trim() || ART.pal.s,
	});
}

/* What is held, on the pad: the same for a key as for a finger. The whole
 * pad drawn again on its canvas, which is the screen's own pixels: the
 * wells, the d-pad with the light of its direction and its held arms, B and
 * A, SELECT and START, a game's other buttons, and the bar's switch and
 * dot. Only when something changed: a press, a lift, a new size. */
function light() {
	for (const k of buttons) k.classList.toggle('on', k.id === 'stick' ? !!(stickX || stickY) : (mask & 1 << k.dataset.bit) !== 0);
	for (const g of arms) g.classList.toggle('on', (mask & ARM[g.dataset.dir]) !== 0);
	if (!L) return;
	const cv = $('art'), k = window.devicePixelRatio || 1;
	const gr = game.getBoundingClientRect();
	const w = Math.max(1, Math.round(gr.width * k)), h = Math.max(1, Math.round(gr.height * k));
	if (cv.width !== w || cv.height !== h) {
		cv.width = w;
		cv.height = h;
	}
	/* Shown at exactly its own pixels: on a phone whose pixels are 1.5,
	 * 2.25 or 2.625 to a CSS px the page is not a whole number of them
	 * wide, and a canvas stretched over it by a part of a pixel would draw
	 * one column of cells wider than the rest */
	cv.style.width = w / k + 'px';
	cv.style.height = h / k + 'px';
	if (!colors) palette();
	const g = cv.getContext('2d');
	g.clearRect(0, 0, w, h);
	const set = dark ? 'dark' : 'light';
	const c = Math.max(1, Math.round(L.cell * k)), cb = Math.max(1, Math.round(BAR_CELL * k));
	/* A sprite with its middle at (cx, cy) CSS px, moved by whole cells */
	const blit = (name, cx, cy, cell, dx, dy) => {
		const rs = sprite(name);
		if (!rs) return;
		const x0 = Math.round(cx * k - rs[0].length * cell / 2) + (dx || 0) * cell;
		const y0 = Math.round(cy * k - rs.length * cell / 2) + (dy || 0) * cell;
		for (let y = 0; y < rs.length; y++) {
			const row = rs[y];
			for (let x = 0; x < row.length;) {
				const ch = row[x];
				let n = 1;
				while (x + n < row.length && row[x + n] === ch) n++;
				if (ch !== '.') {
					g.fillStyle = colors[ch];
					g.fillRect(x0 + x * cell, y0 + y * cell, n * cell, cell);
				}
				x += n;
			}
		}
	};
	const dir = mask & DPAD;
	const vx = (dir & ARM.right ? 1 : 0) - (dir & ARM.left ? 1 : 0), vy = (dir & ARM.down ? 1 : 0) - (dir & ARM.up ? 1 : 0);
	if (n64) n64.draw(g, k, L, mask, stickX, stickY, colors, set, sprite, guided, stickNames);
	else if (display !== 'screen' && (has & DPAD)) {
		const name = [vy < 0 ? 'up' : vy > 0 ? 'down' : '', vx < 0 ? 'left' : vx > 0 ? 'right' : ''].filter(Boolean).join('-');
		blit(set + '-well', L.dpad.cx, L.dpad.cy, c);
		if (dir) blit('glow-' + name, L.dpad.cx, L.dpad.cy, c);
		/* The lean: toward the held side a step at a time, and back the same
		 * way after the lift; flat at the touch itself, its arms lit */
		if (name) lean.dir = name;
		const want = name && !still.matches ? 2 : 0;
		if (still.matches) lean.step = 0;
		if (lean.step !== want && !lean.timer) {
			lean.timer = setTimeout(() => {
				lean.timer = 0;
				lean.step += lean.step < (mask & DPAD && !still.matches ? 2 : 0) ? 1 : -1;
				lean.step = Math.max(0, Math.min(2, lean.step));
				light();
			}, LEAN_STEP_MS);
		}
		if (lean.step > 0 && lean.dir) {
			blit(set + '-lean-' + lean.dir + '-' + lean.step, L.dpad.cx, L.dpad.cy, c);
		} else {
			blit(set + '-dpad', L.dpad.cx, L.dpad.cy, c);
			for (const arm of ['up', 'down', 'left', 'right']) if (mask & ARM[arm]) blit('arm-' + arm, L.dpad.cx, L.dpad.cy, c);
		}
	}
	for (const e of buttons) {
		if (n64 || display === 'screen' || e.hidden) continue;
		const id = e.id, held = (mask & 1 << e.dataset.bit) !== 0;
		if (L[id] && L[id].r) {
			/* Down at the touch itself and all the way a moment after; up a
			 * step at a time after the lift. A diamond's four keys are the
			 * smaller ones (key-*), each in its own well */
			const key = L.four ? 'key-' + id : id;
			const p = press[id], bit = 1 << e.dataset.bit;
			if (still.matches) p.step = 0;
			else if (held && p.step === 0) p.step = 1;
			if (p.step !== (held && !still.matches ? 2 : 0) && !p.timer) {
				p.timer = setTimeout(() => {
					p.timer = 0;
					p.step += p.step < (mask & bit && !still.matches ? 2 : 0) ? 1 : -1;
					p.step = Math.max(0, Math.min(2, p.step));
					light();
				}, held ? PRESS_DOWN_MS : PRESS_UP_MS);
			}
			blit(set + (L.four ? '-well-key' : '-well-round'), L[id].cx, L[id].cy, c);
			blit(p.step > 0 ? key + '-press-' + p.step : held ? key + '-held' : set + '-' + key, L[id].cx, L[id].cy, c,
				held ? p.ox : 0, held ? p.oy : 0);
		} else if (L[id]) {
			/* SELECT and START; a diamond's L and R, L as wide as what is
			 * under it (the d-pad's well upright, a column on its side) */
			const name = id === 'l' && L.side ? 'l-wide' : id;
			blit(held ? name + '-held' : set + '-' + name, L[id].x + L[id].w / 2, L[id].y + L[id].h / 2, c);
		}
	}
	// Dim the completed art once: drawing every overlapping sprite with
	// reduced alpha would leave the buttons much darker than their wells.
	if (!n64 && display === 'overlay') {
		g.save();
		g.globalCompositeOperation = 'destination-out';
		g.globalAlpha = 0.55;
		g.beginPath();
		g.rect(0, 0, w, h);
		for (const id of ['dpad', ...buttons.map(b => b.id)]) {
			if (!(id === 'dpad' ? dir : mask & PlayPad.BIT[id])) continue;
			const b = L[id] || L.more.find(q => q.id === id);
			if (!b) continue;
			if (b.well) g.rect((b.cx - b.well / 2) * k, (b.cy - b.well / 2) * k, b.well * k, b.well * k);
			else g.rect(b.x * k, b.y * k, b.w * k, b.h * k);
		}
		g.fill('evenodd');
		g.restore();
	}
	/* The keys' caps, on cells of their own, each with its button */
	if (guided) {
		g.globalAlpha = reaches() ? 1 : 0.45;
		for (const q of L.caps) blit(mask & q.bit ? 'cap-' + q.cap + '-held' : set + '-cap-' + q.cap, q.cx, q.cy, Math.max(1, Math.round(L.capCell * k)));
		g.globalAlpha = 1;
	}
	const mid = (e) => {
		const r = e.getBoundingClientRect();
		return [r.left + r.width / 2 - gr.left, r.top + r.height / 2 - gr.top];
	};
	let at;
	for (const id of ['sound', 'picture']) {
		if ($(id === 'sound' ? 'soundsw' : 'picsw').hidden) continue;
		at = mid($(id).nextElementSibling);
		blit($(id).checked ? 'switch-on' : 'switch-off', at[0], at[1], cb);
	}
	if (keyboard() && display === 'standard' && $('keysbtn').getClientRects().length) {
		at = mid($('keysbtn').querySelector('i'));
		g.globalAlpha = guided ? 1 : 0.45;
		if (at[0] + gr.left > 0) blit(set + '-board', at[0], at[1], cb);
		g.globalAlpha = 1;
	}
	const dot = document.querySelector('.state i');
	if (dot.getClientRects().length) {
		at = mid(dot);
		blit(state === 'playing' ? 'dot-on' : 'dot-off', at[0], at[1], cb);
	}
}

/* The mask from every finger and key; sent at once when it changes */
function update() {
	if (!n64) keySlide();
	let m = fingers.mask() | physical;
	for (const bit of keys.values()) m |= bit;
	let x = 0, y = 0;
	if (n64) {
		const stick = fingers.stick();
		if (stick) [x, y] = stick;
		else if (m & n64.DIRECTIONS) [x, y] = n64.keyboard(m);
		else { x = padX; y = padY; }
	}
	m &= has;
	if (m !== mask || x !== stickX || y !== stickY) {
		stickX = x; stickY = y;
		mask = m;
		sendPad();
	}
	light();
}

/* A tick under the finger as a button goes down, a direction on the d-pad
 * too, where the browser can: Chrome on Android, from the first lift on
 * (when the page counts as touched) and not with the phone on silent.
 * Android's sign-in sheet, a WebView in an app without the right to
 * vibrate, takes the call and does nothing. iOS gives a page no way to do
 * it on a press: Safari has no Vibration API, and the one haptic a page can
 * cause, a switch control's (Safari 17.4), comes from a finished tap on the
 * switch itself, so on the lift and never under a pad that holds its
 * fingers. 15 ms is felt on the slow motors of cheaper phones too. */
const BUZZ_MS = 15;

function buzz() {
	if (navigator.vibrate) navigator.vibrate(BUZZ_MS);
}

/* A point of the screen in the page's own pixels, which pad.js reads */
function point(e) {
	const g = game.getBoundingClientRect();
	return { x: e.clientX - g.left, y: e.clientY - g.top };
}

/* A finger lands: what it holds is pad.js's, from here to its lift */
function down(e) {
	const f = fingers.down(e.pointerId, point(e));
	update();
	if ((f.bits & has) && e.pointerType !== 'mouse') buzz();
}

/* And slides: a tick for each button that goes down under it */
function move(e) {
	const f = fingers.fingers.get(e.pointerId);
	if (!f) return;
	const was = f.bits;
	fingers.move(e.pointerId, point(e));
	/* Drawn again only when something to draw changed: a button, the
	 * d-pad's thumb, or a held key moved a cell with its finger */
	const slid = n64 ? f.place === 'stick' : keySlide();
	if (f.bits === was && f.place !== 'dpad' && !slid) return;
	update();
	if ((f.bits & ~was & has) && e.pointerType !== 'mouse') buzz();
}

/* A computer's keys. There is a keyboard where there is a mouse, and
 * anywhere else (a tablet) from the first key that is one of the pad's. The
 * caps by the buttons say which key is which, and light with them; dim, the
 * keys do not reach the game now, as another window has the keyboard. Only
 * a page round this one (the site's demo) knows that better: it says so with
 * the event keyslamp, true or false. */
const MOUSE = window.matchMedia ? window.matchMedia('(hover: hover) and (pointer: fine)') : { matches: false };
const KEYS_OFF = 'zyperos.p2.keys';   /* its old name: a friend's browser has it */
const KEY_NAMES = { shift: t('play.key.shift'), enter: t('play.key.enter') };
let typed1 = false;             /* a key was pressed here */
let reach = null;               /* what the page round this one says */
let guided = false;             /* the caps show */
const keyboard = () => MOUSE.matches || typed1;
const reaches = () => reach === null ? document.hasFocus() : reach;

function keyName(bit) {
	const cap = PlayPad.KEYS.find((k) => PlayPad.BIT[k.id] === bit).cap;
	return KEY_NAMES[cap] || cap.toUpperCase();
}

function keysLamp() {
	$('keyslamp').hidden = !(guided && reach === null && state === 'playing' && !reaches());
	if (L) light();
}

/* The caps shown, or not, from the bar: kept for the next game */
function keysShow(on) {
	$('keysbtn').setAttribute('aria-pressed', on);
	try {
		if (on) localStorage.removeItem(KEYS_OFF);
		else localStorage.setItem(KEYS_OFF, '1');
	} catch (e) { /* a browser that keeps nothing */ }
	place();
	keysLamp();
}

function keyboardHere() {
	if (keyboard() === game.classList.contains('keyboard')) return;
	game.classList.toggle('keyboard', keyboard());
	place();
	keysLamp();
}

/* The game's buttons: drawn, named with their keys, and the only ones read or
 * sent. Any held that it has not got go at once. */
function setButtons(m) {
	has = m & (n64 ? n64.MASK : ALL);
	dpad.hidden = display === 'screen' || !(has & DPAD);
	for (const g of arms) g.toggleAttribute('hidden', !(has & ARM[g.dataset.dir]));
	for (const e of buttons) e.hidden = display === 'screen' || (e.id !== 'stick' && !(has & 1 << e.dataset.bit));
	const line = [];
	if (has & DPAD) line.push([t('play.key.arrows'), t('play.dpad')]);
	if (n64) {
		line.push(['WASD, WASD + '+KEY_NAMES.shift, t('play.n64.stick')]);
		for (const b of n64.buttons) line.push([n64.caps[b.id] || stickNames[b.id], b.label]);
	} else for (const b of PAD)
		if (b.place !== 'dpad' && has & 1 << b.bit) line.push([keyName(1 << b.bit), b.label]);
	$('keys').textContent = line.map(([key, what]) => key + ' ' + what).join(', ');
	place();
	update();
}

/* A page that is not looked at holds nothing: the keys' lifts go to
 * another window, and a hidden tab's timers slow past ZyperNet's second */
function letGo() {
	openMenu(false);
	cancelAnimationFrame(polling);
	polling = physical = padX = padY = 0;
	if (local) local.clear();
	fingers.clear();
	keys.clear();
	update();
}

/* ---- the door ------------------------------------------------------------
 *
 * On the network the handheld has joined, ZyperNet asks who comes before the
 * game, S{"state":"pin"} (src/zypernet/door.h). The code on the handheld's
 * screen carries a key after "#" (http://192.168.1.73/play/#…), which a
 * browser never sends in a request: read here, taken out of the address bar at
 * once, and kept for the tab (sessionStorage), so a reload, a link that
 * dropped, or multiplayer stopped and started again plays again by itself, as
 * the key is the same all game. It goes on the socket, 'N' and the key, only
 * when it is asked for: never on the hotspot or the cable. An address typed by
 * hand has none, and the gate asks for the PIN: four boxes, as File
 * Transfer's, with no socket open until the fourth digit lands. A right PIN is
 * answered with the key, and the page keeps that one: the PIN is sent once,
 * when it is typed, and never again by itself. So somebody else's wrong PINs do
 * not keep a friend out who comes back, and an old PIN takes no try from a new
 * game. A wrong one, a closed door and the game's end forget it. */
const PASS = 'zyperos.play.key';
const KEY = /^[0-9a-f]{32}$/;
const gate = $('gate');
let pass = '';                  /* the key, or the PIN just typed */

function keyLoad() {
	const h = location.hash.slice(1);
	if (location.hash) history.replaceState(history.state, '', location.pathname + location.search);
	if (KEY.test(h)) return keyKeep(h);
	try { pass = sessionStorage.getItem(PASS) || ''; } catch (e) { /* no storage: the key lasts as long as the page */ }
	if (!KEY.test(pass)) pass = '';
}

function keyKeep(key) {
	pass = key;
	try { sessionStorage.setItem(PASS, key); } catch (e) { /* as long as the page, then */ }
}

function keyForget() {
	pass = '';
	try { sessionStorage.removeItem(PASS); } catch (e) { /* nothing kept */ }
}

/* To the door, which asked who comes */
function sendPass(sock) {
	const b = new Uint8Array(1 + pass.length);
	b[0] = 0x4e;
	for (let i = 0; i < pass.length; i++) b[1 + i] = pass.charCodeAt(i);
	sock.send(b);
}

/* The gate up in the game's place, saying a wrong PIN's or a closed door's
 * words, or nothing; no socket while it is up. `say` is one of the frame's
 * gate's own: up, wrong, closed, unreachable. */
function gateUp(say, arg) {
	clearTimeout(retry);
	letGo();
	game.hidden = true;
	FRAME.gate[say](arg);
}

function gateDown() {
	if (gate.hidden) return;
	FRAME.gate.down();
	game.hidden = false;
	place();
}

/* The door's answer to a page that may not play. Nobody typed a code's key,
 * so an old code's shows the gate with no word of a wrong PIN. "lost" is a
 * typed PIN that got no answer. */
function atDoor(s, left) {
	const key = KEY.test(pass);
	if (s === 'pin') return gateUp('up', '');
	keyForget();
	if (s === 'lost') gateUp('unreachable');
	else if (key) gateUp('up', '');
	else if (s === 'closed') gateUp('closed', t('play.pin_closed'));
	else gateUp('wrong', left);
}

/* The fourth digit landed: the PIN is on its way */
function typed(digits) {
	pass = digits;
	if (local) return local.join();
	clearTimeout(retry);
	if (!ws) connect();
}

/* ---- the sound ----------------------------------------------------------- */

/* The game's sound, on from the friend's first touch: a browser lets a page
 * make a sound only after one. A phone where the switch was turned off stays
 * off, the next game too. The handheld says that it sends sound at all
 * ("playing" with "sound"); the switch is there only then.
 *
 * Asked for only while it is heard: not with the switch off, the tab hidden
 * or the browser holding the audio back (a call, a locked phone), so nobody's
 * link carries what nobody hears. */
const SOUND_KEY = 'zyperos.play.sound';
let soundOn = true, canSound = false, asked = false;
let audio = null, sounds = null;
try { soundOn = localStorage.getItem(SOUND_KEY) !== '0'; } catch (err) { /* a private tab: on */ }
playStats.sound = { got: 0, played: 0, asked: false, get gaps() { return sounds ? sounds.gaps : 0; }, get left() { return sounds ? sounds.left : 0; } };

function soundAsk() {
	const want = canSound && soundOn && state === 'playing' && !document.hidden && !!audio && audio.state === 'running';
	if (local) {
		playStats.sound.asked = want;
		local.output(want ? audio : null, !document.hidden);
		return;
	}
	if (!ws || ws.readyState !== WebSocket.OPEN || want === asked) return;
	asked = playStats.sound.asked = want;
	if (sounds) sounds.clear();
	ws.send(Uint8Array.of(0x55, want ? 1 : 0));
}

/* A touch, a click or a key: the browser may start the audio now. It is a
 * page's sound like any other: the phone's volume holds, and an iPhone set to
 * silent plays none */
function soundWake() {
	if (!canSound || !soundOn) return;
	const Audio = window.AudioContext || window.webkitAudioContext;
	if (!audio) {
		if (!Audio) return;
		try { audio = new Audio({ latencyHint: 'interactive' }); } catch (err) { return; }
		sounds = GameSound.queue(audio.sampleRate);
		audio.onstatechange = soundAsk;
	}
	if (audio.state === 'running') soundAsk();
	else if (audio.state !== 'closed') audio.resume().then(soundAsk, () => { /* the next touch */ });
}

function soundPiece(b) {
	const m = GameSound.unpack(b);
	if (!m || !asked || !audio || audio.state !== 'running') return;
	playStats.sound.got++;
	const piece = sounds.push(m, audio.currentTime);
	if (!piece || !piece.pcm.length) return;
	const buf = audio.createBuffer(1, piece.pcm.length, audio.sampleRate);
	buf.getChannelData(0).set(piece.pcm);
	const src = audio.createBufferSource();
	src.buffer = buf;
	src.connect(audio.destination);
	src.start(piece.start / audio.sampleRate);
	playStats.sound.played++;
}

/* ---- the link ----------------------------------------------------------- */

/* The status and the frames, the frames in their order. Ended is the end:
 * the socket closes and the page stays as it is. Any other close is
 * tried again every 2 s, a full game too, saying so meanwhile: the place it
 * waits for may be its own, held until ZyperNet finds the old link gone, or
 * another player's who leaves. "Full" stays only while the tries reach it;
 * one that does not (it went with the game, the link lost) is connecting.
 * "Stopped" stays while the tries reach nothing, as they do until the
 * handheld turns multiplayer on again: then the page plays again. A link
 * lost while playing is tried again at once (a quarter of a second): a
 * blip on the Wi-Fi, or ZyperNet letting go of a page that was busy 5 s, and the
 * buttons held are sent again the moment it is back, so as few presses as
 * can be fall in the gap. */
const RETRY_MS = 2000, BACK_MS = 250;

function playing(sock, msg) {
	gateDown();
	const next = msg.n64 === 1 ? window.PlayN64 : null;
	if (n64 !== next) {
		fingers.clear();
		keys.clear();
		mask = physical = padX = padY = stickX = stickY = 0;
		n64 = next;
		fingers = n64 ? n64.pad(() => L) : standardPad;
		makeButtons();
	}
	const first = sock.n64 === undefined;
	sock.n64 = !!n64;
	controllerOnly = !!n64 && msg.picture === 0;
	if (controllerOnly) {
		display = game.dataset.display = 'standard';
		for (const row of menu.querySelectorAll('[data-display]'))
			row.setAttribute('aria-pressed', row.dataset.display === display);
	}
	game.classList.toggle('n64', !!n64);
	game.classList.toggle('controller-only', controllerOnly);
	$('picsw').hidden = controllerOnly;
	$('dsviews').hidden = controllerOnly;
	$('n64only').hidden = !controllerOnly;
	/* The game's buttons, which the handheld names; an NES's if it does not */
	setButtons(typeof msg.buttons === 'number' ? msg.buttons : NES);
	show('playing', Number.isInteger(msg.player) ? msg.player : 2);
	pictureAsk();
	if (canSound !== (msg.sound === 1)) {
		canSound = msg.sound === 1;
		$('soundsw').hidden = !canSound;
		light();
	}
	soundAsk();
	if (first) sendPad();
}

function connect() {
	const sock = ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/play/ws');
	let opened = false;
	sock.binaryType = 'arraybuffer';
	sock.onopen = () => {
		opened = true;
		asked = playStats.sound.asked = false;
	};
	sock.onmessage = (e) => {
		if (ws !== sock) return;
		if (typeof e.data !== 'string') {
			const buf = e.data;
			if (new Uint8Array(buf, 0, Math.min(1, buf.byteLength))[0] === 0x55) {
				soundPiece(new Uint8Array(buf));
				return;
			}
			frame(sock, buf);
			return;
		}
		let msg = null;
		try { msg = e.data[0] === 'S' ? JSON.parse(e.data.slice(1)) : null; } catch (err) { /* not ours */ }
		const s = msg && msg.state;
		if (s) sock.pendingProfile = null;
		if (s === 'pin' && pass) {
			sendPass(sock);
		} else if (s === 'in') {
			keyKeep(msg.key);
		} else if (s === 'pin' || s === 'wrong' || s === 'closed') {
			/* Nothing more comes on this socket, and the next PIN typed
			 * opens its own */
			ws = null;
			sock.close();
			atDoor(s, msg.left);
		} else if (s === 'playing') {
			if (msg.n64 === 1 && !window.PlayN64) {
				// Do not load any N64 assets on other systems. Defer V1
				// until we can receive this session's controls and picture.
				sock.pendingProfile = msg;
				const script = document.createElement('script');
				script.src = 'n64.js';
				script.onload = () => { if (ws === sock && sock.pendingProfile === msg && sock.readyState === WebSocket.OPEN) playing(sock, msg); };
				script.onerror = () => sock.close();
				document.head.append(script);
			} else playing(sock, msg);
		} else if (s === 'taken') {
			show('full');
		} else if (s === 'stopped') {
			show('stopped');
		} else if (s === 'ended') {
			/* The next game has a door of its own */
			keyForget();
			show('ended');
		}
	};
	sock.onclose = () => {
		/* A socket the page closed itself as it was left (pagehide) */
		if (ws !== sock) return;
		ws = null;
		if (sock.video) sock.video.close();
		/* The gate waits for a PIN, not for a try: a typed one that got no
		 * answer is said so, and typed again */
		if (!gate.hidden) {
			if (FRAME.gate.busy()) atDoor('lost');
			return;
		}
		if (state === 'ended') return;
		const was = state;
		if (state !== 'stopped' && (state !== 'full' || !opened)) show('connecting');
		retry = setTimeout(connect, was === 'playing' ? BACK_MS : RETRY_MS);
	};
}

/* Left with Back or for another page: its socket goes now, which frees its
 * place at once, not after 5 s of silence, and the friend who comes back is
 * not told the game is full by the old link. Back again from the browser's
 * page cache, it connects again at once. */
function leave() {
	letGo();
	clearTimeout(retry);
	const sock = ws;
	ws = null;
	if (sock && sock.video) sock.video.close();
	if (sock) sock.close();
}

function back(e) {
	if (!e.persisted || ws || state === 'ended' || !gate.hidden) return;
	clearTimeout(retry);
	if (state !== 'stopped') show('connecting');
	connect();
}

/* ---- the start ---------------------------------------------------------- */

/* Everything the game needs, once the browser can unpack a frame */
function makeButtons() {
	for (const e of buttons) e.remove();
	const source = n64 ? [...n64.buttons, { id:'stick', label:t('play.n64.stick'), place:'more' }] : PAD;
	/* The buttons that are not the d-pad, each made once and shown while the
	 * game has it. Only what is drawn: a touch is read from where it is on
	 * the page (pad.js), never from which of these it is on. */
	buttons = source.filter((b) => b.place !== 'dpad').map((b) => {
		const e = document.createElement('div');
		e.id = b.id;
		if (b.bit !== undefined) e.dataset.bit = b.bit;
		e.dataset.place = b.place;
		e.setAttribute('role', 'img');
		e.setAttribute('aria-label', b.label);
		e.className = 'key ctl ' + (b.place === 'mid' ? 'pill' : 'round');
		if (b.place === 'mid') {
			const label = document.createElement('span');
			label.textContent = b.label;
			e.append(label);
		} else {
			e.textContent = b.label;
		}
		pad.append(e);
		return e;
	});
}

function play() {
	arms = [...dpad.querySelectorAll('[data-dir]')];
	makeButtons();
	new ResizeObserver(place).observe(game);
	window.addEventListener('resize', () => {
		if (n64 && fingers.fingers.size) { fingers.clear(); update(); }
		place();
	});
	if (still.addEventListener) still.addEventListener('change', light);
	/* The page's light or dark changed: the other set, in the new colors */
	const scheme = window.matchMedia ? window.matchMedia('(prefers-color-scheme: dark)') : null;
	if (scheme && scheme.addEventListener) scheme.addEventListener('change', () => { colors = null; light(); });

	// The shared Screens menu keeps LCD layout separate from pad placement.
	// Pointerdown works even while a second finger is already playing.
	$('dsviews').hidden = false;
	menu.querySelector('.dsgroup').hidden = !dsPage;
	screens.title = t('play.ds.screens');
	$('dsviews').addEventListener('click', e => {
		const b = e.target.closest('button');
		if (b && !e.detail) selectView(b); // native keyboard activation
	});
	game.addEventListener('pointerdown', e => {
		tuckGuide();
		const button = e.target.closest('#dsviews button');
		if (menu.hidden && e.target.closest('label, input, #keysbtn')) return;
		e.preventDefault();
		try { game.setPointerCapture(e.pointerId); } catch (err) { /* gone already */ }
		if (button && insideButton(e, button) && (button === screens || insideButton(e, menu)))
			return selectView(button);
		if (!menu.hidden) return openMenu(false);
		if (button) return;
		// A visible overlaid control owns a press until release. Otherwise
		// let the DS stylus take it, even in Screen Only.
		if (display === 'overlay' && (n64 || PlayPad).land(L, point(e), has).place) return down(e);
		if (local && local.down(e)) return;
		if (display === 'standard') down(e);
	});
	document.addEventListener('pointermove', move);
	const lift = (e) => { if (fingers.up(e.pointerId)) update(); };
	document.addEventListener('pointerup', lift);
	document.addEventListener('pointercancel', lift);
	game.addEventListener('lostpointercapture', lift);
	game.addEventListener('contextmenu', (e) => e.preventDefault());

	document.addEventListener('keydown', (e) => {
		if (!gate.hidden || game.hidden) return;
		tuckGuide();
		if (e.key === 'Escape' && !menu.hidden) {
			openMenu(false);
			return;
		}
		if (e.target.closest && e.target.closest('#dsviews') && (e.key === 'Enter' || e.key === ' ')) return;
		/* A Mac sends no keyup for a key let go while Cmd is down: what is
		 * held goes when Cmd comes, rather than staying held */
		if (e.key === 'Meta') {
			keys.clear();
			update();
			return;
		}
		if (e.ctrlKey || e.metaKey || e.altKey) return;
		const bit = (n64 || PlayPad).keyBit(e);
		if (!(has & bit) && !(n64 && bit >= 65536)) return;
		if (!typed1) {
			typed1 = true;
			keyboardHere();
		}
		e.preventDefault();
		if (keys.get(e.code) === bit) return;
		keys.set(e.code, bit);
		update();
	});
	document.addEventListener('keyup', (e) => {
		if (!keys.delete(e.code)) return;
		e.preventDefault();
		update();
	});
	window.addEventListener('blur', () => { letGo(); keysLamp(); });
	window.addEventListener('focus', () => { keysLamp(); pollGamepads(); });
	window.addEventListener('gamepadconnected', pollGamepads);
	window.addEventListener('gamepaddisconnected', pollGamepads);
	window.addEventListener('keyslamp', (e) => {
		reach = e.detail;
		keysLamp();
	});
	if (MOUSE.addEventListener) MOUSE.addEventListener('change', keyboardHere);
	$('keysbtn').addEventListener('click', () => keysShow(!guided));
	document.addEventListener('visibilitychange', () => { if (document.hidden) letGo(); else pollGamepads(); pictureAsk(); soundAsk(); });
	window.addEventListener('pagehide', () => { if (local) local.stop(); else leave(); });
	if (!dsPage) window.addEventListener('pageshow', back);

	/* A held pad again every 100 ms: a lost message heals, and ZyperNet lets a
	 * pad go after a second without one */
	if (!dsPage) setInterval(() => { if (mask || (n64 && !document.hidden && state === 'playing')) sendPad(); }, 100);

	/* Picture off: the friend watches the handheld, and the phone is the
	 * pad. Nothing on the page moves: Zyper sleeps where the picture was. */
	$('picture').addEventListener('change', (e) => {
		pictureOn = e.target.checked;
		pictureAsk();
		game.classList.toggle('picoff', !pictureOn);
		place();
		sleep();
	});
	if (still.addEventListener) still.addEventListener('change', sleep);
	/* Sound, as the phone was left */
	$('sound').checked = soundOn;
	$('sound').addEventListener('change', (e) => {
		soundOn = e.target.checked;
		try { localStorage.setItem(SOUND_KEY, soundOn ? '1' : '0'); } catch (err) { /* this visit only */ }
		light();
		soundAsk();
		soundWake();
	});
	for (const kind of ['pointerup', 'touchend', 'click', 'keydown']) document.addEventListener(kind, soundWake, { capture: true, passive: true });

	try {
		if (localStorage.getItem(KEYS_OFF)) $('keysbtn').setAttribute('aria-pressed', 'false');
	} catch (e) { /* a browser that keeps nothing */ }
	game.classList.toggle('keyboard', keyboard());
	FRAME.gate({ onPin: typed });
	keyLoad();
	if (dsPage) {
		game.hidden = true;
		game.classList.add('ds');
		canvas.height = 384;
		$('picsw').hidden = true;
		$('soundsw').hidden = false;
		canSound = true;
		local = window.DSGuest({
			canvas, game, t, stats: playStats, place, atDoor, held, secret: () => site ? site.key || '' : pass, keep: keyKeep,
			start() {
				game.hidden = false;
				$('dsready').hidden = false;
				guideTimer = setTimeout(tuckGuide, 6500);
				setButtons(0x0fff);
				show('playing', 2);
				soundAsk();
			},
			end() { tuckGuide(); letGo(); keyForget(); show('ended'); soundAsk(); },
		});
		return;
	}
	setButtons(NES);
	show('connecting');
	connect();
}

/* Nothing zooms the page (frame.js's noZoom): two fingers may move where
 * every one of them is on the pad, and nowhere else. Before the browser
 * check below, so the too-old message cannot zoom either. */
FRAME.noZoom((touches) => [...touches].every((f) => L && f.clientY >= L.top));

/* Safari before 16.4 has no raw deflate to unpack a frame with: it says so,
 * rather than a black picture, and opens no socket */
function inflates() {
	try {
		new DecompressionStream('deflate-raw');
		return true;
	} catch (e) {
		return false;
	}
}

if (site && site.gone) {
	// On the way to the handheld's own page
} else if (site && site.old) site.update().then(updated => {
	// Only an older page that is kept on this phone comes here.
	if (!updated) FRAME.fullPage('Nintendo DS', t('play.ds.old_page'));
});
else if (dsPage && window.WebAssembly && window.Worker && window.ResizeObserver) {
	FRAME.fullPage('Nintendo DS', t('play.state.connecting'));
	const style = document.createElement('link');
	style.rel = 'stylesheet';
	style.href = 'ds-loading.css';
	document.head.append(style);
	const names = ['ds-view.js', 'ds-loading.js', 'guest.js'];
	let waiting = names.length;
	for (const name of names) {
		const script = document.createElement('script');
		script.src = name;
		script.onload = () => { if (--waiting === 0) { FRAME.clearPage(); play(); } };
		script.onerror = () => FRAME.fullPage(t('play.name'), t('gate.unreachable'));
		document.head.append(script);
	}
} else if (!dsPage && inflates()) {
	play();
} else {
	game.hidden = true;
	$('old').hidden = false;
}
