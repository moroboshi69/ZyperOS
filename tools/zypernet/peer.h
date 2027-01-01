/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_PEER_H
#define ZYPERNET_PEER_H

#include <stdbool.h>
#include <stddef.h>

/* Developer tool, one session per process. Host binds ip, guest connects to
 * ip. Numeric IPv4 only. A host may pass port zero. stderr gets LISTENING
 * and the actual port. Supply separate PEM identities and the other player's
 * exact certificate, exchanged out of band. Use unencrypted test keys only.
 * The tool ignores SIGPIPE. A failed transfer ends the session. */
bool peer_open(bool host, const char *ip, unsigned port, const char *cert,
               const char *key, const char *peer_cert);
bool peer_send(const void *data, size_t len);
bool peer_recv(void *data, size_t len);
bool peer_readable(size_t bytes); /* next input or disconnect */
bool peer_play(void); /* after both players finish the setup prompts */
void peer_close(void);

#endif
