/* SPDX-License-Identifier: GPL-3.0-only */
/* The game's sound on the phone, as plain functions with no browser in them
 * (tools/zypernet/sound-check.js runs them under node): a message's samples
 * (src/zypernet/sound.h), and the queue that says when each piece is played.
 *
 * The page is served over plain http, where a browser gives no AudioWorklet,
 * so play.js plays each piece as a buffer of its own that starts where the
 * last one ends. For that to be one sound and not a row of clicks, the
 * pieces are made here at the audio's own rate, carried over from one to the
 * next, and each starts on a whole sample.
 *
 * Two clocks: the handheld makes the sound by its own, the phone plays it by
 * its own, and they are never the same. The queue is kept near LEAD: a
 * little long and it is played one part in a hundred faster, a little short
 * and slower, which nobody hears; run dry it starts again LEAD later, and
 * far too long, pieces are left out until it is short again, so the sound
 * never falls behind the game. */
'use strict';

(function (root) {
	const STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
		130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166,
		1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845,
		8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
	const MOVE = [-1, -1, -1, -1, 2, 4, 6, 8];
	const HEAD = 8;
	/* Seconds: how far ahead of now a piece is meant to start, where the
	 * rate is bent, and what is too far. RAMP samples come in from silence */
	const LEAD = 0.06, LONG = 0.11, SHORT = 0.03, FAR = 0.3, BEND = 0.01, RAMP = 96;

	/* { rate, fresh, pcm } of a message, -1 to 1; null for what is not one.
	 * `fresh`: sound was left out before it */
	function unpack(b) {
		if (b.length <= HEAD || b[0] !== 0x55 || b[1] > 1 || b[6] > 88 || b[7]) return null;
		const rate = b[2] | b[3] << 8, pcm = new Float32Array((b.length - HEAD) * 2);
		if (!rate) return null;
		let p = (b[4] | b[5] << 8) << 16 >> 16, i = b[6];
		for (let k = 0; k < pcm.length; k++) {
			const c = b[HEAD + (k >> 1)] >> (k & 1 ? 4 : 0) & 15, st = STEP[i];
			const d = (st >> 3) + (c & 4 ? st : 0) + (c & 2 ? st >> 1 : 0) + (c & 1 ? st >> 2 : 0);
			p = Math.max(-32768, Math.min(32767, c & 8 ? p - d : p + d));
			i = Math.max(0, Math.min(88, i + MOVE[c & 7]));
			pcm[k] = p / 32768;
		}
		return { rate, fresh: b[1] === 1, pcm };
	}

	/* The queue for an audio of `out` samples a second */
	function queue(out) {
		let next = 0;            /* the sample the next piece starts on; 0 for none queued */
		let at = 0, last = 0;    /* where in the next piece to read on, and the sample before it */
		let ramp = 0, over = false;
		const q = {
			gaps: 0,             /* the times it ran dry */
			left: 0,             /* the pieces left out */
			clear() { next = 0; },
			/* Seconds of sound that wait at `now` */
			waits(now) { return next ? Math.max(0, next / out - now) : 0; },
			/* The piece of message `m` at the audio's time `now`: { start
			 * (in samples), pcm }, or null for one that is left out */
			push(m, now) {
				const first = m.fresh || !next;
				if (first || next / out < now + 0.002) {
					if (!first) q.gaps++;
					next = Math.ceil((now + LEAD) * out);
					at = 0;
					last = 0;
					ramp = 0;
				}
				const ahead = next / out - now;
				/* Too far: pieces are left out until the wait is short again,
				 * not one now and then for minutes */
				if (ahead > FAR || (over && ahead > LONG)) {
					over = true;
					q.left++;
					ramp = 0;
					return null;
				}
				over = false;
				const by = m.rate / out * (ahead > LONG ? 1 + BEND : ahead < SHORT ? 1 - BEND : 1);
				const n = m.pcm.length, pcm = [];
				while (at < n - 1) {
					const i = Math.floor(at), a = i < 0 ? last : m.pcm[i];
					let v = a + (m.pcm[i + 1] - a) * (at - i);
					if (ramp < RAMP) v *= ramp++ / RAMP;
					pcm.push(v);
					at += by;
				}
				at -= n;
				last = m.pcm[n - 1];
				const start = next;
				next += pcm.length;
				return { start, pcm: Float32Array.from(pcm) };
			},
		};
		return q;
	}

	root.GameSound = { unpack, queue, LEAD, FAR };
	if (typeof module !== 'undefined') module.exports = root.GameSound;
})(typeof window !== 'undefined' ? window : globalThis);
