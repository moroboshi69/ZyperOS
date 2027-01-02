// SPDX-License-Identifier: GPL-3.0-only
// Linux native ARM64 over one private pipe to the Wasm guest in Node.
// The synthetic cartridge sends one CMD per frame and one reply per CMD.
const { spawn } = require('node:child_process');
const { readFileSync } = require('node:fs');
const { performance } = require('node:perf_hooks');
const { resolve } = require('node:path');
const assert = require('node:assert/strict');

const [js, fixture, command, ...args] = process.argv.slice(2);
const DSCore = require(resolve(js));

function milliseconds(name, fallback) {
    const n = Number(process.env[name] ?? fallback);
    assert(Number.isFinite(n) && n >= 0 && n <= 128, name);
    return n;
}
const delay = milliseconds('ZN_DS_DELAY_MS', 0);
const stall = milliseconds('ZN_DS_STALL_MS', 0);
const catchUp = milliseconds('ZN_DS_CATCHUP_MS', 128);

async function main() {
    const pending = [], service = [];
    let native, board, closed = false, frames = 0, replies = 0, acks = 0;
    let frameAt, slices = 0, ended = false, sent, held = false;

    function onRadio(ptr, n) {
        assert(n >= 16 && n <= 2064);
        const data = Buffer.alloc(n + 2);
        data.writeUInt16BE(n);
        data.set(board.HEAPU8.subarray(ptr, ptr+n), 2);
        sent = true;
        if (data[5] === 2) {
            replies++;
            if (pending.length) service.push(performance.now() - pending.shift());
        }
        const send = () => { if (!closed) native.stdin.write(data); };
        if (delay) setTimeout(send, delay);
        else send();
    }

    board = await DSCore({onRadio, wasmBinary: readFileSync(js.replace(/\.js$/, '.wasm'))});
    const rom = readFileSync(fixture), p = board._malloc(rom.length), rx = board._malloc(2064);
    assert(p && rx);
    board.HEAPU8.set(rom, p);
    assert.equal(board._ds_start(p, rom.length), 1);
    const period = 1000 / board._ds_fps();

    function receive(packet) {
        if (closed) return;
        board.HEAPU8.set(packet, rx);
        if (!board._ds_receive(rx, packet.length)) return;
        if (packet[3] === 1) pending.push(performance.now());
        if (packet[3] === 3) acks++;
        if (packet[3] === 5) ended = true;
        if (held && !board._ds_holds()) {
            held = false;
            setImmediate(step);
        }
    }

    function step() {
        if (closed || ended) return;
        const left = frameAt + slices - performance.now();
        if (left >= 1 && !board._ds_owes()) return setTimeout(step, left);
        sent = false;
        let result;
        do {
            result = board._ds_slice(1, -1, -1, 0);
            assert(result >= 0);
            if (result === 2 && board._ds_holds()) {
                held = true;
                return;
            }
            if (result < 2) slices++;
        } while (result === 2 || (!result && !sent && slices % 2));
        if (result) {
            frames++;
            slices = 0;
            frameAt += period;
            const now = performance.now();
            if (now - frameAt > catchUp) frameAt = now;
            // Opt-in test load. Block this Node task for a fixed, bounded
            // interval at four known frames. No such work runs in the core.
            if (stall && frames % 24 === 0 && frames < 120) {
                const until = now + stall;
                while (performance.now() < until) {}
            }
        }
        setImmediate(step);
    }

    let buffer = Buffer.alloc(0), logs = '';
    native = spawn(command, args, {stdio:['pipe', 'pipe', 'pipe']});
    const expired = setTimeout(() => native.kill(), 30000);
    native.stderr.on('data', d => { logs += d; });
    native.stdin.on('error', e => { if (e.code !== 'EPIPE') throw e; });
    native.stdout.on('data', data => {
        buffer = Buffer.concat([buffer, data]);
        if (frameAt === undefined && buffer.length >= 2) {
            assert.equal(buffer.subarray(0, 2).toString(), 'GO');
            buffer = buffer.subarray(2);
            native.stdin.write('G');
            frameAt = performance.now();
            setImmediate(step);
        }
        while (buffer.length >= 2) {
            const n = buffer.readUInt16BE(0);
            assert(n >= 16 && n <= 2064);
            if (buffer.length < n + 2) break;
            const packet = buffer.subarray(2, 2+n);
            buffer = buffer.subarray(2+n);
            if (delay) setTimeout(receive, delay, packet);
            else receive(packet);
        }
    });
    const rc = await new Promise((resolve, reject) => {
        native.on('error', reject);
        native.on('close', resolve);
    });
    closed = true;
    clearTimeout(expired);
    const counts = /RADIO counted=(\d+) missed=(\d+) elapsed_us=(\d+)/.exec(logs);
    if (!counts || rc !== 0) throw Error(logs || 'Native DS did not finish');
    const [, success, misses, elapsedUs] = counts.map(Number);
    const commands = board._ds_probe(1), clientAcks = board._ds_probe(2);
    board._ds_stop();
    board._free(rx);
    service.sort((a, b) => a-b);
    const ms = f => Number(service[Math.floor(service.length*f)]?.toFixed(3));
    console.log(JSON.stringify({delay, stall, catchUp, frames, elapsedUs, success, misses,
        commands, replies, clientAcks, serviceMedianMs:ms(.5), serviceP95Ms:ms(.95)}));
    assert(success && commands && clientAcks && replies && acks && service.length);
}

main().catch(error => { console.error(error); process.exitCode = 1; });
