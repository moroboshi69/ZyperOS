/* SPDX-License-Identifier: GPL-3.0-only */
/* Loaded only for the Nintendo 64 controller. These are the N64 wire
 * buttons, not a libretro joypad. Diatom maps them to the selected core. */
(function (root) {
	'use strict';
	const BIT = { a: 1, b: 2, start: 8, up: 16, down: 32, left: 64, right: 128,
		z: 256, l: 1024, r: 2048, cu: 4096, cd: 8192, cl: 16384, cr: 32768 };
	const MASK = 0xfdfb;
	const C = ['cu', 'cr', 'cd', 'cl'];
	const labels = { a: 'A', b: 'B', start: 'START', z: 'Z', l: 'L', r: 'R',
		cu: 'C ↑', cd: 'C ↓', cl: 'C ←', cr: 'C →' };
	const buttons = Object.keys(labels).map(id => ({ id, label: labels[id], bit: Math.log2(BIT[id]), place: 'more' }));
	const KEY = { x: BIT.a, z: BIT.b, enter: BIT.start, ' ': BIT.z, q: BIT.l, e: BIT.r,
		i: BIT.cu, k: BIT.cd, j: BIT.cl, l: BIT.cr,
		arrowup: BIT.up, arrowdown: BIT.down, arrowleft: BIT.left, arrowright: BIT.right,
		w: 1 << 16, s: 1 << 17, a: 1 << 18, d: 1 << 19, shift: 1 << 20 };
	const caps = { a: 'X', b: 'Z', l: 'Q', r: 'E', cu: 'I', cd: 'K', cl: 'J', cr: 'L', stick: 'WASD (⇧)', dpad: '← ↑ ↓ →' };

	function keyBit(e) {
		let key = (e.key || '').toLowerCase();
		if (!key || key === 'dead' || key === 'process' || key === 'unidentified' || (key.length === 1 && key > '\x7f'))
			key = (e.code || '').replace(/^Key/, '').toLowerCase();
		return Object.hasOwnProperty.call(KEY, key) ? KEY[key] : 0;
	}

	// Radial dead zone with a continuous slope after the centre. Clamp
	// diagonal travel without losing intermediate angles or slow movement.
	function axes(x, y, dead) {
		if (!Number.isFinite(x) || !Number.isFinite(y)) return [0, 0];
		const d = Math.hypot(x, y);
		if (d <= dead) return [0, 0];
		const scale = 32767 * (Math.min(1, d) - dead) / ((1 - dead) * d);
		return [Math.round(x * scale) || 0, Math.round(y * scale) || 0];
	}

	function keyboard(bits) {
		const x = Number(!!(bits & KEY.d)) - Number(!!(bits & KEY.a));
		const y = Number(!!(bits & KEY.s)) - Number(!!(bits & KEY.w));
		const scale = bits & KEY.shift ? 0.35 / (Math.hypot(x, y) || 1) : 1;
		return axes(x * scale, y * scale, 0);
	}

	const standard = ['a', null, 'b', null, 'l', 'r', 'z', 'z', null, 'start', null, null, 'up', 'down', 'left', 'right'];
	function gamepad(pad) {
		if (!pad || pad.connected === false || pad.mapping !== 'standard') return { bits: 0, stick: [0,0] };
		let bits = 0;
		for (let i = 0; i < standard.length; i++)
			if (standard[i] && pad.buttons[i] && pad.buttons[i].pressed) bits |= BIT[standard[i]];
		const [x, y, cx, cy] = pad.axes || [];
		if (cx < -0.55) bits |= BIT.cl;
		if (cx > 0.55) bits |= BIT.cr;
		if (cy < -0.55) bits |= BIT.cu;
		if (cy > 0.55) bits |= BIT.cd;
		return { bits, stick: axes(x, y, 0.12) };
	}

	function packet(bits, x, y) {
		bits &= MASK;
		return Uint8Array.of(0x4a, bits, bits >> 8, x, x >> 8, y, y >> 8);
	}

	// One thumb on the octagonal stick and one on A and B. The smaller
	// D-pad and the four independent C keys occupy the row above them.
	function layout(w, h, o) {
		const { left=0, top=0, right=0, bottom=0 } = o.inset || {};
		const W = w - left - right, H = h - top - bottom;
		const side = W > H && (W >= 560 || H < 400);
		const gut = W <= 340 ? 8 : 14, bar = side ? 40 : 44;
		const area = H - bar - 16;
		const room = side ? Math.min((W-2*gut)*0.28, H*0.53, 276) : (W-2*gut-8)/2;
		const band = Math.min(side ? area : H * (o.noPicture ? .65 : .51), room*2.15, 456);
		const y0 = top + H - 10 - band;
		const pill = Math.min(54, band*.15);
		const row = (band-pill-12)/2, upper = y0+pill+6+row/2, lower = upper+row+6;
		const edge = Math.min(6, room*.04);
		const large = o.display === 'screen' || o.display === 'overlay';
		const L = { w, h, side, gut, cell: 1, more: [], caps: [], display:o.display, top:y0,
			bar:{ x:left, y:top, w:W, h:bar } };
		let x1 = left + gut + room/2, x2 = left + W - gut - room/2;
		const pw = o.picture.w, ph = o.picture.h;
		const width = large ? W-10 : side ? W-2*gut-2*room-14 : W-2*gut;
		const height = large || side ? area : y0-top-bar-10;
		const k = Math.max(0, Math.min(width/pw, height/ph));
		const viewY = top+bar+5;
		L.pic = { x:left+(W-k*pw)/2, y:viewY+(height-k*ph)/2, w:k*pw, h:k*ph };
		L.view = { ...L.pic };
		if (side && o.display === 'overlay') {
			const dx = Math.max(0, Math.min(W*.1, L.pic.x-x1-room*.14));
			x1 += dx;
			x2 -= dx;
		}
		function shape(id, cx, cy, w, h = w) {
			L[id] = { cx, cy, x:cx-w/2, y:cy-h/2, w, h };
		}
		const half = (room-edge)/2;
		for (const [group, x] of [[['l','z'], x1], [['start','r'], x2]])
			for (const [index,id] of group.entries()) shape(id, x+(index-.5)*(half+edge), y0+pill/2, half, pill);
		const stick = Math.min(row, room-6);
		shape('stick', x1, lower, stick);
		shape('dpad', x1, upper, Math.min(row*.86, room*.81));
		L.dpad.d = L.dpad.w;
		const size = Math.min(room, row*1.05)/2.55;
		const delta = size*.77;
		shape('cu', x2, upper-delta, size);
		shape('cd', x2, upper+delta, size);
		shape('cl', x2-delta, upper, size);
		shape('cr', x2+delta, upper, size);
		const face = Math.min((room-8)/2, row*.67);
		shape('b', x2-face*.51, lower-face*.20, face);
		shape('a', x2+face*.51, lower+face*.20, face);
		return L;
	}

	const dirs = [128, 160, 32, 96, 64, 80, 16, 144];
	function track(L, f, p) {
		const d = L[f.place];
		if (!d) return;
		const x = p.x-d.cx, y = p.y-d.cy;
		if (f.place === 'stick') {
			// CSS rounds each edge to a layout unit. Treat sub-unit
			// drift on the centreline as neutral on that axis.
			const travel = d.w*.34;
			f.stick = axes(Math.abs(x) < 1/64 ? 0 : x/travel, Math.abs(y) < 1/64 ? 0 : y/travel, .045);
		}
		if (f.place === 'dpad') f.bits = Math.hypot(x,y) <= d.w*.115 ? 0 : dirs[Math.round(Math.atan2(y,x)*4/Math.PI) & 7];
		if (f.place === 'a' || f.place === 'b' || C.includes(f.place)) {
			const group = C.includes(f.place) ? C : ['a','b'];
			let best = Infinity;
			for (const id of group) {
				const b = L[id], dist = Math.hypot(p.x-b.cx,p.y-b.cy);
				if (dist < best) { f.bits = BIT[id]; best = dist; }
			}
		}
	}

	function land(L,p) {
		let hit = null, nearest = Infinity;
		if (L.display !== 'screen') {
			for (const id of ['stick','dpad','a','b',...C,'l','r','z','start']) {
				const b = L[id], x = Math.abs(p.x-b.cx), y = Math.abs(p.y-b.cy);
				const distance = b.w === b.h ? Math.hypot(x,y)-b.w/2 : Math.max(x-b.w/2,y-b.h/2);
				if (distance < nearest && distance <= (L.display === 'overlay' ? 0 : 5)) { hit = id; nearest = distance; }
			}
		}
		const f = { place:hit, bits:BIT[hit] || 0 };
		track(L,f,p);
		return f;
	}

	function pad(at) {
		const fingers = new Map();
		return {
			fingers,
			down(id,p) { const f = land(at(),p); fingers.set(id,f); return f; },
			move(id,p) { const f = fingers.get(id); if (f) track(at(),f,p); },
			up(id) { return fingers.delete(id); },
			clear() { fingers.clear(); },
			mask() {
				let m = 0;
				for (const f of fingers.values()) m |= f.bits;
				return m;
			},
			stick() {
				for (const f of fingers.values()) if (f.stick) return f.stick;
				return null;
			},
		};
	}

	// Keep the existing pad's sprites in small pixel canvases. Cache only
	// source cells. The stick moves over its well without regenerating art.
	const images = new Map();
	let previousPalette;
	function image(name, colors, set, sprite) {
		if (previousPalette !== colors) { images.clear(); previousPalette = colors; }
		if (images.has(name)) return images.get(name);
		const canvas = document.createElement('canvas');
		const g = canvas.getContext('2d');
		const dark = set === 'dark';
		const held = name.endsWith('+'), item = name.replace('+','');
		const source = item === 'a' || item === 'b';
		const bar = ['l', 'r', 'z', 'start'].includes(item);
		const art = source ? sprite(held ? item+'-held' : set+'-'+item) : null;
		const d = item === 'base' ? 56 : 24;
		canvas.width = art ? art[0].length : bar ? 28 : d;
		canvas.height = art ? art.length : bar ? 16 : d;
		function rect(x,y,w,h,c) { g.fillStyle = c; g.fillRect(x,y,w,h); }
		function disc(size, color, offset=0) {
			for (let i=0; i<size; i++) {
				const inset = Math.max(0, Math.round(size*.28)-Math.min(i,size-1-i));
				rect((d-size)/2+inset, (d-size)/2+i+offset, size-2*inset, 1, color);
			}
		}
		if (art) {
			for (let y=0; y<art.length; y++) for (let x=0; x<art[y].length; x++) {
				const ch = art[y][x];
				if (ch !== '.') rect(x,y,1,1,colors[ch]);
			}
		} else if (item === 'base') {
			disc(56,colors.s); disc(54,colors.g); disc(50,colors.d);
			disc(46,colors.k); disc(44,colors.d);
			for (const a of [0,1,2,3,4,5,6,7])
				rect(27+Math.round(24*Math.cos(a*Math.PI/4)),27+Math.round(24*Math.sin(a*Math.PI/4)),2,2,colors.w);
		} else if (item === 'thumb') {
			disc(22,colors.s,1); disc(22,held ? colors.L : colors.g);
			disc(20,held ? colors.l : colors.w,-1);
			for (const size of [18,14,10]) {
				disc(size,held ? colors.L : colors.g,-1);
				disc(size-2,held ? colors.l : colors.w,-1);
			}
		} else if (bar) {
			const fill = held ? colors.l : dark ? colors.d : colors.g;
			rect(2,0,24,16,colors.s); rect(0,2,28,12,colors.s);
			rect(2,1,24,13,fill); rect(1,3,26,9,fill);
			rect(3,1,22,1,held ? colors.L : dark ? colors.g : colors.w);
			const ink = held ? colors.X : dark ? colors.w : colors.s;
			const letters = {
				l: ['1000','1000','1000','1000','1111'],
				r: ['1110','1001','1110','1010','1001'],
				z: ['11111','00010','00100','01000','11111'],
				start: ['111101110111011100111','100000100101010010010','111100100111011100010','000100100101010100010','111100100101010010010'],
			}[item];
			const cell = item === 'start' ? 1 : 2;
			for (let y=0; y<5; y++) for (let x=0; x<letters[y].length; x++)
				if (letters[y][x]==='1') rect(Math.floor(14 + (x-letters[y].length/2)*cell), (cell===2 ? 3 : 5)+y*cell,cell,cell,ink);
		} else if (C.includes(item)) {
			disc(24,colors.s); disc(22,held ? colors.L : '#B87C18');
			disc(20,held ? colors.l : '#FFCF48',-1);
			g.translate(12,11); g.rotate(C.indexOf(item)*Math.PI/2);
			for (let y=0; y<6; y++) rect(-1-y, y-4, 2+2*y, 1, held ? colors.X : colors.k);
			rect(-2,2,4,3,held ? colors.X : colors.k);
		} else {
			const pad = item.startsWith('dpad'), key = pad ? 'dpad' : item;
			const src = sprite(pad ? set+'-dpad' : key);
			canvas.width = src[0].length;
			canvas.height = src.length;
			for (let y=0; y<src.length; y++) for (let x=0; x<src[y].length; x++)
				if (src[y][x] !== '.') rect(x,y,1,1,colors[src[y][x]]);
		}
		images.set(name,canvas);
		return canvas;
	}

	function draw(g,k,L,bits,x,y,colors,set,sprite,guided,names) {
		if (L.display === 'screen') return;
		g.save();
		g.imageSmoothingEnabled = false;
		function put(name,box,scale=1,dx=0,dy=0) {
			const w = Math.round(box.w*k*scale), h = Math.round(box.h*k*scale);
			g.drawImage(image(name,colors,set,sprite),Math.round((box.cx+dx)*k-w/2),Math.round((box.cy+dy)*k-h/2),w,h);
		}
		for (const id of ['stick','dpad',...Object.keys(labels)]) {
			const d = L[id];
			const held = id === 'stick' ? x || y : bits & (id === 'dpad' ? 240 : BIT[id]);
			g.globalAlpha = held || L.display !== 'overlay' ? 1 : .45;
			if (id === 'stick') {
				put('base',d);
				const travel = d.w*.25/32767;
				put(held ? 'thumb+' : 'thumb',d,.5,x*travel,y*travel);
			} else if (id === 'dpad') {
				put(set+'-well',d);
				put('dpad',d,50/56);
				for (const arm of ['up','left','right','down']) if (bits & BIT[arm]) put('arm-'+arm,d,50/56);
			} else {
				if (id==='a' || id==='b') {
					put(set+'-well-round',d);
					put(id+(held?'+':''),d,30/34);
				} else put(id+(held?'+':''),d);
			}
		}
		g.globalAlpha = L.display === 'overlay' ? .55 : 1;
		g.textAlign = 'center'; g.textBaseline = 'middle';
		g.font = 'bold '+Math.round(Math.min(19,L.cu.w*.4)*k)+'px ZyperOS,sans-serif';
		g.fillStyle = set === 'dark' ? colors.w : colors.s;
		g.fillText('C',L.cu.cx*k,L.cl.cy*k);
		if (guided) {
			g.globalAlpha=1;
			g.font = '600 '+Math.round(Math.min(14,L.cu.w*.28)*k)+'px ZyperOS,sans-serif';
			for(const [id,text] of Object.entries({...caps,...names})) {
				const b=L[id], cx=b.cx*k, cy=(b.cy+b.h*(b.w===b.h ? .38 : .48))*k;
				const tw=Math.min(g.measureText(text).width+7*k, b.w*k),th=15*k;
				g.fillStyle=colors.s;
				g.fillRect(Math.round(cx-tw/2),Math.round(cy-th/2),Math.round(tw),th);
				g.fillStyle=colors.W;
				g.fillText(text,cx,cy,tw-4*k);
			}
		}
		g.restore();
	}

	const api = { BIT, MASK, DIRECTIONS: KEY.a | KEY.w | KEY.s | KEY.d, buttons, caps, keyBit, axes, keyboard, gamepad, packet, layout, land, pad, draw };
	if (typeof module === 'object' && module.exports) module.exports = api;
	else root.PlayN64 = api;
})(typeof self !== 'undefined' ? self : this);
