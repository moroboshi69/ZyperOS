// SPDX-License-Identifier: GPL-3.0-or-later
// The DS sees only a local radio. The broker owns pairing and the link.
// Native and browser consoles use the same queue, identity checks and
// emulated timestamps. Only the local I/O and the way we wait differ.
//
// Two consoles keep one time, as in melonDS and in DSperate's own LAN
// transport. The one that sent a command stands still until its answer is in.
// The other one stands still where the time that it knows of the first one
// ends. A network or a console that is slow makes the game slow. It never
// makes an answer late for the DS: a client whose clock runs on alone gets
// each command after its game stopped to listen for it, and the game gives up.
// A hold ends with the record, with the other radio's OFF, or with the link.
// Who decides that a link is gone is the broker (ds.c), not this radio.
#pragma once

#include "core/io/wifi_transport.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#ifndef __EMSCRIPTEN__
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace ds::net {
class ZyperRadio final : public io::MpTransport {
  // One record is a 16-byte network-order header, then the DS's 12-byte
  // little-endian transmit header and its wireless frame. No body for ON,
  // OFF and TIME, or for a reply with no data. Byte 6 binds a CMD, its reply
  // and its ACK.
  enum : u8 { Regular, Cmd, Reply, Ack, On, Off, Time };
  static constexpr u8 Version = 3, Room = 255;
  using Clock = std::chrono::steady_clock;
  struct Frame {
    u8 data[2048];
    u64 stamp;
    unsigned len;
    u8 from, kind, aid, command;
    Clock::time_point received;
  };
  struct Queue {
    std::array<Frame, 32> items;
    unsigned head = 0, size = 0;
    void clear() { head = size = 0; }
    void pop() { head = (head + 1) % items.size(); --size; }
    Frame* front() { return size ? &items[head] : nullptr; }
    bool full() const { return size == items.size(); }
    Frame& push() { return items[(head + size++) % items.size()]; }
  } frames_, replies_;

  // Sequence belongs to this adapter, even across radio power cycles.
  // The two active IDs are independent: either console can issue a CMD.
  u8 sequence_ = 0, sent_cmd_ = 0, received_cmd_ = 0;
#ifdef __EMSCRIPTEN__
  u8 player_ = 1;
#else
  int fd_ = -1;
  u8 player_ = 0;
#endif
  bool failed_ = false;
  u8 commander_ = Room;
  u16 peers_ = 0;
  bool powered_ = false;

  bool asked_ = false;             // a CMD of ours has no answer yet
  bool held_ = false;              // a client, at the end of the time it knows
  u64 held_at_ = 0, known_ = 0;    // where it stands, and the other one's clock
  u8 due_ = 0;                     // a CMD that our DS took and did not answer
  u64 due_until_ = 0;

  // For the line at the end of a match
  static constexpr unsigned Step = 250, Steps = 400;   // 0.25 ms, to 100 ms
  struct Match {
    unsigned frames = 0, commands = 0, burst = 0, most = 0, asks = 0, empty = 0, answers = 0;
    std::array<unsigned, Steps + 1> times{};
    u64 longest = 0, held = 0, longest_hold = 0;
  } match_;
  Clock::time_point asked_at_{}, held_since_{};

  static u64 since(Clock::time_point t) {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t).count());
  }
  // Only a CMD with a client in its mask asks for an answer.
  static bool asks(const u8* data, unsigned len) { return len >= 40 && ((data[38] & 0xfe) || data[39]); }

  void hold(bool& why) {
    if (!asked_ && !held_) held_since_ = Clock::now();
    why = true;
    if (pause) pause();
  }
  void release(bool& why) {
    if (!why) return;
    why = false;
    if (asked_ || held_) return;
    const u64 t = since(held_since_);
    match_.held += t;
    match_.longest_hold = std::max(match_.longest_hold, t);
  }

  int send(u8 kind, const u8* data, int len, u64 stamp, u16 aid, u8 to, u8 command) {
#ifndef __EMSCRIPTEN__
    if (fd_ < 0 || failed_) return 0;
#endif
    if (len < 0 || len > 2048 || (len && !data)) return 0;
    u8 header[16] = {'D', 'S', Version, kind, player_, to, command, static_cast<u8>(aid)};
    for (int i = 15; i >= 8; --i) { header[i] = static_cast<u8>(stamp); stamp >>= 8; }
#ifdef __EMSCRIPTEN__
    u8 packet[2064];
    std::memcpy(packet, header, sizeof header);
    if (len) std::memcpy(packet + sizeof header, data, len);
    browser_send(packet, len + sizeof header);
    return len;
#else
    iovec iov[] = {{header, sizeof header}, {const_cast<u8*>(data), static_cast<size_t>(len)}};
    msghdr msg{};
    msg.msg_iov = iov;
    msg.msg_iovlen = len ? 2 : 1;
    const auto n = ::sendmsg(fd_, &msg, MSG_DONTWAIT | MSG_NOSIGNAL);
    if (n == 16 + len) return len;
    // A full socket loses a frame as the air does. But the other console
    // stands still for an answer, and for a radio that is off.
    if (kind == Reply || kind == On || kind == Off || n >= 0 ||
        (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) failed_ = true;
    return 0;
#endif
  }

  // Each CMD that asks gets exactly one answer. This one says that the DS did
  // not hear it, which is a missed slot for the game as on the air.
  void unheard(u8 to, u8 command, u64 stamp) { send(Reply, nullptr, 0, stamp, 0, to, command); }
  void drop() {
    const Frame& f = *frames_.front();
    if (f.kind == Cmd && asks(f.data, f.len)) unheard(f.from, f.command, f.stamp);
    frames_.pop();
  }
  // The next frame for the DS. Before it has a host its clock says nothing of
  // the other one's, and what it did not fetch in 128 ms is over.
  Frame* next() {
    while (Frame* f = frames_.front()) {
      if (f->kind != Regular || state().client || Clock::now() - f->received <= std::chrono::milliseconds(128)) return f;
      frames_.pop();
    }
    return nullptr;
  }

  int host(u8* data, u64* stamp, bool block) {
    if (failed_ || !peers_) return -1;
    settle();
    // A DS that looks for the next frame is done with the last one. It lost
    // this CMD on its way in, as with a full receive buffer.
    if (due_) {
      unheard(commander_, due_, state().clock);
      due_ = 0;
    }
    Frame* f = next();
    if (!f) {
      const u64 now = state().clock;
      if (block && now >= known_) {
        held_at_ = now;
        hold(held_);
      }
      return 0;
    }
    if (!block && f->kind == Regular) return 0;
    if (f->kind == Cmd) {
      commander_ = f->from;
      received_cmd_ = f->command;
      if (asks(f->data, f->len)) {
        // Its slots end here at the latest: the frame, then one for each client
        const unsigned each = (f->data[36] | unsigned(f->data[37]) << 8) + 10;
        unsigned clients = 0;
        for (unsigned m = (f->data[38] | unsigned(f->data[39]) << 8) & 0xfffe; m; m &= m - 1) ++clients;
        due_ = f->command;
        due_until_ = std::max(f->stamp, state().clock) + f->len * 8 + 112 + each * clients;
      }
    }
    if (stamp) *stamp = f->stamp;
    std::memcpy(data, f->data, f->len);
    const int len = static_cast<int>(f->len);
    frames_.pop();
    return len;
  }

public:
  // The DS behind this radio: its clock, if it has a host, and if its receiver
  // is on. And how it stops in the middle of a slice.
  struct Console { u64 clock; bool client, listens; };
  Console (*state)() = [] { return Console{0, false, true}; };
  void (*pause)() = nullptr;

  bool accept(const u8* b, unsigned n) {
    if (n < 16 || n > 2064 || b[0] != 'D' || b[1] != 'S' || b[2] != Version) return false;
    const u8 kind = b[3], from = b[4], command = b[6], aid = b[7];
    if (from >= 2 || from == player_ || kind > Time || b[5] != (kind == Reply ? player_ : Room)) return false;
    if ((kind == Cmd || kind == Reply || kind == Ack) != (command != 0)) return false;
    // Discard a reply to another command before it can consume a slot
    // in the receive queue or count as a blank response.
    if (kind == Reply && command != sent_cmd_) return false;
    n -= 16;
    if (kind != Reply && aid) return false;
    if (kind == On || kind == Off) {
      if (n) return false;
      if (kind == On) peers_ |= 1u << from;
      else peers_ &= ~(1u << from);
      release(asked_);
      release(held_);
      known_ = 0;
      return true;
    }
    if (!powered_) return false;
    if (kind == Reply && (n > 1024 || (n ? !aid || aid > 15 : aid != 0))) return false;
    const u8* p = b + 16;
    if (kind == Time ? n != 0 : !n && kind != Reply) return false;
    if (n) {
      if (n < 36 || (p[10] | unsigned(p[11]) << 8) != n - 12 || p[9] == 0 || p[9] > 14) return false;
      if ((kind == Cmd || kind == Ack) && n < 40) return false;
      // DSperate does not implement WEP. Keep that path off the wire.
      if (p[13] & 0x40) return false;
    }
    u64 stamp = 0;
    for (int i = 8; i < 16; ++i) stamp = (stamp << 8) | b[i];
    peers_ |= 1u << from;
    if (kind == Reply) {
      if (!asked_) return false;       // one answer each
      const u64 t = since(asked_at_);
      ++match_.times[std::min<u64>(t / Step, Steps)];
      ++match_.answers;
      match_.longest = std::max(match_.longest, t);
      if (!n) ++match_.empty;
      release(asked_);
    } else {
      known_ = stamp;
      if (kind == Time) {
        if (held_ && known_ > held_at_) release(held_);
        return true;
      }
      release(held_);
      // A radio in the middle of its own CMD hears nothing.
      if (kind == Cmd && asked_) {
        if (asks(p, n)) unheard(from, command, stamp);
        return true;
      }
    }
    Queue& q = kind == Reply ? replies_ : frames_;
    if (q.full()) {
      if (kind == Reply) q.pop();
      else drop();
    }
    Frame& f = q.push();
    f.received = Clock::now();
    f.from = from;
    f.kind = kind;
    f.command = command;
    f.aid = aid;
    f.len = n;
    f.stamp = stamp;
    if (n) std::memcpy(f.data, p, n);
    return true;
  }

  // This console stands still for the other one.
  bool holds() const { return !failed_ && (asked_ || held_); }
  // For how long already, in microseconds.
  u64 held() const { return holds() ? since(held_since_) + 1 : 0; }
  // The other one stands still for this one: no reason to keep a pace.
  bool owes() {
    settle();
    for (unsigned i = 0; i < frames_.size; ++i) {
      const Frame& f = frames_.items[(frames_.head + i) % frames_.items.size()];
      if (f.kind == Cmd && asks(f.data, f.len)) return true;
    }
    return due_ != 0;
  }

  // Answer for the DS where it will not: it took a CMD and its slot is over,
  // its receiver is off where the CMD was due, or it has no host at all.
  // After each slice, and wherever the DS looks for the next frame.
  void settle() {
    const Console c = state();
    if (due_ && c.clock >= due_until_) {
      unheard(commander_, due_, c.clock);
      due_ = 0;
    }
    while (Frame* f = frames_.front()) {
      if (f->kind != Cmd || (c.client && (c.listens || c.clock < f->stamp))) break;
      drop();
    }
  }

#ifndef __EMSCRIPTEN__
  bool attach(int fd, unsigned player) {
    sockaddr_storage addr{};
    socklen_t n = sizeof addr;
    int type;
    socklen_t t = sizeof type;
    if (fd_ >= 0 || player >= 16 || fd < 0 ||
        getpeername(fd, reinterpret_cast<sockaddr*>(&addr), &n) || addr.ss_family != AF_UNIX ||
        getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &t) || type != SOCK_SEQPACKET ||
        fcntl(fd, F_SETFD, FD_CLOEXEC)) return false;
    fd_ = fd;
    player_ = static_cast<u8>(player);
    failed_ = false;
    match_ = {};
    return true;
  }
  unsigned player() const { return player_; }
  bool alive() const {
    if (failed_ || fd_ < 0) return false;
    pollfd p{fd_, 0, 0};
    const int rc = poll(&p, 1, 0);
    return rc == 0 || (rc < 0 && errno == EINTR);
  }
  void close() {
    if (powered_) end();
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    peers_ = 0;
  }
  void pump() {
    u8 buf[2064];
    for (unsigned i = 0; i < 32 && !failed_ && fd_ >= 0; ++i) {
      const ssize_t n = ::recv(fd_, buf, sizeof buf, MSG_DONTWAIT | MSG_TRUNC);
      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
      if (n <= 0) { failed_ = true; break; }
      accept(buf, static_cast<unsigned>(n));
    }
  }
  // Read the radio, and sleep until no hold is left. False at `until`: the
  // caller shows the same picture again, hears the player's keys and comes back.
  bool wait(Clock::time_point until) { return sleep(until, [this] { return !holds(); }); }
  // Between two frames. True as soon as the other one stands still for this one.
  bool rest(Clock::time_point until) { return sleep(until, [this] { return failed_ || owes(); }); }
private:
  template <class Over> bool sleep(Clock::time_point until, Over over) {
    for (;;) {
      pump();
      if (over()) return true;
      const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(until - Clock::now()).count();
      if (left <= 0) return false;
      const timespec timeout{static_cast<time_t>(left / 1000000000), static_cast<long>(left % 1000000000)};
      pollfd p{fd_, POLLIN, 0};
      if (ppoll(&p, 1, &timeout, nullptr) < 0 && errno != EINTR) failed_ = true;
    }
  }
public:
#endif
  void begin() override {
    commander_ = Room;
    sent_cmd_ = received_cmd_ = 0;
    powered_ = true;
    send(On, nullptr, 0, 0, 0, Room, 0);
  }
  void end() override {
    if (powered_) send(Off, nullptr, 0, 0, 0, Room, 0);
    powered_ = false;
    sent_cmd_ = received_cmd_ = due_ = 0;
    release(asked_);
    release(held_);
    frames_.clear();
    replies_.clear();
    commander_ = Room;
  }
  // Before each video frame of the DS. A console with no host says its time,
  // so that a client never stands still for longer than its host does.
  void frame() {
#ifndef __EMSCRIPTEN__
    pump();
#endif
    const Console c = state();
    if (powered_ && peers_ && !c.client) send(Time, nullptr, 0, c.clock, 0, Room, 0);
    if (match_.burst) ++match_.frames;
    match_.most = std::max(match_.most, match_.burst);
    match_.burst = 0;
  }
  bool powered() const { return powered_; }

  int send_packet(const u8* data, int len, u64 stamp) override {
    return len > 0 ? send(Regular, data, len, stamp, 0, Room, 0) : 0;
  }
  int send_cmd(const u8* data, int len, u64 stamp) override {
#ifndef __EMSCRIPTEN__
    pump();
#endif
    replies_.clear();
    if (len <= 0) return 0;
    sequence_ = sequence_ == 255 ? 1 : sequence_ + 1;
    sent_cmd_ = sequence_;
    const int n = send(Cmd, data, len, stamp, 0, Room, sent_cmd_);
    if (n <= 0) { sent_cmd_ = 0; return 0; }
    ++match_.commands;
    ++match_.burst;
    if (peers_ && asks(data, static_cast<unsigned>(len))) {
      ++match_.asks;
      asked_at_ = Clock::now();
      hold(asked_);
    }
    return n;
  }
  int send_ack(const u8* data, int len, u64 stamp) override {
    if (!sent_cmd_ || len <= 0) return 0;
    const int n = send(Ack, data, len, stamp, 0, Room, sent_cmd_);
    sent_cmd_ = 0;
    return n;
  }
  int send_reply(const u8* data, int len, u64 stamp, u16 aid) override {
    if (!due_ || len > 1024 || (len ? !aid || aid > 15 : aid != 0)) return 0;
    due_ = 0;
    return send(Reply, data, len, stamp, aid, commander_, received_cmd_);
  }
  int recv_packet(u8* data, u64* stamp) override {
    settle();
    while (Frame* f = next()) {
      if (f->kind != Regular) { drop(); continue; }
      const int len = static_cast<int>(f->len);
      if (stamp) *stamp = f->stamp;
      std::memcpy(data, f->data, f->len);
      frames_.pop();
      return len;
    }
    return 0;
  }
  int peek_host_packet(u8* data, u64* stamp) override { return host(data, stamp, false); }
  int recv_host_packet(u8* data, u64* stamp) override { return host(data, stamp, true); }
  // The DS gets here only when the hold of this CMD is over.
  u16 recv_replies(u8* out, u64, u16 mask) override {
#ifndef __EMSCRIPTEN__
    pump();
#endif
    u16 received = 0;
    while (Frame* f = replies_.front()) {
      if (f->len && (mask & (1u << f->aid))) {
        std::memcpy(out + (f->aid - 1) * 1024, f->data, f->len);
        received |= 1u << f->aid;
      }
      replies_.pop();
    }
    return received;
  }

  // One line for the log of a handheld, with no name in it. Empty: no match.
  std::string report() const {
    const Match& m = match_;
    if (!m.asks && !m.held) return {};
    const auto within = [&](unsigned percent) {
      unsigned n = 0, i = 0;
      while (i < Steps && (n += m.times[i]) * 100ull < u64(m.answers) * percent) ++i;
      return std::min<double>((i + 1) * Step, static_cast<double>(m.longest)) / 1000;
    };
    char asked[200] = "", line[256];
    if (m.asks) std::snprintf(asked, sizeof asked,
                              "%u commands, %.1f a frame and %u at most; %u asked, %u answers with no data; "
                              "an answer in %.1f ms, 95%% in %.1f, longest %.1f; ",
                              m.commands, m.frames ? double(m.commands) / m.frames : 0.0, m.most, m.asks, m.empty,
                              m.answers ? within(50) : 0.0, m.answers ? within(95) : 0.0, m.longest / 1000.0);
    std::snprintf(line, sizeof line, "%sheld %.1f s, longest %.1f ms", asked, m.held / 1e6, m.longest_hold / 1000.0);
    return line;
  }
};
} // namespace ds::net
