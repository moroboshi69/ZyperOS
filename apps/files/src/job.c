/* SPDX-License-Identifier: MIT */
/* job.c: a copy, a move, a delete or an unpack, on a thread of its own.
 *
 * The screen never waits for a card: the app plans a job, starts it here,
 * and reads how far it is each frame. A copy, a move and a delete are the
 * engine's (fops.h). An unpack is two steps: the zip's files go into a part
 * folder in the folder they are meant for (FOP_PART_PREFIX, so a dead one
 * is known for what it is and never listed), each on the card, and then the
 * engine moves what is in it to its name, which in one folder's card is one
 * rename an item. A stop or a failure removes the part folder: nothing of a
 * half unpack is left under a real name. */
#include "files.h"

#include <SDL.h>

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const fop_hooks *files_hooks;

/* Remove a folder Files made, with what is in it */
static void remove_tree(const char *path)
{
	const char *one = path;
	fop *gone = fop_plan(FOP_DELETE, &one, 1, NULL, NULL, NULL);

	if (!gone) return;
	fop_run(gone);
	fop_free(gone);
}

/* A part folder in `dir`, new: its path into `out`. 0, or an errno. */
static int stage_make(const char *dir, char *out, size_t room)
{
	static atomic_uint turn;

	for (int tries = 0; tries < 100; tries++) {
		const unsigned mix = (unsigned)SDL_GetPerformanceCounter() ^ ((unsigned)getpid() << 12) ^
		                     (atomic_fetch_add(&turn, 1) * 2654435761u);

		if (snprintf(out, room, "%s/" FOP_PART_PREFIX "%06x", dir, mix & 0xffffffu) >= (int)room) return ENAMETOOLONG;
		if (!mkdir(out, 0777)) return 0;
		if (errno != EEXIST) return errno;
	}
	return EEXIST;
}

static fop_err err_of(int sys)
{
	return sys == ENOSPC ? FOP_E_ROOM : sys == ENOENT || sys == ENOTDIR || sys == ENODEV ? FOP_E_GONE :
	       sys == ENAMETOOLONG ? FOP_E_NAME : sys == ENOMEM ? FOP_E_MEMORY : FOP_E_IO;
}

/* The entries the unpack passed by (zip_refused): of the whole file for
 * Extract Here, and for a copy those in what the player named */
static void left_out(job *j, zip *z)
{
	if (j->kind == JOB_EXTRACT) {
		j->left += zip_refused(z, "");
		return;
	}
	for (int i = 0; i < j->n; i++) j->left += zip_refused(z, j->inner[i]);
}

/* Folders carried out of a zip to a card's top. The top itself is not an
 * app's to write, and the folder the system made there is: each folder is
 * unpacked under a part folder inside the one it goes to, and what is in
 * it is then moved to its names there by the engine. */
static void unpack_tops(job *j, zip *z)
{
	int sys = 0, done = 0;

	j->res.state = FOP_DONE;
	for (int i = 0; i < j->n && !sys && j->res.state == FOP_DONE; i++) {
		const char *base = strrchr(j->inner[i], '/');
		char dest[PATH_ROOM], stage[PATH_ROOM], from[PATH_ROOM];
		char **kids = NULL;
		bool unread = false;
		int nkids = 0;

		if (atomic_load(&j->stop)) {
			sys = ECANCELED;
			break;
		}
		base = base ? base + 1 : j->inner[i];
		if (snprintf(dest, sizeof dest, "%s/%s", j->dest, j->top[i]) >= (int)sizeof dest) {
			sys = ENAMETOOLONG;
			break;
		}
		if ((sys = stage_make(dest, stage, sizeof stage))) break;
		sys = zip_unpack(z, j->inner[i], stage, &j->unpacked, &j->stop, files_hooks);
		if (!sys && snprintf(from, sizeof from, "%s/%s", stage, base) >= (int)sizeof from) sys = ENAMETOOLONG;
		if (!sys) kids = dir_paths(from, &nkids, &unread);
		/* The part folder goes with all in it: nothing of it is moved
		 * unless all of it is known */
		if (unread) sys = EIO;
		/* An empty folder has nothing to move: it is there already */
		if (!sys && nkids) {
			fop_err err = FOP_OK;
			fop *move = fop_plan(FOP_MOVE, (const char *const *)kids, nkids, dest, files_hooks, &err);

			if (!move) {
				j->res.state = FOP_FAILED;
				j->res.err = err;
			} else {
				/* A folder made for it is empty; one that was
				 * there takes what has its names, as the answer said */
				fop_set_clash(move, j->top_made[i] ? FOP_CLASH_KEEP_BOTH : FOP_CLASH_REPLACE);
				if (atomic_load(&j->stop)) fop_stop(move);
				j->res = fop_run(move);
				fop_free(move);
			}
		}
		for (int k = 0; k < nkids; k++) free(kids[k]);
		free(kids);
		remove_tree(stage);
		if (!sys && j->res.state == FOP_DONE) done++;
	}
	if (sys == ECANCELED) {
		j->res.state = FOP_STOPPED;
	} else if (sys) {
		j->res.state = FOP_FAILED;
		j->res.err = err_of(sys);
		j->res.sys = sys;
	}
	j->sys = sys;
	left_out(j, z);
	j->res.items_done = j->res.state == FOP_DONE ? j->n : done;
}

static void unpack(job *j)
{
	zip *z = zip_open(j->zipfile);
	char **staged = NULL, under[PATH_ROOM];
	fop_err err = FOP_OK;
	fop *move = NULL;
	bool unread = false;
	int sys, nstaged = 0;

	memset(&j->res, 0, sizeof j->res);
	if (!z) {
		sys = EILSEQ;
		goto end;
	}
	if (j->top) {
		unpack_tops(j, z);
		zip_close(z);
		return;
	}
	if ((sys = stage_make(j->dest, j->stage, sizeof j->stage))) {
		j->stage[0] = '\0';
		goto end;
	}
	if (j->made[0]) {
		/* All of it, into the folder the system made for it at the top */
		sys = zip_unpack(z, "", j->stage, &j->unpacked, &j->stop, files_hooks);
	} else if (j->kind == JOB_EXTRACT) {
		/* All of it, into a folder of the zip's own name */
		if (snprintf(under, sizeof under, "%s/%s", j->stage, j->inner[0]) >= (int)sizeof under) sys = ENAMETOOLONG;
		else if (mkdir(under, 0777)) sys = errno;
		else sys = zip_unpack(z, "", under, &j->unpacked, &j->stop, files_hooks);
	} else {
		for (int i = 0; i < j->n && !sys; i++)
			sys = zip_unpack(z, j->inner[i], j->stage, &j->unpacked, &j->stop, files_hooks);
	}
	if (sys) goto end;
	/* What is in the part folder now goes to its name, by the engine: all
	 * of it, or nothing, since the part folder goes with what is left */
	staged = dir_paths(j->stage, &nstaged, &unread);
	if (unread || !nstaged) {
		sys = unread ? EIO : EILSEQ;
		goto end;
	}
	if (atomic_load(&j->stop)) {
		sys = ECANCELED;
		goto end;
	}
	if (!(move = fop_plan(FOP_MOVE, (const char *const *)staged, nstaged, j->dest, files_hooks, &err))) {
		j->res.state = FOP_FAILED;
		j->res.err = err;
		goto end;
	}
	fop_set_clash(move, j->kind == JOB_EXTRACT ? FOP_CLASH_KEEP_BOTH : j->way);
	if (atomic_load(&j->stop)) fop_stop(move);
	j->res = fop_run(move);

end:
	if (sys == ECANCELED) {
		j->res.state = FOP_STOPPED;
	} else if (sys) {
		j->res.state = FOP_FAILED;
		j->res.err = err_of(sys);
		j->res.sys = sys;
	}
	j->sys = sys;
	left_out(j, z);
	if (j->res.state == FOP_DONE) j->res.items_done = j->n;
	else j->res.items_done = 0;
	fop_free(move);
	for (int i = 0; i < nstaged; i++) free(staged[i]);
	free(staged);
	zip_close(z);
	if (j->stage[0]) remove_tree(j->stage);
}

static void *run(void *arg)
{
	job *j = arg;

	if (j->kind == JOB_EXTRACT || j->kind == JOB_UNZIP) {
		unpack(j);
	} else {
		/* Its steps in turn: the first that does not end well ends the job */
		memset(&j->res, 0, sizeof j->res);
		j->res.state = FOP_DONE;
		for (int i = 0; i < j->nsteps; i++) {
			if (atomic_load(&j->stop)) {
				j->res.state = FOP_STOPPED;
				break;
			}
			if (j->step[i].plan) {
				const fop_result one = fop_run(j->step[i].plan);

				snprintf(j->step[i].landed, sizeof j->step[i].landed, "%s", one.first);

				/* What the one job of most jobs says is the whole of it */
				if (j->nsteps == 1 || one.state != FOP_DONE) j->res = one;
				j->left += one.skipped;
				if (one.state != FOP_DONE) break;
			}
			atomic_store(&j->steps_done, i + 1);
		}
	}
	atomic_store(&j->over, true);
	return NULL;
}

bool job_add(job *j, fop *plan, const char *gone, int gone_card)
{
	step *more = realloc(j->step, (size_t)(j->nsteps + 1) * sizeof *more);

	if (!more) return false;
	j->step = more;
	memset(&more[j->nsteps], 0, sizeof *more);
	more[j->nsteps].plan = plan;
	/* What it moves is said to the system once it has ended (say_moves) */
	if (j->kind == JOB_MOVE && plan) fop_keep_moves(plan);
	more[j->nsteps].gone = gone ? strdup(gone) : NULL;
	more[j->nsteps].gone_card = gone_card;
	more[j->nsteps].gone_bios = false;
	if (gone && !more[j->nsteps].gone) return false;
	j->nsteps++;
	return true;
}

bool job_moves(job *j, const char *was, const char *now, bool into_new)
{
	step *s = &j->step[j->nsteps - 1];

	s->was = strdup(was);
	s->now = strdup(now);
	s->into_new = into_new;
	return s->was && s->now;
}

bool job_start(job *j)
{
	atomic_store(&j->over, false);
	atomic_store(&j->stop, false);
	atomic_store(&j->unpacked, 0);
	atomic_store(&j->steps_done, 0);
	if (pthread_create(&j->thread, NULL, run, j)) return false;
	j->started = true;
	return true;
}

void job_progress(job *j, fop_progress *out)
{
	memset(out, 0, sizeof *out);
	if (j->kind == JOB_EXTRACT || j->kind == JOB_UNZIP) {
		out->items = j->n;
		out->bytes = j->total;
		out->bytes_done = atomic_load(&j->unpacked);
		snprintf(out->name, sizeof out->name, "%s", j->first);
		return;
	}
	if (j->nsteps == 1) {
		fop_progress_of(j->step[0].plan, out);
	} else {
		/* Every step's files and bytes; the items are the steps */
		const int at = atomic_load(&j->steps_done);

		for (int i = 0; i < j->nsteps; i++) {
			fop_progress one;

			if (!j->step[i].plan) continue;
			fop_progress_of(j->step[i].plan, &one);
			out->files += one.files;
			out->files_done += one.files_done;
			out->bytes += one.bytes;
			out->bytes_done += one.bytes_done;
			if (i == at) snprintf(out->name, sizeof out->name, "%s", one.name);
		}
		out->items_done = at;
	}
	out->items = j->n;
	if (!out->name[0]) snprintf(out->name, sizeof out->name, "%s", j->first);
}

void job_ask_stop(job *j)
{
	j->asked_stop = true;
	atomic_store(&j->stop, true);
	for (int i = 0; i < j->nsteps; i++)
		if (j->step[i].plan) fop_stop(j->step[i].plan);
}

void job_join(job *j)
{
	if (!j->started) return;
	pthread_join(j->thread, NULL);
	j->started = false;
}

void job_free(job *j)
{
	if (!j) return;
	job_join(j);
	for (int i = 0; i < j->nsteps; i++) {
		fop_free(j->step[i].plan);
		free(j->step[i].gone);
		free(j->step[i].was);
		free(j->step[i].now);
	}
	free(j->step);
	for (int i = 0; j->inner && i < j->n; i++) free(j->inner[i]);
	free(j->inner);
	free(j->top);
	free(j->top_made);
	free(j);
}

bool job_remove_empty(const char *path)
{
	/* A folder with something still in it stays: what the engine left
	 * there (a link, a thing that is no file) is not Files' to remove */
	return !rmdir(path) || errno == ENOTEMPTY || errno == EEXIST || errno == ENOENT;
}

void job_sweep(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *de;
	char **left = NULL, **more, path[PATH_ROOM];
	struct stat st;
	int n = 0;

	if (!d) return;
	/* The names first: the folder is not read while it changes */
	while ((de = readdir(d))) {
		if (strncmp(de->d_name, FOP_PART_PREFIX, strlen(FOP_PART_PREFIX))) continue;
		if (snprintf(path, sizeof path, "%s/%s", dir, de->d_name) >= (int)sizeof path) continue;
		if (lstat(path, &st) || !S_ISDIR(st.st_mode)) continue;
		if (!(more = realloc(left, (size_t)(n + 1) * sizeof *left))) break;
		left = more;
		if (!(left[n] = strdup(path))) break;
		n++;
	}
	closedir(d);
	for (int i = 0; i < n; i++) {
		/* What in it can be an entry of `dir` is put aside, and the rest goes */
		if (!fop_spare(left[i], dir, files_hooks)) remove_tree(left[i]);
		free(left[i]);
	}
	free(left);
	/* And the engine's own, a part that is a file */
	fop_sweep_parts(dir);
}
