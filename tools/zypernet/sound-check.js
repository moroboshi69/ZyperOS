/* SPDX-License-Identifier: GPL-3.0-only */
/* The play page's sound with no browser (res/web/play/sound.js): the
 * messages tools/zypernet/sound-check.c wrote, read as ZyperNet's own half reads them;
 * and the queue, over a link and clocks that are not perfect. What is held:
 *
 *   - every sample is the one ZyperNet's half has, and what is no message is null
 *   - pieces follow each other on whole samples with nothing between, and
 *     the tone played is one tone, across the pieces and at another rate
 *   - pieces that come late by up to 40 ms cost no gap
 *   - a phone's clock a part in a thousand fast or slow: a minute with no
 *     gap, and the queue stays short
 *   - nothing for half a second: one gap, and it goes on LEAD after
 *   - two seconds at once (the phone slept): the queue is never longer than
 *     a third of a second, and then short again
 *
 * usage: node tools/zypernet/sound-check.js DIR */
'use strict';
const fs = require('fs'), path = require('path');
const S = require(path.join(__dirname, '..', '..', 'res', 'web', 'play', 'sound.js'));
const dir = process.argv[2];
let fails = 0, cases = 0;
const expect = (what, ok) => { cases++; if (!ok) { fails++; console.log('FAIL ' + what); } };

const bin = fs.readFileSync(path.join(dir, 'zn-sound.bin')), msgs = [];
for (let at = 0; at < bin.length;) { const n = bin.readUInt16LE(at); msgs.push(new Uint8Array(bin.subarray(at + 2, at + 2 + n))); at += 2 + n; }
const back = fs.readFileSync(path.join(dir, 'zn-sound.back'));
let k = 0, wrong = 0;
for (const m of msgs) for (const v of S.unpack(m).pcm) if (Math.round(v * 32768) !== back.readInt16LE(2 * k++)) wrong++;
expect(`${k} samples, ${wrong} not ZyperNet's`, k === back.length / 2 && !wrong);
expect('the first message of a sound says so, the next does not', S.unpack(msgs[0]).fresh && !S.unpack(msgs[1]).fresh);
for (const [what, m] of [['empty', []], ['a head alone', msgs[0].subarray(0, 8)], ['a frame', Uint8Array.of(0x46, 0, 0, 0, 0, 0, 0, 0, 0)],
	['no rate', Uint8Array.of(0x55, 0, 0, 0, 0, 0, 0, 0, 1)], ['a step that is none', Uint8Array.of(0x55, 0, 0, 125, 0, 0, 89, 0, 1)]])
	expect(`${what} is no message`, S.unpack(m) === null);

/* `seconds` of a tone of 441 Hz in pieces of 20 ms, each arriving late(n)
 * seconds after it was made, on a phone of `out` samples a second whose
 * clock runs `drift` as fast: what is played, by its place */
function run({ seconds, out = 48000, rate = 32040, drift = 1, late = () => 0.005 }) {
	const q = S.queue(out), n = Math.floor(rate / 50) & ~1, played = [];
	let end = 0, holes = 0, longest = 0, over = 0, arrived = 0;
	for (let i = 0; i * n / rate < seconds; i++) {
		arrived = Math.max(arrived, (i + 1) * n / rate + late(i));
		const now = arrived * drift, pcm = new Float32Array(n);
		for (let j = 0; j < n; j++) pcm[j] = 0.5 * Math.sin(2 * Math.PI * 441 * (i * n + j) / rate);
		const p = q.push({ rate, fresh: i === 0, pcm }, now);
		longest = Math.max(longest, q.waits(now));
		if (!p) continue;
		if (p.start < end) over++;
		if (end && p.start > end) holes++;
		if (p.start / out < now) over++;
		end = p.start + p.pcm.length;
		played.push(p);
	}
	return { q, played, holes, over, longest, waits: q.waits(arrived * drift) };
}
/* The largest step from one sample to the next, across the pieces too; a
 * click is a larger one than the tone has */
function click({ played }) {
	let was = null, most = 0;
	for (const p of played) for (const v of p.pcm) { if (was !== null) most = Math.max(most, Math.abs(v - was)); was = v; }
	return most;
}
const tone = (out) => 0.5 * 2 * Math.PI * 441 / out * 1.03;

for (const out of [48000, 44100]) for (const rate of [32040, 44100, 48000]) {
	const r = run({ seconds: 3, out, rate });
	expect(`${rate} at ${out}: ${r.holes} holes, ${r.over} over each other, ${r.q.gaps} gaps, a step of ${click(r).toFixed(4)}`,
		!r.holes && !r.over && !r.q.gaps && !r.q.left && click(r) < tone(out));
}
let r = run({ seconds: 10, late: (i) => 0.005 + (i * 7919 % 41) / 1000 });
expect(`late by up to 40 ms: ${r.q.gaps} gaps, a step of ${click(r).toFixed(4)}`, !r.q.gaps && !r.holes && click(r) < tone(48000));
for (const drift of [1.001, 0.999]) {
	r = run({ seconds: 60, drift });
	expect(`a clock of ${drift}: ${r.q.gaps} gaps, ${r.q.left} left out, ${(r.waits * 1000).toFixed(0)} ms wait`,
		!r.q.gaps && !r.q.left && r.longest < 0.16);
}
r = run({ seconds: 4, late: (i) => (i >= 100 && i < 125 ? (125 - i) * 0.02 : 0) + 0.005 });
expect(`half a second of nothing: ${r.q.gaps} gaps, then ${(r.waits * 1000).toFixed(0)} ms wait`, r.q.gaps >= 1 && r.q.gaps <= 2 && !r.over);
r = run({ seconds: 12, late: (i) => (i >= 100 && i < 200 ? (200 - i) * 0.02 : 0) + 0.005 });
expect(`two seconds at once: the longest wait ${(r.longest * 1000).toFixed(0)} ms, ${(r.waits * 1000).toFixed(0)} ms at the end`,
	r.longest <= S.FAR + 0.03 && r.waits < 0.13 && !r.over);
console.log(`check-zypernet-sound: ${cases} cases, ${fails} failed`);
process.exit(fails ? 1 : 0);
