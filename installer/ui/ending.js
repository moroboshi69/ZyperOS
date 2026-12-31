// The end of a send that went well, in sound: the music faded out over two
// seconds, then a short "battle won" fanfare and Zyper's happy barks, all
// made here with Web Audio (no recording, no download): the barks from a
// pitched buzz and a breath of noise through a mouth-like filter, the tune an
// original one on two square-wave voices and a triangle bass, as an old
// console played it.
//
//   Ending.fade(ctx, gain, 2)                  the music's gain to silence
//   Ending.bark(ctx, out, at, style)           "happy" | "yip" | "woof"
//   Ending.fanfare(ctx, out, at, tune)         "quest" | "level"
//   Ending.play(ctx, out, {bark, tune, size, at})  the fanfare, then barks: its length
"use strict";

const Ending = (() => {
	// A note's frequency from its MIDI number (69 is A 440)
	const hz = (m) => 440 * Math.pow(2, (m - 69) / 12);

	// A short burst of white noise, made once a context
	const noises = new WeakMap();
	function noise(ctx) {
		let b = noises.get(ctx);
		if (!b) {
			b = ctx.createBuffer(1, ctx.sampleRate * 0.5, ctx.sampleRate);
			const d = b.getChannelData(0);
			for (let i = 0; i < d.length; i++) d[i] = Math.random() * 2 - 1;
			noises.set(ctx, b);
		}
		return b;
	}

	// A soft clipping curve, for the voice's grit
	const grits = new WeakMap();
	function grit(ctx, amount) {
		let m = grits.get(ctx);
		if (!m) { m = {}; grits.set(ctx, m); }
		if (!m[amount]) {
			const c = new Float32Array(1024);
			for (let i = 0; i < c.length; i++) {
				const x = (i / (c.length - 1)) * 2 - 1;
				c[i] = Math.tanh(x * amount) / Math.tanh(amount);
			}
			m[amount] = c;
		}
		const w = ctx.createWaveShaper();
		w.curve = m[amount];
		return w;
	}

	// One bark at `at`, as a dog's is made: a rough voice (two slightly
	// apart buzzes, fluttering, a little gritty) and breath through it all,
	// shaped by the mouth's two resonances opening fast and closing slower.
	// `p` its pitch, `len` its length in seconds, `f1`/`f2` the mouth's
	// resonances, `rough` how throaty
	function arf(ctx, out, at, p, len, f1, f2, rough, rise = 1.3, fall = 0.62) {
		const env = ctx.createGain();
		env.gain.setValueAtTime(0.0001, at);
		env.gain.exponentialRampToValueAtTime(1, at + 0.006);
		env.gain.exponentialRampToValueAtTime(0.5, at + len * 0.3);
		env.gain.exponentialRampToValueAtTime(0.0001, at + len);
		// the voice: pitch jumps up at the start and falls away
		const voice = ctx.createGain();
		voice.gain.value = 0.5;
		for (const detune of [-18, 14]) {
			const o = ctx.createOscillator();
			o.type = "sawtooth";
			o.detune.value = detune;
			o.frequency.setValueAtTime(p * 0.9, at);
			o.frequency.exponentialRampToValueAtTime(p * rise, at + len * 0.12);
			o.frequency.exponentialRampToValueAtTime(p * fall, at + len);
			o.connect(voice);
			o.start(at);
			o.stop(at + len + 0.03);
		}
		// the throat's flutter: the voice's loudness shaken 50-70 times a second
		const flutter = ctx.createOscillator();
		flutter.frequency.value = 52 + rough * 18;
		const depth = ctx.createGain();
		depth.gain.value = 0.35 * rough;
		const shaken = ctx.createGain();
		shaken.gain.value = 1;
		flutter.connect(depth).connect(shaken.gain);
		flutter.start(at);
		flutter.stop(at + len + 0.03);
		voice.connect(shaken);
		// breath, all through the bark, loudest at its start
		const breath = ctx.createBufferSource();
		breath.buffer = noise(ctx);
		breath.playbackRate.value = 0.9 + Math.random() * 0.2;
		const air = ctx.createGain();
		air.gain.setValueAtTime(0.0001, at);
		air.gain.exponentialRampToValueAtTime(0.9, at + 0.005);
		air.gain.exponentialRampToValueAtTime(0.25, at + 0.05);
		air.gain.exponentialRampToValueAtTime(0.0001, at + len);
		breath.connect(air);
		breath.start(at);
		breath.stop(at + len + 0.03);
		// voice and breath together, made a little gritty
		const mix = ctx.createGain();
		shaken.connect(mix);
		air.connect(mix);
		const rasp = grit(ctx, 1 + rough * 3);
		mix.connect(rasp);
		// the mouth: two resonances, opening fast, closing slower
		const mouth = ctx.createGain();
		for (const [f, q, g] of [[f1, 4, 1], [f2, 6, 0.55]]) {
			const bp = ctx.createBiquadFilter();
			bp.type = "bandpass";
			bp.Q.value = q;
			bp.frequency.setValueAtTime(f * 0.55, at);
			bp.frequency.exponentialRampToValueAtTime(f, at + len * 0.18);
			bp.frequency.exponentialRampToValueAtTime(f * 0.6, at + len);
			const lvl = ctx.createGain();
			lvl.gain.value = g * 2.2;
			rasp.connect(bp).connect(lvl).connect(mouth);
		}
		// and its body: the low end of the chest
		const chest = ctx.createBiquadFilter();
		chest.type = "lowpass";
		chest.frequency.value = p * 2.5;
		const body = ctx.createGain();
		body.gain.value = 0.35;
		rasp.connect(chest).connect(body).connect(mouth);
		mouth.connect(env).connect(out);
	}

	// Zyper's barks: three ways of being happy. Each a list of [when, pitch,
	// length]; the length of the whole
	const BARKS = {
		// a medium dog, glad: "arf, arf, ARF!"
		happy: { gain: 0.4, f1: 750, f2: 1700, rough: 0.6, out: [[0, 380, 0.17], [0.24, 420, 0.16], [0.55, 400, 0.24]] },
		// a small dog, excited: quick and high
		yip: { gain: 0.36, f1: 1100, f2: 2500, rough: 0.35, out: [[0, 640, 0.1], [0.14, 690, 0.1], [0.28, 720, 0.1], [0.5, 680, 0.14]] },
		// a big dog: two deep, throaty woofs
		woof: { gain: 0.75, f1: 520, f2: 1150, rough: 1, out: [[0, 210, 0.28], [0.42, 190, 0.32]] },
	};
	// What he says, by his mood: the same dog and the same voice every time, said the way he feels. Each mood has a few ways of saying it, each a
	// list of arfs: [when, pitch (1 is his own), length, how far it jumps up, how far it falls, how loud]. `rough`: how throaty; `gain`: how loud
	const HE = { p: 400, gain: 0.4, f1: 750, f2: 1700, rough: 0.6 }, MOODS = {
		// glad: "arf, arf, ARF!"
		happy: { say: [
			[[0, 0.95, 0.17, 1.3, 0.62], [0.24, 1.05, 0.16, 1.3, 0.62], [0.55, 1, 0.24, 1.3, 0.62]],
			[[0, 0.92, 0.16, 1.25, 0.66], [0.24, 1.08, 0.16, 1.3, 0.7], [0.55, 1.1, 0.28, 1.22, 0.98]],
			[[0, 1.05, 0.17, 1.35, 0.62], [0.24, 1.07, 0.16, 1.28, 0.6], [0.52, 0.9, 0.27, 1.2, 0.52]],
			[[0, 0.9, 0.15, 1.22, 0.68], [0.22, 1.2, 0.17, 1.42, 0.64], [0.55, 0.98, 0.24, 1.26, 0.6]],
			[[0, 1.03, 0.14, 1.4, 0.72], [0.2, 1.13, 0.13, 1.4, 0.72], [0.5, 1.02, 0.3, 1.48, 0.58]]] },
		// here he comes: two, the second one up
		hello: { say: [
			[[0, 0.95, 0.15, 1.3, 0.7], [0.24, 1.15, 0.22, 1.35, 0.85]],
			[[0, 1.1, 0.12, 1.3, 0.7], [0.18, 1.1, 0.22, 1.45, 0.7]],
			[[0, 1.05, 0.24, 1.4, 0.62]]] },
		// having the time of his life: quick and high
		excited: { gain: 0.42, say: [
			[[0, 1.15, 0.12, 1.35, 0.75], [0.16, 1.2, 0.12, 1.35, 0.75], [0.32, 1.28, 0.12, 1.4, 0.75], [0.54, 1.2, 0.2, 1.5, 0.65]],
			[[0, 1.2, 0.11, 1.4, 0.8], [0.15, 1.1, 0.11, 1.3, 0.8], [0.3, 1.3, 0.24, 1.55, 0.7]],
			[[0, 1.3, 0.1, 1.3, 0.8], [0.13, 1.25, 0.1, 1.3, 0.8], [0.34, 1.2, 0.11, 1.35, 0.8], [0.48, 1.35, 0.2, 1.5, 0.7]]] },
		// a job well done: unhurried, and a big one to end on
		proud: { gain: 0.44, say: [
			[[0, 0.88, 0.17, 1.25, 0.68], [0.3, 0.98, 0.34, 1.35, 0.6]],
			[[0, 0.85, 0.15, 1.2, 0.7], [0.2, 0.95, 0.15, 1.2, 0.7], [0.52, 1.02, 0.36, 1.3, 0.72]]] },
		// a pat: short and soft
		love: { gain: 0.24, rough: 0.3, say: [
			[[0, 1.05, 0.13, 1.2, 0.85], [0.24, 1.18, 0.16, 1.3, 0.8]],
			[[0, 1.2, 0.18, 1.35, 0.75]],
			[[0, 1, 0.12, 1.2, 0.9], [0.17, 1.1, 0.12, 1.2, 0.9], [0.4, 1.22, 0.17, 1.3, 0.8]]] },
		// what's that? something's there
		alert: { rough: 0.8, gain: 0.46, say: [
			[[0, 0.9, 0.16, 1.4, 0.6], [0.42, 0.95, 0.15, 1.4, 0.6], [0.62, 1, 0.18, 1.45, 0.6]],
			[[0, 1, 0.14, 1.45, 0.6], [0.18, 1, 0.14, 1.45, 0.6], [0.6, 0.94, 0.2, 1.45, 0.58]]] },
		// move it: he barks at a thing that won't
		bossy: { rough: 0.75, gain: 0.45, say: [
			[[0, 0.84, 0.18, 1.3, 0.55], [0.34, 0.84, 0.18, 1.3, 0.55], [0.68, 0.8, 0.24, 1.4, 0.5]],
			[[0, 0.8, 0.2, 1.35, 0.55], [0.36, 0.9, 0.24, 1.4, 0.5]]] },
		// a fight: low, rough, from the chest
		fierce: { rough: 1, gain: 0.55, f: 0.85, say: [
			[[0, 0.64, 0.24, 1.2, 0.6], [0.32, 0.68, 0.2, 1.3, 0.55], [0.58, 0.74, 0.3, 1.4, 0.5]],
			[[0, 0.6, 0.34, 1.12, 0.8], [0.4, 0.78, 0.26, 1.5, 0.5]]] },
		// he doesn't follow: one, going up at the end like a question
		puzzled: { gain: 0.32, rough: 0.35, say: [
			[[0, 0.95, 0.24, 1.05, 1.42]],
			[[0, 0.88, 0.12, 1.15, 0.85], [0.34, 0.98, 0.24, 1.05, 1.45]]] },
		// oh dear: low, soft, falling away
		sorry: { gain: 0.24, rough: 0.35, f: 0.9, say: [
			[[0, 0.8, 0.26, 1.05, 0.62]],
			[[0, 0.84, 0.17, 1.08, 0.7], [0.34, 0.72, 0.3, 1.04, 0.62]]] },
		// phew
		relieved: { gain: 0.32, rough: 0.4, say: [
			[[0, 1.02, 0.14, 1.25, 0.7], [0.26, 0.86, 0.34, 1.12, 0.55]],
			[[0, 0.96, 0.34, 1.2, 0.52]]] },
		// come back! longer ones, to carry
		call: { gain: 0.46, say: [
			[[0, 1.02, 0.3, 1.3, 0.85], [0.5, 1.1, 0.36, 1.35, 0.8]],
			[[0, 0.95, 0.18, 1.3, 0.75], [0.26, 1.12, 0.4, 1.35, 0.85]]] },
		// a pup who can't find anyone
		lost: { gain: 0.34, rough: 0.25, f: 1.15, say: [
			[[0, 1.42, 0.16, 1.2, 0.9], [0.3, 1.5, 0.22, 1.1, 1.2]],
			[[0, 1.5, 0.2, 1.15, 1.15]]] },
		// the size of a house
		giant: { gain: 0.8, rough: 1, f: 0.66, say: [
			[[0, 0.47, 0.42, 1.25, 0.6], [0.66, 0.44, 0.5, 1.25, 0.55]],
			[[0, 0.42, 0.44, 1.2, 0.62], [0.66, 0.5, 0.5, 1.35, 0.55]]] },
	};
	// How he'll say it: never the same way twice running, and never quite the same. What he's doing is in it too: `run`, out of breath, so shorter and
	// higher; `sit`, calmer. The list it gives has the times his mouth goes by
	const said = {};
	function say(mood = "happy", { size = 1, run = 0, sit = 0, place = "" } = {}) {
		const m = MOODS[mood] || MOODS.happy, n = m.say.length, off = (v) => 1 + (Math.random() * 2 - 1) * v;
		const k = said[mood] = said[mood] === undefined ? Math.floor(Math.random() * n) : n < 2 ? 0 : (said[mood] + 1 + Math.floor(Math.random() * (n - 1))) % n;
		const s = Math.sqrt(size), whole = off(0.03), pace = off(0.05) * (run ? 0.86 : sit ? 1.06 : 1);
		const out = m.say[k].map(([t, p, len, up, down, v = 1]) => ({ t: t * pace / s, p: HE.p * p * size * whole * off(0.02) * (run ? 1.07 : 1), len: len * off(0.06) * (run ? 0.84 : 1) / s, up: 1 + (up - 1) * off(0.15), down: down * off(0.04), v: v * off(0.08) * (sit ? 0.9 : 1) }));
		const last = out[out.length - 1], f = (m.f || 1) * s;
		return { mood, place, out, gain: m.gain || HE.gain, rough: Math.min(1, (m.rough || HE.rough) * (run ? 1.15 : 1)), f1: HE.f1 * f, f2: HE.f2 * f, end: last.t + last.len };
	}
	// how far open his mouth is `u` seconds in, 0 to 1
	const mouthAt = (said1, u) => { let m = 0; for (const a of said1.out) if (u >= a.t && u < a.t + a.len) m = Math.max(m, Math.sin((u - a.t) / a.len * Math.PI)); return m; };
	// Where he is: the way in to `out` for a voice in that place
	function where(ctx, out, place, at, end) {
		const vol = (v) => { const g = ctx.createGain(); g.gain.value = v; return g; }, pass = (type, f, q = 0.7) => { const b = ctx.createBiquadFilter(); b.type = type; b.frequency.value = f; b.Q.value = q; return b; };
		const echo = (from, l) => { for (const [t, v, f] of l) { const d = ctx.createDelay(1); d.delayTime.value = t; from.connect(d).connect(pass("lowpass", f)).connect(vol(v)).connect(out); } };
		const into = ctx.createGain();
		if (place === "water") {	// muffled, with bubbles coming up after each
			into.connect(pass("lowpass", 620, 2)).connect(vol(0.75)).connect(out);
			for (let i = 0; i < 9; i++) { const o = ctx.createOscillator(), g = ctx.createGain(), t = at + Math.random() * (end + 0.35), f = 260 + Math.random() * 420; o.frequency.setValueAtTime(f, t); o.frequency.exponentialRampToValueAtTime(f * 2.1, t + 0.07); g.gain.setValueAtTime(0.0001, t); g.gain.exponentialRampToValueAtTime(0.09, t + 0.012); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.08); o.connect(g).connect(out); o.start(t); o.stop(t + 0.1); }
		} else if (place === "helmet") {	// over a radio
			into.connect(pass("highpass", 520)).connect(pass("lowpass", 2300)).connect(grit(ctx, 3)).connect(vol(0.55)).connect(out);
			const o = ctx.createOscillator(), g = ctx.createGain(), t = at + end + 0.05; o.frequency.value = 1500; g.gain.setValueAtTime(0.0001, t); g.gain.exponentialRampToValueAtTime(0.05, t + 0.005); g.gain.setValueAtTime(0.05, t + 0.07); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.09); o.connect(g).connect(out); o.start(t); o.stop(t + 0.1);
		} else if (place === "cab") {	// behind glass, in a small box
			const box = pass("lowpass", 1700); into.connect(box).connect(vol(0.75)).connect(out); echo(box, [[0.017, 0.5, 1500], [0.031, 0.3, 1200]]);
		} else if (place === "hall") { into.connect(out); echo(into, [[0.09, 0.3, 2200], [0.19, 0.18, 1600], [0.31, 0.1, 1100]]);
		} else if (place === "far") { into.connect(pass("lowpass", 1300)).connect(vol(0.5)).connect(out); echo(into, [[0.15, 0.16, 1000], [0.29, 0.09, 800]]);
		} else into.connect(out);
		return into;
	}
	// One bark at `at`. `style`: a mood, "yip" or "woof", or what `say` gave (for a mouth that moves with it); its length
	function bark(ctx, out, at, style = "happy", size = 1) {
		const old = style === "yip" || style === "woof" ? BARKS[style] : null;
		const b = old ? { ...old, f1: old.f1 * Math.sqrt(size), f2: old.f2 * Math.sqrt(size), out: old.out.map(([t, p, len]) => ({ t: t / Math.sqrt(size), p: p * size, len: len / Math.sqrt(size), up: 1.3, down: 0.62, v: 1 })) } : typeof style === "string" ? say(style, { size }) : style;
		const last = b.out[b.out.length - 1], end = last.t + last.len, level = ctx.createGain();
		level.gain.value = b.gain;
		level.connect(where(ctx, out, b.place, at, end));
		for (const a of b.out) { const v = ctx.createGain(); v.gain.value = a.v; v.connect(level); arf(ctx, v, at + a.t, a.p, a.len, b.f1, b.f2, b.rough, a.up, a.down); }
		return end;
	}

	// One chiptune note: a square (or triangle) at `m` from `at` for `len`,
	// with a quick attack and a short tail, `vol` loud
	function note(ctx, out, at, m, len, type, vol, duty, slide = 0, wobble = 0) {
		const o = ctx.createOscillator();
		if (type === "pulse" && ctx.createPeriodicWave) {
			// a 25% pulse, the bright lead of an old console
			const n = 32, re = new Float32Array(n), im = new Float32Array(n);
			for (let k = 1; k < n; k++) im[k] = (2 / (k * Math.PI)) * Math.sin(k * Math.PI * duty);
			o.setPeriodicWave(ctx.createPeriodicWave(re, im));
		} else o.type = type === "pulse" ? "square" : type;
		o.frequency.setValueAtTime(hz(m), at);
		// a slide of `slide` semitones over the note's second half
		if (slide) {
			o.frequency.setValueAtTime(hz(m), at + len * 0.4);
			o.frequency.exponentialRampToValueAtTime(hz(m + slide), at + len);
		}
		// a sad wobble, six times a second, `wobble` semitones deep
		if (wobble) {
			const lfo = ctx.createOscillator(), d = ctx.createGain();
			lfo.frequency.value = 6;
			d.gain.value = hz(m) * (Math.pow(2, wobble / 12) - 1);
			lfo.connect(d).connect(o.frequency);
			lfo.start(at + len * 0.25);
			lfo.stop(at + len + 0.02);
		}
		const g = ctx.createGain();
		g.gain.setValueAtTime(0.0001, at);
		g.gain.exponentialRampToValueAtTime(vol, at + 0.008);
		g.gain.setValueAtTime(vol, at + Math.max(0.01, len - 0.04));
		g.gain.exponentialRampToValueAtTime(0.0001, at + len);
		o.connect(g).connect(out);
		o.start(at);
		o.stop(at + len + 0.02);
	}

	// A drum: a snap of noise
	function snare(ctx, out, at, vol) {
		const s = ctx.createBufferSource();
		s.buffer = noise(ctx);
		const f = ctx.createBiquadFilter();
		f.type = "highpass";
		f.frequency.value = 1200;
		const g = ctx.createGain();
		g.gain.setValueAtTime(vol, at);
		g.gain.exponentialRampToValueAtTime(0.0001, at + 0.12);
		s.connect(f).connect(g).connect(out);
		s.start(at);
		s.stop(at + 0.15);
	}

	// The tunes, written for ZyperOS: each a tempo (a beat's seconds) and
	// its voices as [beat, MIDI note, beats long]; drums as beats
	const TUNES = {
		// Up a C major arpeggio, a held high G, a turn, and home on a bright
		// C chord
		quest: {
			beat: 0.11,
			lead: [[0, 67, 1], [1, 72, 1], [2, 76, 1], [3, 79, 3], [6, 77, 1], [7, 79, 1], [8, 81, 2], [10, 79, 1], [11, 84, 6]],
			harm: [[0, 60, 1], [1, 64, 1], [2, 67, 1], [3, 71, 3], [6, 72, 1], [7, 74, 1], [8, 77, 2], [10, 76, 1], [11, 79, 6]],
			bass: [[0, 48, 3], [3, 43, 3], [6, 53, 2], [8, 50, 3], [11, 48, 6]],
			drums: [0, 3, 6, 8, 11],
		},
		// Two quick rising runs and a jump to a held F chord, a level-clear
		// shout
		level: {
			beat: 0.1,
			lead: [[0, 65, 0.5], [0.5, 69, 0.5], [1, 72, 0.5], [1.5, 77, 1.5], [3, 76, 0.5], [3.5, 77, 0.5], [4, 79, 0.5], [4.5, 81, 1.5], [6, 84, 1], [7, 81, 1], [8, 89, 6]],
			harm: [[0, 60, 0.5], [0.5, 65, 0.5], [1, 69, 0.5], [1.5, 72, 1.5], [3, 72, 0.5], [3.5, 74, 0.5], [4, 76, 0.5], [4.5, 77, 1.5], [6, 81, 1], [7, 77, 1], [8, 84, 6]],
			bass: [[0, 41, 1.5], [1.5, 41, 1.5], [3, 43, 1.5], [4.5, 45, 1.5], [6, 46, 2], [8, 41, 6]],
			drums: [0, 1.5, 3, 4.5, 6, 7, 8],
		},
	};
	// When it went wrong: down by halves of a minor scale, slowing, onto a
	// low note that wobbles and sags (the last two numbers of a note: its
	// slide in semitones, its wobble)
	TUNES.lose = {
		beat: 0.15,
		lead: [[0, 72, 1], [1, 70, 1], [2, 67, 1.2], [3.2, 63, 1.4], [4.6, 62, 4, -3, 0.35]],
		harm: [[0, 67, 1], [1, 65, 1], [2, 63, 1.2], [3.2, 60, 1.4], [4.6, 55, 4, -3, 0.35]],
		bass: [[0, 48, 2], [2, 44, 1.2], [3.2, 43, 1.4], [4.6, 36, 4, -2]],
		drums: [0, 4.6],
	};

	function fanfare(ctx, out, at, tune = "quest") {
		const t = TUNES[tune] || TUNES.quest;
		const b = t.beat;
		for (const [s, m, l, sl, wb] of t.lead) note(ctx, out, at + s * b, m, l * b, "pulse", 0.11, 0.25, sl, wb);
		for (const [s, m, l, sl, wb] of t.harm) note(ctx, out, at + s * b, m, l * b, "pulse", 0.06, 0.5, sl, wb);
		for (const [s, m, l, sl] of t.bass) note(ctx, out, at + s * b, m, l * b, "triangle", 0.22, 0, sl);
		for (const s of t.drums) snare(ctx, out, at + s * b, 0.12);
		return Math.max(...[...t.lead, ...t.bass].map(([s, , l]) => s + l)) * b;
	}

	// A sad dog's whine at `at`: a thin nasal voice rising a little and
	// sagging, wavering; `p` its pitch, `len` its length
	function whine(ctx, out, at, p, len) {
		const env = ctx.createGain();
		env.gain.setValueAtTime(0.0001, at);
		env.gain.exponentialRampToValueAtTime(0.8, at + len * 0.15);
		env.gain.setValueAtTime(0.8, at + len * 0.6);
		env.gain.exponentialRampToValueAtTime(0.0001, at + len);
		const o = ctx.createOscillator();
		o.type = "sawtooth";
		o.frequency.setValueAtTime(p, at);
		o.frequency.exponentialRampToValueAtTime(p * 1.12, at + len * 0.3);
		o.frequency.exponentialRampToValueAtTime(p * 0.72, at + len);
		const lfo = ctx.createOscillator(), d = ctx.createGain();
		lfo.frequency.value = 7;
		d.gain.value = p * 0.03;
		lfo.connect(d).connect(o.frequency);
		const nose = ctx.createBiquadFilter();
		nose.type = "bandpass";
		nose.frequency.value = p * 2.2;
		nose.Q.value = 5;
		const soft = ctx.createBiquadFilter();
		soft.type = "lowpass";
		soft.frequency.value = p * 4;
		o.connect(nose).connect(soft).connect(env).connect(out);
		const breath = ctx.createBufferSource();
		breath.buffer = noise(ctx);
		const air = ctx.createBiquadFilter();
		air.type = "bandpass";
		air.frequency.value = p * 3;
		air.Q.value = 2;
		const ag = ctx.createGain();
		ag.gain.value = 0.12;
		breath.connect(air).connect(ag).connect(env);
		for (const n of [o, lfo, breath]) { n.start(at); n.stop(at + len + 0.02); }
	}
	// Zyper sad: two whines, the second longer and lower; the length
	function whimper(ctx, out, at, size = 1) {
		const level = ctx.createGain();
		level.gain.value = 0.9;
		level.connect(out);
		const p = 620 * size;
		whine(ctx, level, at, p, 0.45);
		whine(ctx, level, at + 0.6, p * 0.9, 0.9);
		return 1.5;
	}

	// A low bell's "dong": a few out-of-tune partials, the high ones dying
	// first; the length
	function dong(ctx, out, at) {
		const f = hz(43);
		for (const [r, v, d] of [[0.5, 0.35, 3], [1, 0.5, 2.6], [1.19, 0.2, 2], [1.56, 0.18, 1.6], [2, 0.16, 1.3], [2.74, 0.1, 0.9], [3.76, 0.06, 0.6]]) {
			const o = ctx.createOscillator();
			o.frequency.value = f * r * 2;
			const g = ctx.createGain();
			g.gain.setValueAtTime(0.0001, at);
			g.gain.exponentialRampToValueAtTime(v * 0.5, at + 0.005);
			g.gain.exponentialRampToValueAtTime(0.0001, at + d);
			o.connect(g).connect(out);
			o.start(at);
			o.stop(at + d + 0.02);
		}
		return 3;
	}

	// When a write failed: the losing tune, then `after` ("whimper", "dong"
	// or "both"), from `at`: how long it all takes
	function sad(ctx, out, { after = "whimper", size = 1, at = ctx.currentTime + 0.05 } = {}) {
		const next = at + fanfare(ctx, out, at, "lose") + 0.15;
		// "both": the bell, and the whimper as it rings
		if (after === "both") return next - ctx.currentTime + Math.max(dong(ctx, out, next), 0.9 + whimper(ctx, out, next + 0.9, size));
		const len = after === "dong" ? dong(ctx, out, next) : whimper(ctx, out, next, size);
		return next - ctx.currentTime + len;
	}

	// The music's gain to silence over `secs`, from where it is
	function fade(ctx, gain, secs = 2) {
		const now = ctx.currentTime;
		gain.gain.cancelScheduledValues(now);
		gain.gain.setValueAtTime(Math.max(0.0001, gain.gain.value), now);
		gain.gain.exponentialRampToValueAtTime(0.0001, now + secs);
	}

	// The fanfare, a breath, then Zyper's barks, from now: how long it all takes
	function play(ctx, out, { bark: style = "happy", tune = "quest", size = 1, at = ctx.currentTime + 0.05 } = {}) {
		const barkAt = at + fanfare(ctx, out, at, tune) + 0.2;
		return barkAt - ctx.currentTime + bark(ctx, out, barkAt, style, size);
	}

	return { fade, bark, say, mouthAt, fanfare, play, whimper, dong, sad, BARKS: Object.keys(BARKS), TUNES: Object.keys(TUNES) };
})();
