// SPDX-License-Identifier: GPL-3.0-only
// A dedicated Worker and the same two public entry points used in the browser.
const { Worker, workerData, isMainThread } = require('node:worker_threads');
const { readFileSync } = require('node:fs');
const { createHash } = require('node:crypto');
const { resolve } = require('node:path');
const assert = require('node:assert/strict');

if (isMainThread) {
    const worker = new Worker(__filename, {workerData:process.argv.slice(2).map(f => resolve(f))});
    worker.once('exit', code => { process.exitCode = code; });
} else {
    check().catch(e => { console.error(e); process.exitCode = 1; });
}

async function check() {
    const [js, screen, probe] = workerData;
    const DSCore = require(js);
    let board;
    const packets = [];
    board = await DSCore({
        wasmBinary: readFileSync(js.replace(/\.js$/, '.wasm')),
        onRadio(p, n) { packets.push(board.HEAPU8.slice(p, p+n)); },
    });
    const rx = board._malloc(2064);
    function load(path) {
        const rom = readFileSync(path), p = board._malloc(rom.length);
        assert(p);
        board.HEAPU8.set(rom, p);
        board._cableid_sha256(p, rom.length, rx);
        const sum = createHash('sha256').update(rom).digest();
        assert.deepEqual(Buffer.from(board.HEAPU8.slice(rx, rx+32)), sum);
        assert.equal(board._ds_start(p, rom.length), 1);
    }
    assert.equal(board._ds_start(board._malloc(1), 1), 0);
    assert.equal(board._ds_slice(0, -1, -1, 0), -1);
    load(screen);
    assert(Math.abs(board._ds_fps() - 59.8261) < .001);
    assert(Math.abs(board._ds_rate() - 32728.5) < .01);
    const colors = [0xfb0000, 0x00fb00, 0x0000fb, 0xfb00fb];
    for (const touch of [false, true, false]) {
        for (let i=0; i<3; i++) assert.equal(board._ds_run(0, touch ? 255 : -1, touch ? 191 : -1, i===1), 1);
        const px = board._ds_picture() >>> 2;
        const got = [32,160,224,352].map(row => board.HEAPU32[px + row*256 + 40] & 0xffffff);
        assert.deepEqual(got, touch ? [colors[0], colors[1], 0x00fbfb, 0xfbfbfb] : colors);
    }
    board._ds_stop();
    load(probe);
    let radio = 0, samples = 0;
    assert.equal(board._ds_receive(rx, 15), 0);
    assert.equal(board._ds_receive(rx, 2065), 0);
    for (let i=0; i<24; i++) {
        const value = i < 12 ? 2 : 1;
        let slices = 0, done;
        do {
            done = board._ds_slice(value === 2 ? 1 : 256, -1, -1, 0);
            assert(done >= 0 && ++slices < 30);
            if (!done) assert.equal(board._ds_picture(), 0);
        } while (!done);
        assert(slices > 1 && board._ds_picture());
        assert(board._ds_audio() && board.HEAP16.length && board._ds_samples());
        samples += board._ds_samples();
        for (const pkt of packets.splice(0)) {
            assert(pkt.length >= 16 && pkt.length <= 2064);
            assert(pkt[0] === 68 && pkt[1] === 83 && pkt[2] === 3 && pkt[4] === 1);
            if (pkt[3] !== 0) continue;
            if (i === 10 || i === 22) assert.equal(pkt[52], value);
            pkt[4] = 0;
            board.HEAPU8.set(pkt, rx);
            assert.equal(board._ds_receive(rx, pkt.length), 1);
            radio++;
        }
    }
    assert(radio > 0 && samples > 12000 && samples < 14000);
    board._free(rx);
    board._ds_stop();
    console.log('DS Worker passed SHA-256, screens, pen, audio, controller and radio checks.');
}
