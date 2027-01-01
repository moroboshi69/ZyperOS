/* SPDX-License-Identifier: GPL-3.0-only */
/* One stacked DS frame, in the same three layouts as diatom/src/screens.c.
 * Swap changes which LCD is first. Only the bottom LCD accepts a pen. */
(function (root) {
	'use strict';
	const W = 256, H = 192, BYTES = W * H * 4;
	const first = { x: 0, y: 0, w: W, h: H };
	const stacked = { w: W, h: H * 2, second: { x: 0, y: H, w: W, h: H } };
	const focus = { w: W * 5 / 4, h: H, second: { x: W, y: H * 3 / 4, w: W / 4, h: H / 4 } };
	const single = { w: W, h: H, second: null };

	function create(canvas) {
		const ctx = canvas.getContext('2d', { alpha: false });
		let layout, swapped, small, words;

		function mode(name, swap) {
			if (name === 'stacked') layout = stacked;
			else if (name === 'focus') layout = focus;
			else if (name === 'single') layout = single;
			else throw new RangeError('DS layout');
			swapped = !!swap;
			const { w, h } = layout;
			if (canvas.width !== w) canvas.width = w;
			if (canvas.height !== h) canvas.height = h;
			if (layout === focus && !small) {
				small = ctx.createImageData(focus.second.w, focus.second.h);
				words = new Uint32Array(small.data.buffer);
			}
			return { w, h };
		}

		// ImageData wraps the transferred bytes directly. The worker gets
		// them back after draw. Only the 64x48 inset needs a pixel buffer.
		function draw(pixels) {
			if (pixels.byteLength !== BYTES * 2) throw new RangeError('DS frame');
			const data = ArrayBuffer.isView(pixels) ? pixels.buffer : pixels;
			const start = pixels.byteOffset || 0;
			const offset = start + (swapped && layout !== stacked ? BYTES : 0);
			const bytes = new Uint8ClampedArray(data, offset, layout === stacked ? BYTES * 2 : BYTES);
			const image = new ImageData(bytes, W, layout.h);
			if (layout === stacked && swapped) {
				ctx.putImageData(image, 0, -H, 0, H, W, H);
				ctx.putImageData(image, 0, H, 0, 0, W, H);
				return;
			}
			ctx.putImageData(image, 0, 0);
			if (layout !== focus) return;
			// Sample each inset cell at its centre, like scr_compose.
			// The opaque canvas clears the space above the inset on resize.
			const src = new Uint32Array(data, start + (swapped ? 0 : BYTES), W * H);
			let i = 0;
			for (let y = 2; y < H; y += 4)
				for (let x = 2; x < W; x += 4) words[i++] = src[y * W + x];
			ctx.putImageData(small, focus.second.x, focus.second.y);
		}

		function point(clientX, clientY) {
			const target = swapped ? first : layout.second;
			if (!target) return null;
			// Keep fractional CSS coordinates until the final conversion.
			// A drag outside releases the stylus. Re-entry can press it again.
			const r = canvas.getBoundingClientRect();
			const left = r.left + r.width * (target.x / layout.w);
			const top = r.top + r.height * (target.y / layout.h);
			const right = r.left + r.width * ((target.x + target.w) / layout.w);
			const bottom = r.top + r.height * ((target.y + target.h) / layout.h);
			if (!(clientX >= left && clientX < right && clientY >= top && clientY < bottom)) return null;
			return {
				x: Math.min(W - 1, Math.floor((clientX - left) * W / (right - left))),
				y: Math.min(H - 1, Math.floor((clientY - top) * H / (bottom - top))),
			};
		}

		mode('stacked', false);
		return { mode, draw, point };
	}

	if (typeof module === 'object' && module.exports) module.exports = { create };
	else root.DSView = { create };
})(typeof self !== 'undefined' ? self : this);
