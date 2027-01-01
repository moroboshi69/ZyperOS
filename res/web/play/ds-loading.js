/* SPDX-License-Identifier: GPL-3.0-only */
/* The DS setup panel. It receives labels and counts only. The worker owns
 * the connection and the single cartridge allocation. */
'use strict';

window.DSLoading = {
	create(join, t) {
		const title = join.querySelector('#dstitle');
		const line = join.querySelector('#dsline');
		const bar = join.querySelector('#dsprogress');
		const code = join.querySelector('#dscode');
		const boxes = code.parentElement;
		const mascot = join.querySelector('.zy');
		const panel = title.parentElement;
		const add = (parent, tag, id) => {
			const el = document.createElement(tag);
			el.id = id;
			parent.append(el);
			return el;
		};
		const heading = add(panel, 'div', 'dsheading');
		heading.append(mascot);
		const labels = add(heading, 'div', 'dslabels');
		const system = add(labels, 'span', 'dsplatform');
		system.textContent = 'Nintendo DS';
		labels.append(title);
		const body = add(panel, 'div', 'dsbody');
		const row = add(body, 'div', 'dsstatus');
		const activity = add(row, 'span', 'dsactivity');
		activity.setAttribute('aria-hidden', 'true');
		for (let i = 0; i < 3; i++) activity.append(document.createElement('i'));
		row.append(line);
		const percent = add(row, 'span', 'dspercent');
		percent.setAttribute('aria-hidden', 'true');
		body.append(bar);
		const bytes = add(body, 'span', 'dsbytes');
		body.append(boxes);
		// On zyperos.com: what the website gets, and what it does not
		if (window.DSDirect) add(body, 'p', 'dsprivate').textContent = t('play.ds.private');
		bar.setAttribute('aria-labelledby', 'dsline');
		bar.setAttribute('aria-describedby', 'dsbytes');
		title.tabIndex = -1;
		const way = (window.DSDirect || {}).way;
		const words = {
			code: t('gate.sub'), auth: t('gate.wrong'), connecting: t('play.state.connecting'),
			preparing: t('play.ds.prepare'), request: t('play.ds.approve'), loading: t('play.ds.loading'),
			verifying: t('play.ds.verify'), starting: t('play.ds.boot'), waiting: t('play.ds.countdown'),
			started: t('play.ds.waiting'), declined: t('play.ds.declined'), canceled: t('play.ds.canceled'),
			error: t('play.ds.error'), checksum: t('play.ds.checksum'), full: t('play.state.full'), slow: t('play.ds.slow'),
			scan: t('play.ds.scan'), rejoin: t('play.ds.rejoin'), unreachable: way === 'hotspot' ? t('play.ds.unreachable_hotspot') :
				way === 'network' ? t('play.ds.unreachable') : t('gate.unreachable'),
		};
		const lang = document.documentElement.lang || 'en';
		const amount = new Intl.NumberFormat(lang, { maximumFractionDigits: 2 });
		const ratio = new Intl.NumberFormat(lang, { style: 'percent', maximumFractionDigits: 0 });

		function show(state, info = {}) {
			const pin = state === 'code' || state === 'auth';
			const transfer = state === 'loading';
			const problem = ['declined', 'error', 'full', 'slow', 'unreachable', 'ended'].includes(state);
			const text = state === 'error' && info.detail === 'checksum' ? words.checksum :
				state === 'declined' && info.detail === 'start' ? words.canceled : words[state] || words.error;
			if (pin || state === 'connecting' || info.title !== undefined) {
				title.textContent = info.title || system.textContent;
				system.hidden = !info.title;
			}
			join.hidden = false;
			join.dataset.stage = state;
			join.classList.toggle('dsproblem', problem);
			boxes.hidden = !pin;
			boxes.classList.toggle('bad', state === 'auth');
			code.setAttribute('aria-invalid', String(state === 'auth'));
			if (line.textContent !== text) line.textContent = text;
			activity.hidden = pin || problem || transfer || state === 'scan';
			bar.hidden = percent.hidden = bytes.hidden = !transfer;
			if (transfer) {
				const unit = info.size >= 1048576 ? 1048576 : 1024;
				const value = Math.floor(100 * info.received / info.size);
				const count = n => amount.format(n / unit);
				bar.value = value;
				percent.textContent = ratio.format(value / 100);
				bytes.textContent = count(info.received) + ' / ' + count(info.size) + (unit === 1024 ? ' KiB' : ' MiB');
				bar.setAttribute('aria-valuetext', percent.textContent + ', ' + bytes.textContent);
			} else {
				bar.removeAttribute('value');
				bar.removeAttribute('aria-valuetext');
			}
			if (pin) { code.value = ''; code.focus(); }
		}

		return { show };
	},
};
