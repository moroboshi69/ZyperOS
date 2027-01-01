/* SPDX-License-Identifier: GPL-3.0-only */
/* See tapewords.h */
#include "tapewords.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	const char *key;
	size_t len;
	bool plain;
	int lines;
	tape_word line[2];
} entry;

static uint8_t *g_file;
static entry    g_e[TAPEWORDS_MAX];
static int      g_n;

static unsigned get16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }

static bool read_all(const uint8_t *p, size_t n)
{
	size_t at = 8;
	unsigned want, i;
	int j;

	if (n < 8 || memcmp(p, TAPEWORDS_MAGIC, 4) || get16(p + 4) != TAPEWORDS_VERSION) return false;
	if ((want = get16(p + 6)) > TAPEWORDS_MAX) return false;
	for (i = 0; i < want; i++) {
		entry *e = &g_e[i];

		if (n - at < 2) return false;
		e->plain = p[at] != 0;
		e->len = p[at + 1];
		at += 2;
		if (n - at < e->len + 1) return false;
		e->key = (const char *)p + at;
		at += e->len;
		e->lines = p[at++];
		if (e->lines < 1 || e->lines > 2) return false;
		for (j = 0; j < e->lines; j++) {
			tape_word *w = &e->line[j];

			if (n - at < 8) return false;
			w->w = (int)get16(p + at);
			w->h = (int)get16(p + at + 2);
			w->cap_y = (int)get16(p + at + 4);
			w->cap_h = (int)get16(p + at + 6);
			at += 8;
			if (w->w < 1 || w->h < 1 || w->w > TAPEWORDS_MAX_W || w->h > TAPEWORDS_MAX_H || w->cap_h < 1 ||
			    w->cap_y + w->cap_h > w->h || n - at < (size_t)w->w * (size_t)w->h)
				return false;
			w->px = p + at;
			at += (size_t)w->w * (size_t)w->h;
		}
	}
	g_n = (int)want;
	return true;
}

bool tapewords_load(const char *path)
{
	FILE *f;
	long n;

	free(g_file);
	g_file = NULL;
	g_n = 0;
	if (!path || !*path) return true;
	if (!(f = fopen(path, "rb"))) return false;
	if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 8 || n > 8 << 20 || fseek(f, 0, SEEK_SET) ||
	    !(g_file = malloc((size_t)n)) || fread(g_file, 1, (size_t)n, f) != (size_t)n || !read_all(g_file, (size_t)n)) {
		fclose(f);
		free(g_file);
		g_file = NULL;
		return false;
	}
	fclose(f);
	return true;
}

bool tapewords_on(void) { return g_n > 0; }

const tape_word *tapewords_find(const char *key, size_t len, int line, bool plain)
{
	int i;

	for (i = 0; i < g_n; i++)
		if (g_e[i].len == len && line < g_e[i].lines && (plain || !g_e[i].plain) && !memcmp(g_e[i].key, key, len))
			return &g_e[i].line[line];
	return NULL;
}
