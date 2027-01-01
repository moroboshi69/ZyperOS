/* The words between an app's keeper and portkeys for a send. See sendlink.h. */
#include "sendlink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const WORD[] = { "sent", "part", "none", "refused" };

/* Whether `s` can stand in a line: not empty, no tab, no line break */
static bool plain(const char *s)
{
	return s && *s && !strpbrk(s, "\t\n\r");
}

size_t sendlink_ask(char *out, size_t cap, unsigned n, const char *name, const char *file)
{
	int len;

	if (!plain(name) || !plain(file) || file[0] != '/') return 0;
	len = snprintf(out, cap, "send %u\t%s\t%s\n", n, name, file);
	return len > 0 && (size_t)len < cap && len < SENDLINK_LINE ? (size_t)len : 0;
}

/* A number at `*s`, digits alone, and what follows it */
static bool number(const char **s, unsigned *n)
{
	char *end;
	unsigned long v;

	if (**s < '0' || **s > '9') return false;
	v = strtoul(*s, &end, 10);
	if (end - *s > 9) return false;
	*n = (unsigned)v;
	*s = end;
	return true;
}

bool sendlink_ask_read(const char *line, unsigned *n, char *name, size_t name_cap, char *file, size_t file_cap)
{
	const char *p = line, *tab;

	if (!line || strncmp(p, "send ", 5) != 0) return false;
	p += 5;
	if (!number(&p, n) || *p != '\t') return false;
	p++;
	if (!(tab = strchr(p, '\t')) || tab == p || (size_t)(tab - p) >= name_cap) return false;
	memcpy(name, p, (size_t)(tab - p));
	name[tab - p] = '\0';
	p = tab + 1;
	if (*p != '/' || strpbrk(p, "\t\n\r") || strlen(p) >= file_cap) return false;
	snprintf(file, file_cap, "%s", p);
	return true;
}

size_t sendlink_taken(char *out, size_t cap, unsigned n)
{
	const int len = snprintf(out, cap, "taken %u\n", n);

	return len > 0 && (size_t)len < cap ? (size_t)len : 0;
}

size_t sendlink_ended(char *out, size_t cap, unsigned n, enum sendlink_end end)
{
	int len;

	if ((unsigned)end >= sizeof WORD / sizeof *WORD) return 0;
	len = snprintf(out, cap, "end %u %s\n", n, WORD[end]);
	return len > 0 && (size_t)len < cap ? (size_t)len : 0;
}

void sendlink_init(struct sendlink *l)
{
	l->at = SENDLINK_IDLE;
	l->n = 0;
	l->asked_ms = 0;
}

bool sendlink_begin(struct sendlink *l, unsigned n, long now_ms)
{
	if (l->at != SENDLINK_IDLE) return false;
	l->at = SENDLINK_ASKED;
	l->n = n;
	l->asked_ms = now_ms;
	return true;
}

enum sendlink_do sendlink_step(struct sendlink *l, const char *line, bool gone, long now_ms, enum sendlink_end *end)
{
	const char *p;
	unsigned n, i;

	if (l->at == SENDLINK_IDLE) return SENDLINK_WAIT;
	/* A line of this request; any other line is an earlier one's, or no line */
	if (line && strncmp(line, "taken ", 6) == 0) {
		p = line + 6;
		if (number(&p, &n) && !*p && n == l->n && l->at == SENDLINK_ASKED) l->at = SENDLINK_TAKEN;
	} else if (line && strncmp(line, "end ", 4) == 0) {
		p = line + 4;
		if (number(&p, &n) && *p == ' ' && n == l->n) {
			for (i = 0; i < sizeof WORD / sizeof *WORD; i++)
				if (strcmp(p + 1, WORD[i]) == 0) {
					*end = (enum sendlink_end)i;
					l->at = SENDLINK_IDLE;
					/* portkeys continued the app before it said so; an end
					 * with no "taken" before it showed no page at all */
					return SENDLINK_OVER;
				}
		}
	}
	if (gone) {
		/* portkeys went away: before "taken" the app was never stopped;
		 * after it the app may be, and nobody else will continue it */
		const bool taken = l->at == SENDLINK_TAKEN;

		*end = taken ? SENDLINK_NONE : SENDLINK_REFUSED;
		l->at = SENDLINK_IDLE;
		return taken ? SENDLINK_OVER_CONTINUE : SENDLINK_OVER;
	}
	if (l->at == SENDLINK_ASKED && now_ms - l->asked_ms >= SENDLINK_TAKE_MS) {
		*end = SENDLINK_REFUSED;
		l->at = SENDLINK_IDLE;
		return SENDLINK_OVER;
	}
	return SENDLINK_WAIT;
}
