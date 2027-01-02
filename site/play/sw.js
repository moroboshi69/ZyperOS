/* SPDX-License-Identifier: GPL-3.0-only */
/* This page alone, kept on the phone so that it opens with no internet. It
 * has no game, no key and no address in it, and it touches nothing of the
 * site outside /play/. mk/site_guest.py writes the version and the files, each
 * with its SHA-256: the browser refuses any other content, and then the whole
 * set, so half a deployment or a changed file is never kept. A browser asks
 * for this file at each visit and keeps a new set beside the old one until a
 * page says 'now' (direct.js), so that no page ever has files of two
 * versions. */
'use strict';
const VERSION = '@VERSION@', FILES = ['@FILES@'];
const CACHE = 'play-' + VERSION;

self.addEventListener('install', e => e.waitUntil(
	caches.open(CACHE).then(c => c.addAll(FILES.map(([f, integrity]) => new Request(f, { cache: 'reload', integrity }))))));
self.addEventListener('activate', e => e.waitUntil(
	caches.keys().then(all => Promise.all(all.filter(n => n.startsWith('play-') && n !== CACHE).map(n => caches.delete(n))))));
self.addEventListener('message', e => { if (e.data === 'now') self.skipWaiting(); });
self.addEventListener('fetch', e => {
	if (e.request.method !== 'GET' || new URL(e.request.url).origin !== location.origin) return;
	e.respondWith(caches.open(CACHE).then(c => c.match(e.request, { ignoreSearch: true })).then(kept => kept || fetch(e.request)));
});
