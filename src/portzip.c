/* SPDX-License-Identifier: GPL-3.0-only */
/* What the installer of a port's zip said, and its words. See src/portzip.h;
 * the running of it is src/portzip_run.c's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "i18n.h"
#include "portzip.h"

static const struct { const char *word; toast_tone tone; } KINDS[] = {
	[PZ_INSTALLING] = { "installing", TOAST_PLAIN },
	[PZ_INSTALLED]  = { "installed",  TOAST_DONE },
	[PZ_NO_ROOM]    = { "no-room",    TOAST_WARNING },
	[PZ_NOT_PORT]   = { "not-port",   TOAST_FAILED },
	[PZ_THERE]      = { "there",      TOAST_PLAIN },
	[PZ_NEED_PM]    = { "need-pm",    TOAST_WARNING },
};

/* NUMBER, KIND, BYTES and NAME, a tab between; false for any other line */
static bool line_of(const char *p, size_t len, pz_line *l)
{
	char buf[512], *word, *bytes, *name, *end;
	size_t k;

	if (len >= sizeof buf) len = sizeof buf - 1;
	memcpy(buf, p, len);
	buf[len] = '\0';
	l->n = strtol(buf, &end, 10);
	if (end == buf || *end != '\t' || l->n <= 0) return false;
	word = end + 1;
	if (!(bytes = strchr(word, '\t'))) return false;
	*bytes++ = '\0';
	if (!(name = strchr(bytes, '\t')) || !name[1]) return false;
	*name++ = '\0';
	l->bytes = strtoull(bytes, NULL, 10);
	/* A long name ends at a whole character */
	k = strlen(name);
	if (k >= sizeof l->name) {
		k = sizeof l->name - 1;
		while (k && ((unsigned char)name[k] & 0xc0) == 0x80) k--;
	}
	memcpy(l->name, name, k);
	l->name[k] = '\0';
	for (k = 0; k < sizeof KINDS / sizeof *KINDS; k++)
		if (!strcmp(word, KINDS[k].word)) {
			l->kind = (pz_kind)k;
			return true;
		}
	return false;
}

int pz_parse(const char *text, long seen, pz_line out[PZ_MAX], long *last)
{
	const char *p = text, *e;
	int n = 0;

	*last = seen;
	/* The last line has its end too: one without is half written */
	for (; (e = strchr(p, '\n')); p = e + 1) {
		pz_line l;

		if (!line_of(p, (size_t)(e - p), &l) || l.n <= seen) continue;
		if (l.n > *last) *last = l.n;
		if (n && out[n - 1].kind == PZ_INSTALLING) n--;   /* it ended: this line is how */
		if (n == PZ_MAX) memmove(out, out + 1, sizeof *out * (size_t)--n);
		out[n++] = l;
	}
	return n;
}

void pz_text(const pz_line *l, const char *size, char *out, size_t n)
{
	switch (l->kind) {
	case PZ_INSTALLING: snprintf(out, n, T(S_PORTZIP_INSTALLING), l->name); break;
	case PZ_INSTALLED:  snprintf(out, n, T(S_PORTZIP_INSTALLED), l->name); break;
	case PZ_NOT_PORT:   snprintf(out, n, T(S_PORTZIP_NOT_PORT), l->name); break;
	case PZ_THERE:      snprintf(out, n, T(S_PORTZIP_THERE), l->name); break;
	case PZ_NEED_PM:    snprintf(out, n, T(S_PORTZIP_NEED_PM), l->name); break;
	case PZ_NO_ROOM:    snprintf(out, n, T(S_PORTZIP_NO_ROOM), l->name, size); break;
	}
}

toast_tone pz_tone(pz_kind k)
{
	return KINDS[k].tone;
}
