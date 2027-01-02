/* SPDX-License-Identifier: MIT */
/* What this handheld plays, from the `video` lines of its facts (the file's
 * other lines are libzyper's, sdk/src/facts.c). Each line was measured on
 * the handheld; one with none measures itself (measure.c). */
#include "internal.h"

#include <stdio.h>
#include <string.h>

bool zyv__facts_can(const char *path, zy_codec codec, int w, int h, int fps, bool low_delay)
{
	static const char *const NAMES[ZY_CODECS] = { [ZY_CODEC_H264] = "h264", [ZY_CODEC_HEVC] = "hevc" };
	char line[256];
	bool can = false;
	FILE *in = fopen(path, "r");

	if (!in) return false;
	while (!can && fgets(line, sizeof line, in)) {
		char name[16], mode[16] = "";
		int lw, lh, lf;
		const int n = sscanf(line, "video %15s %5d %5d %4d %15s", name, &lw, &lh, &lf, mode);

		/* A last word this reader does not know is a later level's way
		 * to open one, and no answer for the two there are */
		if (n < 4 || strcmp(name, NAMES[codec]) != 0 || lw <= 0 || lh <= 0 || (*mode && strcmp(mode, "low-delay") != 0))
			continue;
		can = low_delay == (*mode != '\0') && (long)w * h <= (long)lw * lh && fps <= lf;
	}
	fclose(in);
	return can;
}

bool zyv__facts_measured(const char *path)
{
	char line[256];
	bool has = false;
	FILE *in = fopen(path, "r");

	if (!in) return false;
	while (!has && fgets(line, sizeof line, in)) has = !strncmp(line, "video ", 6);
	fclose(in);
	return has;
}
