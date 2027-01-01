/* SPDX-License-Identifier: GPL-3.0-only */
/* The status file: what the store's screens show of a command that runs,
 * written whole to a temporary name and renamed over the old one, so a
 * reader never sees half of it, as System Update's is (update/status.c).
 * store/store.h has every line and every state. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "store.h"

void store_status_write(const store_status *s)
{
	char tmp[1100];
	FILE *f;

	if (!s->path) return;
	if (snprintf(tmp, sizeof tmp, "%s.%ld", s->path, (long)getpid()) >= (int)sizeof tmp) return;
	f = fopen(tmp, "w");
	if (!f) return;
	fprintf(f, "state %s\n", s->state);
	if (s->cmd[0]) fprintf(f, "cmd %s\n", s->cmd);
	if (s->id[0]) fprintf(f, "id %s\n", s->id);
	if (s->build) fprintf(f, "build %ld\n", s->build);
	if (s->version[0]) fprintf(f, "version %s\n", s->version);
	if (s->seq) fprintf(f, "seq %lld\napps %d\n", s->seq, s->apps);
	if (s->total) fprintf(f, "done %llu\ntotal %llu\n", (unsigned long long)s->done, (unsigned long long)s->total);
	if (s->files_total) fprintf(f, "files %d %d\n", s->files_done, s->files_total);
	if (s->need && !strcmp(s->state, "space")) fprintf(f, "need %llu\n", (unsigned long long)s->need);
	if (s->more[0] && !strcmp(s->state, "asks")) fprintf(f, "more %s\n", s->more);
	if (s->counted) fprintf(f, "updated %d\nwaiting %d\n", s->updated, s->waiting);
	if (s->message[0]) fprintf(f, "message %s\n", s->message);
	fprintf(f, "pid %ld\ntime %lld\n", (long)getpid(), (long long)time(NULL));
	if (fclose(f) == 0) rename(tmp, s->path);
	else unlink(tmp);
}
