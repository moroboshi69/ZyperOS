/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-sdk's run of the network example's fetch alone, for the
 * thread and the address sanitizers: sdk/examples/network/main.c as it is,
 * with no SDL and no libzyper in the build (a stand-in SDL.h of the
 * check's, and the calls of libzyper it names as stand-ins here), so the
 * two threads of a fetch are all that runs.
 *
 * A fetch belongs to its thread, to the app, or was left by the app, and
 * changes hands with one exchange. This drives the three ways it can go,
 * hundreds of times at other moments each, against two places on this
 * computer: one that takes a connection and never answers, and one where
 * nothing listens.
 *
 *   left while it waits      the app gives the fetch away; the thread sees
 *                            it and frees it
 *   left as it ends          the app's exchange and the thread's meet: one
 *                            wins, and the fetch is freed once, by its owner
 *   taken as a result        the thread says done; the app joins it, reads
 *                            the result and frees it
 *
 * A read of a fetch that was given away, by either side, is a race with its
 * being freed, which the thread sanitizer says, and a use after free, which
 * the address sanitizer says. Either ends the run with a status that is
 * not 0. */
/* EXAMPLE: another copy of the file, for whoever wants to see the
 * sanitizers find a fault put into one */
#ifndef EXAMPLE
#define EXAMPLE "../sdk/examples/network/main.c"
#endif
#define main example_main
#include EXAMPLE
#undef main

#include <arpa/inet.h>
#include <netinet/in.h>
#include <time.h>

/* ---- What the example names of SDL and of libzyper ---- */

Uint32 SDL_GetTicks(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (Uint32)((long long)t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

int SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 red, Uint8 g, Uint8 b, Uint8 a)
{
	(void)r, (void)red, (void)g, (void)b, (void)a;
	return 0;
}

int SDL_RenderClear(SDL_Renderer *r)
{
	(void)r;
	return 0;
}

/* A network is there: every fetch starts */
zy_net_state zy_net(zy_app *app)
{
	(void)app;
	return ZY_NET_UP;
}

bool zy_net_wanted(zy_app *app, bool wanted)
{
	(void)app, (void)wanted;
	return true;
}

static int marks;

zy_app *zy_open(const zy_config *config) { (void)config; return NULL; }
void zy_close(zy_app *app) { (void)app; }
bool zy_poll(zy_app *app, zy_event *event) { (void)app, (void)event; return false; }
void zy_present(zy_app *app) { (void)app; }
bool zy_allowed(zy_app *app, const char *what) { (void)app, (void)what; return true; }
void zy_sound(zy_app *app, zy_sound_id sound) { (void)app, (void)sound; }
unsigned zy_time(zy_app *app) { (void)app; return 0; }
void zy_mark(zy_app *app, const char *name) { (void)app, (void)name; marks++; }
bool zy_load(zy_app *app, const char *name, void *bytes, size_t room, size_t *n) { (void)app, (void)name, (void)bytes, (void)room, (void)n; return false; }
bool zy_save(zy_app *app, const char *name, const void *bytes, size_t n) { (void)app, (void)name, (void)bytes, (void)n; return true; }
const char *zy_tr(zy_app *app, const char *key) { (void)app; return key; }
const char *zy_details_word(zy_app *app) { (void)app; return "Details"; }
const zy_theme *zy_theme_of(zy_app *app) { static const zy_theme theme; (void)app; return &theme; }
const zy_screen *zy_screen_of(zy_app *app) { static const zy_screen screen; (void)app; return &screen; }
struct SDL_Renderer *zy_renderer(zy_app *app) { (void)app; return NULL; }
void zy_statusbar(zy_app *app) { (void)app; }
bool zy_text_size(zy_app *app, zy_text_role role, const char *utf8, int *w, int *h) { (void)app, (void)role, (void)utf8, (void)w, (void)h; return false; }
int zy_text(zy_app *app, zy_text_role role, int x, int y, zy_color color, const char *utf8) { (void)app, (void)role, (void)x, (void)y, (void)color, (void)utf8; return 0; }
int zy_text_fit(zy_app *app, zy_text_role role, int x, int y, int w, zy_color color, const char *utf8, int mode) { (void)app, (void)role, (void)x, (void)y, (void)w, (void)color, (void)utf8, (void)mode; return 0; }
int zy_text_box(zy_app *app, zy_text_role role, int x, int y, int w, unsigned flags, zy_color color, const char *utf8) { (void)app, (void)role, (void)x, (void)y, (void)w, (void)flags, (void)color, (void)utf8; return 0; }
int zy_text_lines(zy_app *app, zy_text_role role, int x, int y, int w, int most_lines, unsigned flags, zy_color color, const char *utf8) { (void)app, (void)role, (void)x, (void)y, (void)w, (void)most_lines, (void)flags, (void)color, (void)utf8; return 0; }
int zy_legend(zy_app *app, const zy_hint *hints, int n) { (void)app, (void)hints, (void)n; return 0; }
void zy_ring(zy_app *app, int cx, int cy, int r, int width, float from, float to, zy_color color) { (void)app, (void)cx, (void)cy, (void)r, (void)width, (void)from, (void)to, (void)color; }
void zy_fill_round(zy_app *app, int x, int y, int w, int h, int radius, zy_color color) { (void)app, (void)x, (void)y, (void)w, (void)h, (void)radius, (void)color; }
int zy_details(zy_app *app, const zy_details_menu *menu) { (void)app, (void)menu; return ZY_DETAILS_CLOSED; }
bool zy_type(zy_app *app, const zy_typing *typing) { (void)app, (void)typing; return false; }

/* ---- The run ---- */

static int fails;

#define OK(cond, ...) do { \
	if (cond) { printf("  ok   "); } else { printf("  FAIL "); fails++; } \
	printf(__VA_ARGS__); printf("\n"); \
} while (0)

/* A place on this computer, its port into *port: one that listens and
 * never takes a connection off its queue, so a request to it is never
 * answered; or, closed again at once, one where nothing listens */
static int place(int *port, bool listening)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr = { htonl(INADDR_LOOPBACK) } };
	socklen_t n = sizeof a;
	const int fd = socket(AF_INET, SOCK_STREAM, 0);

	if (fd < 0 || bind(fd, (struct sockaddr *)&a, sizeof a) != 0 || getsockname(fd, (struct sockaddr *)&a, &n) != 0 ||
	    listen(fd, 64) != 0) {
		perror("a place to fetch from");
		exit(2);
	}
	*port = ntohs(a.sin_port);
	if (listening) return fd;
	close(fd);
	return -1;
}

static void pause_us(long us)
{
	const struct timespec t = { us / 1000000, us % 1000000 * 1000 };

	nanosleep(&t, NULL);
}

int main(void)
{
	enum { ROUNDS = 200, TAKEN = 20 };
	struct state st = { .at = IDLE };
	/* The stand-ins look into no app */
	zy_app *const app = NULL;
	int silent, nobody, listener, i, started = 0, taken = 0, as_said = 0, waited;

	listener = place(&silent, true);
	place(&nobody, false);

	/* Left while it waits: at once, and up to 3 ms in, through its
	 * connecting, its request and its wait for the answer */
	snprintf(st.address, sizeof st.address, "http://127.0.0.1:%d/", silent);
	for (i = 0; i < ROUNDS; i++) {
		fetch_start(app, &st);
		if (st.job) started++;
		pause_us(i * 37 % 3000);
		fetch_stop(&st);
	}
	OK(started == ROUNDS && !st.job && st.at == IDLE,
	   "%d fetches from a place that never answers, each left after another wait of up to 3 ms: the app gives each away and "
	   "reads nothing of it after", started);

	/* Left as it ends: nothing listens, so the thread is done in a moment,
	 * and the app's exchange meets the thread's */
	snprintf(st.address, sizeof st.address, "http://127.0.0.1:%d/", nobody);
	for (i = started = 0; i < ROUNDS; i++) {
		fetch_start(app, &st);
		if (st.job) started++;
		pause_us(i * 13 % 400);
		fetch_stop(&st);
	}
	OK(started == ROUNDS && !st.job && marks == 0,
	   "%d fetches that end by themselves, each left within 400 us of its start: whichever exchange wins, the fetch is "
	   "freed once, by its owner", started);

	/* Taken as a result: the app looks once a round, as its loop does */
	for (i = 0; i < TAKEN; i++) {
		fetch_start(app, &st);
		for (waited = 0; st.job && waited < 20000; waited++) {
			fetch_look(app, &st);
			pause_us(100);
		}
		if (!st.job) taken++;
		if (st.at == NOT_THERE) as_said++;
	}
	OK(taken == TAKEN && as_said == TAKEN && marks == TAKEN,
	   "%d fetches taken as a result, each joined, read (\"Nothing answers\": %d) and freed by the app, and marked for a "
	   "script", taken, as_said);

	/* Every thread that was let go sees it within a piece, and ends */
	pause_us((PIECE_MS + 400) * 1000L);
	close(listener);
	if (fails) printf("the fetch: %d failed\n", fails);
	return fails ? 1 : 0;
}
