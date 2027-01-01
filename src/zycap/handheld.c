/* SPDX-License-Identifier: GPL-3.0-only */
/* source.h on a handheld with a DRM display: the panel, by the GPU or else by
 * the CPU. The sound is tap.c's. */
#include "cpuread.h"
#include "gpu.h"
#include "panel.h"
#include "source.h"

#include <stdio.h>

static enum { UNKNOWN, GPU, CPU } g_by;
static bool g_cpu;                    /* --cpu */
static bool g_rgb;
static bool g_made;                   /* the GPU's picture is out */

static void choose(void)
{
	if (g_by != UNKNOWN) return;
	g_by = !g_cpu && gpu_open() ? GPU : CPU;
	if (g_by == CPU) gpu_close();
}

/* The picture's size for the panel's: upright, and even as an encoder has it */
static bool whole(const panel_fb *f, bool half, cap_slot *is, bool *turn)
{
	*turn = f->h > f->w;
	is->w = (*turn ? f->h : f->w) / (half ? 2 : 1) & ~1u;
	is->h = (*turn ? f->w : f->h) / (half ? 2 : 1) & ~1u;
	is->fmt = g_by == GPU && !g_rgb ? CAP_NV12 : CAP_XRGB8888;
	/* Every such panel's pixels are square */
	is->aspect = is->h ? (uint32_t)(((uint64_t)is->w << 16) / is->h) : 0;
	return cap_bytes(is) != 0;
}

bool source_is(bool half, cap_slot *is)
{
	const panel_fb *f = panel_shows();
	bool turn;

	choose();
	return f && whole(f, half, is, &turn);
}

static void cpu(void)
{
	fprintf(stderr, "zycap: the CPU reads the panel from here\n");
	gpu_close();
	g_by = CPU;
}

static const uint8_t *take(source_job *job, double *ms)
{
	const uint8_t *px;

	if (g_by != GPU || gpu_fd() < 0) return NULL;
	if (!gpu_take(job, ms, &px)) {
		cpu();
		return NULL;
	}
	g_made = px != NULL;
	/* Check the sign again after the GPU finished. A sign that has
	 * disappeared in the meantime must not cover a queued picture. */
	if (px && (job->is.flags & CAP_SIGNED)) panel_confirm();
	return px;
}

const source_queue source_pending = { gpu_fd, gpu_submitted, take };
void source_rgb(bool ask) { g_rgb = ask; }

const uint8_t *source_look(bool half, cap_slot *is, double *waited)
{
	const panel_fb *f = panel_shows();
	bool turn;

	choose();
	*waited = 0;
	if (!f || !whole(f, half, is, &turn)) return NULL;
	if (g_by == GPU) {
		if (gpu_submit(f, is, turn)) return NULL;
		cpu();
		if (!whole(f, half, is, &turn)) return NULL;
	}
	const uint8_t *px = cpuread_make(f, is->w, is->h, turn, half);

	if (px && panel_signed()) panel_confirm();
	return px;
}

void source_done(void)
{
	if (g_made && !gpu_done()) cpu();
	g_made = false;
}

void source_sign(bool ask) { panel_sign(ask); }
bool source_signed(void) { return panel_signed(); }

const char *source_spent(void) { return ""; }

void source_close(void)
{
	gpu_close();
	cpuread_close();
	panel_close();
	g_by = UNKNOWN;
}

bool source_arg(const char *arg)
{
	if (strcmp(arg, "--cpu")) return false;
	return g_cpu = true;
}

const char *source_name(void)
{
	choose();
	return g_by == GPU ? "by the GPU" : "by the CPU";
}
