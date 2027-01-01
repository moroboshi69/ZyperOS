/* SPDX-License-Identifier: GPL-3.0-only */
/* The play page's picture as plain functions: a frame message's parts in,
 * the picture's pixels out, with no document, no socket and no canvas in it,
 * so tools/zypernet/picture-check.js runs it under node on the frames the codec's
 * own check writes (make check-zypernet-picture) and play.js only unpacks a
 * message, hands it over and draws what comes back.
 *
 * A frame (src/zypernet/codec.h) is the picture's palette indices, XORed with the
 * frame before unless it is a KEY: an NES's, as it always was. A system
 * after it has frames with MOVES, each 16 by 16 block XORed with the frame
 * before moved as the game scrolled it, and WIDE ones, 5-6-5 pixels with no
 * palette, for a picture of more than 256 colors. ZyperNet can also
 * use 0RGB1555 or send an RGB KEY to preserve every color.
 */
(function (root) {
	'use strict';

	const KEY = 1, PAL = 2, WIDE = 4, MOVES = 8, RGB = 16, RGB1555 = 32;
	const BLOCK = 16, MOST_MOVES = 4;

	/* Expand the native colors as the handheld does (src/zypernet/gameshare.h).
	 * Make each table only when a frame first needs it. */
	const wide = {};
	function wideWords(five) {
		const n = five ? 32768 : 65536;
		if (wide[five]) return wide[five];
		const colors = wide[five] = new Uint32Array(n);
		for (let v = 0; v < n; v++) {
			const r = v >> (five ? 10 : 11) & 31, g = v >> 5 & (five ? 31 : 63), b = v & 31;
			const green = five ? g << 3 | g >> 2 : g << 2 | g >> 4;
			colors[v] = (0xff000000 | (b << 3 | b >> 2) << 16 | green << 8 | (r << 3 | r >> 2)) >>> 0;
		}
		return colors;
	}

	/* A picture: its palette as ImageData's words, the last frame's values
	 * (palette indices, or native words when `wide`; null for none to add a
	 * delta to), and their size */
	function make() {
		return { pal: new Uint32Array(256).fill(0xff000000), idx: null, w: 0, h: 0, wide: false, five: false, rgb: false, spare: null };
	}

	/* The palette a message carries, from byte `at` of b: where the frame's
	 * bytes start after it */
	function palette(p, b, at) {
		const count = b[at] | b[at + 1] << 8;
		at += 2;
		if (count < 1 || count > 256 || at + count * 3 > b.length) throw new Error('a palette cut short');
		for (let i = 0; i < count; i++, at += 3)
			p.pal[i] = (0xff000000 | b[at + 2] << 16 | b[at + 1] << 8 | b[at]) >>> 0;
		return at;
	}

	/* Whether a frame with these flags and this size can be taken now: a
	 * KEY always, a delta only onto a frame of its size and kind */
	function fits(p, flags, w, h) {
		const key = flags & KEY, moves = flags & MOVES, pixels = flags & WIDE;
		if (flags === (KEY | RGB)) return true;
		if ((flags & ~(KEY | PAL | WIDE | MOVES | RGB1555)) || (key && moves)) return false;
		if ((flags & RGB1555) && !pixels) return false;
		if (pixels && ((flags & PAL) || (!key && !moves))) return false;
		return !!key || (!p.rgb && p.idx !== null && w === p.w && h === p.h &&
			!!pixels === p.wide && !!(flags & RGB1555) === p.five);
	}

	/* The frame whose unpacked bytes are d, taken into p. A frame that is
	 * not one (a wrong size, a table of moves that is none, flags that do
	 * not go together) throws, and p has then no frame to add a delta to. */
	function add(p, flags, w, h, d) {
		const key = (flags & KEY) !== 0, pixels = (flags & WIDE) !== 0, moves = (flags & MOVES) !== 0;
		const count = w * h, across = Math.ceil(w / BLOCK), blocks = across * Math.ceil(h / BLOCK);
		const mx = [0], my = [0];
		let from = 0, pick = null;
		try {
			if (flags === (KEY | RGB)) {
				if (d.length !== count * 3) throw new Error('an RGB frame of the wrong size');
				p.idx = d;
				p.rgb = true;
				p.wide = p.five = false;
				p.w = w;
				p.h = h;
				return;
			}
			if (!fits(p, flags, w, h))
				throw new Error('a frame that does not follow');
			/* A frame with moves starts with their table: how many (the
			 * first is no move), each one's dx and dy, and each block's */
			if (moves) {
				const nv = d[0];
				if (!(nv >= 1 && nv <= MOST_MOVES)) throw new Error('a table of moves that is not one');
				for (let k = 1; k < nv; k++) {
					mx.push(d[2 * k - 1] << 24 >> 24);
					my.push(d[2 * k] << 24 >> 24);
				}
				from = 2 * nv - 1 + blocks;
				pick = d.subarray(2 * nv - 1, from);
			}
			if (d.length !== from + count * (pixels ? 2 : 1)) throw new Error('a frame of the wrong size');
			if (!pixels && !moves) {
				/* An NES's frame, as it always was */
				if (key) p.idx = d;
				else for (let i = 0; i < d.length; i++) p.idx[i] ^= d[i];
			} else {
				const s = p.spare;
				const next = s && s !== p.idx && s.length === count && (s instanceof Uint16Array) === pixels
					? s : pixels ? new Uint16Array(count) : new Uint8Array(count);
				const last = p.idx;
				for (let y = 0, i = 0; y < h; y++) {
					const row = (y >> 4) * across;
					for (let x = 0; x < w; x++, i++) {
						let v = pixels ? d[from + 2 * i] | d[from + 2 * i + 1] << 8 : d[from + i];
						if ((flags & RGB1555) && (v & 0x8000)) throw new Error('a 1555 pixel with bit 15 set');
						if (moves) {
							const k = pick[row + (x >> 4)];
							if (k >= mx.length) throw new Error('a block with a move the frame has not got');
							const sx = x + mx[k], sy = y + my[k];
							if (sx >= 0 && sx < w && sy >= 0 && sy < h) v ^= last[sy * w + sx];
						}
						next[i] = v;
					}
				}
				p.spare = last;
				p.idx = next;
			}
		} catch (e) {
			p.idx = null;
			throw e;
		}
		if (key) {
			p.rgb = false;
			p.w = w;
			p.h = h;
			p.wide = pixels;
			p.five = (flags & RGB1555) !== 0;
		}
	}

	/* The picture as ImageData's words, into out (w x h of them) */
	function words(p, out) {
		const idx = p.idx;
		if (p.rgb) {
			for (let i = 0, j = 0; i < idx.length; i += 3)
				out[j++] = 0xff000000 | (idx[i + 2] << 16) | (idx[i + 1] << 8) | idx[i];
			return;
		}
		const color = p.wide ? wideWords(p.five) : p.pal;
		for (let i = 0; i < idx.length; i++) out[i] = color[idx[i]];
	}

	const api = { KEY, PAL, WIDE, MOVES, RGB, RGB1555, make, palette, fits, add, words };
	if (typeof module === 'object' && module.exports) module.exports = api;
	else root.P2PIC = api;
})(typeof self !== 'undefined' ? self : this);
