/* SPDX-License-Identifier: MIT */
/* The system's look as an app has it: the theme that is on, the player's
 * language and the app's own words in it, units and pixels, the curves.
 *
 * The system says the look as it starts an app, in the environment:
 *
 *   ZY_THEME    light or dark; light where nothing says
 *   ZY_TONE     the background the player picked for that theme: warm,
 *               neutral or cool for light, black, deepblue or darkgrey for
 *               dark; the first where nothing says
 *   ZY_ACCENT   the player's accent: lime, green, teal, blue, purple, pink,
 *               red, orange, yellow or silver; lime where nothing says
 *   ZY_LANG     the language, as the system names it ("en", "pt-BR")
 *
 * The colors of every theme are in looks.h, a table of numbers the system's
 * own arithmetic wrote, so the app wears what the launcher wears. A word
 * this library does not know (a later release's) reads as the first. */
#include "internal.h"

#include <zyper/tokens.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "looks.h"

/* A language's file, read whole: its pairs point into `text` */
struct zy_words {
	char *text;
	struct zy_pair { const char *key, *text; } *pair;
	int n;
};

static zy_color rgb(unsigned v, unsigned char a)
{
	const zy_color c = { (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v, a };

	return c;
}

/* Which of `words` the env `name` says; the first for none or one unknown */
static int said(const char *name, const char *const *words, int n)
{
	const char *v = getenv(name);
	int i;

	for (i = 0; v && i < n; i++)
		if (strcmp(v, words[i]) == 0) return i;
	return 0;
}

void zy__look_open(zy_app *app)
{
	/* zy_theme's colors in looks.h's order */
	zy_theme *t = &app->look.theme;
	zy_color *const role[ZY__ROLES] = {
		&t->ground, &t->surface, &t->raised, &t->edge, &t->track, &t->text, &t->text_soft,
		&t->text_dim, &t->accent, &t->on_accent, &t->accent_ink, &t->light, &t->favorite,
		&t->warning, &t->ink,
	};
	const int theme = said("ZY_THEME", ZY__THEME_WORD, ZY__THEMES);
	const int tone = said("ZY_TONE", ZY__TONE_WORD[theme], ZY__TONES);
	const int accent = said("ZY_ACCENT", ZY__ACCENT_WORD, ZY__ACCENTS);
	const char *lang = getenv("ZY_LANG");
	size_t n;
	int i;

	t->dark = theme == 1;
	for (i = 0; i < ZY__ROLES; i++) *role[i] = rgb(ZY__LOOK[theme][tone][accent][i], 255);
	t->scrim = t->ink;
	t->scrim.a = ZY__SCRIM[theme];

	/* A language is a name of letters, digits and "-": anything else could
	 * not be a file's name in i18n/, and reads as English */
	if (!lang || !*lang) lang = "en";
	n = strlen(lang);
	for (i = 0; i < (int)n; i++) {
		const char c = lang[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) break;
	}
	if (i < (int)n || n >= sizeof app->look.lang) lang = "en";
	snprintf(app->look.lang, sizeof app->look.lang, "%s", lang);

	app->pose.k = 1.0f;
	app->pose.alpha = 1.0f;
}

static void words_free(struct zy_words *w)
{
	if (!w) return;
	free(w->pair);
	free(w->text);
	free(w);
}

void zy__look_close(zy_app *app)
{
	int i;

	for (i = 0; i < 3; i++) words_free(app->look.words[i]);
	memset(app->look.words, 0, sizeof app->look.words);
	app->look.words_read = false;
}

const zy_theme *zy_theme_of(zy_app *app)
{
	return app ? &app->look.theme : NULL;
}

const char *zy_lang(zy_app *app)
{
	return app ? app->look.lang : "en";
}

/* ---- The app's own words ---- */

static char *trim(char *s)
{
	char *end;

	while (*s == ' ' || *s == '\t') s++;
	end = s + strlen(s);
	while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) end--;
	*end = '\0';
	return s;
}

/* i18n/<name>.txt of the pack, read; NULL where there is none */
static struct zy_words *words_read(zy_app *app, const char *name)
{
	const char *dir = zy_dir(app, ZY_DIR_APP);
	struct zy_words *w;
	char path[1024], *line, *next;
	long size;
	FILE *f;
	int room = 0;

	if (!dir || snprintf(path, sizeof path, "%s/i18n/%s.txt", dir, name) >= (int)sizeof path) return NULL;
	if (!(f = fopen(path, "rb"))) return NULL;
	w = calloc(1, sizeof *w);
	/* A megabyte of words is more than any app's: a file larger is not one */
	if (!w || fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || size > (1L << 20) ||
	    fseek(f, 0, SEEK_SET) != 0 || !(w->text = malloc((size_t)size + 1))) {
		fclose(f);
		free(w);
		return NULL;
	}
	size = (long)fread(w->text, 1, (size_t)size, f);
	fclose(f);
	w->text[size] = '\0';
	line = w->text;
	/* A file saved with a byte order mark still has its first key */
	if (strncmp(line, "\xEF\xBB\xBF", 3) == 0) line += 3;
	for (; line && *line; line = next) {
		char *eq, *key;

		next = strchr(line, '\n');
		if (next) *next++ = '\0';
		key = trim(line);
		if (!*key || *key == '#' || !(eq = strchr(key, '='))) continue;
		*eq = '\0';
		key = trim(key);
		if (!*key) continue;
		if (w->n == room) {
			struct zy_pair *more = realloc(w->pair, (size_t)(room ? room * 2 : 32) * sizeof *more);

			if (!more) break;
			w->pair = more;
			room = room ? room * 2 : 32;
		}
		w->pair[w->n].key = key;
		w->pair[w->n].text = trim(eq + 1);
		w->n++;
	}
	return w;
}

static const char *words_find(const struct zy_words *w, const char *key)
{
	int i;

	/* The last of a key written twice, as a file read down says it */
	for (i = w ? w->n - 1 : -1; i >= 0; i--)
		if (strcmp(w->pair[i].key, key) == 0) return w->pair[i].text;
	return NULL;
}

const char *zy_tr(zy_app *app, const char *key)
{
	const char *text;
	int i;

	if (!key) return "";
	if (!app) return key;
	if (!app->look.words_read) {
		const char *lang = app->look.lang, *dash = strchr(lang, '-');

		app->look.words_read = true;
		app->look.words[0] = words_read(app, lang);
		/* "pt-BR" with no file of its own: "pt" */
		if (dash) {
			char first[sizeof app->look.lang];

			snprintf(first, sizeof first, "%.*s", (int)(dash - lang), lang);
			app->look.words[1] = words_read(app, first);
		}
		if (strcmp(lang, "en") != 0) app->look.words[2] = words_read(app, "en");
	}
	for (i = 0; i < 3; i++)
		if ((text = words_find(app->look.words[i], key))) return text;
	return key;
}

/* ---- Units ---- */

float zy__pxf(zy_app *app, float units)
{
	return units * app->screen.scale;
}

int zy_px(zy_app *app, int units)
{
	const float v = app ? (float)units * app->screen.scale : 0.0f;

	return (int)(v < 0 ? v - 0.5f : v + 0.5f);
}

int zy_units(zy_app *app, int pixels)
{
	const float v = app && app->screen.scale > 0 ? (float)pixels / app->screen.scale : 0.0f;

	return (int)(v < 0 ? v - 0.5f : v + 0.5f);
}

bool zy__can_draw(zy_app *app, const char *what)
{
	static bool said;

	if (!app) return false;
	if (app->renderer) return true;
	/* Once: an app draws every frame */
	if (!said)
		zy__fail("%s: this app draws with its own OpenGL context (ZY_OWN_GL), and libzyper draws with "
		         "the renderer it has not", what);
	said = true;
	return false;
}

/* ---- Motion ---- */

float zy_ease(int curve, float t)
{
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	switch (curve) {
	case ZY_CURVE_OUT:
		t = 1 - t;
		return 1 - t * t * t * t * t;
	case ZY_CURVE_IN:
		return t * t * t;
	case ZY_CURVE_TURN:
		return t * t * (3 - 2 * t);
	default:
		/* fade, and a curve of a later level: a straight line */
		return t;
	}
}

struct zy_pose zy__pose_push(zy_app *app, float cx, float cy, float k, float alpha)
{
	const struct zy_pose was = app->pose;

	/* p -> c + (p - c) k, then the pose that was */
	app->pose.k = was.k * k;
	app->pose.ox = was.ox + was.k * cx * (1 - k);
	app->pose.oy = was.oy + was.k * cy * (1 - k);
	app->pose.alpha = was.alpha * alpha;
	return was;
}

void zy__pose_pop(zy_app *app, struct zy_pose was)
{
	app->pose = was;
}
