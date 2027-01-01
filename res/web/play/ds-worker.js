/* SPDX-License-Identifier: GPL-3.0-only */
/* One local DS in a dedicated worker. Only the setup exchange and raw DS
 * radio records use the socket. Host-approved ROM bytes go straight into
 * the core's heap. No persistent game or token. */
'use strict';

const PIXELS = 256 * 384, PACKET = 16 + 2048;
const buffers = [new Uint32Array(PIXELS), new Uint32Array(PIXELS)];
let link, core, rom, scratch, expected, size, received, stage;
let sound = false, visible = true, rate, frameMs, frameAt, frame = 0, slice = 0;
let held = 0, pressed = 0, pen = false, tap = false, x, y;
const BLOW = 0x1000;
let gameTitle, lastProgress;

function status(state, extra) {
	postMessage({ state, ...extra });
}

function end(reason, detail) {
	if (stage === 'end') return;
	stage = 'end';
	if (link) link.close();
	status(reason, { detail });
	// Terminating this single-use worker also releases the entire Wasm heap.
	close();
}

function progress() {
	lastProgress = performance.now();
	status('loading', { received, size, percent: Math.floor(received * 100 / size) });
}

function verify() {
	status('verifying');
	core._cableid_sha256(rom, size, scratch);
	let sum = '';
	for (const b of core.HEAPU8.subarray(scratch, scratch + 32)) sum += b.toString(16).padStart(2, '0');
	if (sum !== expected) return end('error', 'checksum');
	stage = 'starting';
	status('starting');
	// The core takes ownership of rom. No host can start the session while
	// the client is still compiling, checking the file, or booting its DS.
	if (!core._ds_start(rom, size) || stage === 'end') return end('error');
	rate = core._ds_rate();
	frameMs = 1000 / core._ds_fps();
	stage = 'verified';
	link.send('HAVE ' + sum);
	status('waiting');
}

async function request() {
	// Reserve the one cartridge buffer before asking. No separate download
	// endpoint, intermediate Blob, or user-selected file is involved.
	importScripts('ds.js');
	core = await DSCore({ onRadio: transmit, onAbort: () => end('error') });
	if (stage !== 'loading') return;
	scratch = core._malloc(PACKET);
	rom = core._malloc(size);
	if (!scratch || !rom) return end('error');
	received = 0;
	stage = 'request';
	link.send('WANT');
	status('request', { title: gameTitle, size });
}

const early = [];
let sent = false, powered = false, timer = null, urgent = 0;
function transmit(ptr, len) {
	if (len < 16 || len > PACKET || link.bufferedAmount > 128 * 1024) return end('error');
	const bytes = core.HEAPU8.subarray(ptr, ptr + len);
	if (bytes[3] === 2) urgent = 0; // reply sent
	if (bytes[3] === 4 || bytes[3] === 5) powered = bytes[3] === 4;
	if (stage === 'playing') {
		link.send(bytes);
		sent = true;
	} else if (stage === 'starting' && early.length < 64) {
		early.push(bytes.slice());
	} else end('error');
}

function present() {
	if (!visible || !buffers.length) return;
	const pixels = buffers.pop(), at = core._ds_picture() >>> 2, src = core.HEAPU32;
	// The DS writes XRGB8888. ImageData needs opaque RGBA bytes.
	for (let i = 0; i < PIXELS; i++) {
		const c = src[at + i];
		pixels[i] = 0xff000000 | ((c & 255) << 16) | (c & 0xff00) | ((c >>> 16) & 255);
	}
	const n = sound ? core._ds_samples() : 0, start = core._ds_audio() >>> 1;
	const pcm = n ? core.HEAP16.slice(start, start + 2 * n) : null;
	postMessage({ pixels, frame, pcm, rate }, pcm ? [pixels.buffer, pcm.buffer] : [pixels.buffer]);
}

/* Yield for radio traffic every two milliseconds of emulated time and
 * after every transmission. A MessageChannel breaks nested timer clamping
 * on plain HTTP. Only one turn or one timer can be pending at a time. */
const turn = new MessageChannel();
turn.port1.onmessage = ({ data: due }) => {
	const delay = due - performance.now();
	if (!urgent && delay >= 1) timer = setTimeout(step, delay);
	else step();
};

function step() {
	if (stage !== 'playing') return;
	timer = null;
	sent = false;
	let done;
	try {
		// With the radio off, finish in one task. For a command, let the
		// DS run to its reply or through at most six urgent slices.
		do {
			const bits = held | pressed;
			done = core._ds_slice(bits & 0xfff, pen || tap ? x : -1, pen || tap ? y : -1, bits & BLOW ? 1 : 0);
			if (!slice) {
				pressed = 0;
				tap = false;
			}
			slice++;
			if (urgent) urgent--;
			if (done < 0) return end('error');
		} while (!done && !sent && (!powered || urgent || slice % 2));
		if (done) {
			frame++;
			present();
			slice = 0;
			frameAt += frameMs;
			// Preserve the DS clock across short browser stalls. Older
			// records expire in the radio at 128 ms, so bound catch-up there.
			const now = performance.now();
			if (now - frameAt > 128) frameAt = now - 128;
		}
		turn.port2.postMessage(frameAt + slice);
	} catch (err) { end('error'); }
}

function receive(bytes) {
	core.HEAPU8.set(bytes, scratch);
	// A closed in-game radio drops frames, even while the room stays open.
	if (!core._ds_receive(scratch, bytes.length)) return;
	// CMD or a regular association response (frame control after the
	// 16-byte wire and 12-byte transmit headers). Interrupt an idle timer
	// without advancing the normal deadlines or adding a second turn.
	if (bytes[3] !== 1 && !(bytes[3] === 0 && bytes[28] === 0x10)) return;
	if (frameAt + slice > performance.now() + 3) return;
	urgent = 6;
	if (timer !== null) {
		clearTimeout(timer);
		step();
	}
}

function packet(data) {
	if (typeof data !== 'string') {
		const n = data.byteLength;
		if (stage === 'playing') {
			if (n < 16 || n > PACKET) return end('error');
			receive(new Uint8Array(data));
		} else if (stage === 'request' && rom && n && n <= 65536 && n <= size - received) {
			const before = Math.floor(received * 100 / size);
			core.HEAPU8.set(new Uint8Array(data), rom + received);
			received += n;
			// The first bytes matter even if they represent less than 1%.
			if (received === n || Math.floor(received * 100 / size) !== before ||
			    performance.now() - lastProgress >= 125) progress();
			if (received === size) verify();
		} else end('error');
		return;
	}
	if (data === 'ERROR declined') return end('declined', stage === 'ready' ? 'start' : 'transfer');
	if (data === 'ERROR checksum') return end('error', 'checksum');
	if (stage === 'join' && data === 'ERROR auth') return end('auth');
	if (stage === 'join' && data === 'ERROR busy') return end('full');
	const game = stage === 'join' && /^GAME ([1-9][0-9]{0,8}) ([0-9a-f]{64})(?: ([^\x00-\x1f\x7f]{0,128}))?$/.exec(data);
	if (game) {
		size = Number(game[1]);
		if (size < 4096 || size > 512 * 1024 * 1024) return end('error');
		expected = game[2];
		stage = 'loading';
		gameTitle = game[3] || '';
		// Display the title before fetching or compiling the emulator.
		status('preparing', { title: gameTitle, size });
		request().catch(() => end('error'));
	} else if (stage === 'verified' && data === 'OK') {
		stage = 'ready';
	} else if (stage === 'ready' && data === 'GO') {
		stage = 'playing';
		for (const record of early) link.send(record);
		early.length = 0;
		status('playing');
		frameAt = performance.now();
		step();
	} else end('error');
}

function join(token) {
	if (stage || !/^(?:[a-f0-9]{32}|[0-9]{8})$/.test(token)) return end('auth');
	stage = 'join';
	link = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/dsws');
	link.binaryType = 'arraybuffer';
	link.onopen = () => { link.send('JOIN ' + token); token = ''; };
	link.onmessage = e => {
		try { packet(e.data); } catch (err) { end('error'); }
	};
	link.onclose = () => end(stage === 'playing' ? 'ended' : 'error');
}

onmessage = ({ data: m }) => {
	if (m.join) join(m.join);
	else if (m.recycle) buffers.push(m.recycle);
	else if (m.output) {
		visible = m.visible;
		sound = m.sound;
	} else if (m.clear) {
		held = pressed = 0;
		pen = tap = false;
	} else if (m.pad !== undefined && stage === 'playing') {
		// A tap wholly between frame polls must reach one frame.
		const bits = m.pad | (m.blow ? BLOW : 0);
		pressed |= bits & ~held;
		held = bits;
		if (m.release) tap = false;
		if (m.x >= 0) {
			x = m.x;
			y = m.y;
			if (!pen) tap = true;
		}
		pen = m.x >= 0;
	}
};
