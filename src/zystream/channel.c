/* SPDX-License-Identifier: GPL-3.0-only */
/* See channel.h. Ordered, reliable binary messages over SCTP/DTLS
 * (RFC 8831). The browser opens the same stream with negotiated = true:
 * no DCEP, text, extra streams or messages from another SCTP port. */
#include "channel.h"

#ifdef ZS_SCTP
#include <arpa/inet.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <usrsctp.h>

enum { PORT = 5000, BINARY = 53 };

struct zs_channel {
	struct socket *socket;
	void *ctx;
	channel_cb output, receive;
	size_t longest;
	bool ready, failed;
	/* AF_CONN addresses are opaque. A timer or an abort from a retired
	 * association must not reach the next viewer in its place. */
	void *id;
	struct zs_channel *next;
};

static zs_channel *channels;
static uintptr_t serial;
static int64_t previous;

static zs_channel *find(void *id)
{
	for (zs_channel *ch = channels; ch; ch = ch->next)
		if (ch->id == id) return ch;
	return NULL;
}

static int send_packet(void *id, void *p, size_t n, uint8_t tos, uint8_t df)
{
	zs_channel *ch = find(id);
	(void)tos;
	(void)df;
	if (!ch || ch->failed) return EPIPE;
	if (ch->output(ch->ctx, p, n)) return 0;
	ch->failed = true;
	return EIO;
}

static int received(struct socket *s, union sctp_sockstore peer, void *p, size_t n,
                    struct sctp_rcvinfo info, int flags, void *id)
{
	zs_channel *ch = find(id);
	(void)peer;
	if (ch && ch->socket == s && !ch->failed) {
		if (!p) ch->failed = true;
		else if (flags & MSG_NOTIFICATION) {
			const struct sctp_assoc_change *a = p;

			if (n >= sizeof *a && a->sac_type == SCTP_ASSOC_CHANGE &&
			    a->sac_state == SCTP_COMM_UP && !ch->ready) ch->ready = true;
			else ch->failed = true;
		} else if (!ch->ready || !(flags & MSG_EOR) || (info.rcv_flags & SCTP_UNORDERED) ||
		           info.rcv_sid || ntohl(info.rcv_ppid) != BINARY || !n || n > ch->longest ||
		           !ch->receive(ch->ctx, p, n)) ch->failed = true;
	}
	free(p);
	return 1;
}

void channel_tick(int64_t now)
{
	if (!serial) return;
	if (previous && now > previous) {
		int64_t elapsed = now - previous;
		usrsctp_handle_timers(elapsed > UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed);
	}
	previous = now;
}

void channel_close(zs_channel *ch)
{
	if (!ch) return;
	zs_channel **link = &channels;
	while (*link != ch) link = &(*link)->next;
	*link = ch->next;
	if (ch->socket) usrsctp_close(ch->socket);
	usrsctp_deregister_address(ch->id);
	free(ch);
	/* The stack holds TIME_WAIT tags and their timers beyond socket
	 * close. Release those too once every viewer has left. If SCTP
	 * still owns an endpoint, leave the stack and its clock running
	 * and keep the address sequence for the next viewer. */
	if (!channels && usrsctp_finish() == 0) {
		serial = 0;
		previous = 0;
	}
}

zs_channel *channel_open(void *ctx, channel_cb output, channel_cb receive, size_t longest)
{
	/* AF_CONN carries only SCTP, inside the existing DTLS transport. The
	 * path MTU leaves room for DTLS and UDP/IP within the 1200-byte link. */
	struct sctp_paddrparams path = {0};
	struct sockaddr_conn addr = {0};
	const struct sctp_event event = { .se_type = SCTP_ASSOC_CHANGE, .se_on = 1 };
	const struct linger abort_close = { .l_onoff = 1, .l_linger = 0 };
	/* A whole picture at once, then nothing until the next: after each rest
	 * the library's limit of four packets a burst starts the picture again
	 * from four, and 64 KB take five round trips. 0 is no such limit (RFC
	 * 6458, 8.1.24). The congestion window and the send buffer stay. */
	const struct sctp_assoc_value burst = { .assoc_id = SCTP_FUTURE_ASSOC, .assoc_value = 0 };
	/* The last packets of a picture have nothing behind them that would tell
	 * of their loss, only this timer: the library's second is a picture that
	 * stands for a second. 400 ms is what a browser's own end waits
	 * (WebRTC's dcsctp_options.h), above its 200 ms for a late SACK. */
	const struct sctp_rtoinfo again = { .srto_assoc_id = SCTP_FUTURE_ASSOC, .srto_initial = 500, .srto_min = 400 };
	const int yes = 1, send_bytes = 8 * ZS_CHUNK, receive_bytes = ZS_CHUNK;
	struct socket *s;
	zs_channel *ch;

	if (!output || !receive || serial == UINTPTR_MAX || !(ch = calloc(1, sizeof *ch))) return NULL;
	if (!serial) {
		usrsctp_init_nothreads(0, send_packet, NULL);
		if (usrsctp_sysctl_set_sctp_ecn_enable(0)) {
			usrsctp_finish();
			free(ch);
			return NULL;
		}
	}
	ch->ctx = ctx;
	ch->output = output;
	ch->receive = receive;
	ch->longest = longest;
	ch->id = (void *)++serial;
	ch->next = channels;
	channels = ch;
	usrsctp_register_address(ch->id);
	s = ch->socket = usrsctp_socket(AF_CONN, SOCK_STREAM, IPPROTO_SCTP, received, NULL, 0, ch->id);
	addr.sconn_family = path.spp_address.ss_family = AF_CONN;
#ifdef __APPLE__
	addr.sconn_len = path.spp_address.ss_len = sizeof addr;
#endif
	addr.sconn_port = htons(PORT);
	addr.sconn_addr = ch->id;
	path.spp_flags = SPP_PMTUD_DISABLE;
	path.spp_pathmtu = 1100;
	if (!s || usrsctp_set_non_blocking(s, 1) ||
	    usrsctp_setsockopt(s, SOL_SOCKET, SO_LINGER, &abort_close, sizeof abort_close) ||
	    usrsctp_setsockopt(s, SOL_SOCKET, SO_SNDBUF, &send_bytes, sizeof send_bytes) ||
	    usrsctp_setsockopt(s, SOL_SOCKET, SO_RCVBUF, &receive_bytes, sizeof receive_bytes) ||
	    usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_NODELAY, &yes, sizeof yes) ||
	    usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_MAX_BURST, &burst, sizeof burst) ||
	    usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_RTOINFO, &again, sizeof again) ||
	    usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_PEER_ADDR_PARAMS, &path, sizeof path) ||
	    usrsctp_setsockopt(s, IPPROTO_SCTP, SCTP_EVENT, &event, sizeof event) ||
	    usrsctp_bind(s, (struct sockaddr *)&addr, sizeof addr) ||
	    (usrsctp_connect(s, (struct sockaddr *)&addr, sizeof addr) &&
	     errno != EWOULDBLOCK && errno != EINPROGRESS) || ch->failed) {
		channel_close(ch);
		return NULL;
	}
	return ch;
}

bool channel_input(zs_channel *ch, const uint8_t *p, size_t n)
{
	if (!ch || ch->failed || !p || n < 16 || n > ZS_CHUNK ||
	    p[0] != (PORT >> 8) || p[1] != (PORT & 255) || p[2] != p[0] || p[3] != p[1]) return false;
	usrsctp_conninput(ch->id, p, n, 0);
	return !ch->failed;
}

bool channel_ready(const zs_channel *ch) { return ch && ch->ready && !ch->failed; }
bool channel_failed(const zs_channel *ch) { return ch && ch->failed; }

int channel_send(zs_channel *ch, const uint8_t *p, size_t n)
{
	struct sctp_sndinfo info = { .snd_ppid = htonl(BINARY) };
	ssize_t sent;

	if (!ch || ch->failed || !p || !n || n > ZS_CHUNK) return -1;
	if (!ch->ready) return 0;
	sent = usrsctp_sendv(ch->socket, p, n, NULL, 0, &info, sizeof info, SCTP_SENDV_SNDINFO, 0);
	if (ch->failed) return -1;
	if (sent < 0 && (errno == EWOULDBLOCK || errno == EAGAIN)) return 0;
	return sent == (ssize_t)n ? 1 : -1;
}

bool channel_unsent(const zs_channel *ch)
{
	struct sctp_status st = {0};
	socklen_t n = sizeof st;
	return channel_ready(ch) && !usrsctp_getsockopt(ch->socket, IPPROTO_SCTP, SCTP_STATUS, &st, &n) &&
	       (st.sstat_unackdata || st.sstat_penddata);
}

#else
zs_channel *channel_open(void *ctx, channel_cb output, channel_cb receive, size_t longest)
{
	(void)ctx; (void)output; (void)receive; (void)longest;
	return NULL;
}
void channel_close(zs_channel *ch) { (void)ch; }
void channel_tick(int64_t now) { (void)now; }
bool channel_input(zs_channel *ch, const uint8_t *p, size_t n) { (void)ch; (void)p; (void)n; return false; }
bool channel_ready(const zs_channel *ch) { (void)ch; return false; }
bool channel_failed(const zs_channel *ch) { (void)ch; return false; }
int channel_send(zs_channel *ch, const uint8_t *p, size_t n) { (void)ch; (void)p; (void)n; return -1; }
bool channel_unsent(const zs_channel *ch) { (void)ch; return false; }
#endif
