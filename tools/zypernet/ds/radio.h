// SPDX-License-Identifier: GPL-3.0-or-later
// The DS sees only a local radio. The broker owns pairing and the link.
// One connected AF_UNIX SOCK_SEQPACKET descriptor, no host network access.
#pragma once

#include "core/io/wifi_transport.h"
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace ds::net {
class ZyperRadio final : public io::MpTransport {
  // One record is a 16-byte network-order header, then the DS's 12-byte
  // little-endian transmit header and its wireless frame. No body for
  // ON/OFF or a reply from a client without a slot in the current CMD.
  enum : u8 { Regular, Cmd, Reply, Ack, On, Off };
  static constexpr u8 Room = 255;
  using Clock = std::chrono::steady_clock;
  struct Frame {
    u8 data[2048];
    u64 stamp;
    unsigned len;
    u8 from, kind, aid;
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

  int fd_ = -1;
  u8 player_ = 0, commander_ = Room;
  u16 peers_ = 0;
  bool failed_ = false, powered_ = false, expired_ = false;
  Clock::time_point deadline_;

  int send(u8 kind, const u8* data, int len, u64 stamp, u16 aid = 0) {
    if (fd_ < 0 || failed_ || len < 0 || len > 2048 || (len && !data)) return 0;
    if (kind == Reply && (commander_ == Room || len > 1024 || (len ? !aid || aid > 15 : aid != 0))) return 0;
    const u8 to = kind == Reply ? commander_ : Room;
    u8 header[16] = {'D', 'S', 1, kind, player_, to, 0, static_cast<u8>(aid)};
    for (int i = 15; i >= 8; --i) { header[i] = static_cast<u8>(stamp); stamp >>= 8; }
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
  }

  void accept(const u8* b, unsigned n) {
    if (n < 16 || n > 2064 || b[0] != 'D' || b[1] != 'S' || b[2] != 1) return;
    const u8 kind = b[3], from = b[4], aid = b[7];
    if (from >= 16 || from == player_ || kind > Off || b[6] || b[5] != (kind == Reply ? player_ : Room)) return;
    n -= 16;
    if (kind != Reply && aid) return;
    if (kind == On || kind == Off) {
      if (n) return;
      if (kind == On) peers_ |= 1u << from;
      else peers_ &= ~(1u << from);
      return;
    }
    if (!powered_) return;
    if (kind == Reply && (n > 1024 || (n ? !aid || aid > 15 : aid != 0))) return;
    const u8* p = b + 16;
    if (n) {
      if (n < 36 || (p[10] | unsigned(p[11]) << 8) != n - 12 || p[9] == 0 || p[9] > 14) return;
      if ((kind == Cmd || kind == Ack) && n < 40) return;
      // DSperate does not implement WEP. Keep that path off the wire.
      if (p[13] & 0x40) return;
    } else if (kind != Reply) return;
    Frame& f = (kind == Reply ? replies_ : frames_).push();
    f.received = Clock::now();
    f.from = from;
    f.kind = kind;
    f.aid = aid;
    f.len = n;
    f.stamp = 0;
    for (int i = 8; i < 16; ++i) f.stamp = (f.stamp << 8) | b[i];
    if (n) std::memcpy(f.data, p, n);
    peers_ |= 1u << from;
  }

  // Only synchronous MP handshakes may wait. All waits in a frame share
  // one deadline. A regular receive or an early peek never blocks.
  bool wait() {
    if (expired_ || failed_ || fd_ < 0) return false;
    auto left = std::chrono::duration_cast<std::chrono::microseconds>(deadline_ - Clock::now()).count();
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
  }

  int host(u8* data, u64* stamp, bool block) {
    for (;;) {
      if (failed_ || (commander_ != Room && !(peers_ & (1u << commander_)))) return -1;
      Frame* f = frames_.front();
      if (f) {
        if (!block && f->kind == Regular) return 0;
        if (f->kind == Cmd) commander_ = f->from;
        if (stamp) *stamp = f->stamp;
        std::memcpy(data, f->data, f->len);
        frames_.pop();
        return static_cast<int>(f->len);
      }
      if (!block || !wait()) return 0;
    }
  }

public:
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
  void begin() override {
    commander_ = Room;
    powered_ = true;
    send(On, nullptr, 0, 0);
  }
  void end() override {
    if (powered_) send(Off, nullptr, 0, 0);
    powered_ = false;
    frames_.clear();
    replies_.clear();
    commander_ = Room;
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
  void frame() {
    deadline_ = Clock::now() + std::chrono::microseconds(16715);
    expired_ = false;
    pump();
  }
  bool powered() const { return powered_; }
  int send_packet(const u8* data, int len, u64 stamp) override { return send(Regular, data, len, stamp); }
  int send_cmd(const u8* data, int len, u64 stamp) override {
    // Replies still in the socket belong to an earlier command.
    pump();
    replies_.clear();
    return send(Cmd, data, len, stamp);
  }
  int send_ack(const u8* data, int len, u64 stamp) override { return send(Ack, data, len, stamp); }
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
    // A slot can finish before the next one-millisecond slice. A spent
    // wait budget forbids blocking, not reading replies already here.
    pump();
    u16 received = 0, seen = 0;
    while ((peers_ & ~seen) && (received & mask) != mask) {
      Frame* f = replies_.front();
      if (!f) {
        if (!wait()) break;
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
