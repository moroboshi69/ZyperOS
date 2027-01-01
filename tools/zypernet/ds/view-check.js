/* SPDX-License-Identifier: GPL-3.0-only */
/* node tools/zypernet/ds/view-check.js */
'use strict';
const assert = require('node:assert/strict');
const DSView = require('../../../res/web/play/ds-view.js');

// Include a non-zero view offset. Each source pixel identifies its screen,
// x and y. No conversion, crop or accidental copy can hide in a flat fill.
const W = 256, H = 192, black = 0xff000000;
const input = new Uint32Array(new ArrayBuffer(2 * W * H * 4 + 8), 4, 2 * W * H);
for (let i = 0; i < input.length; i++) input[i] = black + 1 + i;
const plain = input.slice().buffer;
let source, rect, surface, previews = 0;

global.ImageData = class {
	constructor(data, width, height) {
		assert(data instanceof Uint8ClampedArray);
		assert.equal(data.length, width * height * 4);
		this.data = data;
		this.width = width;
		this.height = height;
	}
};
const ctx = {
	createImageData(w, h) {
		assert.deepEqual([w, h], [64, 48]);
		previews++;
		return new ImageData(new Uint8ClampedArray(w*h*4), w, h);
	},
	putImageData(image, x, y, sx=0, sy=0, sw=image.width, sh=image.height) {
		if (image.width === W) assert.equal(image.data.buffer, source);
		const src = new Uint32Array(image.data.buffer, image.data.byteOffset, image.width * image.height);
		for (let j = sy; j < sy + sh; j++) {
			assert(x + sx >= 0 && x + sx + sw <= canvas.width);
			assert(y + j >= 0 && y + j < canvas.height);
			const start = j * image.width + sx;
			surface.set(src.subarray(start, start+sw), (y+j) * canvas.width + x+sx);
		}
	},
};
const canvas = {
	w: 0, h: 0,
	get width() { return this.w; },
	get height() { return this.h; },
	set width(w) { this.w = w; this.clear(); },
	set height(h) { this.h = h; this.clear(); },
	clear() { surface = new Uint32Array(this.w * this.h).fill(black); },
	getContext(kind, options) {
		assert.equal(kind, '2d');
		assert.equal(options.alpha, false);
		return ctx;
	},
	getBoundingClientRect() { return rect; },
};
const view = DSView.create(canvas);
assert.deepEqual([canvas.width, canvas.height, previews], [256, 384, 0]);
assert.throws(() => view.mode('unknown', true), RangeError);
assert.throws(() => view.draw(input.subarray(1)), RangeError);

function touch(box) {
	const { left, top, width, height } = rect;
	if (!box) {
		assert.equal(view.point(left, top), null);
		assert.equal(view.point(left + width / 2, top + height / 2), null);
		return;
	}
	const x0 = left + width * box[0], y0 = top + height * box[1];
	const x1 = left + width * box[2], y1 = top + height * box[3];
	assert.deepEqual(view.point(x0, y0), {x:0, y:0});
	assert.deepEqual(view.point(x1-.001, y1-.001), {x:255, y:191});
	assert.equal(view.point(x1, y0), null);
	assert.equal(view.point(x0, y1), null);
	assert.equal(view.point(x0, y0-.001), null);
	assert.equal(view.point(x0-.001, y0), null);
	assert.equal(view.point(NaN, y0), null);
	assert.equal(view.point(x0, Infinity), null);
	// Re-enter the touch panel after dragging outside. Check every DS pixel,
	// including the subpixel positions on the quarter-sized panel.
	for (let y = 0; y < H; y++) {
		for (let x = 0; x < W; x++) {
			const p = view.point(x0 + (x+.5) * (x1-x0) / W, y0 + (y+.5) * (y1-y0) / H);
			assert(p && p.x === x && p.y === y);
		}
	}
}

for (const [name, swap, w, h, box] of [
	['stacked', false, 256, 384, [0, .5, 1, 1]],
	['stacked', true, 256, 384, [0, 0, 1, .5]],
	['focus', false, 320, 192, [.8, .75, 1, 1]],
	['focus', true, 320, 192, [0, 0, .8, 1]],
	['single', false, 256, 192, null],
	['single', true, 256, 192, [0, 0, 1, 1]],
	['focus', false, 320, 192, [.8, .75, 1, 1]],
	['stacked', false, 256, 384, [0, .5, 1, 1]],
]) {
	assert.deepEqual(view.mode(name, swap), {w, h});
	assert.deepEqual([canvas.width, canvas.height], [w, h]);
	for (const pixels of [input, plain]) {
		source = pixels.buffer || pixels;
		view.draw(pixels);
		for (let y = 0; y < h; y++) {
			for (let x = 0; x < w; x++) {
				let index;
				if (x >= W) {
					index = y < 144 ? -1 : ((swap ? 0 : H) + (y-144)*4 + 2) * W + (x-W)*4 + 2;
				} else index = ((y + (swap ? H : 0)) % (H*2)) * W + x;
				assert.equal(surface[y*w+x], black + 1 + index);
			}
		}
	}
	rect = {left:1.25, top:3.75, width:0, height:0};
	assert.equal(view.point(1.25, 3.75), null);
	for (const [width, height] of [[w, h], [389.375, 661.625], [608.125, 171.625]]) {
		rect = {left:7.125, top:11.75, width, height};
		touch(box);
		// Check all visible main, secondary and blank screen areas as well.
		for (let y = 0; y < h; y++) {
			for (let x = 0; x < w; x++) {
				const u = (x+.5) / w, v = (y+.5) / h;
				const p = view.point(rect.left + width*u, rect.top + height*v);
				const expected = !!box && u >= box[0] && u < box[2] && v >= box[1] && v < box[3];
				assert.equal(!!p, expected);
			}
		}
	}
}
assert.equal(previews, 1);
assert.deepEqual(input, new Uint32Array(plain));
console.log('DS view passed every layout, swap, pixel and pen check.');
