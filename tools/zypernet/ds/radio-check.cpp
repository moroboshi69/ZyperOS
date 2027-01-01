// SPDX-License-Identifier: GPL-3.0-only
// Exercise the DSperate callbacks in both directions without a network.
#include <poll.h>
#include <signal.h>
// Drive the radio wait with a deterministic local response. No timing
// assumption about when a second test thread will get scheduled.
static int (*poll_event)(const timespec*);
static int test_poll(pollfd* f, nfds_t n, const timespec* t, const sigset_t* mask) {
  return poll_event ? poll_event(t) : ppoll(f, n, t, mask);
}
#define ppoll test_poll
#include "radio.h"
#undef ppoll
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "DS radio line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

// Observe the wire without removing the record from its peer.
static void header(int fd, unsigned kind, unsigned id, ds::u64 stamp) {
  ds::u8 p[16];
  CHECK(recv(fd, p, sizeof p, MSG_PEEK | MSG_DONTWAIT) == 16);
  CHECK(p[2] == 2 && p[3] == kind && p[6] == id);
  ds::u64 when = 0;
  for (int i = 8; i < 16; i++) when = when * 256 + p[i];
  CHECK(when == stamp);
}

static void command_ids() {
  int fd[2];
  ds::net::ZyperRadio host, guest;
  CHECK(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fd) == 0);
  CHECK(host.attach(fd[0], 0) && guest.attach(fd[1], 1));
  host.begin(); guest.begin();
  host.frame(); guest.frame();
  ds::u8 mp[44]{}, data[2048]{}, slots[15 * 1024]{};
  ds::u64 stamp;
  mp[8] = 0x14; mp[9] = 1; mp[10] = 32; mp[12] = 8;
  // Reproduce a delayed client with a fast clock. Both commands are
  // already queued. An early peek must still reply to the first one.
  CHECK(host.send_cmd(mp, 44, 664280) == 44);
  header(fd[1], 1, 1, 664280);
  CHECK(host.send_cmd(mp, 44, 681000) == 44);
  guest.pump();
  CHECK(guest.peek_host_packet(data, &stamp) == 44 && stamp == 664280);
  mp[36] = 36;
  CHECK(guest.send_reply(mp, 44, 709376, 1) == 44);
  header(fd[0], 2, 1, 709376);
  CHECK(guest.send_reply(nullptr, 0, 709377, 0) == 0);
  CHECK(guest.recv_host_packet(data, &stamp) == 44 && stamp == 681000);
  mp[36] = 37;
  CHECK(guest.send_reply(mp, 44, 716096, 1) == 44);
  CHECK(host.recv_replies(slots, 681128, 2) == 2 && slots[36] == 37);
  CHECK(host.send_ack(mp, 44, 681768) == 44);
  header(fd[1], 3, 2, 681768);
  guest.pump();
  CHECK(guest.recv_host_packet(data, &stamp) == 44 && stamp == 681768);

  // An empty reply still identifies its CMD. Local power cycling never
  // rewinds the sequence, and byte zero is skipped on wrap.
  CHECK(host.send_cmd(mp, 44, 700000) == 44);
  guest.pump();
  CHECK(guest.recv_host_packet(data, &stamp) == 44 && stamp == 700000);
  CHECK(guest.send_reply(nullptr, 0, 700100, 0) == 0);
  header(fd[0], 2, 3, 700100);
  CHECK(!host.recv_replies(slots, 700100, 2));
  host.end(); guest.end();
  host.begin(); guest.begin();
  host.frame(); guest.frame();
  CHECK(!guest.send_reply(mp, 44, 700101, 1));
  for (unsigned i = 4; i <= 256; i++) {
    CHECK(host.send_cmd(mp, 44, i * 20000) == 44);
    header(fd[1], 1, i == 256 ? 1 : i, i * 20000);
    guest.pump();
    CHECK(guest.recv_host_packet(data, &stamp) == 44 && stamp == i * 20000);
  }
  // Even when the ID matches after wrap, preserve the 32 us stamp bound.
  mp[36] = 1;
  CHECK(guest.send_reply(mp, 44, stamp + 95, 1) == 44);
  mp[36] = 2;
  CHECK(guest.send_reply(mp, 44, stamp + 96, 1) == 44);
  CHECK(host.recv_replies(slots, stamp + 128, 2) == 2 && slots[36] == 2);
  host.close(); guest.close();
}

// Expired client-poll time cannot cancel the next outgoing command.
// Deliver exactly one response on demand instead of preloading the socket.
static void independent_windows() {
  static ds::net::ZyperRadio host, guest;
  static ds::u8 packet[44]{};
  int fd[2];
  CHECK(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fd) == 0);
  CHECK(host.attach(fd[0], 0) && guest.attach(fd[1], 1));
  host.begin(); guest.begin();
  host.frame(); guest.frame();
  packet[8] = 0x14; packet[9] = 1; packet[10] = 32;
  ds::u8 data[2048]{}, slots[15 * 1024]{};
  ds::u64 when;
  poll_event = [](const timespec*) { return 0; };
  CHECK(host.recv_host_packet(data, &when) == 0);
  CHECK(host.send_cmd(packet, 44, 700) == 44);
  guest.pump();
  CHECK(guest.recv_host_packet(data, &when) == 44 && when == 700);
  poll_event = [](const timespec* t) {
    CHECK(t && !t->tv_sec && t->tv_nsec > 0 && t->tv_nsec <= 25000000L);
    packet[36] = 87;
    CHECK(guest.send_reply(packet, 44, 828, 1) == 44);
    poll_event = nullptr;
    return 1;
  };
  CHECK(host.recv_replies(slots, 828, 2) == 2 && !poll_event && slots[36] == 87);
  host.close(); guest.close();
}

int main() {
  command_ids();
  independent_windows();
  int fd[2];
  ds::net::ZyperRadio host, guest;
  CHECK(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fd) == 0);
  CHECK(host.attach(fd[0], 0) && guest.attach(fd[1], 1));
  CHECK(!host.attach(fd[0], 0));
  host.begin();
  guest.begin();
  host.frame();
  guest.frame();

  ds::u8 mp[44]{}, data[2048]{}, slots[15 * 1024]{};
  ds::u64 stamp = 0;
  const ds::u64 when = 0x123456789abcdef0ull;
  mp[8] = 0x14; mp[9] = 1; mp[10] = 32; mp[12] = 8; mp[36] = 91;
  CHECK(host.send_packet(mp, 44, when) == 44);
  guest.pump();
  CHECK(!guest.peek_host_packet(data, &stamp));
  CHECK(guest.recv_packet(data, &stamp) == 44 && stamp == when && std::memcmp(mp, data, 44) == 0);
  CHECK(!guest.recv_packet(data, &stamp));
  for (int side = 0; side < 2; side++) {
    auto& a = side ? guest : host;
    auto& b = side ? host : guest;
    a.frame(); b.frame();
    CHECK(a.send_cmd(mp, 44, 40) == 44);
    b.pump();
    CHECK(b.peek_host_packet(data, &stamp) == 44 && stamp == 40);
    CHECK(b.send_reply(mp, 44, 42, 15) == 44);
    CHECK(a.recv_replies(slots, 42, 1 << 15) == (1 << 15));
    CHECK(std::memcmp(slots + 14 * 1024, mp, 44) == 0);
    CHECK(a.send_ack(mp, 44, 43) == 44);
    CHECK(b.recv_host_packet(data, &stamp) == 44 && stamp == 43);
    CHECK(a.send_cmd(mp, 44, 50) == 44);
    CHECK(b.recv_host_packet(data, &stamp) == 44 && stamp == 50);
    CHECK(b.send_reply(nullptr, 0, 51, 0) == 0);
    CHECK(!a.recv_replies(slots, 51, 2));
    CHECK(!b.send_reply(mp, 44, 52, 16) && !b.send_reply(mp, 1025, 52, 1));
  }

  // No wait budget left, but a reply already reached the socket.
  // A late old reply must not occupy this command's slot either.
  host.frame();
  CHECK(host.recv_host_packet(data, &stamp) == 0);
  CHECK(guest.send_reply(mp, 44, 70, 1) == 44);
  CHECK(host.send_cmd(mp, 44, 71) == 44);
  guest.pump();
  CHECK(guest.peek_host_packet(data, &stamp) == 44 && stamp == 71);
  mp[36]++;
  CHECK(guest.send_reply(mp, 44, 73, 1) == 44);
  pollfd pending{fd[0], POLLIN, 0};
  CHECK(poll(&pending, 1, 0) == 1 && (pending.revents & POLLIN));
  CHECK(host.recv_replies(slots, 73, 2) == 2 && slots[36] == mp[36]);

  // Reject wrong version, source, destination, AID, length and truncated
  // records before the DS ever sees them. One valid frame still follows.
  ds::u8 record[2065] = {'D', 'S', 2, 0, 0, 255};
  std::memcpy(record + 16, mp, 44);
  for (int i : {0, 1, 2, 3, 4, 5, 6, 7, 26}) {
    record[i] ^= 0x80;
    CHECK(send(fd[0], record, 60, 0) == 60);
    record[i] ^= 0x80;
  }
  CHECK(send(fd[0], record, 14, 0) == 14);
  CHECK(send(fd[0], record, sizeof record, 0) == sizeof record);
  CHECK(host.send_packet(mp, 44, 123) == 44);
  guest.pump();
  CHECK(guest.recv_packet(data, &stamp) == 44 && stamp == 123);
  CHECK(!guest.recv_packet(data, &stamp));
  host.end();
  guest.pump();
  CHECK(guest.peek_host_packet(data, &stamp) < 0);
  CHECK(guest.alive());
  host.close();
  CHECK(!guest.alive());
  guest.close();
  std::puts("DS radio: both CMD directions, ACK, empty and full replies, invalid records and disconnect passed");
}
