/* SPDX-License-Identifier: MIT */
/* Files and folders of the card sent to another handheld, for an app.
 *
 * An app sends nothing itself. It names what it reads on a card, and the
 * system stops it as MENU's menu does, shows its own pages (which handheld,
 * who asks and what would go, the page while they move), and continues it.
 * What came of it is one event. The player picks the handheld and the other
 * one says yes on the system's pages, so this needs no permission of its
 * own beside the card's.
 *
 * Here: what the library judges at once (the permission, how many, where
 * each path is), and the stand-in on a computer, where the env ZY_SEND
 * says the end. On a handheld the request goes to the system; that way is
 * the system's to open (ZY_SEND says so there), and until it does
 * zy_send_can says no. */
#include "internal.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

/* The end the stand-in gives, from the env ZY_SEND: 1 with it in *end */
static bool said(zy_send_result *end)
{
	static const struct { const char *word; zy_send_result end; } ENDS[] = {
		{ "sent", ZY_SEND_SENT }, { "part", ZY_SEND_PART }, { "none", ZY_SEND_NONE }, { "refused", ZY_SEND_REFUSED },
	};
	const char *env = getenv("ZY_SEND");
	size_t i;

	for (i = 0; env && i < sizeof ENDS / sizeof *ENDS; i++)
		if (strcmp(env, ENDS[i].word) == 0) {
			if (end) *end = ENDS[i].end;
			return true;
		}
	return false;
}

/* On a handheld: the system takes a send from an app (it says so with
 * ZY_SEND=ask), over the pipes it gave the app for the card */
static bool asks(void)
{
	const char *env = getenv("ZY_SEND"), *ask = getenv("ZY_CARD_ASK"), *answer = getenv("ZY_CARD_SAID");

	return env && strcmp(env, "ask") == 0 && ask && *ask && answer && *answer;
}

bool zy_send_can(zy_app *app)
{
	return app && zy_allowed(app, "card") && (said(NULL) || asks());
}

/* Whether `path` is a file or a folder under the card `top` that the
 * system would take for a send, as far as a computer can say it: below the
 * top, no step back, no hidden name, none of the system's own at the top,
 * nothing the sender refuses by a name's form, and there, each step no
 * link. The handheld's own rule is src/sendask.h; this stand-in says no to
 * the same paths, so an app's wrong path shows on a computer too. */
static bool under(zy_app *app, const char *path, const char *top)
{
	static const char *const never[] = { "Emulators", "Save States" };
	const size_t n = top ? strlen(top) : 0;
	char walked[1200], first[256];
	struct stat st;
	const char *p;
	size_t i;
	int step;

	if (!n || strncmp(path, top, n) != 0 || strlen(path) >= sizeof walked) return false;
	p = path + n;
	if (top[n - 1] != '/') {
		if (*p != '/') return false;
		p++;
	}
	if (!*p || strlen(p) > 511) return false;
	for (step = 0; *p; step++) {
		const size_t len = strcspn(p, "/");

		if (!len || len > 255 || p[0] == '.' || p[len - 1] == ' ' || p[len - 1] == '.' || memchr(p, '\\', len)) return false;
		if (!step) {
			memcpy(first, p, len);
			first[len] = '\0';
			if (zy_card_top_kind(app, first) == ZY_TOP_HIDDEN || strncasecmp(first, "zyperos-", 8) == 0) return false;
			for (i = 0; i < sizeof never / sizeof *never; i++)
				if (strcasecmp(first, never[i]) == 0) return false;
		}
		p += len;
		/* Where it is: there, and no link on the way or at its end */
		memcpy(walked, path, (size_t)(p - path));
		walked[p - path] = '\0';
		if (lstat(walked, &st) != 0 || (!S_ISDIR(st.st_mode) && (*p || !S_ISREG(st.st_mode)))) return false;
		if (*p == '/' && !p[1]) return false;
		if (*p == '/') p++;
	}
	return true;
}

unsigned zy_send(zy_app *app, const char *const *paths, int n)
{
	zy_send_result end = ZY_SEND_REFUSED;
	int i;

	if (!app) return 0;
	if (!zy_send_can(app)) {
		zy__refuse(zy_allowed(app, "card") ? "this system sends nothing for an app (zy_send_can)" :
		           "the app is not allowed the card (asks card in its manifest, and the player's yes)");
		return 0;
	}
	if (!paths || n < 1) {
		zy__refuse("a send names one file or folder at least");
		return 0;
	}
	if (app->send.id) {
		zy__refuse("a send is still asked: its ZY_EV_SEND_DONE has not come");
		return 0;
	}
	/* On a computer the env says the end. On a handheld the system does,
	 * unless the library refuses here what the system would refuse too. */
	if (!said(&end) && asks()) end = ZY_SEND_SENT;
	/* What the system would refuse with no page, refused here the same way:
	 * too many, or one that is no file or folder of a card */
	if (n > ZY_SEND_MOST) end = ZY_SEND_REFUSED;
	for (i = 0; i < n && i < ZY_SEND_MOST; i++)
		if (!paths[i] || (!under(app, paths[i], zy_dir(app, ZY_DIR_CARD)) && !under(app, paths[i], zy_dir(app, ZY_DIR_CARD2))))
			end = ZY_SEND_REFUSED;
	app->send.asked = false;
	if (asks() && end != ZY_SEND_REFUSED) {
		/* The system judges the paths again, by its own rule, and shows
		 * its pages; its answer is the end */
		if (!zy__card_send(app, paths, n)) return 0;
		app->send.asked = true;
	}
	if (!++app->send.next) app->send.next = 1;
	app->send.id = app->send.next;
	app->send.end = end;
	app->send.told = false;
	return app->send.id;
}

/* Once a round of zy_poll: whether a send's end is to be told now. Never in
 * the round the call was made in: the event is pushed here, at the next. */
bool zy__send_tick(zy_app *app)
{
	/* One that is with the system has its end from the system (card.c) */
	if (!app->send.id || app->send.told || app->modals || app->send.asked) return false;
	app->send.told = true;
	return true;
}

/* The event's number and end, as it is given; the request is over */
bool zy__send_take(zy_app *app, unsigned *id, zy_send_result *end)
{
	if (!app->send.id || !app->send.told) return false;
	*id = app->send.id;
	*end = app->send.end;
	app->send.id = 0;
	app->send.asked = false;
	return true;
}

const char *zy_send_result_text(zy_send_result end)
{
	switch (end) {
	case ZY_SEND_SENT: return "all of it went";
	case ZY_SEND_PART: return "it stopped, and a part went";
	case ZY_SEND_NONE: return "nothing went: the player left, or the other handheld said no";
	case ZY_SEND_REFUSED: return "refused: the system sends none of it";
	}
	return "no such end";
}
