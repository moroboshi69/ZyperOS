/* SPDX-License-Identifier: GPL-3.0-only */
/* Share Screen in a browser (index.html): the handheld's picture and sound by
 * WebRTC from zystream, which is all of the other end (src/zystream/).
 *
 * The door: the address a QR code gave has a key after its #, and this page
 * sends it; an address typed by hand has none, and the gate asks for the PIN
 * on the handheld's screen. With either, the page sends what its browser
 * offers and is answered with where and how to listen. A viewer can then
 * pause its own pictures. Pictures and sound come by UDP, each as a stream of its
 * own, so the browser shows a picture the moment it has it and does not hold
 * it back for the sound (zystream's sdp.h says why).
 *
 * The frame's own (res/web/play/frame.js, window.FRAME): the words, the gate
 * with its boxes, and the states that take the page. Their names are in the
 * block below and nowhere else in this file. */
'use strict';

/* ---- the frame (res/web/play/frame.js) ----------------------------------- */
const FR = FRAME;
const F = {
	t: FR.t,
	tn: FR.tn,
	/* Under the bar, which goes on saying whose screen it was */
	fullPage: (title, line) => FR.fullPage(title, line, { under: true }),
	clearPage: () => FR.clearPage(),
	gate: FR.gate,
	/* The status dot: on, wait (dim and breathing), warn or off */
	dot: (page, how) => { page.dataset.dot = how; },
};

const $ = (id) => document.getElementById(id);
const page = $('watch'), video = $('screen');
const RETRY_MS = 2000;          /* how often a page that lost the handheld asks again */
const STALL_MS = 5000;          /* nothing received for this long: the share is gone */

let pc = null, sound = null, door = '', name = '', retry = 0, checking = false;
let viewer = null, away = false;

document.title = F.t('watch.name');

let state = '', gateShown = false;   /* connecting, live, full, ended, unsupported, or gate (the PIN's boxes are up) */

function show(s) {
	state = s;
	F.dot(page, s === 'live' ? 'on' : s === 'connecting' ? 'wait' : s === 'full' ? 'warn' : 'off');
	page.dataset.state = s;
	/* The exit button goes away with the picture. Leave either kind of full screen with it. */
	if (s !== 'live') fullLeave();
	$('state').textContent = s === 'live' ? (name || F.t('watch.name')) : s === 'gate' || s === 'unsupported' ? F.t('watch.name')
		: s === 'full' ? F.t('watch.state.full') : s === 'ended' ? F.t('watch.state.ended') : F.t('watch.state.connecting');
	if (s === 'ended') F.fullPage(F.t('watch.state.ended'), F.t('watch.ended_line'));
	else if (s === 'unsupported') F.fullPage(F.t('watch.name'), F.t('watch.old_browser'));
	else F.clearPage();
}

/* ---- the sound's switch --------------------------------------------------
 * A browser plays nothing before a tap. The switch is the tap; the frame
 * remembers the choice for the next visit, and a remembered "on" starts with
 * the first touch or key on the page, since it still needs one. */
let wantSound = FR.sound.on();
function soundApply() {
	if (!sound) return;
	sound.muted = !wantSound;
	if (wantSound) sound.play().catch(() => { /* no touch yet: the first one tries again */ });
}
FR.sound.bind($('sound'), { on: F.t('watch.sound_on'), off: F.t('watch.sound_off') }, (on) => { wantSound = on; soundApply(); });
function firstTouch() { if (wantSound && sound && sound.paused) soundApply(); }
document.addEventListener('pointerdown', firstTouch);
/* A TV's remote has no pointer: Enter is the tap, and turns the switch */
document.addEventListener('keydown', (e) => {
	lightUp();
	if (e.key === 'Enter' && !gateShown && e.target === document.body) $('sound').click();
	else firstTouch();
});

/* ---- full screen ------------------------------------------------------------
 * For a finger or a mouse, never for a TV's remote, whose browser has nothing
 * around the page. The page takes the screen, and turns to the picture's side
 * where a phone's browser lets a page ask that. An iPhone's has no full screen
 * for a page, only for a video, in its own player with its own way out. It
 * can stop the picture on return, so resume a live share. A browser with
 * neither gets no button. */
const fullButton = $('full'), view = document.querySelector('.watch .view');
const FULL_LIT_MS = 3000;       /* the bar and the way out, after a tap (--t-hold-controls) */
const TWICE_MS = 350;           /* two taps are a double tap (frame.js's DOUBLE_TAP_MS) */
const finger = navigator.maxTouchPoints > 0 && matchMedia('(any-pointer: coarse)').matches;
const fullWay = !(finger || matchMedia('(hover: hover)').matches) ? null
	: page.requestFullscreen && document.fullscreenEnabled ? 'page'
	: video.webkitEnterFullscreen && video.webkitExitFullscreen ? 'video' : null;
let unlit = 0, tapped = -TWICE_MS;

function fullOn() { return document.fullscreenElement === page || video.webkitDisplayingFullscreen === true; }
function lightUp() {
	if (document.fullscreenElement !== page) return;
	clearTimeout(unlit);
	page.classList.add('lit');
	unlit = setTimeout(() => page.classList.remove('lit'), FULL_LIT_MS);
}
function fullLeave() {
	if (document.fullscreenElement === page) document.exitFullscreen().catch((e) => console.warn('exitFullscreen', e));
	else if (video.webkitDisplayingFullscreen) video.webkitExitFullscreen();
}
async function fullEnter() {
	if (state !== 'live' || fullButton.hidden) return;
	try {
		if (fullWay === 'video') { video.webkitEnterFullscreen(); return; }
		await page.requestFullscreen();
	} catch (e) { console.warn('Full screen', e); return; }
	/* The share may have ended while the browser handled the request. */
	if (state !== 'live') { fullLeave(); return; }
	if (finger && video.videoWidth > video.videoHeight && screen.orientation && screen.orientation.lock) {
		/* If the phone refuses the turn, keep full screen the way it is. */
		try { await screen.orientation.lock('landscape'); }
		catch (e) { console.debug('Landscape unavailable', e); }
	}
}
function fullToggle() { if (fullOn()) fullLeave(); else fullEnter(); }
/* The picture as it runs: a browser may have stopped it */
function pictureOn() {
	if (state === 'live' && video.srcObject && video.paused)
		video.play().catch((e) => console.warn('Resume video', e));
}

if (fullWay) {
	/* Keep the translated name of the toggle stable. aria-pressed gives its state. */
	fullButton.title = fullButton.getAttribute('aria-label');
	/* The native player's answer depends on the stream, after metadata. */
	function offerFull(available) {
		fullButton.hidden = !available;
		page.classList.toggle('has-full', available);
	}
	if (fullWay === 'page') offerFull(true);
	else video.addEventListener('loadedmetadata', () => offerFull(video.webkitSupportsFullscreen));
	fullButton.addEventListener('click', fullToggle);
	document.addEventListener('fullscreenchange', () => {
		tapped = -TWICE_MS;
		fullButton.setAttribute('aria-pressed', String(fullOn()));
		lightUp();
	});
	video.addEventListener('webkitbeginfullscreen', () => {
		if (state !== 'live') fullLeave();
		else fullButton.setAttribute('aria-pressed', 'true');
	});
	video.addEventListener('webkitendfullscreen', () => {
		fullButton.setAttribute('aria-pressed', 'false');
		if (state === 'live') { pictureOn(); soundApply(); }
	});
	document.addEventListener('pointerdown', pictureOn);
	/* One tap on the picture shows the bar and the way out for a moment, two
	 * are the button; a mouse shows them as it moves */
	view.addEventListener('pointerup', (e) => {
		if (state !== 'live' || fullButton.hidden || !e.isPrimary || e.button) return;
		if (e.timeStamp - tapped < TWICE_MS) { tapped = -TWICE_MS; fullToggle(); return; }
		tapped = e.timeStamp;
		lightUp();
	});
	page.addEventListener('pointermove', (e) => { if (e.pointerType === 'mouse') lightUp(); });
}

/* ---- the gate: the frame's, with this page's way through it --------------- */
F.gate({
	onPin(digits) {
		checking = true;
		door = 'pin=' + digits;
		connect();
	},
});
function gateUp(msg) { gateShown = true; show('gate'); F.gate.up(msg || ''); }
function gateDown() { if (gateShown) F.gate.down(); gateShown = false; }

/* ---- the link -------------------------------------------------------------- */
/* A negotiated, ordered channel shares the authenticated WebRTC session.
 * One bounded LZ4 block per picture. A new first chunk replaces a partial
 * picture after a privacy or visibility change. No delta chain or queue.
 *
 * A link that does not carry such pictures gets H.264, and back (zystream's
 * way.h). Nothing says so here: every picture of both ways has its time on one
 * clock, and the newest one shows. The one before stands until then, so a
 * change shows no black and no older picture, in whatever order they come. */
function unpack(block, dest) {
	let i = 0, out = 0;
	function length(n) {
		if (n === 15) {
			let next;
			do {
				if (i === block.length) throw Error('short length');
				next = block[i++];
				n += next;
			} while (next === 255);
		}
		return n;
	}
	while (i < block.length) {
		const token = block[i++], literals = length(token >> 4);
		if (i + literals > block.length || out + literals > dest.length) throw Error('literal');
		dest.set(block.subarray(i, i + literals), out);
		i += literals;
		out += literals;
		if (i === block.length) break;
		if (i + 2 > block.length) throw Error('short offset');
		const back = block[i] | (block[i + 1] << 8);
		i += 2;
		const count = length(token & 15) + 4;
		if (!back || back > out || out + count > dest.length) throw Error('match');
		/* A match can overlap its own output. */
		for (let j = 0; j < count; j++, out++) dest[out] = dest[out - back];
	}
	if (out !== dest.length) throw Error('incomplete image');
}

const canvas = $('pixels');
let shown = null, under = null;     /* the newest one's time; an iPhone's second video (onCanvas) */
function newest(time) {
	if (shown !== null && ((time - shown) | 0) <= 0) return false;
	shown = time;
	return true;
}
/* Each picture of the video track as it comes to the screen; `mine` and no
 * later link's. It lies under the canvas of the exact ones all the time. */
function follow(track, mine, came) {
	track.requestVideoFrameCallback((now, frame) => {
		if (mine !== pc) return;
		follow(track, mine, came);
		if (frame.rtpTimestamp !== undefined && newest(frame.rtpTimestamp)) came();
	});
}
function pixels(mine) {
	if (!mine.createDataChannel || !canvas || !video.requestVideoFrameCallback || (fullWay === 'video' && !canvas.captureStream)) return;
	let channel;
	try {
		channel = mine.createDataChannel('pixels', { negotiated: true, id: 0, ordered: true });
	} catch (e) { return; } // The ordinary WebRTC video track is always offered.
	channel.binaryType = 'arraybuffer';
	let frame, packed, rgba, pen, native;
	function paper(w, h) {
		page.style.setProperty('--shape', String(w / h));
		if (pen && w === canvas.width && h === canvas.height) return;
		canvas.width = w;
		canvas.height = h;
		pen = canvas.getContext('2d', { alpha: false });
		rgba = pen.createImageData(w, h);
	}
	follow(video, mine, () => {
		page.classList.remove('exact');
		shape();
	});
	/* An iPhone's own player shows one video element. From the first exact
	 * picture on that one shows the canvas, and the H.264 is drawn there too. */
	function onCanvas() {
		under = document.createElement('video');
		under.muted = under.playsInline = under.autoplay = true;
		under.srcObject = video.srcObject;
		view.prepend(under);
		const track = under;
		follow(track, mine, () => {
			paper(track.videoWidth, track.videoHeight);
			pen.drawImage(track, 0, 0);
		});
		native = canvas.captureStream();
		video.srcObject = native;
	}
	channel.onmessage = (event) => {
		if (mine !== pc) return;
		try {
			const msg = new DataView(event.data);
			if (msg.byteLength <= 20 || msg.byteLength > 16384) throw Error('chunk size');
			const id = msg.getUint32(0, true), size = msg.getUint32(4, true), offset = msg.getUint32(8, true);
			const w = msg.getUint16(12, true), h = msg.getUint16(14, true);
			const time = msg.getUint32(16, true), bytes = w * h * 4;
			/* With no width and height: the start of a picture, sent to measure the link */
			const most = w || h ? bytes : 1280 * 960 * 4;
			if (!id || !w !== !h || w > 1280 || h > 960 || !size || size > most + Math.floor(most / 255) + 16)
				throw Error('image size');
			if (!offset) {
				if (!packed || packed.length < size) packed = new Uint8Array(size);
				frame = { id, size, w, h, got: 0 };
			}
			const chunk = new Uint8Array(event.data, 20);
			if (!frame || frame.id !== id || frame.got !== offset || frame.size !== size ||
			    frame.w !== w || frame.h !== h || offset + chunk.length > size) throw Error('chunk order');
			packed.set(chunk, offset);
			frame.got += chunk.length;
			if (frame.got !== size) return;
			frame = null;
			if (w && !document.hidden && newest(time)) {
				paper(w, h);
				const data = rgba.data;
				unpack(packed.subarray(0, size), data);
				for (let i = 0; i < bytes; i += 4) {
					const b = data[i];
					data[i] = data[i + 2];
					data[i + 2] = b;
					data[i + 3] = 255;
				}
				pen.putImageData(rgba, 0, 0);
				page.classList.add('exact');
				if (fullWay === 'video' && !native) onCanvas();
				if (state !== 'live') show('live');
				receivedAt = performance.now();
			}
			channel.send(event.data.slice(0, 4));
		} catch (e) {
			console.warn('Screen transport', e);
			lost();
		}
	};
}

function hangUp() {
	page.classList.remove('exact');
	if (canvas) canvas.width = 0;
	viewer = null;
	shown = null;
	if (under) under.remove();
	under = null;
	received = -1;
	receivedAt = performance.now();
	if (video.srcObject) {
		for (const track of video.srcObject.getTracks()) track.stop();
		video.srcObject = null;
	}
	if (pc) { pc.ontrack = pc.onconnectionstatechange = null; pc.close(); }
	pc = null;
}

/* The sender starts with video on. Every change names the intended state,
 * even if the last request lost its reply. The sequence lets a newer request
 * win when two arrive out of order. The token stays with this connection. */
async function pictureVisibility() {
	const on = !document.hidden;
	if (!viewer || viewer.on === on) return;
	viewer.on = on;
	received = -1;
	receivedAt = performance.now();
	const mine = viewer, seq = ++mine.seq;
	const body = `${mine.token} ${seq} ${on ? 1 : 0}`;
	try {
		const res = await fetch('picture', {
			method: 'POST', body, mode: 'same-origin', redirect: 'error',
			credentials: 'omit', cache: 'no-store', keepalive: true
		});
		if (res.ok) return;
	} catch (e) { /* A sleeping phone can lose either the request or its reply. */ }
	/* Keep the audio connection. When visible, the ordinary byte watchdog
	 * recovers a missing resume, but leaves a working stream alone. */
	if (viewer === mine && mine.seq === seq)
		console.warn(on ? 'No confirmation of video resume' : 'No confirmation of video pause');
}

/* The lines of the browser's offer that zystream reads, and no others: its
 * server takes 4 KB for a request, and a whole offer is larger */
function needed(sdp) {
	return sdp.split(/\r?\n/).filter((l) => /^(m=|a=mid:|a=fingerprint:|a=sctp-port:|a=max-message-size:)/.test(l)
		|| (/^a=rtpmap:/.test(l) && /H264|opus/.test(l)) || (/^a=fmtp:/.test(l) && /profile-level-id/.test(l))).join('\r\n') + '\r\n';
}

function again() {
	clearTimeout(retry);
	retry = setTimeout(connect, RETRY_MS);
}

async function connect() {
	if (away) return;
	clearTimeout(retry);
	hangUp();
	if (!door) { gateUp(''); return; }
	let res, answer, mine;
	try {
		mine = pc = new RTCPeerConnection();
		for (const kind of ['video', 'audio']) {
			const tr = pc.addTransceiver(kind, { direction: 'recvonly' });
			/* Show and play at once: a network at home loses little, and late is worse than lost here */
			try { tr.receiver.jitterBufferTarget = 0; } catch (e) { /* a browser without it */ }
		}
		pixels(mine);
		pc.ontrack = (e) => {
			if (e.track.kind === 'video') { video.srcObject = new MediaStream([e.track]); return; }
			sound = sound || new Audio();
			sound.srcObject = new MediaStream([e.track]);
			soundApply();
		};
		pc.onconnectionstatechange = () => {
			if (pc && (pc.connectionState === 'failed' || pc.connectionState === 'closed')) lost();
		};
		await mine.setLocalDescription(await mine.createOffer());
		if (mine !== pc) return;
		res = await fetch('offer?' + door, { method: 'POST', body: needed(mine.localDescription.sdp), cache: 'no-store' });
		answer = await res.text();
		if (mine !== pc) return;
		if (res.status === 400 && answer === 'offer') {
			checking = false;
			door = '';
			hangUp();
			gateDown();
			show('unsupported');
			return;
		}
	} catch (e) {
		if (away || (mine && mine !== pc)) return;
		/* The handheld did not answer: off, asleep, or on another network now */
		if (checking) { hangUp(); checking = false; door = ''; F.gate.unreachable(); return; }
		lost();
		return;
	}
	const typed = checking;
	checking = false;
	if (res.status === 403) {
		const why = answer.split(' ');
		hangUp();
		if (!typed && door.startsWith('k=')) { door = ''; show('ended'); again(); return; }   /* the key is an old share's */
		door = '';
		gateShown = true;
		show('gate');
		if (!typed) F.gate.up('');
		else if (why[0] === 'closed') F.gate.closed(F.t('watch.pin_closed'));
		else if (why[0] === 'locked') F.gate.locked();
		else F.gate.wrong(why[0] === 'wrong' ? Number(why[1]) : NaN);
		return;
	}
	if (res.status === 503) { hangUp(); gateDown(); show('full'); again(); return; }
	if (!res.ok) { lost(); return; }
	name = res.headers.get('X-Zyper-Name') || '';
	gateDown();
	if (state !== 'live') show('connecting');
	const token = res.headers.get('X-Zyper-Viewer');
	if (token && /^[a-zA-Z0-9]{24}$/.test(token)) {
		viewer = { token, seq: 0, on: true };
		pictureVisibility();
	}
	try {
		await mine.setRemoteDescription({ type: 'answer', sdp: answer });
	} catch (e) {
		if (mine === pc) lost();
	}
}

/* The share is gone, or not there yet: say so, and ask again by itself */
function lost() {
	hangUp();
	if (!door) return;
	show('ended');
	again();
}

video.addEventListener('playing', () => { if (pc) show('live'); });
/* The picture's own shape, which is not every handheld's 4:3, and can change as the share goes */
function shape() { if (!page.classList.contains('exact') && video.videoWidth && video.videoHeight) page.style.setProperty('--shape', String(video.videoWidth / video.videoHeight)); }
video.addEventListener('loadedmetadata', shape);
video.addEventListener('resize', shape);
/* Is the share still there? The sender gives a picture at least once a second
 * even while the handheld's screen stands still, so bytes come all the time.
 * The video's own clock runs on without pictures, and a link that broke is
 * only "disconnected" for half a minute: neither says it. What was received
 * does. */
let received = -1, receivedAt = 0;
setInterval(async () => {
	if (!pc || (viewer && !viewer.on) || (state !== 'live' && state !== 'connecting')) return;
	const mine = pc, seq = viewer && viewer.seq;
	let bytes = 0;
	try {
		for (const s of (await mine.getStats()).values()) if (s.type === 'inbound-rtp' && s.kind === 'video') bytes = s.bytesReceived || 0;
	} catch (e) { return; }
	if (mine !== pc || seq !== (viewer && viewer.seq)) return;
	const now = performance.now();
	if (bytes !== received) { received = bytes; receivedAt = now; return; }
	if (now - receivedAt > STALL_MS) lost();
}, 1000);
/* A phone that slept and woke: ask at once */
document.addEventListener('visibilitychange', () => {
	pictureVisibility();
	if (!document.hidden) {
		if (pc) pictureOn();
		else if (door && !checking) connect();
	}
});
window.addEventListener('pagehide', () => {
	away = true;
	clearTimeout(retry);
	hangUp();
});
window.addEventListener('pageshow', () => {
	if (!away) return;
	away = false;
	if (door) connect();
});

FR.noZoom(() => false);
if (!window.RTCPeerConnection) {
	show('unsupported');
} else {
	door = location.hash.length > 1 ? 'k=' + encodeURIComponent(location.hash.slice(1)) : '';
	show('connecting');
	connect();
}
