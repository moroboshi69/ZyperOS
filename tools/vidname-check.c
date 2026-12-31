/* SPDX-License-Identifier: GPL-3.0-only */
/* check-vidname: what a video's name says (src/vidname.h). Every name here is
 * a shape people's cards have; the shows are made up. */
#include "../src/vidname.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c, ...) do { \
	if (c) { printf("  ok   "); } else { printf("  FAIL "); failures++; } \
	printf(__VA_ARGS__); printf("\n"); } while (0)

static void episodes(void)
{
	static const struct { const char *file; vn_how how; int s, e; const char *title, *show; } T[] = {
		{ "Night.Ferry.S01E03.Harbor.Watch.720p.WEB.x264-GRP.mkv", VN_SURE, 1, 3, "Harbor Watch", "Night Ferry" },
		{ "Night Ferry - S01E03 - Harbor Watch.mkv",  VN_SURE, 1, 3, "Harbor Watch", "Night Ferry" },
		{ "night_ferry_s1e3.mp4",                     VN_SURE, 1, 3, "", "night ferry" },
		{ "Night Ferry S01 E03 Harbor Watch.mp4",     VN_SURE, 1, 3, "Harbor Watch", "Night Ferry" },
		{ "Night.Ferry.S01E03.1080p.WEB-DL.DDP5.1.H.264-GRP.mkv", VN_SURE, 1, 3, "", "Night Ferry" },
		{ "Night Ferry S01E01-E02 Low Tide.mkv",      VN_SURE, 1, 1, "Low Tide", "Night Ferry" },
		{ "Night Ferry S01E01-02 Low Tide.mkv",       VN_SURE, 1, 1, "Low Tide", "Night Ferry" },
		{ "Night Ferry S01E05-10 Knots.mkv",          VN_SURE, 1, 5, "10 Knots", "Night Ferry" },
		{ "Night Ferry S00E02 The Making.mkv",        VN_SURE, 0, 2, "The Making", "Night Ferry" },
		{ "Orbit Nine - 2x04 - Cold Start.mp4",       VN_SURE, 2, 4, "Cold Start", "Orbit Nine" },
		{ "Orbit Nine Season 2 Episode 4.mp4",        VN_SURE, 2, 4, "", "Orbit Nine" },
		{ "Episode 10 - Pho.mp4",                     VN_WORD, -1, 10, "Pho", "" },
		{ "Ep. 3.mp4",                                VN_WORD, -1, 3, "", "" },
		{ "Episódio 3 - O Porto.mp4",                 VN_WORD, -1, 3, "O Porto", "" },
		{ "Folge 12 Nachtschicht.mp4",                VN_WORD, -1, 12, "Nachtschicht", "" },
		{ "第3話 港.mp4",                              VN_WORD, -1, 3, "港", "" },
		{ "3화 항구.mp4",                              VN_WORD, -1, 3, "항구", "" },
		{ "[Group] Clay Harbor - 07 [1080p][A1B2C3D4].mkv", VN_NUMBER, -1, 7, "", "Clay Harbor" },
		{ "[Group] Clay Harbor - 07v2 (BD 1080p).mkv", VN_NUMBER, -1, 7, "", "Clay Harbor" },
		{ "Clay Harbor - 1071.mkv",                   VN_NUMBER, -1, 1071, "", "Clay Harbor" },
		{ "1071 The Long Way Home.mp4",               VN_NUMBER, -1, 1071, "The Long Way Home", "" },
		{ "1071.mp4",                                 VN_NUMBER, -1, 1071, "", "" },
		{ "Clay Harbor 1071.mkv",                     VN_NUMBER, -1, 1071, "", "Clay Harbor" },
		{ "1917.mkv",                                 VN_NONE, -1, -1, "1917", "" },
		{ "2001 A Space Odyssey.mkv",                 VN_NONE, -1, -1, "2001 A Space Odyssey", "" },
		{ "03 Rusty Learns to Whistle.mp4",           VN_NUMBER, -1, 3, "Rusty Learns to Whistle", "" },
		{ "3. Rusty Learns to Whistle.mp4",           VN_NUMBER, -1, 3, "Rusty Learns to Whistle", "" },
		{ "07.mp4",                                   VN_NUMBER, -1, 7, "", "" },
		{ "Cooking 04.mp4",                           VN_NUMBER, -1, 4, "", "Cooking" },
		{ "The Making of the Boat.mp4",               VN_NONE, -1, -1, "The Making of the Boat", "" },
		{ "Wonder Woman 1984.mkv",                    VN_NONE, -1, -1, "Wonder Woman 1984", "" },
		{ "Sintel.1920x1080.mp4",                     VN_NONE, -1, -1, "Sintel 1920x1080", "" },
		{ "Toy Boat 2.mkv",                           VN_NONE, -1, -1, "Toy Boat 2", "" },
		{ "A Web of Lies.mkv",                        VN_NONE, -1, -1, "A Web of Lies", "" },
	};
	size_t i;

	printf("an episode's file\n");
	for (i = 0; i < sizeof T / sizeof *T; i++) {
		vn_episode v;

		vn_read(T[i].file, &v);
		CHECK(v.how == T[i].how && v.season == T[i].s && v.episode == T[i].e &&
		      !strcmp(v.title, T[i].title) && !strcmp(v.show, T[i].show),
		      "%s: %d, S%d E%d \"%s\" of \"%s\"", T[i].file, v.how, v.season, v.episode, v.title, v.show);
	}
}

static void seasons(void)
{
	static const struct { const char *dir; vn_folder is; int s; const char *show; } T[] = {
		{ "Season 2", VN_SEASON, 2, "" },         { "season_02", VN_SEASON, 2, "" },
		{ "S02", VN_SEASON, 2, "" },              { "Specials", VN_SEASON, 0, "" },
		{ "Temporada 3", VN_SEASON, 3, "" },      { "Staffel 1", VN_SEASON, 1, "" },
		{ "第2季", VN_SEASON, 2, "" },             { "시즌 2", VN_SEASON, 2, "" },
		{ "Night Ferry S02", VN_SEASON, 2, "Night Ferry" },
		{ "Night.Ferry.S02.1080p.WEB-DL.x264-GRP", VN_SEASON, 2, "Night Ferry" },
		{ "Night Ferry - Season 2", VN_SEASON, 2, "Night Ferry" },
		{ "Season 1 (2019)", VN_SEASON, 1, "" },
		{ "2", VN_SEASON_BARE, 2, "" },           { "Extras", VN_EXTRAS, 0, "" },
		{ "Night Ferry S01-S03", VN_NO_SEASON, 0, "" },
		{ "Movies", VN_NO_SEASON, 0, "" },        { "2010", VN_NO_SEASON, 0, "" },
		{ "Four Seasons", VN_NO_SEASON, 0, "" },
	};
	size_t i;

	printf("a season's folder\n");
	for (i = 0; i < sizeof T / sizeof *T; i++) {
		char show[VN_NAME];
		int s;
		vn_folder is = vn_season(T[i].dir, &s, show);

		CHECK(is == T[i].is && s == T[i].s && !strcmp(show, T[i].show),
		      "%s: %d, season %d of \"%s\"", T[i].dir, is, s, show);
	}
}

static void films(void)
{
	static const struct { const char *name, *title; int year; } T[] = {
		{ "Sintel (2010)", "Sintel", 2010 },
		{ "Sintel.2010.1080p.BluRay.x264-GRP.mkv", "Sintel", 2010 },
		{ "Sintel.mkv", "Sintel", 0 },
		{ "12 Angry Men.mkv", "12 Angry Men", 0 },
		{ "Wonder Woman 1984.mkv", "Wonder Woman 1984", 0 },
		{ "Blade.Runner.2049.2017.2160p.mkv", "Blade Runner 2049", 2017 },
		{ "2001 A Space Odyssey (1968).mkv", "2001 A Space Odyssey", 1968 },
		{ "Big Buck Bunny (2008) Director's Cut.mp4", "Big Buck Bunny Director's Cut", 2008 },
		{ "Mr. Boat.mp4", "Mr. Boat", 0 },
		{ "John Mayer - Where the Light Is.mp4", "John Mayer - Where the Light Is", 0 },
		{ "1080p.mkv", "1080p", 0 },
	};
	size_t i;

	printf("a film\n");
	for (i = 0; i < sizeof T / sizeof *T; i++) {
		char t[VN_NAME];
		int y;

		vn_film(T[i].name, t, &y);
		CHECK(!strcmp(t, T[i].title) && y == T[i].year, "%s: \"%s\", %d", T[i].name, t, y);
	}
}

static void order(void)
{
	char longname[600];
	vn_episode v;

	printf("order, one show's names, samples\n");
	CHECK(vn_cmp("Episode 9.mp4", "Episode 10.mp4") < 0, "9 before 10");
	CHECK(vn_cmp("Episode 010.mp4", "episode 9.mp4") > 0, "010 after 9");
	CHECK(vn_cmp("a", "B") < 0 && vn_cmp("b", "A") > 0, "case aside");
	CHECK(vn_cmp("Same", "Same") == 0 && vn_cmp("same", "Same") != 0, "never equal for two names");
	CHECK(vn_same("Night Ferry", "night.ferry") && vn_same("Night Ferry (2019)", "Night Ferry") &&
	      vn_same("Night Ferry 2019", "Night Ferry (2019)"), "one show however it is spelled");
	CHECK(!vn_same("Night Ferry (1978)", "Night Ferry (2019)") && !vn_same("Base 1999", "Base") &&
	      !vn_same("Night.Ferry.1978", "Night.Ferry.2019"), "two shows of one name by their years");
	CHECK(!vn_same("Night Ferry", "Night Ferries"), "two shows");
	CHECK(vn_sample("sample.mkv") && vn_sample("night.ferry.s01e01-sample.mkv") && vn_sample("Sample"),
	      "a release's sample");
	CHECK(!vn_sample("Free Samples of Love.mkv") && !vn_sample("Resample.mkv"), "not a sample");
	memset(longname, 'a', sizeof longname);
	memcpy(longname, "S01E01 ", 7);
	longname[sizeof longname - 1] = '\0';
	vn_read(longname, &v);
	CHECK(v.how == VN_SURE && strlen(v.title) == VN_NAME - 1, "a name longer than its room is cut");
}

int main(void)
{
	printf("vidname: what a video's name says\n");
	episodes();
	seasons();
	films();
	order();
	if (failures) { printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s"); return 1; }
	printf("ok\n");
	return 0;
}
