/* SPDX-License-Identifier: GPL-3.0-only */
/* "A friend can play": the suggestion over an ordinary game that two can
 * play. The rules are ../hint.h's; what is read and kept for them is here. */
#include "../hint.h"

#include "../../app.h"
#include "../../card2io.h"
#include "../../linked_screen.h"
#include "link.h"
#include "../../notice.h"
#include "../../noticeq.h"
#include "../../panel.h"
#include "../../sha1.h"
#ifdef ZYPEROS_DESK
#include "../../device/desk.h"
#endif
#include "device.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* One ordinary RUN. The menu can dismiss this run's suggestion
 * without forgetting what its core reports later. */
static struct {
	mp_hint state;
	char key[80], identity[112];
} hint;

void multiplayer_hint_dismiss(void)
{
	hint.state.armed = hint.state.visible = false;
	hint.state.last_hint = false;
}

/* This is a local UI hint, never a pairing or cartridge check. Scope
 * observations to one system and path. Use the file version and a
 * bounded sample to reject a replacement, including a same-size game
 * on a coarse-clock card. Never unpack an archive or hash a whole ROM.
 * Keep game names and paths out of settings. */
static void hint_identity(const char *tag, const char *path)
{
	unsigned char data[512], digest[20];
	char hex[41], old[sizeof hint.identity];
	struct stat st;
	sha1_ctx sample;
	int fd = card2io_open(path, O_RDONLY | O_CLOEXEC, 0);
	if (fd < 0) return;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) goto done;
	size_t n = st.st_size < (off_t)sizeof data ? (size_t)st.st_size : sizeof data;
	if (pread(fd, data, n, 0) != (ssize_t)n) goto done;
	sha1_begin(&sample);
	sha1_add(&sample, data, n);
	/* The end of a ZIP includes its directory and entry checksums. */
	const char *ext = strrchr(path, '.');
	if (st.st_size > (off_t)n && ext && !strcasecmp(ext, ".zip")) {
		if (pread(fd, data, n, st.st_size - (off_t)n) != (ssize_t)n) goto done;
		sha1_add(&sample, data, n);
	}
	sha1_end(&sample, digest);
	sha1_hex(digest, hex);
#ifdef __APPLE__
	const struct timespec mt = st.st_mtimespec;
#else
	const struct timespec mt = st.st_mtim;
#endif
	snprintf(hint.identity, sizeof hint.identity, "%lld %lld.%09ld %s",
	         (long long)st.st_size, (long long)mt.tv_sec, mt.tv_nsec, hex);
	sha1(path, strlen(path), digest);
	sha1_hex(digest, hex);
	snprintf(hint.key, sizeof hint.key, "mp.seen.v1.%s.%s", tag, hex);
	if (db_get_str(db_lib(), hint.key, old, sizeof old, "") && !strcmp(old, hint.identity)) {
		hint.state.known = true;
		hint.key[0] = 0;   /* no repeated writes */
	}
done:
	close(fd);
}

void multiplayer_hint_end(void)
{
	/* The resident latches MULTIPLAYER until the next RUN. Write only
	 * after play, even when the menu was opened before the request. */
	if (hint.key[0] && plat_resident_started() && plat_resident_multiplayer() &&
	    !db_set_str(db_lib(), hint.key, hint.identity))
		fprintf(stderr, "multiplayer: could not remember the game request\n");
	memset(&hint, 0, sizeof hint);
}

void multiplayer_hint_begin(const system_cfg *q, const char *folder, const char *file, const char *path)
{
	memset(&hint, 0, sizeof hint);
	if (!mp_supported(q->tag, file)) return;
	if (!plat_guests() && !plat_link_wifi() && !plat_link_cable() && !zn_usb_offered(q->tag)) return;
	hint.state.armed = true;
	char players[sizeof ((game_meta *)0)->players];
	hint.state.known = db_game_players(db_lib(), folder, file, players, sizeof players) && mp_two_players(players);
	if (!strcmp(q->tag, "GBA") || !strcmp(q->tag, "NDS")) {
		if (db_lib()) hint_identity(q->tag, path);
	} else if (!hint.state.known && zn_hint_for(q->tag, file, q->core, plat_guests())) {
		char name[ZN_HINT_NAME];
		int fd = card2io_open(path, O_RDONLY | O_CLOEXEC, 0);
		if (fd < 0) return;
		hint.state.known = pread(fd, name, sizeof name, ZN_HINT_AT) == (ssize_t)sizeof name && zn_hint_is(name);
		close(fd);
	}
}

void multiplayer_hint_tick(void)
{
	if (!hint.state.armed || !plat_resident_has_picture() || plat_resident_stop_asked()) return;
	bool together = zn_seat_now() != ZN_SEAT_OFF || link_state_now() != LINK_OFF || linked_on();
	bool busy = g_nq.n || (int32_t)(plat_now_ms() - g_nq.busy_until) < 0;
	if (!mp_hint_due(&hint.state, plat_resident_started(), plat_resident_multiplayer(), together, busy)) return;
	nq_item it = { .kind = NQ_MULTIPLAYER, .art = TOASTART_PAD, .ms = MP_HINT_MS };
	snprintf(it.key, sizeof it.key, "MENU");
	snprintf(it.head, sizeof it.head, "%s", T(S_MULTIPLAYER_ROW));
	snprintf(it.body, sizeof it.body, "%s", T(S_MULTIPLAYER_HINT));
	nq_push(&g_nq, &it);
}

/* A successful overlay submission is not yet a visible suggestion. */
void multiplayer_hint_submit(bool is_hint)
{
	if (hint.state.armed || hint.state.overlays || hint.state.visible || is_hint)
		mp_hint_submit(&hint.state, is_hint);
}

void multiplayer_hint_ack(bool ok)
{
	if (!hint.state.overlays) return;
	if (!mp_hint_ack(&hint.state, ok, plat_now_ms())) return;
#ifdef ZYPEROS_DESK
	desk_note_multiplayer_hint();
#endif
}

bool multiplayer_hint_focus(void)
{
	return mp_hint_take_focus(&hint.state, plat_now_ms());
}
