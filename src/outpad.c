/* SPDX-License-Identifier: GPL-3.0-only */
/* A pad or a keyboard plugged in, as the launcher's buttons: src/outpad.h. */
#include "outpad.h"

#include <string.h>

#include "device/evcode.h"

typedef struct {
	unsigned short code;
	signed char    b;
} row;

static const row PAD[] = {
	{ EVC_BTN_SOUTH, IN_ACCEPT },    { EVC_BTN_EAST, IN_BACK },
	{ EVC_BTN_NORTH, IN_X },         { EVC_BTN_WEST, IN_Y },
	{ EVC_BTN_TL, IN_L1 },           { EVC_BTN_TR, IN_R1 },
	{ EVC_BTN_TL2, IN_L2 },          { EVC_BTN_TR2, IN_R2 },
	{ EVC_BTN_SELECT, IN_SELECT },   { EVC_BTN_START, IN_START },
	{ EVC_BTN_MODE, IN_MENU },
	{ EVC_BTN_THUMBL, IN_L3 },       { EVC_BTN_THUMBR, IN_R3 },
	{ EVC_BTN_DPAD_UP, IN_UP },      { EVC_BTN_DPAD_DOWN, IN_DOWN },
	{ EVC_BTN_DPAD_LEFT, IN_LEFT },  { EVC_BTN_DPAD_RIGHT, IN_RIGHT },
	/* A pad with a headset's level keys, and a keyboard with a pad on it */
	{ EVC_KEY_VOLUMEUP, IN_VOLUP },  { EVC_KEY_VOLUMEDOWN, IN_VOLDN },
};

/* A PlayStation pad's report, first button to last (the touchpad's click left
 * out), from BTN_SOUTH on */
static const signed char SONY_RAW[] = {
	IN_Y, IN_ACCEPT, IN_BACK, IN_X, IN_L1, IN_R1, IN_L2, IN_R2, IN_SELECT, IN_START, IN_L3, IN_R3, IN_MENU,
};

/* src/device/keymap.h's, by the kernel's codes; P, its POWER, left out */
static const row KEYS[] = {
	{ EVC_KEY_LEFT, IN_LEFT },       { EVC_KEY_RIGHT, IN_RIGHT },
	{ EVC_KEY_UP, IN_UP },           { EVC_KEY_DOWN, IN_DOWN },
	{ EVC_KEY_X, IN_ACCEPT },        { EVC_KEY_Z, IN_BACK },
	{ EVC_KEY_S, IN_X },             { EVC_KEY_A, IN_Y },
	{ EVC_KEY_Q, IN_L1 },            { EVC_KEY_W, IN_R1 },
	{ EVC_KEY_E, IN_L2 },            { EVC_KEY_R, IN_R2 },
	{ EVC_KEY_ENTER, IN_START },     { EVC_KEY_KPENTER, IN_START },
	{ EVC_KEY_RIGHTSHIFT, IN_SELECT }, { EVC_KEY_BACKSPACE, IN_SELECT },
	{ EVC_KEY_ESC, IN_MENU },        { EVC_KEY_M, IN_MENU },
	{ EVC_KEY_EQUAL, IN_VOLUP },     { EVC_KEY_MINUS, IN_VOLDN },
	{ EVC_KEY_LEFTBRACE, IN_BRIGHTDN }, { EVC_KEY_RIGHTBRACE, IN_BRIGHTUP },
	{ EVC_KEY_VOLUMEUP, IN_VOLUP },  { EVC_KEY_VOLUMEDOWN, IN_VOLDN },
};

/* While the text is taken: src/device/keytext.h's, and a keyboard's own
 * volume keys, which type nothing */
static const row TEXT[] = {
	{ EVC_KEY_LEFT, IN_L1 },         { EVC_KEY_RIGHT, IN_R1 },
	{ EVC_KEY_ENTER, IN_START },     { EVC_KEY_KPENTER, IN_START },
	{ EVC_KEY_BACKSPACE, IN_BACK },  { EVC_KEY_ESC, IN_MENU },
	{ EVC_KEY_VOLUMEUP, IN_VOLUP },  { EVC_KEY_VOLUMEDOWN, IN_VOLDN },
};

/* The kernel's codes 0 to 83 as the US layout prints them, plain and with
 * Shift; a space is a key that types nothing here (Space itself is asked
 * first). The number pad types its digits, Num Lock or not. */
static const char PLAIN[] = "  1234567890-=  qwertyuiop[]  asdfghjkl;'` \\zxcvbnm,./ *               789-456+1230.";
static const char SHIFTED[] = "  !@#$%^&*()_+  QWERTYUIOP{}  ASDFGHJKL:\"~ |ZXCVBNM<>? *               789-456+1230.";

#define ROWS(t) (int)(sizeof (t) / sizeof (t)[0])
#define BIT(b) ((uint64_t)1 << (b))
#define VENDOR_NINTENDO 0x057e
#define VENDOR_SONY     0x054c

static bool has(const unsigned long *keys, int n, int code)
{
	const int bits = 8 * (int)sizeof(long);

	return code / bits < n && (keys[code / bits] >> (code % bits)) & 1;
}

int outpad_kind(const unsigned long *keys, int n)
{
	int i;

	if (has(keys, n, EVC_BTN_SOUTH)) return OUTPAD_PAD;
	for (i = 0; i < ROWS(KEYS); i++)
		if (has(keys, n, KEYS[i].code)) return OUTPAD_KEYS;
	return OUTPAD_NONE;
}

in_button outpad_button(int kind, int layout, int code)
{
	const row *t = kind == OUTPAD_PAD ? PAD : KEYS;
	const int n = kind == OUTPAD_PAD ? ROWS(PAD) : kind == OUTPAD_KEYS ? ROWS(KEYS) : 0;
	int i;

	if (kind == OUTPAD_PAD && layout == OUTPAD_SONY_RAW && code >= EVC_BTN_SOUTH) {
		code -= EVC_BTN_SOUTH;
		return code < ROWS(SONY_RAW) ? (in_button)SONY_RAW[code] : IN_NONE;
	}
	if (kind == OUTPAD_PAD && layout == OUTPAD_NINTENDO) {
		if (code == EVC_BTN_SOUTH) code = EVC_BTN_EAST;
		else if (code == EVC_BTN_EAST) code = EVC_BTN_SOUTH;
	}
	for (i = 0; i < n; i++)
		if (t[i].code == code) return (in_button)t[i].b;
	return IN_NONE;
}

in_button outpad_text_button(int code)
{
	int i;

	for (i = 0; i < ROWS(TEXT); i++)
		if (TEXT[i].code == code) return (in_button)TEXT[i].b;
	return IN_NONE;
}

char outpad_char(int code, bool shift, bool caps)
{
	char c;

	if (code == EVC_KEY_SPACE) return ' ';
	if (code == EVC_KEY_KPSLASH) return '/';
	if (code < 0 || code >= (int)sizeof PLAIN - 1) return 0;
	c = PLAIN[code];
	if (c >= 'a' && c <= 'z' ? shift != caps : shift) c = SHIFTED[code];
	return c == ' ' ? 0 : c;
}

void outpad_text(outpads *o, bool on)
{
	o->text = on;
	o->ntyped = 0;
	kbtype_wipe(o->typed, sizeof o->typed);
}

int outpad_text_take(outpads *o, char *out, int cap)
{
	return kbtype_take(o->typed, &o->ntyped, out, cap);
}

int outpad_add(outpads *o, const unsigned long *keys, int n, unsigned vendor)
{
	const int kind = outpad_kind(keys, n);
	int i;

	for (i = 0; kind != OUTPAD_NONE && i < OUTPAD_MAX; i++) {
		outpad *p = &o->p[i];

		if (p->kind != OUTPAD_NONE) continue;
		memset(p, 0, sizeof *p);
		p->kind = kind;
		/* BTN_C: Sony's own drivers name no such button, the generic one's
		 * numbering does */
		p->layout = vendor == VENDOR_NINTENDO ? OUTPAD_NINTENDO
		          : vendor == VENDOR_SONY && has(keys, n, EVC_BTN_C) ? OUTPAD_SONY_RAW : OUTPAD_LETTERS;
		p->trigger_keys = p->layout == OUTPAD_SONY_RAW || has(keys, n, EVC_BTN_TL2);
		p->rx_right = vendor == VENDOR_SONY && p->layout != OUTPAD_SONY_RAW;
		p->right = p->trig = -1;
		return i;
	}
	return -1;
}

static int axis_of(int code)
{
	switch (code) {
	case EVC_ABS_X:     return OA_X;
	case EVC_ABS_Y:     return OA_Y;
	case EVC_ABS_Z:     return OA_Z;
	case EVC_ABS_RZ:    return OA_RZ;
	case EVC_ABS_RX:    return OA_RX;
	case EVC_ABS_RY:    return OA_RY;
	case EVC_ABS_HAT0X: return OA_HAT_X;
	case EVC_ABS_HAT0Y: return OA_HAT_Y;
	default:            return -1;
	}
}

bool outpad_wants(int code) { return axis_of(code) >= 0; }

void outpad_axis(outpads *o, int i, int code, int value, int min, int max, int flat)
{
	const int a = axis_of(code);
	outpad *p = &o->p[i];

	if (p->kind != OUTPAD_PAD || a < 0) return;
	p->axis[a].value = value;
	p->axis[a].min = min;
	p->axis[a].max = max;
	p->axis[a].flat = flat;
	p->axis[a].known = max > min;
}

/* What all the devices hold, said where it changed */
static void say_held(outpads *o, outpad_say say, void *ctx)
{
	uint64_t now = 0, was = o->held;
	int i;

	for (i = 0; i < OUTPAD_MAX; i++) now |= o->p[i].keys | o->p[i].axes;
	o->held = now;
	for (i = 0; i < IN_COUNT; i++)
		if ((now ^ was) & BIT(i)) say(ctx, (in_button)i, (now & BIT(i)) != 0);
}

/* Whether a pair of axes both rest at their low end, as triggers do and a
 * stick's do not */
static bool low(const outpad *p, int a)
{
	int k;

	for (k = a; k < a + 2; k++)
		if (((long)p->axis[k].value - p->axis[k].min) * 4 >= (long)p->axis[k].max - p->axis[k].min) return false;
	return true;
}

/* Whether a pair of axes goes below 0, as a stick's may and a trigger's never */
static bool below(const outpad *p, int a) { return p->axis[a].min < 0 || p->axis[a + 1].min < 0; }

/* The right stick and the triggers told apart, at the first report: RX, RY
 * and Z, RZ by most drivers, the other way round by a PlayStation pad's
 * report, and Z, RZ a right stick with no analog trigger at all on many. By
 * the driver or the range first, which a thumb on the pad as it is plugged in
 * does not change, and where they rest last */
static void axes_named(outpad *p)
{
	const bool r = p->axis[OA_RX].known && p->axis[OA_RY].known;
	const bool z = p->axis[OA_Z].known && p->axis[OA_RZ].known;

	if (p->layout == OUTPAD_SONY_RAW) {
		p->right = z ? OA_Z : -1;
		p->trig = r ? OA_RX : -1;
	} else if (r && (p->rx_right || below(p, OA_RX))) {
		p->right = OA_RX;
		p->trig = z ? OA_Z : -1;
	} else if (r && !(z && (below(p, OA_Z) || low(p, OA_RX)))) {
		p->right = OA_RX;
		p->trig = z ? OA_Z : -1;
	} else if (z && (below(p, OA_Z) || !low(p, OA_Z))) {
		p->right = OA_Z;
		p->trig = r ? OA_RX : -1;
	} else {
		/* Both pairs at their low end: a push of the stick, on most */
		p->right = r ? OA_RX : -1;
		p->trig = z ? OA_Z : -1;
	}
	p->reported = true;
}

/* A trigger as an axis alone: held from half the way, let go under a third,
 * as a stick's push is (src/stickpad.h) */
static bool trigger(const outpad *p, int k, bool was)
{
	const int a = p->trig + k;

	if (p->trigger_keys || p->trig < 0) return false;
	return ((long)p->axis[a].value - p->axis[a].min) * 100 >=
	       ((long)p->axis[a].max - p->axis[a].min) * (was ? STICK_OFF_PCT : STICK_ON_PCT);
}

static void axes_apply(outpad *p, bool sticks)
{
	uint64_t now = 0;
	int k;

	if (!p->reported) axes_named(p);
	if (!sticks && p->axis[OA_X].known && p->axis[OA_Y].known) {
		int rx, ry, x, y;

		x = stickpad_centred(p->axis[OA_X].value, p->axis[OA_X].min, p->axis[OA_X].max, p->axis[OA_X].flat, &rx);
		y = stickpad_centred(p->axis[OA_Y].value, p->axis[OA_Y].min, p->axis[OA_Y].max, p->axis[OA_Y].flat, &ry);
		if (rx > 0 && ry > 0) {
			if (rx > ry) x = (int)((long)x * ry / rx);
			else y = (int)((long)y * rx / ry);
			stickpad_update(&p->stick, x, y, rx < ry ? rx : ry);
		}
		for (k = 0; k < STICK_DIRS; k++)
			if (p->stick.held[k]) now |= BIT(IN_LEFT + k);
	}
	if (p->axis[OA_HAT_X].known) {
		if (p->axis[OA_HAT_X].value < 0) now |= BIT(IN_LEFT);
		if (p->axis[OA_HAT_X].value > 0) now |= BIT(IN_RIGHT);
	}
	if (p->axis[OA_HAT_Y].known) {
		if (p->axis[OA_HAT_Y].value < 0) now |= BIT(IN_UP);
		if (p->axis[OA_HAT_Y].value > 0) now |= BIT(IN_DOWN);
	}
	if (trigger(p, 0, ((p->axes | p->hide) & BIT(IN_L2)) != 0)) now |= BIT(IN_L2);
	if (trigger(p, 1, ((p->axes | p->hide) & BIT(IN_R2)) != 0)) now |= BIT(IN_R2);
	p->hide &= now;
	p->axes = now & ~p->hide;
}

/* One key less on a button: let go with the last */
static void key_up(outpad *p, in_button b)
{
	if (p->down[b]) p->down[b]--;
	if (!p->down[b]) p->keys &= ~BIT(b);
}

void outpad_event(outpads *o, int i, int type, int code, int value, outpad_say say, void *ctx)
{
	outpad *p = &o->p[i];
	in_button b, as_text = IN_NONE;

	if (p->kind == OUTPAD_NONE) return;
	if (type == EVC_EV_SYN) {
		if (code == EVC_SYN_DROPPED) {
			int a;

			p->dropped = true;
			if (p->kind == OUTPAD_KEYS) o->shift[0] = o->shift[1] = false;
			p->keys = p->axes = p->hide = 0;
			memset(p->down, 0, sizeof p->down);
			memset(&p->stick, 0, sizeof p->stick);
			/* An axis whose way back was lost would hold its button for
			 * good: at rest until it moves again */
			for (a = 0; a < OUTPAD_AXES; a++)
				p->axis[a].value = p->trig >= 0 && (a == p->trig || a == p->trig + 1) ? p->axis[a].min
				                 : (int)(((long)p->axis[a].min + p->axis[a].max) / 2);
		} else if (p->dropped) {
			/* The rest of the report that ran over; the next is whole */
			p->dropped = false;
		} else {
			axes_apply(p, o->sticks);
		}
		say_held(o, say, ctx);
		return;
	}
	if (p->dropped) return;
	if (type == EVC_EV_ABS) {
		const int a = axis_of(code);

		if (a >= 0) p->axis[a].value = value;
		return;
	}
	if (type != EVC_EV_KEY) return;
	if (p->kind == OUTPAD_KEYS) {
		const char c = outpad_char(code, o->shift[0] || o->shift[1], o->caps);

		if (code == EVC_KEY_LEFTSHIFT) o->shift[0] = value != 0;
		if (code == EVC_KEY_RIGHTSHIFT) o->shift[1] = value != 0;
		if (code == EVC_KEY_CAPSLOCK && value == 1) o->caps = !o->caps;
		if (o->text && value && c) {   /* a key held repeats, as anywhere */
			const char one[2] = { c, 0 };

			kbtype_add(o->typed, (int)sizeof o->typed, &o->ntyped, one);
		}
		as_text = outpad_text_button(code);
	}
	if (value == 2) return;
	b = outpad_button(p->kind, p->layout, code);
	/* A key goes up both ways: X that was A before the on-screen keyboard
	 * opened comes up as text, and would stay held */
	if (as_text != IN_NONE && as_text != b && !value) key_up(p, as_text);
	if (o->text && p->kind == OUTPAD_KEYS && value) b = as_text;
	if (b == IN_NONE) {
		say_held(o, say, ctx);
		return;
	}
	if (o->level_keys && p->kind == OUTPAD_KEYS && b != IN_VOLUP && b != IN_VOLDN) return;
	/* Two keys of one keyboard may be one button (Enter and the keypad's) */
	if (value) p->down[b]++;
	else key_up(p, b);
	if (p->down[b]) p->keys |= BIT(b);
	say_held(o, say, ctx);
}

/* A stick's dead middle: the kernel's flat, or a tenth of the way where that
 * is less. A pad's flat is next to nothing (0 on a PlayStation's, 128 of
 * 32767 on an Xbox one's), and its stick rests a few steps off its middle:
 * a game would creep, and Auto Off would never count. */
#define STICK_DEAD_PCT 10

/* One axis as a stick's, its dead middle out and the rest stretched */
static int stick_at(const outpad *p, int a)
{
	int reach, v, dead;
	long out;

	if (!p->axis[a].known) return 0;
	dead = (int)(((long)p->axis[a].max - p->axis[a].min) / 2 * STICK_DEAD_PCT / 100);
	if (dead < p->axis[a].flat) dead = p->axis[a].flat;
	v = stickpad_centred(p->axis[a].value, p->axis[a].min, p->axis[a].max, dead, &reach);
	if (reach <= 0) return 0;
	out = (long)v * 0x7fff / reach;
	return (int)(out > 0x7fff ? 0x7fff : out < -0x7fff ? -0x7fff : out);
}

bool outpad_sticks(const outpads *o, int16_t axes[4])
{
	long far[2] = { 0, 0 };
	bool any = false;
	int i, k;

	memset(axes, 0, 4 * sizeof axes[0]);
	for (i = 0; i < OUTPAD_MAX; i++) {
		const outpad *p = &o->p[i];

		if (p->kind != OUTPAD_PAD) continue;
		any = true;
		if (p->dropped || !p->reported) continue;
		for (k = 0; k < 2; k++) {
			const int a = k ? p->right : OA_X;
			int x, y;
			long d;

			if (a < 0) break;
			x = stick_at(p, a);
			y = stick_at(p, a + 1);
			d = (long)(x < 0 ? -x : x) + (y < 0 ? -y : y);
			if (d <= far[k]) continue;
			far[k] = d;
			axes[k * 2] = (int16_t)x;
			axes[k * 2 + 1] = (int16_t)y;
		}
	}
	return any;
}

void outpad_gone(outpads *o, int i, outpad_say say, void *ctx)
{
	/* A Shift held at the pull has no way back */
	if (o->p[i].kind == OUTPAD_KEYS) o->shift[0] = o->shift[1] = false;
	memset(&o->p[i], 0, sizeof o->p[i]);
	say_held(o, say, ctx);
}

void outpad_forget(outpads *o)
{
	int i;

	for (i = 0; i < OUTPAD_MAX; i++) {
		o->p[i].hide |= o->p[i].axes;
		o->p[i].keys = o->p[i].axes = 0;
		memset(o->p[i].down, 0, sizeof o->p[i].down);
	}
	o->held = 0;
	o->ntyped = 0;
	kbtype_wipe(o->typed, sizeof o->typed);
}
