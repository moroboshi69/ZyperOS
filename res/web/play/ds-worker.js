/* SPDX-License-Identifier: GPL-3.0-only */
/* One local DS in a dedicated worker. Only the setup exchange and raw DS
 * radio records use the link, a WebSocket or a data channel. Host-approved
 * ROM bytes go straight into the core's heap. No persistent game or token. */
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
	if (replyTimer !== null) clearTimeout(replyTimer);
	if (timer !== null) clearTimeout(timer);
	if (link) link.close();
	status(reason, { detail });
	// Terminating this single-use worker also releases the entire Wasm heap.
	close();
}

function progress() {
	lastProgress = performance.now();
	status('loading', { received, size, percent: Math.floor(received * 100 / size) });
}

/* A browser that interprets WebAssembly instead of compiling it runs a DS
 * at about 3 frames a second. Safari on iOS 27 does so for each page from
 * a plain http address, and nothing in the page names it. So measure, with
 * the core's own SHA-256: about 7 MB/s interpreted and 250 compiled on one
 * M3, where a 3D race ran at 3 and 131 frames a second. 20 is about ten
 * frames a second. A compiler needs a moment before its code is in use. */
const ENOUGH = 20e3, TRY_MS = 1000, PIECE = 65536;    // ENOUGH: bytes each ms
function fast() {
	const data = core._malloc(PIECE), until = performance.now() + TRY_MS;
	let quick = !data, tries = 0;
	while (!quick && (tries++ < 8 || performance.now() < until)) {
		const at = performance.now();
		core._cableid_sha256(data, PIECE, scratch);
		quick = PIECE >= ENOUGH * (performance.now() - at);
	}
	core._free(data);
	return quick;
}

/* Before the socket, so that a guest whose browser cannot play has not taken
 * the place and can open the page somewhere else. */
async function prepare() {
	status('preparing');
	importScripts('ds.js');
	core = await DSCore({ onRadio: transmit, onAbort: () => end('error') });
	scratch = core._malloc(PACKET);
	if (!scratch) return end('error');
	if (!fast()) return end('slow');
	status('ready');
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

function request() {
	// Reserve the one cartridge buffer before asking. No separate download
	// endpoint, intermediate Blob, or user-selected file is involved.
	rom = core._malloc(size);
	if (!rom) return end('error');
	received = 0;
	stage = 'request';
	link.send('WANT');
	status('request', { title: gameTitle, size });
}

const early = [];
let sent = false, powered = false, timer = null, queued = false;

// Estimate the DS radio clock from the last actual reply. The callback
// occurs within a one-ms slice. This is a scheduling hint only. Neither
// the DS timestamps nor any packet bytes are changed.
let radioOffset = 0, priorityEnd = 0, pendingTag = 0;
const virtualTime = () => frame * frameMs + slice;
// The phone can also create a wireless game. A partially executed
// slice keeps its input sample until its actual reply slot closes.
let replyTimer = null, command = 0, partial = false;
function resumeCommand() {
	if (replyTimer === null) return;
	clearTimeout(replyTimer);
	replyTimer = null;
	step();
}
function radioTime(bytes) {
	const v = new DataView(bytes.buffer, bytes.byteOffset, 16);
	return (v.getUint32(8) * 4294967296 + v.getUint32(12)) / 1000;
}

function answered(bytes) {
	// Commands arrive in order. Running toward the newest also services
	// older ones. A delayed reply must not cancel the newer command.
	if (bytes[6] && bytes[6] === pendingTag) {
		pendingTag = 0;
		priorityEnd = 0;
	}
}

function transmit(ptr, len) {
	if (len < 16 || len > PACKET || link.bufferedAmount > 128 * 1024) return end('error');
	const bytes = core.HEAPU8.subarray(ptr, ptr + len);
	if (bytes[3] === 1) command = bytes[6];
	if (bytes[3] === 2) {
		radioOffset = radioTime(bytes) - virtualTime();
		answered(bytes);
	}
	if (bytes[3] === 4 || bytes[3] === 5) {
		powered = bytes[3] === 4;
		pendingTag = priorityEnd = radioOffset = 0;
	}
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
turn.port1.onmessage = () => {
	queued = false;
	if (replyTimer !== null) return;
	// A command may have advanced the DS since this turn was posted.
	const delay = frameAt + slice - performance.now();
	if (delay >= 1) timer = setTimeout(step, delay);
	else step();
};

function step() {
	if (stage !== 'playing' || replyTimer !== null) return;
	timer = null;
	sent = false;
	let done;
	try {
		// Only while late, spend already-due time on the current
		// command. Always yield on transmission or a frame boundary.
		do {
			const bits = held | pressed;
			done = core._ds_slice(bits & 0xfff, pen || tap ? x : -1, pen || tap ? y : -1, bits & BLOW ? 1 : 0);
			if (!slice && !partial) {
				pressed = 0;
				tap = false;
			}
			partial = done === 2;
			if (partial) {
				// Resume on delivery. The timer bounds a silent peer without
				// blocking the socket, UI input or cancellation.
				replyTimer = setTimeout(resumeCommand, Math.ceil(core._ds_wait_ms()));
				return;
			}
			if (done < 0) return end('error');
			slice++;
		} while (!done && !sent && (!powered || slice % 2 ||
			(virtualTime() < priorityEnd && frameAt + slice <= performance.now())));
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
		if (!queued) {
			queued = true;
			turn.port2.postMessage(0);
		}
	} catch (err) { end('error'); }
}

function receive(bytes) {
	core.HEAPU8.set(bytes, scratch);
	// A closed in-game radio drops frames, even while the room stays open.
	if (!core._ds_receive(scratch, bytes.length)) return;
	const kind = bytes[3];
	if (replyTimer !== null) {
		if ((kind === 2 && bytes[6] === command) || kind === 5) resumeCommand();
		return;
	}
	if (kind === 3) return answered(bytes);
	const at = virtualTime();
	if (kind === 0 && bytes[28] === 0x10) {
		// The association response establishes a new wireless clock.
		radioOffset = radioTime(bytes) - at;
		pendingTag = priorityEnd = 0;
	} else if (kind === 1 && bytes[6]) {
		// Radio TX header: length in bytes, 4 or 8 us per byte.
		// Allow one slice of uncertainty and cap the target at the
		// 128 ms radio queue lifetime. Keep normal pacing when on time.
		const airtime = (bytes[26] | bytes[27] << 8) * (bytes[24] === 0x14 ? 4 : 8) / 1000;
		pendingTag = bytes[6];
		priorityEnd = Math.min(at + 128, radioTime(bytes) + airtime - radioOffset + 1);
	} else return;
	// Interrupt an idle timer only for a turn that is already due.
	// A pending MessageChannel turn is reused, never duplicated.
	if (frameAt + slice - performance.now() >= 1) return;
	if (timer !== null) clearTimeout(timer);
	step();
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
	if (stage === 'join' && data[0] === 'S') {
		const { state, left, key } = JSON.parse(data.slice(1));
		if (state === 'in') return status('in', { key });       // for the next time: the page's to keep
		if (state === 'taken') return end('full');
		if (state !== 'pin' || !secret) return back(state, left);
		link.send(new TextEncoder().encode('N' + secret));
		secret = '';
		return;
	}
	const game = stage === 'join' && /^GAME ([1-9][0-9]{0,8}) ([0-9a-f]{64})(?: ([^\x00-\x1f\x7f]{0,128}))?$/.exec(data);
	if (game) {
		size = Number(game[1]);
		if (size < 4096 || size > 512 * 1024 * 1024) return end('error');
		expected = game[2];
		gameTitle = game[3] || '';
		request();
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

/* The data channel has one kind of message. Its first byte is what the
 * WebSocket's opcode would be: 1 for words, 2 for bytes. */
function direct(channel) {
	const wire = {
		get bufferedAmount() { return channel.bufferedAmount; },
		send(data) {
			const words = typeof data === 'string';
			const body = words ? new TextEncoder().encode(data) : data, all = new Uint8Array(1 + body.length);
			all[0] = words ? 1 : 2;
			all.set(body, 1);
			channel.send(all);
		},
		close() { channel.close(); },
	};
	channel.binaryType = 'arraybuffer';
	channel.onopen = () => wire.onopen();
	channel.onclose = () => { if (wire.onclose) wire.onclose(); };
	channel.onmessage = e => {
		const all = new Uint8Array(e.data), body = all.subarray(1);
		if (wire.onmessage) wire.onmessage({ data: all[0] === 1 ? new TextDecoder().decode(body) : body });
	};
	return wire;
}

/* The channel closed, or the page's connection under it failed: whichever
 * is heard first. Before an answer of its own no handheld was there. A channel
 * that never opened says nothing here: on a hotspot the page makes the next
 * one (site/play/direct.js), and it says so itself when it makes no more. */
function lost() {
	end(stage === 'playing' ? 'ended' : stage === 'join' ? 'unreachable' : 'error');
}

// Out of the door again. The emulator stays: another try is only another
// socket.
function back(state, left) {
	if (straight) return end('error');      // no gate there: the code's key is all
	link.onclose = link.onmessage = null;
	link.close();
	stage = undefined;
	status(state, { left });
}

let secret = '';               // the code's key or the PIN, until it is asked for
let straight = false;          // over the data channel
function join(said, channel) {
	if (stage && !(stage === 'join' && channel)) return end('error');
	stage = 'join';
	secret = said;
	straight = !!channel;
	if (channel) {
		link = direct(channel);
		link.onopen = () => { link.onclose = lost; };
	} else {
		link = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/play/ws');
		link.binaryType = 'arraybuffer';
		link.onclose = () => stage === 'join' ? back('lost') : end(stage === 'playing' ? 'ended' : 'error');
	}
	link.onmessage = e => {
		try { packet(e.data); } catch (err) { end('error'); }
	};
}

onmessage = ({ data: m }) => {
	if (m.join !== undefined) join(m.join, m.channel);
	else if (m.lost) lost();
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

prepare().catch(() => end('error'));
