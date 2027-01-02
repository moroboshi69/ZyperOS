/* SPDX-License-Identifier: GPL-3.0-only */
/* The page's bar and the layout choices reuse genpad's cells. Separate
 * canvases keep the bar opaque even when the game covers the pad canvas.
 * Draw only on a change of theme, device scale or button state. */
(() => {
	'use strict';
	const art = window.PlayArt;
	const items = [];
	const rows = new Map();
	function sprite(name) {
		if (!rows.has(name)) rows.set(name, art.s[name].map(r => r.replace(/(\D)(\d+)/g, (_, c, n) => c.repeat(+n))));
		return rows.get(name);
	}
	function add(button, parent, icon, key) {
		if (!button || !parent) return;
		const canvas = document.createElement('canvas');
		canvas.setAttribute('aria-hidden', 'true');
		canvas.className = 'pad-icon';
		parent.prepend(canvas);
		items.push({ button, canvas, icon, key });
	}
	const screens = document.getElementById('dsscreens');
	const mic = document.getElementById('blow');
	const swap = document.getElementById('dsswap');
	add(screens, screens?.querySelector('.view-icon'), 'views', true);
	add(mic, mic, 'mic', true);
	if (location.pathname.startsWith('/ds/')) {
		const guide = document.getElementById('dsready');
		add(guide, guide, 'stacked', false);
	}
	for (const button of document.querySelectorAll('#dsmenu button')) {
		const name = button.dataset.view || button.dataset.display || (button.id === 'dsswap' && 'swap');
		if (art.s['view-' + name]) add(button, button, name, false);
	}

	const exchange = { u: 'p', Z: 'I', U: 't', p: 'u', I: 'Z', t: 'U' };
	let palette, style, scale;
	function draw(item) {
		const { button, canvas, icon, key } = item;
		const active = button.getAttribute('aria-pressed') === 'true' || button.getAttribute('aria-expanded') === 'true';
		const name = key ? (active ? icon + '-held' : style + '-' + icon) : 'view-' + icon;
		const cells = sprite(name);
		const max = key ? 40 : 32;
		const size = Math.max(1, Math.min(Math.round((key ? 2 : 1.5) * scale),
			Math.floor(max * scale / cells[0].length)));
		const flipped = ['stacked', 'focus', 'single'].includes(icon) && swap?.getAttribute('aria-pressed') === 'true';
		canvas.width = cells[0].length * size;
		canvas.height = cells.length * size;
		canvas.style.width = canvas.width / scale + 'px';
		canvas.style.height = canvas.height / scale + 'px';
		const ctx = canvas.getContext('2d');
		for (let y = 0; y < cells.length; y++) {
			for (let x = 0; x < cells[y].length; x++) {
				const c = cells[y][x];
				if (c === '.') continue;
				ctx.fillStyle = palette[flipped && exchange[c] ? exchange[c] : c];
				ctx.fillRect(x * size, y * size, size, size);
			}
		}
	}
	function theme() {
		const css = getComputedStyle(document.documentElement);
		const rgb = value => css.getPropertyValue(value).split(',').map(Number);
		const [r, g, b] = rgb('--ground-rgb');
		style = r * 0.2126 + g * 0.7152 + b * 0.0722 < 128 ? 'dark' : 'light';
		scale = window.devicePixelRatio || 1;
		palette = Object.assign({}, art.pal, {
			l: css.getPropertyValue('--accent').trim(),
			L: 'rgb(' + rgb('--accent-rgb').map(v => Math.round(v * 0.67)).join(',') + ')',
			X: css.getPropertyValue('--on-accent').trim(),
		});
		for (const item of items) draw(item);
	}
	theme();
	for (const item of items) {
		new MutationObserver(() => {
			if (item.button === swap) {
				for (const other of items) if (other.button.dataset.view) draw(other);
			}
			if (item.key) draw(item);
		}).observe(item.button, {
			attributes: true, attributeFilter: ['aria-pressed', 'aria-expanded'],
		});
	}
	window.addEventListener('resize', () => { if (scale !== window.devicePixelRatio) theme(); });
	matchMedia('(prefers-color-scheme: dark)').addEventListener('change', theme);
})();
