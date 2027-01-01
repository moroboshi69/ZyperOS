/* SPDX-License-Identifier: GPL-3.0-only */
/* Turning the handheld off from the screen (src/powerask.h): the question
 * asked first, nothing on Cancel or a way out of it, and on its yes POWER's
 * own way off, once: the shelf's power_off, or the power rule of what it is
 * asked over (a paused game's, which saves it). The same said where POWER or
 * Auto Off came while it asked; and a button still down from the screen before
 * answers nothing (src/usbpower.h's guard, on the question's own rule). No
 * window. */
#include <stdio.h>
#include <string.h>

#include "../src/confirmq.h"
#include "../src/i18n.h"
#include "../src/powerask.h"
#include "../src/usbpower.h"

static int checks, fails;
static int asked, offs, rules;
/* What ends the question: Cancel, Power Off, or POWER as it asks */
static enum { SAY_NO, SAY_YES, SAY_POWER } answer;
static bool held_right;
static void *rule_ctx, *under_ctx;
static int unders, moved, guards;
static char words[256];
static cq_id which;

static void ck(int ok, const char *what)
{
	checks++;
	if (!ok) {
		fails++;
		printf("  FAIL %s\n", what);
	}
}

bool g_tiles_hints = true;
void ask_guard_start(app *a, usbpower_guard *g)
{
	guards++;
	usbpower_guard_start(g, 1000, a->in.down[IN_RIGHT] ? 1u << IN_RIGHT : 0);
}

/* The question's loop in short: under it drawn, Right held from the screen
 * before (its repeat is a press to the rule), then the answer. With no guard a
 * held Right is on Power Off before anybody looked */
int confirm_ask_ex(app *a, cq_id q, const char *text, const menu_style *over, void *ctx, usbpower_guard *guard)
{
	cq_state st = cq_start(cq_of(q), true);

	ck(!offs && !rules, "asked before anything goes off");
	asked++;
	which = q;
	snprintf(words, sizeof words, "%s", text);
	if (over && over->backdrop) over->backdrop(a, ctx, 1.0f);
	if (held_right) {
		const unsigned right = 1u << IN_RIGHT;

		if (!guard || usbpower_guard_pass(guard, 1000 + USBPOWER_TAKES_MS, right, right))
			st.sel = cq_press(cq_of(q), st, CQK_RIGHT, false).sel;
		moved = st.sel;
	}
	if (answer == SAY_POWER) {
		if (over && over->on_power) over->on_power(a, ctx);
		else power_off(a);
		return CQ_NONE;
	}
	return answer == SAY_YES ? CQ_RIGHT : CQ_NONE;
}

void power_off(app *a) { (void)a; offs++; }

static menu_result rule(app *a, void *ctx)
{
	(void)a;
	rules++;
	rule_ctx = ctx;
	return MENU_DONE;
}

static void under(app *a, void *ctx, float k)
{
	(void)a; (void)k;
	unders++;
	under_ctx = ctx;
}

static bool run(int say, const menu_style *over, void *ctx)
{
	static app a;

	asked = offs = rules = unders = moved = guards = 0;
	answer = say;
	a.in.down[IN_RIGHT] = held_right;
	return power_ask(&a, over, ctx);
}

int main(void)
{
	const menu_style plain = { .backdrop = under }, game = { .backdrop = under, .on_power = rule };
	int here;

	i18n_set(lang_parse("en"));
	ck(!run(SAY_NO, NULL, NULL) && asked == 1 && !offs && !rules, "Cancel, B or MENU: nothing goes off");
	ck(which == CQ_POWER_OFF && !strcmp(words, "Turn the handheld off?"), "its own question, in its words");
	ck(cq_start(cq_of(CQ_POWER_OFF), true).sel == 0 && cq_of(CQ_POWER_OFF)->left == S_PANEL_CANCEL,
	   "the cursor on Cancel");
	ck(run(SAY_YES, NULL, NULL) && offs == 1, "Power Off over the shelf: power_off, once");
	ck(run(SAY_YES, &plain, &here) && offs == 1 && unders == 1 && under_ctx == &here,
	   "over a screen with no power rule: the same");
	ck(!run(SAY_NO, &game, &here) && !offs && !rules, "Cancel over a game: the game stays");
	ck(run(SAY_YES, &game, &here) && rules == 1 && rule_ctx == &here && !offs,
	   "Power Off over a game: its power rule, once, and never power_off under a game that runs");
	ck(run(SAY_POWER, &game, &here) && rules == 1 && rule_ctx == &here && !offs,
	   "POWER or Auto Off while it asks over a game: its rule, once, and said, so the screens close");
	ck(run(SAY_POWER, NULL, NULL) && offs == 1, "and over the shelf: power_off, once, and said");
	held_right = true;
	ck(!run(SAY_NO, &game, &here) && guards == 1 && moved == 0, "Right still held from the screen before: the cursor stays on Cancel");
	if (fails) {
		printf("powerask: %d of %d checks failed\n", fails, checks);
		return 1;
	}
	printf("powerask: %d checks passed\n", checks);
	return 0;
}
