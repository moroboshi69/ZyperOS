/* SPDX-License-Identifier: GPL-3.0-only */
/* Can a build talk to ScreenScraper, and does an account survive a restart?
 *
 *     make check-ss
 *
 * Built twice, and both run whole on any computer. Without a developer pair
 * (tools/ss-check/none), a supported build: ScreenScraper says it is
 * unavailable, which every caller falls back to libretro on, and nothing is
 * asked of anyone. With one (tools/ss-check/pair): the sign-in, the account
 * read back after a restart, and the lookups. That pair is made up and is this
 * check's alone; tools/ss-pair-check.sh holds every other build away from it.
 *
 * No network, and never the real service: curl is all there is between
 * src/ss.c and the network, and this check is its own curl, as
 * tools/signin-check.c is. src/net.c is read in here whole with this binary
 * for its only curl. Run as curl, with -K and a config, it plays the server:
 * it reads what the request carries, refuses an address, a developer pair or
 * an account that is not the one it knows, and answers a checksum or a name.
 * `make ss-live` asks the real one, by hand.
 *
 * Links src/ss.c, src/ssfetch.c, src/db.c and src/rajson.c, and NOT SDL.
 */
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/stat.h>

#include "../src/ss.h"

#include "../src/db.h"
#include "../src/i18n.h"
#include "../src/net.h"
#include "../src/ssfetch.h"
#include "ss_creds.h"

#ifndef SS_CHECK_PAIR
#error "build with -DSS_CHECK_PAIR=0 or 1 (the Makefile does)"
#endif

/* ---- src/net.c, with this binary for its only curl ----------------------- */

/* realpath() writes up to PATH_MAX bytes (tools/signin-check.c) */
static char g_self[PATH_MAX];
static bool g_online = true;

#define NET_CURL_BINARIES g_self
#define net_online net_online_of_this_computer
#include "../src/net.c"
#undef net_online

/* What the step says, so a computer with no network runs this as well */
bool net_online(void) { return g_online; }

static int fails;

static void ck(int cond, const char *what)
{
	if (!cond) { printf("  FAIL %s\n", what); fails++; }
}

/* This run's databases, named for the process: two runs at once never share
 * them. Set in main. */
static char DEV[64], LIB[64], XOUT[64], ASKED[64];

static void scrub(void)
{
	const char *suffix[] = { "", "-wal", "-shm" };
	char p[256];
	size_t i;

	for (i = 0; i < sizeof suffix / sizeof suffix[0]; i++) {
		snprintf(p, sizeof p, "%s%s", DEV, suffix[i]); unlink(p);
		snprintf(p, sizeof p, "%s%s", LIB, suffix[i]); unlink(p);
	}
}

/* ---- reading a reply, with no network in sight -------------------------- */

/* Not a captured reply: a written one.
 *
 * A real jeuInfos answer is 40 KB of ScreenScraper's own text, which is not
 * ours to keep in this repository, and it would pin one game rather than the
 * SHAPES that are worth pinning - a name in four regions, a synopsis in five
 * languages, a genre list where only some entries are English, and eleven
 * media of which two are the cover. Each of those is a decision this file
 * makes and a place it could quietly make the wrong one. `make ss-live` is
 * what holds this against the real thing. */
static const char *FIXTURE =
"{\"response\":{"
" \"ssuser\":{\"id\":\"someone\",\"maxthreads\":\"1\","
"            \"requeststoday\":\"20\",\"maxrequestsperday\":\"20000\"},"
" \"jeu\":{"
" \"noms\":[{\"region\":\"jp\",\"text\":\"Rokudenashi Blues\"},"
"           {\"region\":\"us\",\"text\":\"Good For Nothing Blues 2\"},"
"           {\"region\":\"eu\",\"text\":\"Nothing Blues\"}],"
" \"dates\":[{\"region\":\"jp\",\"text\":\"1993-03-05\"},"
"            {\"region\":\"us\",\"text\":\"1994-11-22\"}],"
" \"editeur\":{\"text\":\"Banpresto\"},"
" \"developpeur\":{\"text\":\"Nova\"},"
" \"joueurs\":{\"text\":\"1-2\"},"
" \"note\":{\"text\":\"14\"},"
" \"classifications\":[{\"type\":\"PEGI\",\"text\":\"12\"},"
"                      {\"type\":\"ESRB\",\"text\":\"T\"}],"
" \"genres\":[{\"noms\":[{\"langue\":\"fr\",\"text\":\"Combat\"},"
"                        {\"langue\":\"en\",\"text\":\"Fighting\"}]},"
"            {\"noms\":[{\"langue\":\"en\",\"text\":\"Beat em Up\"}]}],"
" \"synopsis\":[{\"langue\":\"fr\",\"text\":\"Un jeu de combat.\"},"
"              {\"langue\":\"en\",\"text\":\"Taison says &quot;hello&quot; with his fists.\\n\\nThen he says it again.\"}],"
" \"medias\":[{\"type\":\"wheel\",\"region\":\"us\",\"url\":\"https://x/wheel\"},"
"            {\"type\":\"box-2D\",\"region\":\"jp\",\"url\":\"https://x/box-jp\"},"
"            {\"type\":\"box-3D\",\"region\":\"us\",\"url\":\"https://x/box3d\"},"
"            {\"type\":\"box-2D\",\"region\":\"us\",\"url\":\"https://x/box-us\"},"
"            {\"type\":\"video\",\"url\":\"https://x/video-big\"},"
"            {\"type\":\"video-normalized\",\"url\":\"https://x/video-small\",\"size\":\"2400000\"},"
"            {\"type\":\"box-2D\",\"region\":\"wor\",\"url\":\"https://x/box-wor\"},"
"            {\"type\":\"box-2D\",\"region\":\"eu\",\"url\":\"https://x/box-eu\"},"
"            {\"type\":\"sstitle\",\"region\":\"jp\",\"url\":\"https://x/title-jp\"},"
"            {\"type\":\"sstitle\",\"region\":\"wor\",\"url\":\"https://x/title-wor\"},"
"            {\"type\":\"ss\",\"url\":\"https://x/shot\"},"
"            {\"type\":\"box-2D-back\",\"region\":\"us\",\"url\":\"https://x/back\"}]"
"}}}";

static void reads_a_reply(void)
{
	ss_result r;

	printf("reading a reply:\n");
	ck(ss_parse(FIXTURE, strlen(FIXTURE), "Good For Nothing Blues 2 (USA).zip", &r),
	   "it parses");
	ck(r.found, "and says the game is known");
	ck(!strcmp(r.name, "Good For Nothing Blues 2"), "the US name is preferred");
	ck(r.name_ok, "and the file's number agrees with it");
	ck(!strcmp(r.meta.title, r.name), "the validated regional name is stored as the title");
	ck(!strcmp(r.meta.year, "1994"), "the US date wins, and only its year is kept");
	ck(!strcmp(r.meta.publisher, "Banpresto"), "publisher");
	ck(!strcmp(r.meta.developer, "Nova"), "developer");
	ck(!strcmp(r.meta.players, "1-2"), "players");
	ck(!strcmp(r.meta.note, "14"), "their score");
	ck(!strcmp(r.meta.esrb, "T"), "the ESRB rating, not the PEGI one beside it");
	ck(!strcmp(r.meta.genres, "Fighting,Beat em Up"), "English genres only, joined");
	ck(strstr(r.meta.synopsis, "\"hello\"") != NULL, "&quot; is decoded");
	ck(strstr(r.meta.synopsis, "Un jeu") == NULL, "and the French one is not taken");
	ck(strstr(r.meta.synopsis, "\n\n") != NULL, "the paragraph break survives");
	ck(!strcmp(r.art, "https://x/box-us"), "the US box-2D is the cover");
	ck(!strcmp(r.art_region, "us"), "and it says which region that is");
	ck(!strcmp(r.video, "https://x/video-small"), "the snap is the normalized video, not the big one");
	ck(r.video_size == 2400000, "and its size, as the reply writes it, a string");
	/* What Cover and Video offers (DESIGN.md 11.34): the box in three
	 * regions, the shelf's order, then one of each other kind */
	ck(r.nmedia == 6, "six pictures that could be a cover");
	ck(r.nmedia == 6 && r.media[0].kind == SSM_BOX && !strcmp(r.media[0].region, "us") &&
	   !strcmp(r.media[0].url, "https://x/box-us"), "the shelf's own cover first");
	ck(r.nmedia == 6 && r.media[1].kind == SSM_BOX && !strcmp(r.media[1].region, "wor") &&
	   r.media[2].kind == SSM_BOX && !strcmp(r.media[2].region, "eu"),
	   "then the next two regions in art_of's order; Japan's, fourth, is left out");
	ck(r.nmedia == 6 && r.media[3].kind == SSM_BOX3D && !strcmp(r.media[3].region, "us"), "then the 3D box");
	ck(r.nmedia == 6 && r.media[4].kind == SSM_TITLE && !strcmp(r.media[4].region, "wor"),
	   "then the title screen in the better region");
	ck(r.nmedia == 6 && r.media[5].kind == SSM_SHOT && !strcmp(r.media[5].url, "https://x/shot"),
	   "then a screenshot with no region");
	for (int i = 0; i < r.nmedia; i++)
		ck(strcmp(r.media[i].url, "https://x/wheel") && strcmp(r.media[i].url, "https://x/back"),
		   "never the logo or the back of the box");
	{
		char sized[600];

		ck(ss_media_sized("https://x/m.php?a=1", 256, sized, sizeof sized) &&
		   !strcmp(sized, "https://x/m.php?a=1&maxwidth=256&maxheight=256"), "a small copy asked by size");
		ck(ss_media_sized("https://x/m", 512, sized, sizeof sized) &&
		   !strcmp(sized, "https://x/m?maxwidth=512&maxheight=512"), "with the query begun where there is none");
		ck(!ss_media_sized("https://x/m", 512, sized, 10), "and refused where it would be cut");
	}
	/* The account's counters, which a bulk run stops on. They arrive as
	 * STRINGS, and js_int answers 0 for a string - which would read as a
	 * fresh quota on every reply, so the run would never stop. */
	ck(r.used_today == 20 && r.max_today == 20000,
	   "the account's day is read off the same reply, strings and all");

	/* A reply about a different game, which is the case the whole check
	 * exists for: 4 of this card's 1,708 games get one. */
	ck(ss_parse(FIXTURE, strlen(FIXTURE), "Good For Nothing Blues 3 (USA).zip", &r),
	   "a reply about another game still parses");
	ck(r.found && !r.name_ok, "and is flagged rather than dropped");
	ck(!r.meta.title[0], "a rejected reply supplies no display title");
}

/* The nine the whole card flagged, settled by reading each ROM's own header.
 * Four were genuinely another game; five were the right game under a romanized
 * or regional name. Both kinds are here, because a rule that only ever sees
 * one of them is a rule nobody can tune. */
static void the_name_check(void)
{
	static const struct { const char *file; const char *name; bool ok; } CASE[] = {
		{ "Kid Niki 2 (Japan) (Translated).zip", "Kid Niki - Radical Ninja", false },
		{ "Dragon Quest III (Japan) (Translated).zip", "Dragon Quest 1 And 2", false },
		{ "Shin Megami Tensei II (Japan) (Translated).zip", "Shin Megami Tensei", false },
		{ "Mother 3 (Japan) (Translated).zip", "ZZZ(notgame):#NONGAME", false },
		/* FLAGGED AND RIGHT: the two false alarms this rule accepts paying
		 * for. The romanized title drops the numeral in one, and buries it
		 * inside "GB2" in the other, where it is not a number any more. Both
		 * cost a libretro cover in place of a correct one, which is the cheap
		 * side of the trade - the four above would have put another game's
		 * synopsis on the shelf, where nothing about it looks wrong. */
		{ "Gargoyle's Quest II - The Demon Darkness (Japan) (Translated).zip",
		  "Makai Mura Gaiden - The Demon Darkness", false },
		{ "Pokemon Trading Card Game 2 (Japan) (Translated).zip",
		  "Pokemon Card GB2 - GR Dan Sanjou!", false },
		/* NOT FLAGGED, AND RIGHT, which is the ordinary case: 1,699 of the
		 * card's 1,708 games came through here without comment. */
		{ "Sonic The Hedgehog 2 (World).zip", "Sonic the Hedgehog 2", true },
		{ "Castlevania - Bloodlines (USA).zip", "Vampire Killer", true },
		{ "Samurai Pizza Cats (Japan) (Translated).zip", "Kyatto Ninden Teyandee", true },
		{ "Legend of Zelda, The - A Link to the Past (USA).zip",
		  "The Legend of Zelda: A Link to the Past", true },
		/* A dot in THEIR title is not an extension. This one was cut to
		 * "Super Mario Bros" and lost its 3, on the fresh card 2026-09-26. */
		{ "Super Mario Bros. 3 (USA) (Rev 1).zip", "Super Mario Bros. 3", true },
	};
	size_t i;

	printf("the sequel-number check:\n");
	for (i = 0; i < sizeof CASE / sizeof CASE[0]; i++) {
		const char *names[1] = { CASE[i].name };

		ck(ss_name_ok(CASE[i].file, names, 1) == CASE[i].ok, CASE[i].file);
	}
	/* A game whose name carries no number is not checked at all, because
	 * there is nothing here to check it with. */
	{
		const char *nope[1] = { "Something Else Entirely" };

		ck(ss_name_ok("Contra (USA).zip", nope, 1), "no number means no opinion");
	}
}

static void the_system_ids(void)
{
	printf("the system table:\n");
	ck(ss_system_id("NES") == 3, "NES");
	ck(ss_system_id("Genesis") == 1, "Genesis");
	ck(ss_system_id("TurboGrafx-16") == 31, "TurboGrafx-16, CD games included");
	ck(ss_system_id("Neo Geo Pocket Color") == 82, "Neo Geo Pocket Color");
	ck(ss_system_id("Game Boy Advance") == 12, "Game Boy Advance");
	ck(ss_system_id("Game & Watch") == 52, "Game & Watch, ampersand and all");
	ck(ss_system_id("Arcade") == 75, "Arcade, as MAME");
	ck(ss_system_id("Neo Geo") == 142, "Neo Geo, the cartridge one");
	ck(ss_system_id("Neo Geo CD") == 70, "Neo Geo CD, not Neo Geo");
	ck(ss_system_id("PICO-8") == 234, "PICO-8, hyphen and all");
	ck(ss_system_id("Nintendo 64") == 14, "Nintendo 64, by its folder name");
	ck(ss_system_id("WonderSwan Color") == 46, "WonderSwan Color, not WonderSwan");
	ck(ss_system_id("PlayStation") == 57, "PlayStation, missing until 2026-11-06");
	ck(ss_system_id("Nintendo DS") == 15, "Nintendo DS, missing until 2026-11-06");
	ck(ss_system_id("Dreamcast") == 23, "Dreamcast, missing until 2026-11-06");
	ck(ss_system_id("Ports") == 0, "a folder they have no system for is 0");
	ck(ss_system_id(NULL) == 0, "and no folder at all is survivable");
}

/* A media URL comes from ScreenScraper's reply, and net.c writes it into
 * curl's config. A line break in it would have ended that line and made the
 * rest an option of the reply's own (an output path, a file:// URL), so such
 * a URL is refused before any file is written or any curl is started. */
static void refuses_a_line_break(void)
{
	char out[16];

	printf("a URL from a reply that would break curl's config:\n");
	ck(!net_get_async("https://x/cover.png\nurl = file:///etc/passwd", XOUT, 5),
	   "a newline in a URL is refused");
	ck(!net_get_async("https://x/cover.png\routput = /tmp/x", XOUT, 5),
	   "and a carriage return");
	ck(net_get_hdr_buf("https://x/a\tb", NULL, out, sizeof out, 5) < 0,
	   "and any control character, on the waiting path too");
	ck(net_get_hdr_buf("https://x/", "Authorization: Bearer a\nb", out, sizeof out, 5) < 0,
	   "and a header with a line break");
	ck(net_async_poll() < 0, "and nothing was started");
}

/* ---- the server, played by this binary as curl --------------------------- */

/* The one account it knows. Both halves carry what a query string would cut
 * at or change if either were sent as it is. */
#define USER "tester one&two"
#define PASS "p&ss=w+rd 100%#"
/* The API's address, written again here: a request for any other is refused */
#define API  "https://api.screenscraper.fr/api2/"

#define GUNSTAR_CRC  0x1F3C05A1u
#define KID_NIKI_CRC 0xEFAD8ECEu
#define KID_NIKI     "Kid Niki 2 (Japan) (Translated).zip"

/* A line for each request, in ASKED: its address without the query, then
 * what was wrong with it, "FAIL" first. Never a credential. */
static void say(FILE *f, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vfprintf(f, fmt, ap);
	va_end(ap);
	fputc('\n', f);
}

static int hexv(int c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
	     : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* A parameter of a query string, decoded as a server decodes it */
static bool in_query(const char *q, const char *key, char *out, size_t n)
{
	const size_t k = strlen(key);
	size_t o = 0;

	out[0] = '\0';
	for (; q && *q; q = strchr(q, '&') ? strchr(q, '&') + 1 : NULL) {
		if (strncmp(q, key, k) || q[k] != '=') continue;
		for (q += k + 1; *q && *q != '&' && o + 1 < n; q++) {
			if (*q == '%' && hexv(q[1]) >= 0 && hexv(q[2]) >= 0) {
				out[o++] = (char)(hexv(q[1]) * 16 + hexv(q[2]));
				q += 2;
			} else {
				out[o++] = *q == '+' ? ' ' : *q;
			}
		}
		out[o] = '\0';
		return true;
	}
	return false;
}

/* The quoted value whose line in the config begins with `start`, unescaped
 * as curl reads it */
static bool in_config(const char *cfg, const char *start, char *out, size_t n)
{
	const char *p;
	size_t o = 0;

	out[0] = '\0';
	for (p = cfg; (p = strstr(p, start)); p++)
		if (p == cfg || p[-1] == '\n') break;
	if (!p) return false;
	for (p += strlen(start); *p && *p != '"' && o + 1 < n; p++) {
		if (*p == '\\' && p[1]) p++;
		out[o++] = *p;
	}
	out[o] = '\0';
	return *p == '"';
}

/* What the request says of `key`: a data-urlencode field or the query's */
static void sent(const char *cfg, const char *query, const char *key, char *out, size_t n)
{
	char start[80];

	snprintf(start, sizeof start, "data-urlencode = \"%s=", key);
	if (!in_config(cfg, start, out, n)) in_query(query, key, out, n);
}

/* As curl ends: the body, the config's write-out (a line break and the
 * status, src/net.c's write_config) and the exit, 22 for an HTTP error */
static int answer(int http, const char *body)
{
	if (http == 200) fputs(body, stdout);
	printf("\n%d", http);
	return fflush(stdout) ? 23 : http == 200 ? 0 : 22;
}

static int standin(int argc, char **argv)
{
	static char cfg[8192], url[4096];
	const char *asked = getenv("SS_CHECK_ASKED"), *path, *query;
	char v[256], crc[32], name[256], sys[16];
	FILE *rep = asked ? fopen(asked, "a") : NULL, *f;
	struct stat st;
	bool known;

	if (!rep) return 99;
	if (argc != 3 || strcmp(argv[1], "-qK")) say(rep, "FAIL curl was given %d arguments, not -qK and a config", argc - 1);
	if (lstat(argv[argc - 1], &st) != 0 || !S_ISREG(st.st_mode) || (st.st_mode & 07777) != 0600)
		say(rep, "FAIL the config is not a regular file, 0600");
	if ((f = fopen(argv[argc - 1], "r"))) {
		cfg[fread(cfg, 1, sizeof cfg - 1, f)] = '\0';
		fclose(f);
	}
	if (!in_config(cfg, "url = \"", url, sizeof url) || strncmp(url, API, strlen(API))) {
		say(rep, "FAIL a request that is not for " API);
		fclose(rep);
		return 6;
	}
	path = url + strlen(API);
	query = strchr(path, '?');
	say(rep, "asked %.*s", (int)(query ? (size_t)(query - path) : strlen(path)), path);
	if (query) query++;
	if (!strstr(cfg, "\nfail\n")) say(rep, "FAIL an HTTP error would read as an answer");
	if (strstr(cfg, "\nlocation\n")) say(rep, "FAIL a request with a password follows redirects");

	/* Which software asks: the pair this build was given, and its name */
	sent(cfg, query, "devid", v, sizeof v);
	if (!SS_DEVID[0] || strcmp(v, SS_DEVID)) say(rep, "FAIL devid is not this build's");
	sent(cfg, query, "devpassword", v, sizeof v);
	if (!SS_DEVPASS[0] || strcmp(v, SS_DEVPASS)) say(rep, "FAIL devpassword is not this build's");
	sent(cfg, query, "softname", v, sizeof v);
	if (strcmp(v, "zyperos")) say(rep, "FAIL softname is \"%s\"", v);
	sent(cfg, query, "output", v, sizeof v);
	if (strcmp(v, "json")) say(rep, "FAIL output is \"%s\"", v);

	/* And who: a wrong pair is an HTTP error */
	sent(cfg, query, "ssid", v, sizeof v);
	known = !strcmp(v, USER);
	sent(cfg, query, "sspassword", v, sizeof v);
	known = known && !strcmp(v, PASS);
	sent(cfg, query, "crc", crc, sizeof crc);
	sent(cfg, query, "romnom", name, sizeof name);
	sent(cfg, query, "systemeid", sys, sizeof sys);
	if (crc[0] || name[0]) say(rep, "game sys=%s crc=%s name=%s", sys, crc, name);
	fclose(rep);

	if (!known) return answer(403, "");
	if (!strncmp(path, "ssuserInfos.php", 15)) {
		const char *how = getenv("SS_CHECK_ACCOUNT");

		if (how && !strcmp(how, "silent")) return 28;
		if (how && !strcmp(how, "none"))
			return answer(200, "{\"response\":{\"serveurs\":{}}}");
		return answer(200, "{\"response\":{\"ssuser\":{\"id\":\"tester\",\"maxthreads\":\"1\"}}}");
	}
	if (strncmp(path, "jeuInfos.php?", 13)) return answer(404, "");
	if (!strcmp(sys, "1") && !strcmp(crc, "1F3C05A1") && !strcmp(name, "Gunstar Heroes (USA).zip"))
		return answer(200, "{\"response\":{\"ssuser\":{\"requeststoday\":\"21\",\"maxrequestsperday\":\"20000\"},"
			"\"jeu\":{\"noms\":[{\"region\":\"us\",\"text\":\"Gunstar Heroes\"}],"
			"\"dates\":[{\"region\":\"us\",\"text\":\"1993-09-09\"}],"
			"\"synopsis\":[{\"langue\":\"en\",\"text\":\"Words of our own.\"}],"
			"\"medias\":[{\"type\":\"box-2D\",\"region\":\"us\",\"url\":\"https://x/box\"}]}}}");
	/* A checksum filed under another game, and the name that finds the one
	 * asked for (ssfetch.c's ss_lookup) */
	if (!strcmp(sys, "3") && !strcmp(name, KID_NIKI))
		return answer(200, crc[0]
			? "{\"response\":{\"jeu\":{\"noms\":[{\"region\":\"us\",\"text\":\"Kid Niki - Radical Ninja\"}]}}}"
			: "{\"response\":{\"jeu\":{\"noms\":[{\"region\":\"jp\",\"text\":\"Kaiketsu Yancha Maru 2\"}]}}}");
	return answer(404, "");
}

/* ---- the account and the lookups, asked of it ---------------------------- */

static char g_asked[4096];     /* ASKED's lines since the last look */

/* How many requests went since the last look, what they were left in
 * g_asked; anything the server found wrong fails here */
static int asked(void)
{
	FILE *f = fopen(ASKED, "r");
	char *p;
	int n = 0;

	g_asked[0] = '\0';
	if (f) {
		g_asked[fread(g_asked, 1, sizeof g_asked - 1, f)] = '\0';
		fclose(f);
		unlink(ASKED);
	}
	for (p = g_asked; (p = strstr(p, "asked ")); p++) n++;
	if (strstr(g_asked, "FAIL")) {
		printf("  the server found:\n%s", g_asked);
		fails++;
	}
	return n;
}

/* The words a refusal shows; net.c's own line for the log is not wanted */
static void refused(const char *what, const char *user, const char *pass,
                    const char *want, int requests)
{
	char err[160] = "";
	bool ok = ss_sign_in(user, pass, err, sizeof err);
	int n = asked();

	if (ok || strcmp(err, want) || n != requests) {
		printf("  FAIL %s: %s, \"%s\", %d request(s); wanted \"%s\", %d\n", what,
		       ok ? "signed in" : "refused", err, n, want, requests);
		fails++;
	}
}

static void without_a_pair(void)
{
	ss_result r;
	char q[512];

	printf("a build with no developer pair:\n");
	ck(!ss_have_dev(), "it says it has none");
	refused("a sign-in", USER, PASS, T(S_SS_SIGN_IN_NO_KEY), 0);
	ck(!ss_signed_in(), "nothing is signed in without it");

	/* An account from a build that had one, still on the card */
	ck(db_set_str(db_dev(), "ss.user", USER) && db_set_str(db_dev(), "ss.password", PASS),
	   "an account is on the card");
	ck(!ss_creds_load() && !ss_signed_in(), "and it signs nobody in");
	ck(!ss_auth_query(q, sizeof q) && !q[0], "there is no query to send");
	ck(!ss_lookup("Genesis", "Gunstar Heroes (USA).zip", GUNSTAR_CRC, &r), "a lookup is refused");
	ck(asked() == 0, "and nothing was asked of anyone");
}

static void with_a_pair(void)
{
	char err[160] = "";
	ss_result r;
	struct stat st;

	printf("a build with one, the sign-in:\n");
	ck(ss_have_dev(), "it says it has one");
	ck(!ss_lookup("Genesis", "Gunstar Heroes (USA).zip", GUNSTAR_CRC, &r) && asked() == 0,
	   "with nobody signed in a lookup asks nothing");
	refused("a wrong password", USER, "another", T(S_SS_SIGN_IN_FAILED), 1);
	refused("a user it does not know", "another", PASS, T(S_SS_SIGN_IN_FAILED), 1);
	refused("no password", USER, "", T(S_SS_SIGN_IN_NEED_BOTH), 0);
	setenv("SS_CHECK_ACCOUNT", "silent", 1);
	refused("no answer in its time", USER, PASS, T(S_SS_SIGN_IN_FAILED), 1);
	setenv("SS_CHECK_ACCOUNT", "none", 1);
	refused("an answer with no account in it", USER, PASS, T(S_SS_SIGN_IN_UNKNOWN), 1);
	unsetenv("SS_CHECK_ACCOUNT");
	g_online = false;
	refused("no network", USER, PASS, T(S_SS_SIGN_IN_NO_NETWORK), 0);
	g_online = true;
	ck(!ss_signed_in() && !ss_creds_load(), "none of those signed anyone in or stored anything");

	ck(ss_sign_in(USER, PASS, err, sizeof err), "the right pair signs in");
	ck(asked() == 1 && strstr(g_asked, "asked ssuserInfos.php"), "with one request, for the account's record");
	ck(ss_signed_in() && !strcmp(ss_user(), USER), "under the account that was given");

	/* The point of storing it: a handheld that has been off still knows the
	 * account, because there is no token to ask for again */
	printf("after a restart:\n");
	db_shutdown();
	ss_creds_clear();
	ck(!ss_signed_in(), "nobody is signed in before the database is read");
	ck(db_init(DEV, LIB, NULL), "the database opens again");
	ck(ss_creds_load() && ss_signed_in(), "the account comes back from it");
	ck(!strcmp(ss_user(), USER), "still the same one");
	ck(stat(DEV, &st) == 0 && (st.st_mode & 0777) == 0600, "in a file only its owner reads");
	ck(asked() == 0, "and nothing was asked for that");

	printf("the lookups:\n");
	ck(ss_lookup("Genesis", "Gunstar Heroes (USA).zip", GUNSTAR_CRC, &r) && r.found && r.name_ok,
	   "a checksum finds its game");
	ck(!strcmp(r.name, "Gunstar Heroes") && !strcmp(r.meta.year, "1993") &&
	   !strcmp(r.meta.synopsis, "Words of our own.") && !strcmp(r.art, "https://x/box"),
	   "with its name, year, prose and cover");
	ck(r.used_today == 21 && r.max_today == 20000, "and the account's day");
	ck(asked() == 1 && strstr(g_asked, "game sys=1 crc=1F3C05A1 name=Gunstar Heroes (USA).zip\n"),
	   "in one request, the system, the checksum and the file's name in it");

	ck(ss_lookup("NES", KID_NIKI, KID_NIKI_CRC, &r) && r.found && r.name_ok &&
	   !strcmp(r.name, "Kaiketsu Yancha Maru 2"),
	   "a checksum filed under another game is asked again by name, and that is the right one");
	ck(asked() == 2 && strstr(g_asked, "game sys=3 crc=EFAD8ECE name=" KID_NIKI "\n") &&
	   strstr(g_asked, "game sys=3 crc= name=" KID_NIKI "\n"),
	   "in two requests, the second with no checksum");
	ck(!ss_lookup("NES", "Nobody Knows This (USA).zip", 0x12345678u, &r) && asked() == 1,
	   "a game it does not know is no answer");
	ck(!ss_lookup("Ports", "Something.sh", 0, &r) && asked() == 0,
	   "a folder it has no system for asks nothing");
}

int main(int argc, char **argv)
{
	if (argc > 1) return standin(argc, argv);
	if (!realpath(argv[0], g_self)) {
		printf("  FAIL where is this check? %s\n", strerror(errno));
		return 1;
	}

	snprintf(DEV, sizeof DEV, "/tmp/zyperos-ss-check-%ld-device.db", (long)getpid());
	snprintf(LIB, sizeof LIB, "/tmp/zyperos-ss-check-%ld-library.db", (long)getpid());
	snprintf(XOUT, sizeof XOUT, "/tmp/zyperos-ss-check-%ld-x", (long)getpid());
	snprintf(ASKED, sizeof ASKED, "/tmp/zyperos-ss-check-%ld-asked", (long)getpid());
	setenv("SS_CHECK_ASKED", ASKED, 1);
	unlink(ASKED);
	the_system_ids();
	the_name_check();
	reads_a_reply();
	refuses_a_line_break();

	scrub();
	if (!db_init(DEV, LIB, NULL)) {
		printf("  FAIL no database, so no account can be kept\n");
		return 1;
	}

	printf("with no account stored:\n");
	ss_creds_clear();
	ck(!ss_creds_load(), "loading finds nothing");
	ck(!ss_signed_in(), "and nothing claims to be signed in");
	ck(ss_user()[0] == '\0', "the account name is empty");

	if (SS_CHECK_PAIR) with_a_pair();
	else without_a_pair();

	db_shutdown();
	scrub();
	unlink(ASKED);
	if (fails) { printf("\n%d ScreenScraper check(s) failed\n", fails); return 1; }
	printf("\nok: %s\n", SS_CHECK_PAIR
	       ? "with a developer pair an account signs in, survives a restart and looks games up"
	       : "with no developer pair ScreenScraper is unavailable and nothing is asked of it");
	return 0;
}
