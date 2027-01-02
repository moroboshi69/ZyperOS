// SPDX-License-Identifier: GPL-3.0-only
// DSperate in a single worker. No local filesystem, network, saved games,
// Slot-2, physical microphone or external firmware. Seat 1 is the phone.
#include <emscripten.h>
#include "core/host_cores.h"
#include "core/input/input_log.h"
#include "core/nds.h"
#include "core/cart/rom_source.h"
#include <cstdlib>
#include <cstring>
#include <memory>

EM_JS(void, browser_send, (const unsigned char* p, int n), {
    if (Module['onRadio']) Module['onRadio'](p, n);
});

#include "../radio.h"

namespace {
using namespace ds;
std::unique_ptr<NDS> board;
std::unique_ptr<net::ZyperRadio> radio;
std::unique_ptr<u8, decltype(&std::free)> cart_bytes(nullptr, std::free);
constexpr unsigned W = 256, H = 192;
u32 joined[2 * W * H];
s16 sound[4096 * 2];
unsigned samples;
bool midframe, completed;
constexpr u64 slice_cycles = ARM9_CLOCK_HZ / 1000;
u64 remaining;
u32 noise;

void apply_pad(unsigned pad, int x, int y, bool blow) {
    // The DS A, B, Select, Start, Right, Left, Up, Down, R, L, X, Y buttons.
    static constexpr unsigned id[] = {8, 0, 2, 3, 7, 6, 4, 5, 11, 10, 9, 1};
    input::Frame f{};
    for (unsigned i = 0; i < 12; ++i)
        if (pad & (1u << id[i])) f.buttons |= 1u << i;
    if (x >= 0 && x < int(W) && y >= 0 && y < int(H)) {
        f.x = x;
        f.y = y;
        f.down = true;
    }
    if (blow) {
        s16 mic[800];
        for (s16& v : mic) {
            noise ^= noise << 13;
            noise ^= noise >> 17;
            noise ^= noise << 5;
            v = s16((int(noise & 65535u) - 32768) * 4 / 5);
        }
        input::apply(*board, f, mic, 800);
    } else {
        input::apply(*board, f);
    }
}
} // namespace

extern "C" {
void ds_stop() {
    if (board) board->io.wifi.set_transport(nullptr);
    board.reset();
    radio.reset();
    cart_bytes.reset();
    samples = 0;
    completed = midframe = false;
    remaining = slice_cycles;
}

// Accept a _malloc allocation. Take ownership even when the game fails
// to load. The cart reads the original span with private page overlays.
int ds_start(uint8_t* rom, unsigned length) {
    ds_stop();
    cart_bytes.reset(rom);
    if (!rom || length < 4096 || length > (512u << 20)) return 0;
    ds::set_host_cores(1);
    ds::set_thread_layout(false);
    noise = 1;
    radio = std::make_unique<ds::net::ZyperRadio>();
    radio->state = [] {
        const auto& w = board->io.wifi;
        return ds::net::ZyperRadio::Console{w.clock(), w.is_client(), w.listens()};
    };
    radio->pause = [] { board->sched.stop_for_radio(); };
    board = std::make_unique<ds::NDS>();
    ds::bios::UserSettings user{};
    user.nickname = "Player 2";
    if (!board->load_bios("", "", "", user)) { ds_stop(); return 0; }
    board->set_wifi_mac_suffix(0x5a4e01u);
    board->io.wifi.set_transport(radio.get());
    board->reset();
    if (!board->load_rom_source(ds::cart::RomSource::from_browser(rom, length))) {
        ds_stop();
        return 0;
    }
    board->setup_direct_boot();
    board->io.start_rtc_clock();
    return 1;
}

// This DS stands still for the other one, and the other one for this.
int ds_holds() { return radio && radio->holds(); }
int ds_owes() { return radio && radio->owes(); }

int ds_receive(const uint8_t* p, unsigned n) {
    return radio && p && radio->accept(p, n);
}

// Return to JavaScript at most one emulated millisecond later, so the worker
// can handle the link's messages. 1: a frame is complete. 2: the DS stands
// still, and the same slice goes on with the next call, once ds_holds() is 0.
int ds_slice(unsigned pad, int x, int y, int blow) {
    if (!board) return -1;
    if (!midframe) {
        radio->frame();
        apply_pad(pad, x, y, blow);
        midframe = true;
    }
    if (remaining) {
        const auto before = board->sched.now();
        completed = board->run_frame_slice(remaining);
        radio->settle();
        if (board->sched.yield_for_radio) {
            // Keep the same input sample and finish this exact slice on
            // the next call. A CMD may coincide with a frame boundary.
            board->sched.yield_for_radio = false;
            const auto spent = board->sched.now() - before;
            remaining = !completed && spent < remaining ? remaining - spent : 0;
            return 2;
        }
    }
    remaining = slice_cycles;
    if (!completed) return 0;
    midframe = false;
    samples = board->spu.take(sound, 4096);
    return 1;
}

int ds_run(unsigned pad, int x, int y, int blow) {
    int complete;
    do complete = ds_slice(pad, x, y, blow); while (complete == 0 || complete == 2);
    return complete == 1;
}

const uint32_t* ds_picture() {
    if (!board || midframe) return nullptr;
    const auto* a = board->gpu.framebuffer(0);
    const auto* b = board->gpu.framebuffer(1);
    if (b == a + W * H) return a;
    std::memcpy(joined, a, W * H * sizeof(*a));
    std::memcpy(joined + W * H, b, W * H * sizeof(*b));
    return joined;
}
const int16_t* ds_audio() { return sound; }
unsigned ds_samples() { return samples; }
double ds_rate() { return board ? board->spu.output_rate_hz() : 0; }
double ds_fps() { return double(ds::ARM9_CLOCK_HZ) / ds::CYCLES_PER_FRAME; }

#ifdef ZN_DS_TEST
// Test executable only. The original radio cartridge's ARM7 writes
// peer button, packet count and local button to the first three words, and
// match.s what it counts to the four after the first.
unsigned ds_probe(unsigned index) {
    if (!board || index > 4) return 0;
    uint32_t word;
    std::memcpy(&word, board->bus.main_ram.get() + 0x100000 + index * 4, sizeof word);
    return word;
}
#endif
}

// This build has only DS firmware. No DSi font table is built in.
namespace ds::io {
bool is_builtin_font_signature(const u8*) { return false; }
}
