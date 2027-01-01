// SPDX-License-Identifier: GPL-3.0-only
// Exercise the DSperate callbacks in both directions without a network.
#include "radio.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "DS radio line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main() {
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
  ds::u8 record[2065] = {'D', 'S', 1, 0, 0, 255};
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
