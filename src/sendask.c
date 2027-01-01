/* The paths of a send for an app, by the app's own view. See sendask.h. */
#include "sendask.h"
#include "cardask.h"

#include "cardown.h"
#include "zyrun.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

const char *sendask_text(enum sendask why)
{
	switch (why) {
	case SENDASK_OK: return "taken";
	case SENDASK_PLACE: return "a path under no card as the app has it";
	case SENDASK_NAME: return "a path with a step back, an empty step or a hidden name, or a list that is not whole";
	case SENDASK_OWN: return "the system's own folder";
	case SENDASK_LINK: return "a link, or no plain file and no folder";
	case SENDASK_GONE: return "not there";
	case SENDASK_LONG: return "too long";
	case SENDASK_MANY: return "more than one send takes";
	case SENDASK_CLOSED: return "closed to the app by its mode";
	}
	return "no such reason";
}

/* Whether `seen` is under `card` as the app has it; with yes, what follows
 * the card's own name, from its slash on ("" for the card itself) */
static bool under(const char *seen, const char *card, const char **rest)
{
	const size_t n = strlen(card);

	if (strncmp(seen, card, n) != 0 || (seen[n] != '/' && seen[n] != '\0')) return false;
	*rest = seen + n;
	return true;
}

enum sendask sendask_map(const char *seen, int *card, const char **rel)
{
	const char *rest, *p;
	char first[256];
	size_t len;
	int step = 0;

	if (!seen) return SENDASK_PLACE;
	/* The second card's name starts as the first one's does: asked first */
	if (under(seen, ZYRUN_CARD2, &rest)) *card = 2;
	else if (under(seen, ZYRUN_CARD, &rest)) *card = 1;
	else return SENDASK_PLACE;
	/* `rest` begins with the slash after the card's name */
	if (strlen(rest) > SENDASK_PATH_MOST + 1) return SENDASK_LONG;
	/* A card's own top is no file and no folder of it */
	if (!rest[0] || !rest[1]) return SENDASK_PLACE;
	*rel = rest + 1;
	for (p = *rel; ; step++) {
		len = strcspn(p, "/");
		if (!len || (len == 1 && p[0] == '.') || (len == 2 && p[0] == '.' && p[1] == '.')) return SENDASK_NAME;
		/* What the sender refuses by a name's form: said here, with no page */
		if (len > 255) return SENDASK_LONG;
		if (p[len - 1] == ' ' || p[len - 1] == '.' || memchr(p, '\\', len)) return SENDASK_NAME;
		if (!step) {
			/* The top's name: what no send takes from a card's top */
			memcpy(first, p, len);
			first[len] = '\0';
			if (!cardown_sent(first)) return SENDASK_OWN;
		} else if (p[0] == '.') {
			return SENDASK_NAME;
		}
		p += len;
		if (!*p) break;
		p++;
		if (!*p) return SENDASK_NAME;   /* a slash at the end */
	}
	return SENDASK_OK;
}

int sendask_listed(int dir, const char *asked, char listed[256])
{
	struct dirent *e;
	int twins = 0, fd = dup(dir);
	DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
	bool same = false;

	listed[0] = '\0';
	if (!d) {
		if (fd >= 0) close(fd);
		return -1;
	}
	rewinddir(d);
	errno = 0;
	while ((e = readdir(d))) {
		if (strlen(e->d_name) > 255 || !cardown_same(e->d_name, asked)) continue;
		if (strcmp(e->d_name, asked) == 0) {
			same = true;
			snprintf(listed, 256, "%s", asked);
			break;
		}
		twins++;
		snprintf(listed, 256, "%s", e->d_name);
	}
	/* A list that ended with an error is no list to go by */
	if (!same && errno) twins = -1;
	closedir(d);
	if (same) return 1;
	if (twins != 1) listed[0] = '\0';
	return twins < 0 ? -1 : twins > 1 ? 2 : twins;
}

/* The answer for an open or a look that failed */
static enum sendask failed(int e)
{
	return e == ENOENT ? SENDASK_GONE : e == ENAMETOOLONG ? SENDASK_LONG : e == EACCES ? SENDASK_CLOSED : SENDASK_LINK;
}

bool sendask_open_to_app(const struct stat *st)
{
	const mode_t need = S_ISDIR(st->st_mode) ? 05 : 04;
	const mode_t has = st->st_uid == 0 ? st->st_mode >> 6 : st->st_gid == 0 ? st->st_mode >> 3 : st->st_mode;

	return (has & need) == need;
}

enum sendask sendask_walk(int top, const char *rel, char *as_listed, size_t cap)
{
	enum sendask why = SENDASK_OK;
	char name[256], listed[256];
	struct stat st;
	const char *p = rel;
	size_t used = 0;
	int at = dup(top), step;

	if (as_listed && cap) as_listed[0] = '\0';
	if (at < 0) return SENDASK_GONE;
	for (step = 0; why == SENDASK_OK; step++) {
		const size_t len = strcspn(p, "/");
		const bool last = !p[len];
		int next, r;

		if (!len || len >= sizeof name) { why = len ? SENDASK_LONG : SENDASK_NAME; break; }
		memcpy(name, p, len);
		name[len] = '\0';
		/* The name as its folder lists it, or it is not there: a name only
		 * the card's driver would find is no name here */
		r = sendask_listed(at, name, listed);
		if (r != 1) { why = r == 2 ? SENDASK_NAME : SENDASK_GONE; break; }
		/* Judged in the list's spelling: the top's own rule, a dot below it */
		if (step ? listed[0] == '.' : !cardown_sent(listed)) { why = step ? SENDASK_NAME : SENDASK_OWN; break; }
		if (fstatat(at, listed, &st, AT_SYMLINK_NOFOLLOW) != 0) { why = failed(errno); break; }
		if (as_listed) {
			const int put = snprintf(as_listed + used, cap - used, "%s%s", step ? "/" : "", listed);

			if (put < 0 || (size_t)put >= cap - used) { why = SENDASK_LONG; break; }
			used += (size_t)put;
		}
		if (last) {
			if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) why = SENDASK_LINK;
			else if (!sendask_open_to_app(&st)) why = SENDASK_CLOSED;
			break;
		}
		if (!S_ISDIR(st.st_mode)) { why = SENDASK_LINK; break; }
		if (!sendask_open_to_app(&st)) { why = SENDASK_CLOSED; break; }
		/* No link is gone through: a name made one since the look is refused here */
		next = openat(at, listed, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if (next < 0) { why = failed(errno); break; }
		close(at);
		at = next;
		p += len + 1;
	}
	close(at);
	if (why != SENDASK_OK && as_listed && cap) as_listed[0] = '\0';
	return why;
}

int sendask_list(const char *bytes, size_t len, const char *root1, const char *root2, char *out, size_t cap,
                 size_t *out_len, enum sendask *why)
{
	size_t at, used = 0;
	int n = 0;

	*out_len = 0;
	*why = SENDASK_PLACE;
	if (!bytes || !len) return 0;
	/* Whole: a zero byte ends its last path */
	*why = SENDASK_NAME;
	if (bytes[len - 1] != '\0') return 0;
	for (at = 0; at < len; at += strlen(bytes + at) + 1) n++;
	*why = SENDASK_MANY;
	if (n > SENDASK_MOST) return 0;
	for (at = 0; at < len; at += strlen(bytes + at) + 1) {
		char listed[SENDASK_PATH_MOST + 1];
		const char *rel, *root;
		int card, top, put;

		if ((*why = sendask_map(bytes + at, &card, &rel)) != SENDASK_OK) return 0;
		root = card == 2 ? root2 : root1;
		*why = SENDASK_GONE;
		if (!root || (top = open(root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)) < 0) return 0;
		*why = sendask_walk(top, rel, listed, sizeof listed);
		close(top);
		if (*why != SENDASK_OK) return 0;
		*why = SENDASK_LONG;
		put = snprintf(out + used, cap - used, "%s/%s", root, listed);
		if (put < 0 || (size_t)put >= cap - used) {
			if (cap) out[0] = '\0';
			return 0;
		}
		used += (size_t)put + 1;
	}
	*why = SENDASK_OK;
	*out_len = used;
	return n;
}

void sendgate_init(struct sendgate *g)
{
	g->asked = g->any = false;
	g->ended = 0;
}

bool sendgate_take(struct sendgate *g, long now)
{
	if (g->asked || (g->any && now - g->ended < SENDGATE_GAP_MS)) return false;
	g->asked = true;
	return true;
}

long sendgate_left(const struct sendgate *g, long now)
{
	const long left = g->any ? SENDGATE_GAP_MS - (now - g->ended) : 0;

	return left > 0 ? left > SENDGATE_GAP_MS ? SENDGATE_GAP_MS : left : 0;
}

void sendgate_end(struct sendgate *g, long now)
{
	g->asked = false;
	g->any = true;
	g->ended = now;
}

_Static_assert(CARDASK_SEND_PATH_MAX == SENDASK_SEEN_MOST && CARDASK_SEND_MOST == SENDASK_MOST &&
               sizeof ZYRUN_CARD2 - 1 + 1 == SENDASK_SEEN_MOST - SENDASK_PATH_MOST && sizeof ZYRUN_CARD <= sizeof ZYRUN_CARD2,
               "a record of a list holds what a list may have: the longest path under a card, behind the longer card's name");

void sendask_got_init(struct sendask_got *g)
{
	g->len = 0;
	g->n = 0;
	g->over = false;
	g->id = 0;
}

void sendask_got_add(struct sendask_got *g, unsigned id, const char *path)
{
	const size_t n = strlen(path);

	if (id != g->id) {
		sendask_got_init(g);
		g->id = id;
	}
	if (g->n >= SENDASK_MOST || !n || n > SENDASK_SEEN_MOST) {
		g->over = true;
		return;
	}
	memcpy(g->bytes + g->len, path, n + 1);
	g->len += n + 1;
	g->n++;
}

enum sendask sendask_got_whole(const struct sendask_got *g, unsigned id, int said)
{
	if (!id || id != g->id) return SENDASK_GONE;
	if (g->over) return SENDASK_MANY;
	return said >= 1 && said == g->n ? SENDASK_OK : SENDASK_GONE;
}
