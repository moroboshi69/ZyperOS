/* SPDX-License-Identifier: GPL-3.0-only */
/* The worker and the fallback use the same ordered decoder. Only the
 * picture crosses this boundary. Pad events go straight to the socket. */
(function (root) {
	'use strict';

	function decoder() {
		const pic = PlayPicture.make();
		const spare = [];
		let next = Promise.resolve();

		/* Bound both output and work by the advertised dimensions. A
		 * move table holds at most four vectors and one byte per block. */
		async function inflate(bytes, limit) {
			const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('deflate-raw'));
			const input = stream.getReader();
			let count = 0, out;
			for (;;) {
				const { value, done } = await input.read();
				if (done) return out && out.subarray(0, count);
				if (count + value.length > limit) {
					await input.cancel();
					throw Error('oversize picture');
				}
				if (!out) out = value.length === limit ? value : new Uint8Array(limit);
				if (out !== value) out.set(value, count);
				count += value.length;
			}
		}

		async function unpack(buf) {
			const b = new Uint8Array(buf), v = new DataView(buf);
			const flags = b[1], w = v.getUint16(2, true), h = v.getUint16(4, true);
			if (!w || !h || w > 640 || h > 480 || !PlayPicture.fits(pic, flags, w, h)) throw Error('frame');
			if (pic.idx === null && !(flags & (PlayPicture.PAL | PlayPicture.WIDE | PlayPicture.RGB))) throw Error('no palette');
			const at = flags & PlayPicture.PAL ? PlayPicture.palette(pic, b, 10) : 10;
			const stride = flags & PlayPicture.RGB ? 3 : flags & PlayPicture.WIDE ? 2 : 1;
			const moves = flags & PlayPicture.MOVES ? 7 + Math.ceil(w / 16) * Math.ceil(h / 16) : 0;
			const data = await inflate(b.subarray(at), w * h * stride + moves);
			PlayPicture.add(pic, flags, w, h, data);
			const old = spare.pop();
			const pixels = old && old.byteLength === 4 * w * h ? old : new ArrayBuffer(4 * w * h);
			PlayPicture.words(pic, new Uint32Array(pixels));
			return { w, h, pixels };
		}

		return {
			recycle(pixels) { if (spare.length < 2) spare.push(pixels); },
			read(buf) {
				next = next.then(() => unpack(buf)).catch(() => {
					pic.idx = null;
					return null;
				});
				return next;
			}
		};
	}

	if (typeof document !== 'undefined') {
		root.PlayDecoder = decoder;
		return;
	}
	importScripts('picture.js');
	/* Some web views have a worker but lack the worker's stream decoder. */
	new DecompressionStream('deflate-raw');
	const reader = decoder();
	root.onmessage = ({ data }) => {
		if (data.recycle) reader.recycle(data.recycle);
		else reader.read(data.frame).then(result => {
			root.postMessage(result, result ? [result.pixels] : []);
		});
	};
})(self);
