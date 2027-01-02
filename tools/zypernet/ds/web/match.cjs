// SPDX-License-Identifier: GPL-3.0-only
// A match of a native DS and the page's own worker with a network between
// them: node match.cjs DS.JS 'COMMAND...' [host=browser] [commands=1] [delay=0]
// [jitter=0] [peak=0] [fps=59.83,59.83] [stop=0,0] [every=60] [frames=600].
// Times are in milliseconds. The delay, its jitter and a peak each so many
// frames are each way, and the link keeps its order as the data channel and
// the WebSocket do. fps and stop are the native DS's and the page's: how fast
// each console runs, and how long it stands still each so many frames.
// The cartridge is ../match.s. Prints one line of JSON, and fails if one slot
// was missed: a network makes a game slow, and it loses no command. It fails
// too if the page does not say when the native DS stands still for two seconds.
const { spawn, execFileSync } = require('node:child_process');
const { readFileSync } = require('node:fs');
const { join, resolve } = require('node:path');
const { performance } = require('node:perf_hooks');
const { createHash } = require('node:crypto');
const vm = require('node:vm');

const [js, command, ...words] = process.argv.slice(2);
const set = { host: 'native', commands: 1, delay: 0, jitter: 0, peak: 0, fps: '59.83,59.83', stop: '0,0', every: 60, frames: 600 };
for (const word of words) {
    const [name, value] = word.split('=');
    if (!(name in set)) throw Error(word);
    set[name] = ['host', 'fps', 'stop'].includes(name) ? value : Number(value);
}
const [fpsNative, fpsPage] = set.fps.split(',').map(Number), [stopNative, stopPage] = set.stop.split(',').map(Number);
const page = resolve(__dirname, '../../../../res/web/play/ds-worker.js');
const rom = execFileSync('python3', ['-B', '-c',
    'import sys; sys.path.insert(0, sys.argv[1]); import rom; sys.stdout.buffer.write(rom.match(int(sys.argv[2])) + bytes(131072))',
    resolve(__dirname, '..'), String(set.commands)]);

/* One way of the network. A record waits for its time and for those before it. */
function way(take) {
    const line = [];
    let last = 0, peakAt = performance.now() + set.every * 16.715;
    const go = () => {
        while (line.length && performance.now() >= line[0].at - 0.3) take(line.shift().data);
        if (line.length) setTimeout(go, Math.max(0, Math.floor(line[0].at - performance.now()) - 1));
    };
    return data => {
        const now = performance.now();
        let at = now + set.delay + Math.random() * set.jitter;
        if (set.peak && now >= peakAt) {
            at += set.peak;
            peakAt = now + set.every * 16.715;
        }
        last = Math.max(last, at);
        if (!line.length && last - now < 0.5 && !set.delay) return take(data);
        line.push({ at: last, data });
        if (line.length === 1) go();
    };
}

async function main() {
    let over = false, said = '', frames = 0, began, ended;
    const holds = [];
    const host = set.host === 'browser';
    const native = spawn('/bin/sh', ['-c', `${command} - ${set.frames}${host ? ' --client' : ''}`], {
        stdio: ['pipe', 'pipe', 'pipe'], env: { ...process.env, ZN_DS_FPS: String(fpsNative), ZN_DS_STOP: `${stopNative} ${set.every}` },
    });
    native.stdin.on('error', () => {});
    native.stderr.on('data', d => { said += d; });
    const gone = new Promise(done => native.on('close', done));

    // The worker as the page starts it, with a channel in place of WebRTC's
    const channel = { bufferedAmount: 0, close() {}, send: null };
    const world = {
        performance, MessageChannel, Uint8Array, Uint32Array, DataView, TextEncoder, TextDecoder, setTimeout, clearTimeout, setInterval, console,
        location: { protocol: 'https:' },
        close() {},
        importScripts() { world.DSCore = require(resolve(js)); },
        postMessage(m) {
            if (m.state === 'held') return holds.push(m.on);
            if (!m.pixels) return tell(m);
            frames = m.frame;
            world.onmessage({ data: { recycle: m.pixels } });
            if (stopPage && frames % set.every === 0) for (const until = performance.now() + stopPage; performance.now() < until;);
        },
    };
    world.globalThis = world.self = world;
    vm.createContext(world);
    let tell;
    const state = name => new Promise(done => {
        tell = m => {
            if (m.state === name) done(m);
            else if (['error', 'slow', 'ended'].includes(m.state)) {
                native.kill();
                throw Error(JSON.stringify(m));
            }
        };
    });
    const core = require(resolve(js)), wasm = readFileSync(js.replace(/\.js$/, '.wasm'));
    world.importScripts = () => { world.DSCore = async options => Object.assign(await core({ ...options, wasmBinary: wasm }), { _ds_fps: () => fpsPage }); };
    const ready = state('ready');
    vm.runInContext(readFileSync(page, 'utf8') + '\nglobalThis.onmessage = onmessage; globalThis.probe = i => core._ds_probe(i);', world);
    world.onmessage = vm.runInContext('onmessage', world);
    await ready;

    const words_ = new TextEncoder(), text = t => { const b = words_.encode(t), all = new Uint8Array(1 + b.length); all[0] = 1; all.set(b, 1); return all; };
    const toPage = all => channel.onmessage({ data: new Uint8Array(all).buffer });
    const out = way(body => {
        if (over) return;
        const head = Buffer.alloc(2);
        head.writeUInt16BE(body.length);
        native.stdin.write(Buffer.concat([head, body]));
    });
    let heard;
    channel.send = all => {
        if (all[0] === 1) heard(new TextDecoder().decode(all.subarray(1)));
        else out(Buffer.from(all.subarray(1)));
    };
    const word = () => new Promise(done => { heard = done; });
    world.onmessage({ data: { join: 'key', channel } });
    channel.onopen();
    let answer = word();
    toPage(text(`GAME ${rom.length} ${createHash('sha256').update(rom).digest('hex')} Match`));
    await answer;
    answer = word();
    for (let at = 0; at < rom.length; at += 16384) toPage(Buffer.concat([Buffer.from([2]), rom.subarray(at, at + 16384)]));
    await answer;
    toPage(text('OK'));

    // The native one leaves first. What the page asks after its OFF is no slot.
    const counts = () => [1, 2, 3, 4].map(i => world.probe(i));
    let here;
    const inward = way(packet => {
        if (packet[3] === 5) here = counts();
        if (!over) toPage(Buffer.concat([Buffer.from([2]), packet]));
    });
    let buffer = Buffer.alloc(0);
    native.stdout.on('data', data => {
        buffer = Buffer.concat([buffer, data]);
        if (began === undefined) {
            if (buffer.length < 2) return;
            buffer = buffer.subarray(2);
            if (host) world.onmessage({ data: { pad: 1 << 8, x: -1 } });
            native.stdin.write('G');
            began = performance.now();
            toPage(text('GO'));
            if (host) world.onmessage({ data: { pad: 1 << 8, x: -1 } });
        }
        while (buffer.length >= 2 && buffer.length >= buffer.readUInt16BE(0) + 2) {
            const n = buffer.readUInt16BE(0);
            inward(Buffer.from(buffer.subarray(2, 2 + n)));
            buffer = buffer.subarray(2 + n);
        }
    });
    await gone;
    ended = performance.now();
    over = true;
    const there = /MATCH (\d+) (\d+) (\d+) (\d+) (\d+)/.exec(said);
    if (!there) throw Error(said);
    here ||= counts();
    const far = there.slice(1, 5).map(Number);
    const [p, c] = host ? [here, far] : [far, here];
    console.log(JSON.stringify({ ...set, fpsNative: +(set.frames * 1e6 / there[5]).toFixed(1), fpsPage: +(frames * 1000 / (ended - began)).toFixed(1),
        answered: p[0], missed: p[1], noData: p[2], replyGaps: p[3], heard: c[0], acks: c[1], commandGaps: c[3], holds: holds.length / 2 }));
    const long = stopNative >= 2000 ? Math.ceil(set.frames / set.every) - 1 : 0;
    process.exit((!long || holds.length === long * 2 && holds.every((on, i) => on === !(i % 2))) && p[0] && c[0] && !p[1] && !p[2] && !p[3] && !c[3] ? 0 : 1);
}

main().catch(error => { console.error(error); process.exit(1); });
