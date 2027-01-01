// SPDX-License-Identifier: GPL-3.0-or-later
// The DS sees only a local radio. The broker owns pairing and the link.
// Native and browser consoles use the same queue, identity checks and
// emulated timestamps. Only the local I/O and the way we yield differ.
#pragma once

#include "core/io/wifi_transport.h"
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#ifndef __EMSCRIPTEN__
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace ds::net {
class ZyperRadio final : public io::MpTransport {
  // One record is a 16-byte network-order header, then the DS's 12-byte
  // little-endian transmit header and its wireless frame. No body for
  // ON/OFF or a reply from a client without a slot in the current CMD.
  // Byte 6 binds a CMD, its replies and its ACK. The clocks can drift
  // apart, so a late reply may have a timestamp ahead of the next CMD.
  enum : u8 { Regular, Cmd, Reply, Ack, On, Off };
  static constexpr u8 Room = 255;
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
    Frame* front() {
      while (size && Clock::now() - items[head].received > std::chrono::milliseconds(128)) pop();
      return size ? &items[head] : nullptr;
    }
    Frame& push() {
      if (size == items.size()) pop();
      return items[(head + size++) % items.size()];
    }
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
  u8 commander_ = Room;
  u16 peers_ = 0;
  bool powered_ = false;
#ifndef __EMSCRIPTEN__
  bool failed_ = false, expired_ = false;
  Clock::time_point deadline_;
#endif
  // The video frame may be nearly over when the ARM7 writes TXSLOTCMD.
  // Start the reply window at transmission, independently of rendering.
  // Bound the entire burst by the upstream LanMp receive window. Further
  // commands and late unrelated packets cannot renew it this frame.
  Clock::time_point reply_deadline_{};
  bool first_cmd_ = true;

  int send(u8 kind, const u8* data, int len, u64 stamp, u16 aid = 0) {
#ifndef __EMSCRIPTEN__
    if (fd_ < 0 || failed_) return 0;
#endif
    if (len < 0 || len > 2048 || (len && !data)) return 0;
    if (kind == Reply && (commander_ == Room || len > 1024 || (len ? !aid || aid > 15 : aid != 0))) return 0;
    const u8 command = kind == Reply ? received_cmd_ : (kind == Cmd || kind == Ack ? sent_cmd_ : 0);
    if ((kind == Cmd || kind == Reply || kind == Ack) && !command) return 0;
    const u8 to = kind == Reply ? commander_ : Room;
    u8 header[16] = {'D', 'S', 2, kind, player_, to, command, static_cast<u8>(aid)};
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
    // Radio frames expire: a full socket drops a frame instead of queuing
    // old traffic. Failure to publish a lifecycle change ends the session.
    if (kind >= On || n >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) failed_ = true;
    return 0;
#endif
  }

public:
  bool accept(const u8* b, unsigned n) {
    if (n < 16 || n > 2064 || b[0] != 'D' || b[1] != 'S' || b[2] != 2) return false;
    const u8 kind = b[3], from = b[4], command = b[6], aid = b[7];
    if (from >= 2 || from == player_ || kind > Off || b[5] != (kind == Reply ? player_ : Room)) return false;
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
      return true;
    }
    if (!powered_) return false;
    if (kind == Reply && (n > 1024 || (n ? !aid || aid > 15 : aid != 0))) return false;
    const u8* p = b + 16;
    if (n) {
      if (n < 36 || (p[10] | unsigned(p[11]) << 8) != n - 12 || p[9] == 0 || p[9] > 14) return false;
      if ((kind == Cmd || kind == Ack) && n < 40) return false;
      // DSperate does not implement WEP. Keep that path off the wire.
      if (p[13] & 0x40) return false;
    } else if (kind != Reply) return false;
    Frame& f = (kind == Reply ? replies_ : frames_).push();
    f.received = Clock::now();
    f.from = from;
    f.kind = kind;
    f.command = command;
    f.aid = aid;
    f.len = n;
    f.stamp = 0;
    for (int i = 8; i < 16; ++i) f.stamp = (f.stamp << 8) | b[i];
    if (n) std::memcpy(f.data, p, n);
    peers_ |= 1u << from;
    return true;
  }

private:
  // A normal receive or peek never blocks. A client can wait for the
  // next host packet within its current frame. Reply waits are tied to
  // the command, not to the client polling clock.
  bool wait(bool reply = false) {
#ifdef __EMSCRIPTEN__
    // The interpreter yields to the worker at TX. By the time it reaches
    // the reply slots, either the slot has resolved or its window ended.
    (void)reply;
    return false;
#else
    if ((!reply && expired_) || failed_ || fd_ < 0) return false;
    const auto end = reply ? reply_deadline_ : deadline_;
    auto left = std::chrono::duration_cast<std::chrono::microseconds>(end - Clock::now()).count();
    if (left <= 0) { expired_ = true; return false; }
    timespec timeout{0, static_cast<long>(left * 1000)};
    pollfd p{fd_, POLLIN, 0};
    int rc = ppoll(&p, 1, &timeout, nullptr);
    if (rc <= 0) {
      if (rc < 0 && errno != EINTR) failed_ = true;
      expired_ = true;
      return false;
    }
    pump();
    return !failed_;
#endif
  }

  int host(u8* data, u64* stamp, bool block) {
    for (;;) {
#ifndef __EMSCRIPTEN__
      if (failed_) return -1;
#endif
      if (commander_ != Room && !(peers_ & (1u << commander_))) return -1;
      Frame* f = frames_.front();
      if (f) {
        if (!block && f->kind == Regular) return 0;
        // Latch only on delivery, including an early peek. The socket
        // can already hold the next command before this one is read.
        if (f->kind == Cmd) {
          commander_ = f->from;
          received_cmd_ = f->command;
        }
        if (stamp) *stamp = f->stamp;
        std::memcpy(data, f->data, f->len);
        frames_.pop();
        return static_cast<int>(f->len);
      }
      if (!block || !wait()) return 0;
    }
  }

public:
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
#endif
  void begin() override {
    commander_ = Room;
    sent_cmd_ = received_cmd_ = 0;
    powered_ = true;
    send(On, nullptr, 0, 0);
  }
  void end() override {
    if (powered_) send(Off, nullptr, 0, 0);
    powered_ = false;
    sent_cmd_ = received_cmd_ = 0;
    frames_.clear();
    replies_.clear();
    commander_ = Room;
  }
  void pump() {
#ifndef __EMSCRIPTEN__
    u8 buf[2064];
    for (unsigned i = 0; i < 32 && !failed_ && fd_ >= 0; ++i) {
      const ssize_t n = ::recv(fd_, buf, sizeof buf, MSG_DONTWAIT | MSG_TRUNC);
      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
      if (n <= 0) { failed_ = true; break; }
      accept(buf, static_cast<unsigned>(n));
    }
#endif
  }
  void frame() {
#ifndef __EMSCRIPTEN__
    deadline_ = Clock::now() + std::chrono::microseconds(16715);
    expired_ = false;
#endif
    first_cmd_ = true;
    pump();
  }
  bool powered() const { return powered_; }
  int send_packet(const u8* data, int len, u64 stamp) override { return send(Regular, data, len, stamp); }
  int send_cmd(const u8* data, int len, u64 stamp) override {
    // Replies still in the socket belong to an earlier command.
    pump();
    replies_.clear();
    sequence_ = sequence_ == 255 ? 1 : sequence_ + 1;
    sent_cmd_ = sequence_;
    const int n = send(Cmd, data, len, stamp);
    if (n <= 0) { sent_cmd_ = 0; return 0; }
    if (first_cmd_) {
      first_cmd_ = false;
      reply_deadline_ = Clock::now() + std::chrono::milliseconds(25);  // LanMp::RECV_TIMEOUT_MS
    }
#ifdef __EMSCRIPTEN__
    // Only a nonempty client mask and a live remote radio need a wait.
    if (peers_ && len >= 40 && ((data[38] & 0xfe) || data[39])) {
      const auto left = std::chrono::duration<double, std::milli>(reply_deadline_ - Clock::now()).count();
      if (left > 0) browser_pause(left);
    }
#endif
    return n;
  }
  int send_ack(const u8* data, int len, u64 stamp) override {
    const int n = send(Ack, data, len, stamp);
    sent_cmd_ = 0;
    return n;
  }
  int send_reply(const u8* data, int len, u64 stamp, u16 aid) override { return send(Reply, data, len, stamp, aid); }
  int recv_packet(u8* data, u64* stamp) override {
    while (Frame* f = frames_.front()) {
      frames_.pop();
      if (f->kind != Regular) continue;
      if (stamp) *stamp = f->stamp;
      std::memcpy(data, f->data, f->len);
      return static_cast<int>(f->len);
    }
    return 0;
  }
  int peek_host_packet(u8* data, u64* stamp) override { return host(data, stamp, false); }
  int recv_host_packet(u8* data, u64* stamp) override { return host(data, stamp, true); }
  u16 recv_replies(u8* out, u64 stamp, u16 mask) override {
    // A slot can finish before the next one-millisecond slice. Even
    // after expiry, process already available responses without blocking.
    pump();
    u16 received = 0, seen = 0;
    while ((peers_ & ~seen) && (received & mask) != mask) {
      Frame* f = replies_.front();
      if (!f) {
        if (!sent_cmd_ || !wait(true)) break;
        continue;
      }
      replies_.pop();
      if (f->stamp < stamp && stamp - f->stamp > 32) continue;
      seen |= 1u << f->from;
      if (!f->len || !(mask & (1u << f->aid))) continue;
      std::memcpy(out + (f->aid - 1) * 1024, f->data, f->len);
      received |= 1u << f->aid;
    }
    return received;
  }
};
} // namespace ds::net
