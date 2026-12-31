/* SPDX-License-Identifier: GPL-3.0-only */
/* An app's manifest as the in-game menu's Controls pages. See src/appdoc.h. */
#include "appdoc.h"

#include <stdio.h>
#include <string.h>

/* src into dst of cap bytes, cut at a whole character where it is longer */
static void put(char *dst, size_t cap, const char *src)
{
	size_t n = strlen(src);

	if (n >= cap) {
		n = cap - 1;
		while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
	}
	memcpy(dst, src, n);
	dst[n] = '\0';
}

void app_doc_from(const zypack_manifest *m, port_doc *out)
{
	static const struct { const char *button, *key; unsigned dirs; } said[] = {
		{ "a", "A", 0 }, { "b", "B", 0 }, { "x", "X", 0 }, { "y", "Y", 0 },
		{ "l1", "L1", 0 }, { "r1", "R1", 0 }, { "l2", "L2", 0 }, { "r2", "R2", 0 },
		{ "l3", "L3", 0 }, { "r3", "R3", 0 }, { "start", "START", 0 }, { "select", "SELECT", 0 },
		{ "up", "", PD_DIR_UP }, { "down", "", PD_DIR_DOWN }, { "left", "", PD_DIR_LEFT },
		{ "right", "", PD_DIR_RIGHT }, { "dpad", "", PD_DIR_ALL },
		{ "lstick", "Left Stick", 0 }, { "rstick", "Right Stick", 0 },
	};
	size_t k;
	int i;

	memset(out, 0, sizeof *out);
	put(out->title, sizeof out->title, m->name);
	for (i = 0; i < m->ncontrols && out->nsaid < PD_SAID; i++) {
		pd_row *r = &out->said[out->nsaid];

		for (k = 0; k < sizeof said / sizeof said[0]; k++)
			if (!strcmp(m->controls[i].button, said[k].button)) break;
		if (k == sizeof said / sizeof said[0] || !m->controls[i].does[0]) continue;
		put(r->key, sizeof r->key, said[k].key);
		r->dirs = said[k].dirs;
		put(r->said, sizeof r->said, m->controls[i].does);
		out->nsaid++;
	}
}

bool app_doc_read(const char *dir, const char *id, port_doc *out)
{
	char path[1024], text[ZYPACK_FILE_MAX];
	zypack_manifest m;
	size_t n = 0;
	FILE *f;

	memset(out, 0, sizeof *out);
	put(out->title, sizeof out->title, id);
	if (snprintf(path, sizeof path, "%s/zyper.manifest", dir) >= (int)sizeof path) return false;
	if (!(f = fopen(path, "rb"))) return false;
	n = fread(text, 1, sizeof text, f);
	/* One byte more than a manifest may have is no manifest */
	if (n == sizeof text && fgetc(f) != EOF) n = 0;
	fclose(f);
	if (!n || !zypack_parse(text, n, &m, NULL, 0) || strcmp(m.id, id) != 0) return false;
	app_doc_from(&m, out);
	return true;
}
