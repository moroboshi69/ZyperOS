/* SPDX-License-Identifier: GPL-3.0-only */
/* A password's field on the on-screen keyboard (src/kbsecret.h), through
 * src/keyboard.c's own loop: its buttons and a keyboard's text given frame by
 * frame on a clock of this check's, and read back what the field drew - its
 * dots, the text among them and the caret - and every string that was turned
 * into pixels. Text and panel are stand-ins, each letter LETTER wide.
 *
 * The letter just typed shows for DS_MS_SECRET_PEEK or until the next one; the
 * rest are dots, and so is whatever was in the field before, whole; a delete
 * and the cursor show nothing; SELECT alone shows it all and hides it, and
 * every open and every field starts hidden. A field that is no secret is in
 * clear, and SELECT does nothing there. What is typed is what comes back. */
#include <SDL.h>
#include <SDL_ttf.h>

static SDL_Surface *spy_render(TTF_Font *f, const char *s, SDL_Color c);
static int spy_copy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *from, const SDL_Rect *to);
static int spy_fill(SDL_Renderer *r, const SDL_Rect *q);
#define TTF_RenderUTF8_Blended spy_render
#define SDL_RenderCopy spy_copy
#define SDL_RenderFillRect spy_fill
#include "../src/keyboard.c"
#undef TTF_RenderUTF8_Blended
#undef SDL_RenderCopy
#undef SDL_RenderFillRect

#include <stdio.h>
#include <string.h>

#define LETTER 20
#define TEXT_H 51                /* the typed text's height, as nothing else's is */

static int fails, ran;
static unsigned now = 5000;
static ds_theme colors;
int canvas_w = 1024, canvas_h = 768;

/* ---- what a frame drew */
static int dots[600], ndots, text_x, text_on, caret_x;
static int key_w = 40;            /* a button's glyph; words printed on it make it wide */
static int line_end, line_gap;    /* the line under the keys: its right end, its least gap */
static char text_is[600], every[4096];

static SDL_Surface *spy_render(TTF_Font *f, const char *s, SDL_Color c)
{
	(void)f; (void)c;
	snprintf(text_is, sizeof text_is, "%s", s);
	snprintf(every + strlen(every), sizeof every - strlen(every), "[%s]", s);
	return SDL_CreateRGBSurfaceWithFormat(0, (int)strlen(s) * LETTER, TEXT_H, 32, SDL_PIXELFORMAT_ARGB8888);
}

static int spy_copy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *from, const SDL_Rect *to)
{
	(void)r; (void)t; (void)from;
	if (to && to->h == TEXT_H) { text_on = 1; text_x = to->x; }
	if (to && to->w == DS_SECRET_DOT && to->h == DS_SECRET_DOT) dots[ndots++] = to->x;
	return 0;
}

static int spy_fill(SDL_Renderer *r, const SDL_Rect *q)
{
	(void)r;
	if (q && q->w == DS_CARET && q->h > 8) caret_x = q->x;
	return 0;
}

/* The field as it reads: a star for each dot, the text where it stands */
static const char *field(void)
{
	static char s[1300];
	const int room = (int)sizeof s - 1;
	const char *c;
	int i, n = 0;
	bool put = !text_on;

	for (i = 0; i <= ndots; i++) {
		if (!put && (i == ndots || dots[i] > text_x)) {
			for (c = text_is; *c && n < room; c++) s[n++] = *c;
			put = true;
		}
		if (i < ndots && n < room) s[n++] = '*';
	}
	s[n] = '\0';
	return s;
}

/* ---- the script: one step a frame */
typedef struct {
	const char *say;         /* what the step is, for a failure */
	int press;               /* this button's press, let go in the next frame; -1 none */
	int with;                /* ...and this one's held with it; -1 none */
	const char *type;        /* a keyboard's text */
	unsigned wait;           /* the clock on by this much */
	const char *want;        /* the field after it; NULL not looked at */
	int caret;               /* the caret from the first character's left; -1 not looked at */
} step;
static const step *script;
static int at, asked;

static void ck(bool ok, const char *say, const char *got, const char *want)
{
	ran++;
	if (!ok) { printf("FAIL %s: \"%s\", not \"%s\"\n", say, got, want); fails++; }
}

void plat_input_poll(in_state *in)
{
	const step *s = &script[at];

	memset(in, 0, sizeof *in);
	now += 16;
	if (!s->say) { in->quit_requested = true; return; }
	now += s->wait;
	if (s->press >= 0) in->pressed[s->press] = true;
	if (s->with >= 0) in->pressed[s->with] = in->down[s->with] = in->down[s->press] = true;
	asked = 0;
	ndots = text_on = 0;
	line_end = 0;
	line_gap = 1000;
	caret_x = -1;
}

int plat_text_take(char *out, int cap)
{
	const step *s = &script[at];

	out[0] = '\0';
	if (asked || !s->type) return 0;
	asked = 1;
	snprintf(out, (size_t)cap, "%s", s->type);
	return (int)strlen(out);
}

void plat_present(void)
{
	const step *s = &script[at++];
	const int left = kb_geometry_of(false).panel.x + DS_MENU_PAD + FIELD_PAD;
	char a[16], b[16];

	if (s->want) ck(!strcmp(field(), s->want), s->say, field(), s->want);
	if (s->caret >= 0) {
		snprintf(a, sizeof a, "%d", caret_x - left);
		snprintf(b, sizeof b, "%d", s->caret);
		ck(caret_x - left == s->caret, s->say, a, b);
	}
}

/* ---- stand-ins */
unsigned plat_now_ms(void) { return now; }
void plat_text(bool on) { (void)on; }
void plat_draw_osd(SDL_Renderer *r) { (void)r; }
void ui_frame_rest(Uint32 ms) { (void)ms; }
bool in_repeat(in_state *in, in_button b) { return in->pressed[b]; }
bool in_repeat_even(in_state *in, in_button b) { return in->pressed[b]; }
bool levels_keys(in_state *in, int where) { (void)in; (void)where; return false; }
uis_cue uisound_step(uis_steps *st, bool moved, bool repeat) { (void)st; (void)moved; (void)repeat; return (uis_cue){ 0 }; }
void uisound_cue(uis_cue c) { (void)c; }
void uisound_play(ds_sound s) { (void)s; }
const ds_theme *theme(void) { return &colors; }
int theme_index(void) { return 0; }
TTF_Font *ui_font(ui_font_role role) { (void)role; return (TTF_Font *)&colors; }
int TTF_FontAscent(const TTF_Font *f) { (void)f; return 40; }
int TTF_FontDescent(const TTF_Font *f) { (void)f; return -9; }
int ui_font_line(ui_font_role role) { (void)role; return 50; }
TTF_Font *ui_face_at(int pt, bool semibold) { (void)pt; (void)semibold; return (TTF_Font *)&colors; }
static int marked;                /* kb_draw's frames that said they are private */
void private_mark(void) { marked++; }
int ui_cap_y(TTF_Font *f, int mid) { (void)f; return mid - 20; }
int ui_cap_height(TTF_Font *f) { (void)f; return 30; }
int ui_text_width(TTF_Font *f, const char *s) { (void)f; return (int)strlen(s) * LETTER; }
int ui_text_overhang(TTF_Font *f, const char *s) { (void)f; (void)s; return 0; }
int ui_text(SDL_Renderer *r, TTF_Font *f, const char *s, int x, int y, int al, SDL_Color c)
{
	(void)r; (void)f; (void)c;
	if (al < 0 && y > kb_geometry_of(false).line_cy - 40) line_end = x + (int)strlen(s) * LETTER;
	if (strlen(s) > 1) snprintf(every + strlen(every), sizeof every - strlen(every), "{%s}", s);
	return 0;
}
void ui_fit_text(TTF_Font *f, const char *src, char *dst, size_t n, int w)
{
	(void)f; (void)w;
	snprintf(dst, n, "%s", src);
}
void ui_button(SDL_Renderer *r, const char *l, int cx, int cy, int size, int style)
{
	(void)r; (void)size; (void)style;
	if (cy == kb_geometry_of(false).line_cy) {
		if (line_end && cx - key_w / 2 - line_end < line_gap) line_gap = cx - key_w / 2 - line_end;
	}
	if (!strcmp(l, "SELECT")) snprintf(every + strlen(every), sizeof every - strlen(every), "<SELECT>");
}
int ui_button_width(const char *l, int size) { (void)l; (void)size; return key_w; }
void ui_glyph_draw(SDL_Renderer *r, ui_glyph g, int cx, int cy, int size, SDL_Color c)
{
	(void)r; (void)g; (void)cx; (void)cy; (void)size; (void)c;
}
void ui_lift(SDL_Renderer *r, const SDL_Rect *q, unsigned rgb, int kind) { (void)r; (void)q; (void)rgb; (void)kind; }
void ui_lift_k(SDL_Renderer *r, const SDL_Rect *q, unsigned rgb, int kind, float k)
{
	(void)r; (void)q; (void)rgb; (void)kind; (void)k;
}
void ui_panel(SDL_Renderer *r, const SDL_Rect *q, int radius) { (void)r; (void)q; (void)radius; }
void ui_round_rect(SDL_Renderer *r, const SDL_Rect *q, int radius, SDL_Color c) { (void)r; (void)q; (void)radius; (void)c; }

/* ---- */
#define NO -1, -1, NULL, 0
#define PRESS(b) b, -1, NULL, 0
#define TYPE(s) -1, -1, s, 0
#define WAIT(ms) -1, -1, NULL, ms
#define DOT(n) ((n) * (DS_SECRET_DOT + DS_SECRET_GAP))   /* the caret after n dots */

static kb_result play(SDL_Renderer *r, const step *s, const kb_field *f, int n)
{
	in_state in;

	script = s;
	at = 0;
	every[0] = '\0';
	return kb_prompt_fields(r, &in, f, n, NULL, NULL, NULL);
}

static void is(bool ok, const char *say)
{
	ck(ok, say, "no", "yes");
}

int main(void)
{
	SDL_Surface *px = SDL_CreateRGBSurfaceWithFormat(0, 64, 64, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_Renderer *r = px ? SDL_CreateSoftwareRenderer(px) : NULL;
	char buf[96], user[96];
	kb_field one = { .title = "Net", .buf = buf, .cap = sizeof buf, .secret = true }, two[2];

	if (!r) { fprintf(stderr, "no software renderer\n"); return 2; }

	/* Typed on the keys: A on q, then the letters beside it */
	buf[0] = '\0';
	is(play(r, (step[]){
		{ "empty", NO, "", 0 },
		{ "a letter just typed shows", PRESS(IN_ACCEPT), "q", DOT(0) + LETTER + DS_SECRET_GAP },
		{ "it shows on the way to the next key", PRESS(IN_RIGHT), "q", -1 },
		{ "the next one makes it a dot", PRESS(IN_ACCEPT), "*w", DOT(1) + LETTER + DS_SECRET_GAP },
		{ "Shift hides nothing", PRESS(IN_X), "*w", -1 },
		{ "nearly a second", WAIT(DS_MS_SECRET_PEEK - 60), "*w", -1 },
		{ "a second later all are dots", WAIT(60), "**", DOT(2) },
		{ "done", PRESS(IN_START), NULL, -1 }, { 0 } }, &one, 1) == KB_ACCEPT && !strcmp(buf, "qw"),
	   "what was typed comes back in clear");

	/* A keyboard's text, several at once */
	buf[0] = '\0';
	play(r, (step[]){
		{ "a keyboard's letter shows", TYPE("a"), "a", -1 },
		{ "of three at once, the last", TYPE("bcd"), "***d", -1 }, { 0 } }, &one, 1);
	/* No press at all: frame after frame, 16 ms each, and it goes by itself */
	{
		enum { FRAMES = DS_MS_SECRET_PEEK / 16 + 8 };
		step idle[FRAMES + 2] = { { "a letter, then hands off", TYPE("z"), "z", -1 } };
		int i, gone = 0;

		for (i = 1; i <= FRAMES; i++)
			idle[i] = (step){ "hands off", NO, i * 16 < DS_MS_SECRET_PEEK ? "z" : "*", -1 };
		buf[0] = '\0';
		gone = fails;
		play(r, idle, &one, 1);
		is(gone == fails && at == FRAMES + 1, "it becomes a dot after its second with no press, and not before");
	}
	buf[0] = '\0';
	play(r, (step[]){ { "three at once again", TYPE("bcd"), "**d", -1 }, { 0 } }, &one, 1);
	is(!strstr(every, "ab") && !strstr(every, "bc"), "no two letters drawn together");

	/* What was there before, a delete and the cursor */
	strcpy(buf, "Wrong-One");
	play(r, (step[]){
		{ "an old text is dots, its last letter too", NO, "*********", DOT(9) },
		{ "a delete shows nothing", PRESS(IN_BACK), "********", DOT(8) },
		{ "the cursor shows nothing", PRESS(IN_L1), "********", DOT(7) },
		{ "a letter in the middle shows where it is", TYPE("k"), "*******k*", DOT(7) + LETTER + DS_SECRET_GAP },
		{ "a step from it hides it", PRESS(IN_L1), "*********", DOT(7) },
		{ "and back shows nothing", PRESS(IN_R1), "*********", DOT(8) },
		{ "typed again", TYPE("m"), "********m*", -1 },
		{ "deleted: not the one before", PRESS(IN_BACK), "*********", DOT(8) }, { 0 } }, &one, 1);
	is(!strstr(every, "[W") && !strstr(every, "Wrong"), "the old text was never drawn");

	/* SELECT */
	strcpy(buf, "Wrong-One");
	play(r, (step[]){
		{ "hidden", NO, "*********", -1 },
		{ "SELECT shows it all", PRESS(IN_SELECT), "Wrong-One", 9 * LETTER },
		{ "shown stays shown", WAIT(5000), "Wrong-One", -1 },
		{ "and as one types", TYPE("s"), "Wrong-Ones", 10 * LETTER },
		{ "SELECT hides it, the last letter too", PRESS(IN_SELECT), "**********", DOT(10) },
		{ "SELECT with another button shows nothing", IN_L2, IN_SELECT, NULL, 0, "**********", -1 },
		{ "nor as they are let go", NO, "**********", -1 }, { 0 } }, &one, 1);
	is(strstr(every, "<SELECT>") && strstr(every, T(S_KEYBOARD_SHOW)) && strstr(every, T(S_KEYBOARD_HIDE)),
	   "the line under the keys says Show and Hide by SELECT");
	play(r, (step[]){ { "opened again: hidden", NO, "*********", -1 }, { 0 } }, &one, 1);

	/* A field in clear, and an account's two */
	strcpy(buf, "Road Trip");
	one.secret = false;
	play(r, (step[]){
		{ "no secret: in clear", NO, "Road Trip", 9 * LETTER },
		{ "and SELECT does nothing", PRESS(IN_SELECT), "Road Trip", -1 }, { 0 } }, &one, 1);
	is(!strstr(every, "<SELECT>"), "and no SELECT under its keys");
	one.secret = true;
	strcpy(user, "zyper");
	strcpy(buf, "old");
	two[0] = (kb_field){ .title = "Name", .buf = user, .cap = sizeof user };
	two[1] = (kb_field){ .title = "Password", .buf = buf, .cap = sizeof buf, .secret = true };
	is(play(r, (step[]){
		{ "the name in clear", TYPE("s"), "zypers", -1 },
		{ "the password in dots", PRESS(IN_START), "***", -1 },
		{ "its letter", TYPE("x"), "***x", -1 },
		{ "done", PRESS(IN_START), NULL, -1 }, { 0 } }, two, 2) == KB_ACCEPT &&
	   !strcmp(user, "zypers") && !strcmp(buf, "oldx"), "both come back as typed");

	/* Two secrets one after the other, the first shown as it is left; then the
	 * keyboard again on both, as after a sign-in that did not work */
	two[0].secret = true;
	for (int again = 0; again < 2; again++) {
		strcpy(user, "first");
		strcpy(buf, "second");
		play(r, (step[]){
			{ "the first field opens hidden", NO, "*****", -1 },
			{ "shown", PRESS(IN_SELECT), "first", -1 },
			{ "the next one opens hidden", PRESS(IN_START), "******", -1 },
			{ "shown too", PRESS(IN_SELECT), "second", -1 },
			{ "and left", PRESS(IN_START), NULL, -1 }, { 0 } }, two, 2);
	}

	/* The line under the keys: with short words, and with keys and words wider
	 * together than the keyboard's (German on the RG35XX SP) */
	for (key_w = 40; key_w <= 160; key_w += 40) {
		const SDL_Rect q = kb_geometry_of(false).panel;

		play(r, (step[]){ { "the line", NO, NULL, -1 }, { 0 } }, &one, 1);
		is(line_gap >= LINE_SEP_MIN, "the parts of the line under the keys keep a gap");
		is(line_end <= q.x + q.w - LINE_SEP_MIN, "and it ends inside the panel");
	}
	key_w = 40;

	/* A long one: the caret and the last dots stay in the field */
	memset(buf, 'n', 63);
	buf[63] = '\0';
	play(r, (step[]){ { "63 letters: the caret at the field's end", NO, NULL,
	                    KB_GRID_W - FIELD_PAD * 2 - DS_CARET }, { 0 } }, &one, 1);
	is(ndots > 20 && ndots < 63, "only the dots in the field are drawn");

	/* A letter of two bytes is one dot, and one step of the cursor */
	strcpy(buf, "caf\xc3\xa9s");
	play(r, (step[]){
		{ "a dot for each letter", NO, "*****", DOT(5) },
		{ "one step over the last", PRESS(IN_L1), "*****", DOT(4) },
		{ "and one over the accented one", PRESS(IN_L1), "*****", DOT(3) },
		{ "and back", PRESS(IN_R1), "*****", DOT(4) },
		{ "a letter typed after it, as itself", TYPE("x"), "****x*", -1 },
		{ "and gone", PRESS(IN_BACK), "*****", DOT(4) },
		{ "the accented one deleted whole", PRESS(IN_BACK), "****", DOT(3) }, { 0 } }, &one, 1);

	/* An account's password with something to know before it is typed, as
	 * Immich's has where the way is not encrypted: the words while it is empty,
	 * then dots */
	two[0] = (kb_field){ .title = "User", .buf = user, .cap = sizeof user };
	two[1] = (kb_field){ .title = "Password", .buf = buf, .cap = sizeof buf, .secret = true, .hint = "Not encrypted" };
	strcpy(user, "me");
	buf[0] = '\0';
	marked = 0;
	play(r, (step[]){
		{ "the user name in clear", NO, "me", -1 },
		{ "then its password", PRESS(IN_START), NULL, -1 },
		{ "a letter in place of the hint", TYPE("p"), "p", -1 },
		{ "and a dot after it", TYPE("w"), "*w", -1 }, { 0 } }, two, 2);
	is(strstr(every, "Not encrypted") != NULL, "a secret's hint shows while it is empty");
	is(marked > 0, "the keyboard's frames say that they are private");

	printf("kbsecret-check: %d checks, %d failed\n", ran, fails);
	return fails != 0;
}
