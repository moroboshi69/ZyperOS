/* SPDX-License-Identifier: GPL-3.0-only */
/* Does MP4 read the Music folder the way its header says?
 *
 *     make check-mp4lib
 *
 * A folder is built under /tmp in both shapes mp4lib understands, with the
 * litter a Mac leaves on a card copied from it, and read back. Then the
 * questions the screens ask of it: which album is this track in, where is that
 * album's cover kept, and which album is each card on the shelf in either of
 * its orders.
 *
 * No SDL, no daemon, no device.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/mp4lib.h"
#include "../src/textadd.h"

static int failures;

#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

static char root[256];

static void touch(const char *rel)
{
	char p[512];
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", root, rel);
	f = fopen(p, "w");
	if (f) fclose(f);
}

static void dir(const char *rel)
{
	char p[512];

	snprintf(p, sizeof p, "%s/%s", root, rel);
	mkdir(p, 0755);
}

static int album_named(const ml_lib *l, const char *name)
{
	int i;

	for (i = 0; i < l->nalbums; i++)
		if (!strcmp(l->albums[i].name, name)) return i;
	return -1;
}

static void names(void)
{
	char out[128];

	printf("track names\n");
	ml_track_name("03 High And Dry.mp3", out, sizeof out);
	CHECK(!strcmp(out, "High And Dry"), "number and space: got \"%s\"", out);
	ml_track_name("01 - Orphan.flac", out, sizeof out);
	CHECK(!strcmp(out, "Orphan"), "number and dash: got \"%s\"", out);
	ml_track_name("1979.mp3", out, sizeof out);
	CHECK(!strcmp(out, "1979"), "a track CALLED a number keeps it: got \"%s\"", out);
	ml_track_name("Intro.opus", out, sizeof out);
	CHECK(!strcmp(out, "Intro"), "no number: got \"%s\"", out);

	/* Names some downloads come with, dots and underscores for spaces, shown
	 * with spaces; the card's names are left as they are */
	printf("names with dots for spaces\n");
	ml_track_name("01..American.Music.mp3", out, sizeof out);
	CHECK(!strcmp(out, "American Music"), "dotted track: got \"%s\"", out);
	ml_track_name("31..Good.Feeling.(Live.At.The.Boathouse._.1991).mp3", out, sizeof out);
	CHECK(!strcmp(out, "Good Feeling (Live At The Boathouse 1991)"),
	      "a track keeps its year: got \"%s\"", out);
	ml_track_name("06..Used.To.Be.mp3", out, sizeof out);
	CHECK(!strcmp(out, "Used To Be"), "short words between: got \"%s\"", out);
	ml_track_name("16..He.Likes.Me.mp3", out, sizeof out);
	CHECK(!strcmp(out, "He Likes Me"), "one long word of three: got \"%s\"", out);
	ml_track_name("07 R.E.M..mp3", out, sizeof out);
	CHECK(!strcmp(out, "R.E.M."), "initials keep their dots: got \"%s\"", out);
	ml_track_name("02 Mr. Brightside.mp3", out, sizeof out);
	CHECK(!strcmp(out, "Mr. Brightside"), "a name with spaces is left alone: got \"%s\"", out);

	snprintf(out, sizeof out, "%s",
	         "Violent.Femmes.-.Why.Do.Birds.Sing_._Deluxe.Edition_._2021_.Mp3.320kbps._PMEDIA_._-xpost");
	ml_clean_album(out, "Violent Femmes");
	CHECK(!strcmp(out, "Why Do Birds Sing Deluxe Edition"),
	      "a release name: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "Violent.Femmes.-.Why.Do.Birds.Sing.2021.MP3");
	ml_clean_album(out, NULL);
	CHECK(!strcmp(out, "Violent Femmes - Why Do Birds Sing"),
	      "a release name standing as its own artist: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "George.Orwell.-.1984.MP3");
	ml_clean_album(out, "George Orwell");
	CHECK(!strcmp(out, "1984"), "a year as the whole title stays: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "The Bends");
	ml_clean_album(out, "Radiohead");
	CHECK(!strcmp(out, "The Bends"), "an ordinary name is left alone: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "Pablo Honey 1993");
	ml_clean_album(out, "Radiohead");
	CHECK(!strcmp(out, "Pablo Honey 1993"),
	      "a year in a spaced name stays: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "R.E.M.");
	ml_clean_words(out);
	CHECK(!strcmp(out, "R.E.M."), "an artist's initials stay: got \"%s\"", out);

	/* What plays */
	printf("what plays\n");
	CHECK(ml_is_audio("01 Song.mp4") && ml_is_audio("01 Song.MP4"), "an mp4 plays");
	CHECK(ml_is_audio("Book 3.m4b"), "an m4b plays");
	CHECK(!ml_is_audio("01 Song.m4p"), "a locked m4p does not");
	CHECK(!ml_is_audio(".hidden.mp3"), "a hidden file does not");

	/* The same as names on the card, for Tidy names */
	printf("names to rename to\n");
	CHECK(ml_tidy_file("01..American.Music.mp3", out, sizeof out) &&
	      !strcmp(out, "01 American Music.mp3"), "a track keeps its number: got \"%s\"", out);
	CHECK(ml_tidy_file("31..Good.Feeling.(Live.At.The.Boathouse._.1991).mp3", out, sizeof out) &&
	      !strcmp(out, "31 Good Feeling (Live At The Boathouse 1991).mp3"),
	      "and its year: got \"%s\"", out);
	CHECK(ml_tidy_file("Used.To.Be.flac", out, sizeof out) && !strcmp(out, "Used To Be.flac"),
	      "no number: got \"%s\"", out);
	CHECK(!ml_tidy_file("03 High And Dry.mp3", out, sizeof out), "a tidy name is left alone");
	CHECK(!ml_tidy_file("07 R.E.M..mp3", out, sizeof out), "initials are left alone");
	CHECK(!ml_tidy_file("1979.mp3", out, sizeof out), "a number for a name is left alone");
	CHECK(ml_tidy_file("03..Toes.mp3", out, sizeof out) && !strcmp(out, "03 Toes.mp3"),
	      "a one-word track loses its dots: got \"%s\"", out);
	CHECK(ml_tidy_file("03_Toes.mp3", out, sizeof out) && !strcmp(out, "03 Toes.mp3"),
	      "and its underscore: got \"%s\"", out);
	CHECK(!ml_tidy_file("03. Toes.mp3", out, sizeof out), "a number and a dot and a space is left alone");
	CHECK(!ml_tidy_file("03 - Toes.mp3", out, sizeof out), "a number and a dash is left alone");
	CHECK(!ml_tidy_file("1.5.mp3", out, sizeof out), "a number for a title is left alone");
	CHECK(ml_tidy_folder("Violent.Femmes.-.Why.Do.Birds.Sing_._Deluxe.Edition_._2021_.Mp3.320kbps._PMEDIA_._-xpost",
	                     "Violent Femmes", out, sizeof out) &&
	      !strcmp(out, "Why Do Birds Sing Deluxe Edition"), "a release folder: got \"%s\"", out);
	CHECK(!ml_tidy_folder("The Bends", "Radiohead", out, sizeof out), "a tidy folder is left alone");
}

static void scan(void)
{
	ml_lib l;
	char base[512], want[512];
	int bends, bends2, pod, i;

	printf("the folder\n");
	dir("Radiohead");
	dir("Radiohead/The Bends");
	dir("Radiohead/The Bends 2");
	dir("Radiohead/.media");
	dir("Podcast");
	dir("Empty");
	touch("Radiohead/The Bends/02 Bones.mp3");
	touch("Radiohead/The Bends/01 Planet Telex.mp3");
	touch("Radiohead/The Bends/._01 Planet Telex.mp3");   /* AppleDouble */
	touch("Radiohead/The Bends/notes.txt");
	touch("Radiohead/The Bends 2/01 Bonus.mp3");
	touch("Radiohead/.media/The Bends.jpg");               /* a cover, not an album */
	touch("Podcast/ep1.mp3");
	touch("loose.mp3");                                   /* under the root: no album */
	dir("Singles");                                       /* where the launcher moves it */
	touch("Singles/A Single.mp3");

	CHECK(ml_scan(root, &l), "a folder that is there scans");
	CHECK(l.nartists == 3, "two artists with music and Singles, not the empty one: %d",
	      l.nartists);
	CHECK(l.nalbums == 4, "three albums and Singles, and .media is not one: %d", l.nalbums);
	CHECK(l.ntracks == 5, "five tracks, no AppleDouble, no text, nothing loose: %d",
	      l.ntracks);

	printf("Singles\n");
	{
		int s = album_named(&l, ML_SINGLES);

		CHECK(s >= 0 && l.albums[s].singles && !l.albums[s].book,
		      "Music/Singles is an album marked as Singles");
		CHECK(album_named(&l, "The Bends") >= 0 &&
		      !l.albums[album_named(&l, "The Bends")].singles,
		      "and no other album is");
	}

	bends  = album_named(&l, "The Bends");
	bends2 = album_named(&l, "The Bends 2");
	pod    = album_named(&l, "Podcast");
	CHECK(bends >= 0 && bends2 >= 0 && pod >= 0, "the albums are named by folder");
	if (bends < 0 || bends2 < 0 || pod < 0) { ml_free(&l); return; }
	CHECK(l.albums[bends].n == 2, "The Bends has two tracks: %d", l.albums[bends].n);
	CHECK(!strcmp(l.tracks[l.albums[bends].first].name, "Planet Telex"),
	      "sorted by file name, shown without the number: \"%s\"",
	      l.tracks[l.albums[bends].first].name);

	printf("which album a track is in\n");
	CHECK(ml_album_of(&l, "Radiohead/The Bends/02 Bones.mp3") == bends,
	      "a track in The Bends");
	CHECK(ml_album_of(&l, "Radiohead/The Bends 2/01 Bonus.mp3") == bends2,
	      "a folder whose name starts with another's is its own album");
	CHECK(ml_album_of(&l, "Podcast/ep1.mp3") == pod, "the flat shape");
	CHECK(ml_album_of(&l, "Radiohead/Pablo Honey/01 You.mp3") == -1,
	      "a folder the scan never saw");
	CHECK(ml_album_of(&l, "") == -1, "nothing playing");

	printf("where covers are kept\n");
	ml_cover_base(root, &l, bends, base, sizeof base);
	snprintf(want, sizeof want, "%s/Radiohead/.media/The Bends", root);
	CHECK(!strcmp(base, want), "beside the album: got %s", base);
	ml_cover_base(root, &l, pod, base, sizeof base);
	snprintf(want, sizeof want, "%s/.media/Podcast", root);
	CHECK(!strcmp(base, want), "under the root for the flat shape: got %s", base);
	ml_cover_base(root, &l, l.nalbums, base, sizeof base);
	CHECK(base[0] == '\0', "no album, no path");

	for (i = 0; i < l.ntracks; i++)
		CHECK(l.tracks[i].path[0] != '/', "paths are relative: %s", l.tracks[i].path);
	ml_free(&l);
}

/* The shelf's two orders, on a folder where they differ: two artists with a
 * "Greatest Hits" each, and an album named in lower case, which has to sort
 * where its letters say and not after every capital. */
static void orders(void)
{
	static const char *const want[] = {
		"amnesiac", "Greatest Hits", "Greatest Hits", "Parklife", "The Bends"
	};
	char sub[300];
	ml_lib l;
	int out[8], k;

	printf("the shelf's orders\n");
	CHECK(ml_order_index("album") == ML_BY_ALBUM, "album is stored as \"album\"");
	CHECK(ml_order_index("artist") == ML_BY_ARTIST, "artist as \"artist\"");
	CHECK(ml_order_index("name") == ML_BY_ARTIST && ml_order_index(NULL) == ML_BY_ARTIST,
	      "anything else is the folder's own order");
	CHECK(!strcmp(ml_order_label(ML_BY_ALBUM, false), "Album") &&
	      !strcmp(ml_order_label(ML_BY_ARTIST, false), "Artist"), "what the menu says");
	CHECK(!strcmp(ml_order_label(ML_BY_ALBUM, true), "Title") &&
	      !strcmp(ml_order_label(ML_BY_ARTIST, true), "Author"),
	      "and what it says on the books");
	CHECK(!strcmp(ml_order_name((ml_order)ML_ORDERS), "artist"),
	      "a number out of range reads as the first order, not past the table");

	dir("o");
	dir("o/Blur");
	dir("o/Blur/Parklife");
	dir("o/Blur/Greatest Hits");
	dir("o/Queen");
	dir("o/Queen/Greatest Hits");
	dir("o/Radiohead");
	dir("o/Radiohead/The Bends");
	dir("o/Radiohead/amnesiac");
	touch("o/Blur/Parklife/01 Girls And Boys.mp3");
	touch("o/Blur/Greatest Hits/01 Beetlebum.mp3");
	touch("o/Queen/Greatest Hits/01 Bohemian Rhapsody.mp3");
	touch("o/Radiohead/The Bends/01 Planet Telex.mp3");
	touch("o/Radiohead/amnesiac/01 Packt.mp3");
	snprintf(sub, sizeof sub, "%s/o", root);
	CHECK(ml_scan(sub, &l) && l.nalbums == 5, "five albums: %d", l.nalbums);
	if (l.nalbums != 5) { ml_free(&l); return; }

	CHECK(ml_shelf_order(&l, ML_BY_ARTIST, false, out) == 5, "every album is music");
	for (k = 0; k < 5; k++)
		CHECK(out[k] == k, "by artist is the scan's order: card %d is album %d", k, out[k]);

	ml_shelf_order(&l, ML_BY_ALBUM, false, out);
	for (k = 0; k < 5; k++)
		CHECK(!strcmp(l.albums[out[k]].name, want[k]),
		      "by album, card %d: want %s, got %s", k, want[k], l.albums[out[k]].name);
	CHECK(!strncmp(l.tracks[l.albums[out[1]].first].path, "Blur/", 5) &&
	      !strncmp(l.tracks[l.albums[out[2]].first].path, "Queen/", 6),
	      "two of one title go in their artists' order");
	CHECK(ml_shelf_order(&l, ML_BY_ALBUM, true, out) == 0, "and none is a book");
	ml_free(&l);
}

/* A card's two folders read as one library, the books marked: what MP4's
 * shelf filters on, and what the launcher resumes. Then the pictures a folder
 * carries, which is where a book's cover usually is. */
static void card(void)
{
	char c[300], img[600], want[600];
	ml_lib l;
	int out[8], dcc, hs, n;

	printf("a card's Music and Audiobooks\n");
	dir("card");
	dir("card/Music");
	dir("card/Music/Blur");
	dir("card/Music/Blur/Parklife");
	touch("card/Music/Blur/Parklife/01 Girls And Boys.mp3");
	touch("card/Music/Blur/Parklife/cover.JPG");
	dir("card/Audiobooks");
	dir("card/Audiobooks/Dungeon Crawler Carl 3");
	touch("card/Audiobooks/Dungeon Crawler Carl 3/Book 3.m4b");
	touch("card/Audiobooks/Dungeon Crawler Carl 3/Book 3.jpg");
	touch("card/Audiobooks/Dungeon Crawler Carl 3/Book 3.cue");
	/* An album with a poster beside its cover, in either order of the folder */
	touch("card/Music/Blur/Parklife/Poster.jpg");
	touch("card/Music/Blur/Parklife/folder.png");
	dir("card/Audiobooks/Banks");
	dir("card/Audiobooks/Banks/The Hydrogen Sonata");
	touch("card/Audiobooks/Banks/The Hydrogen Sonata/disc 02.mp3");
	touch("card/Audiobooks/Banks/The Hydrogen Sonata/disc 01.mp3");
	touch("card/Audiobooks/Banks/The Hydrogen Sonata/back.jpg");
	touch("card/Audiobooks/Banks/The Hydrogen Sonata/front.jpg");
	snprintf(c, sizeof c, "%s/card", root);

	CHECK(ml_scan_card(c, &l), "a card with both folders scans");
	CHECK(l.nalbums == 3 && ml_count(&l, false) == 1 && ml_count(&l, true) == 2,
	      "one album and two books: %d, %d, %d", l.nalbums, ml_count(&l, false),
	      ml_count(&l, true));
	dcc = album_named(&l, "Dungeon Crawler Carl 3");
	hs  = album_named(&l, "The Hydrogen Sonata");
	CHECK(dcc >= 0 && hs >= 0, "books named by folder, in both shapes");
	if (dcc < 0 || hs < 0) { ml_free(&l); return; }
	CHECK(l.albums[dcc].book && l.albums[hs].book && !l.albums[album_named(&l, "Parklife")].book,
	      "the books are marked, the album is not");
	CHECK(!strcmp(l.tracks[l.albums[hs].first].path,
	              "Audiobooks/Banks/The Hydrogen Sonata/disc 01.mp3"),
	      "paths are relative to the card: %s", l.tracks[l.albums[hs].first].path);
	CHECK(ml_album_of(&l, "Audiobooks/Dungeon Crawler Carl 3/Book 3.m4b") == dcc,
	      "which book a file is in");
	n = ml_shelf_order(&l, ML_BY_ARTIST, true, out);
	CHECK(n == 2 && out[0] == hs && out[1] == dcc,
	      "the book shelf is the books alone, by author: %d", n);
	CHECK(ml_shelf_order(&l, ML_BY_ARTIST, false, out) == 1, "the music shelf the album alone");

	ml_cover_base(c, &l, dcc, img, sizeof img);
	snprintf(want, sizeof want, "%s/Audiobooks/.media/Dungeon Crawler Carl 3", c);
	CHECK(!strcmp(img, want), "a book's cover is kept like an album's: %s", img);

	printf("pictures in a folder\n");
	snprintf(want, sizeof want, "%s/Audiobooks/Dungeon Crawler Carl 3/Book 3.jpg", c);
	CHECK(ml_folder_image(c, &l, dcc, img, sizeof img) && !strcmp(img, want),
	      "the only picture, whatever it is called: %s", img);
	snprintf(want, sizeof want, "%s/Music/Blur/Parklife/cover.JPG", c);
	CHECK(ml_folder_image(c, &l, album_named(&l, "Parklife"), img, sizeof img) &&
	      !strcmp(img, want), "cover, in any case: %s", img);
	CHECK(!ml_folder_image(c, &l, hs, img, sizeof img),
	      "two pictures and neither named cover: no guess");
	ml_free(&l);

	snprintf(c, sizeof c, "%s/nothing", root);
	CHECK(!ml_scan_card(c, &l), "a card with neither folder does not scan");
	ml_free(&l);
}

/* MP4's Videos: a film straight in the folder is an album of its own, told
 * apart from the films beside it by its file; a folder of videos is a series,
 * with a season under it like an album under an artist. */
/* A folder and a song that are links (a card of a developer's, a share): the scan takes
 * what an entry is from the folder's listing, and still asks after a link, which the
 * listing names only as a link */
static void links(void)
{
	char sub[512], from[600], to[600];
	ml_lib l;
	int far, own;

	printf("links\n");
	dir("elsewhere");
	dir("elsewhere/Far Album");
	touch("elsewhere/Far Album/01 Far.mp3");
	dir("linked");
	dir("linked/Someone");
	dir("linked/Someone/Own Album");
	snprintf(from, sizeof from, "%s/elsewhere/Far Album", root);
	snprintf(to, sizeof to, "%s/linked/Someone/Far Album", root);
	if (symlink(from, to) != 0) { printf("  (no links here: passed over)\n"); return; }
	snprintf(from, sizeof from, "%s/elsewhere/Far Album/01 Far.mp3", root);
	snprintf(to, sizeof to, "%s/linked/Someone/Own Album/01 Near.mp3", root);
	if (symlink(from, to) != 0) { printf("  (no links here: passed over)\n"); return; }
	snprintf(sub, sizeof sub, "%s/linked", root);
	CHECK(ml_scan(sub, &l) && l.nalbums == 2, "an album that is a link and one with a linked song: %d albums", l.nalbums);
	far = album_named(&l, "Far Album");
	own = album_named(&l, "Own Album");
	CHECK(far >= 0 && l.albums[far].n == 1, "the linked folder is an album of its song");
	CHECK(own >= 0 && l.albums[own].n == 1, "the linked song is a song of its album");
	ml_free(&l);
}

static void videos(void)
{
	char c[300], img[600], want[600];
	ml_lib l;
	int out[8], film, eps, office, n, i;

	printf("a card's Videos\n");
	dir("vcard");
	dir("vcard/Music");
	dir("vcard/Music/Blur");
	dir("vcard/Music/Blur/Parklife");
	touch("vcard/Music/Blur/Parklife/01 Girls And Boys.mp3");
	dir("vcard/Videos");
	touch("vcard/Videos/John Mayer - Where the Light Is.mp4");
	touch("vcard/Videos/John Mayer - Where the Light Is.jpg");
	touch("vcard/Videos/Another Film.mkv");
	touch("vcard/Videos/notes.txt");
	touch("vcard/Videos/._Another Film.mkv");                 /* AppleDouble */
	touch("vcard/Videos/song.mp3");                           /* not a video */
	dir("vcard/Videos/Planet Earth");
	touch("vcard/Videos/Planet Earth/02 Mountains.mp4");
	touch("vcard/Videos/Planet Earth/01 From Pole to Pole.mp4");
	dir("vcard/Videos/The Office");
	dir("vcard/Videos/The Office/Season 1");
	touch("vcard/Videos/The Office/Season 1/S01E01 Pilot.webm");
	dir("vcard/Videos/.media");
	snprintf(c, sizeof c, "%s/vcard", root);

	CHECK(ml_scan_card(c, &l), "a card with Music and Videos scans");
	CHECK(ml_count_kind(&l, ML_MUSIC) == 1 && ml_count_kind(&l, ML_BOOKS) == 0 &&
	      ml_count_kind(&l, ML_VIDEOS) == 4,
	      "one album, no books, four videos: %d, %d, %d", ml_count_kind(&l, ML_MUSIC),
	      ml_count_kind(&l, ML_BOOKS), ml_count_kind(&l, ML_VIDEOS));
	film = album_named(&l, "John Mayer - Where the Light Is");
	eps  = album_named(&l, "Planet Earth");
	office = album_named(&l, "The Office");
	CHECK(film >= 0 && eps >= 0 && office >= 0 && album_named(&l, "Another Film") >= 0,
	      "films by their file, shows by their folder, none by its season's");
	if (film < 0 || eps < 0 || office < 0) { ml_free(&l); return; }
	CHECK(l.albums[film].solo && l.albums[film].n == 1 && !l.albums[eps].solo &&
	      l.albums[eps].n == 2 && l.albums[film].kind == ML_VIDEOS && !l.albums[film].book,
	      "a film is a solo album of one; the show is not");
	CHECK(l.albums[eps].show && l.albums[office].show && !l.albums[film].show &&
	      l.tracks[l.albums[office].first].season == 1 && l.tracks[l.albums[office].first].episode == 1 &&
	      !strcmp(l.tracks[l.albums[office].first].name, "Pilot"),
	      "The Office: season 1, episode 1, Pilot");
	CHECK(!strcmp(l.tracks[l.albums[film].first].path,
	              "Videos/John Mayer - Where the Light Is.mp4"),
	      "a film's path: %s", l.tracks[l.albums[film].first].path);
	CHECK(ml_album_of(&l, "Videos/Another Film.mkv") == album_named(&l, "Another Film") &&
	      ml_album_of(&l, "Videos/John Mayer - Where the Light Is.mp4") == film,
	      "two films in one folder are two albums");
	CHECK(ml_album_of(&l, "Videos/Planet Earth/02 Mountains.mp4") == eps,
	      "an episode is in its series");
	for (i = 0, n = 0; i < l.nartists; i++)
		if (l.artists[i].kind == ML_VIDEOS && !l.artists[i].name[0]) n = l.artists[i].n;
	CHECK(n == 2, "the films are under one artist with no name: %d", n);

	n = ml_shelf_order_kind(&l, ML_BY_ALBUM, ML_VIDEOS, out);
	CHECK(n == 4 && out[0] == album_named(&l, "Another Film") && out[3] == office,
	      "the video shelf by title: %d", n);
	CHECK(!strcmp(ml_order_label_kind(ML_BY_ARTIST, ML_VIDEOS), "Folder") &&
	      !strcmp(ml_order_label_kind(ML_BY_ALBUM, ML_VIDEOS), "Title"),
	      "the video shelf's orders are Folder and Title");

	/* All: the album and the four videos on one shelf, mixed - by folder,
	 * the folders' names (a loose film's own), and by title, the titles */
	CHECK(ml_count_kind(&l, ML_ALL) == 5, "All counts every album: %d", ml_count_kind(&l, ML_ALL));
	n = ml_shelf_order_kind(&l, ML_BY_ARTIST, ML_ALL, out);
	CHECK(n == 5 && out[0] == album_named(&l, "Another Film") &&
	      out[1] == album_named(&l, "Parklife") && out[2] == film && out[3] == eps && out[4] == office,
	      "All by folder: Another Film, Blur's Parklife, John Mayer, Planet Earth, The Office");
	n = ml_shelf_order_kind(&l, ML_BY_ALBUM, ML_ALL, out);
	CHECK(n == 5 && out[0] == album_named(&l, "Another Film") && out[1] == film &&
	      out[2] == album_named(&l, "Parklife") && out[3] == eps && out[4] == office,
	      "All by title, the album among the films");
	CHECK(!strcmp(ml_order_label_kind(ML_BY_ARTIST, ML_ALL), "Folder") &&
	      !strcmp(ml_order_label_kind(ML_BY_ALBUM, ML_ALL), "Title"),
	      "All's orders are Folder and Title");

	ml_cover_base(c, &l, film, img, sizeof img);
	snprintf(want, sizeof want, "%s/Videos/.media/John Mayer - Where the Light Is", c);
	CHECK(!strcmp(img, want), "a film's cover is kept by its file: %s", img);
	ml_file_cover_base(c, "Music/Singles/Vol. 2 Intro.flac", img, sizeof img);
	snprintf(want, sizeof want, "%s/Music/Singles/.media/Vol. 2 Intro", c);
	CHECK(!strcmp(img, want), "a song of Singles' own cover is kept by its file: %s", img);
	ml_cover_base(c, &l, eps, img, sizeof img);
	snprintf(want, sizeof want, "%s/Videos/.media/Planet Earth", c);
	CHECK(!strcmp(img, want), "a series' like an album's: %s", img);
	snprintf(want, sizeof want, "%s/Videos/John Mayer - Where the Light Is.jpg", c);
	CHECK(ml_folder_image(c, &l, film, img, sizeof img) && !strcmp(img, want),
	      "a film's own picture, named as it is: %s", img);
	CHECK(!ml_folder_image(c, &l, album_named(&l, "Another Film"), img, sizeof img),
	      "not another film's picture");
	CHECK(ml_is_video("a.MKV") && ml_is_video("b.webm") && !ml_is_video("c.mp3") &&
	      !ml_is_video("._d.mp4"), "video names");
	ml_free(&l);
}

/* A show's episodes in their order as one line: "1.1 Pilot|1.2 ..." */
static const char *watched(const ml_lib *l, int al)
{
	static char s[1200];
	size_t o = 0;
	int i;

	s[0] = '\0';
	for (i = 0; al >= 0 && i < l->albums[al].n; i++) {
		const ml_track *t = &l->tracks[l->albums[al].first + i];

		text_addf(s, sizeof s, &o, "%s%d.%d %s%s", i ? "|" : "", t->season, t->episode,
		          t->name, t->titled ? "" : "*");
	}
	return s;
}

#define SHOW_IS(name, want) do { \
	int al_ = album_named(&l, name); \
	CHECK(al_ >= 0 && l.albums[al_].show && !strcmp(watched(&l, al_), want), "%s: %s", name, \
	      al_ < 0 ? "not there" : watched(&l, al_)); } while (0)

/* A film of this name */
static bool film(const ml_lib *l, const char *name)
{
	const int al = album_named(l, name);

	return al >= 0 && l->albums[al].solo && !l->albums[al].show;
}

static int nput;                 /* the videos put on the card */

/* Folders and an empty file in them */
static void put(const char *path)
{
	char p[600], *s;

	snprintf(p, sizeof p, "scard/Videos/%s", path);
	for (s = p + 13; (s = strchr(s, '/')); s++) { *s = '\0'; dir(p); *s = '/'; }
	touch(p);
	if (ml_is_video(path)) nput++;
}

static void list_file(const char *path, const char *data, size_t n)
{
	FILE *f = fopen(path, "w");

	if (!f) return;
	fwrite(data, 1, n, f);
	fclose(f);
}

/* The videos' kept list: written, read back and made a library, it is the one
 * the folders gave, `l`, album by album */
static void kept(const char *card, const ml_lib *l)
{
	char path[600], *all;
	ml_videos now, back, none;
	ml_lib again;
	size_t size, cut;
	FILE *f;
	int i, bad = 0;

	printf("the videos' kept list\n");
	snprintf(path, sizeof path, "%s/saved-videos", root);
	ml_videos_read(card, &now);
	CHECK(now.folder && now.n == l->ntracks, "every video is in it: %d of %d", now.n, l->ntracks);
	CHECK(ml_videos_save(path, &now) && ml_videos_load(path, &back) && ml_videos_same(&now, &back),
	      "written and read back");
	/* The card's name is a folder that is not there: only the list can say */
	CHECK(ml_scan_card_with("/nonexistent", &back, &again), "a library without the folders");
	CHECK(again.nalbums == l->nalbums && again.ntracks == l->ntracks && again.nartists == l->nartists,
	      "as many shows and films: %d of %d", again.nalbums, l->nalbums);
	for (i = 0; i < l->nalbums && i < again.nalbums; i++) {
		const ml_album *a = &l->albums[i], *b = &again.albums[i];

		bad += strcmp(a->name, b->name) || a->show != b->show || a->solo != b->solo || a->own != b->own ||
		       a->dir != b->dir || a->year != b->year || a->first != b->first || a->n != b->n;
	}
	for (i = 0; i < l->ntracks && i < again.ntracks; i++) {
		const ml_track *a = &l->tracks[i], *b = &again.tracks[i];

		bad += strcmp(a->path, b->path) || strcmp(a->name, b->name) || a->season != b->season ||
		       a->episode != b->episode || a->titled != b->titled;
	}
	CHECK(!bad, "%d of them are not the same", bad);
	ml_free(&again);
	ml_videos_free(&back);

	/* One more video, and the list is another */
	put("TV/Rusty/2. Rusty Naps.mp4");
	ml_videos_read(card, &back);
	CHECK(back.n == now.n + 1 && !ml_videos_same(&now, &back), "a new episode is a change");
	ml_videos_free(&back);

	/* A file cut anywhere is no list */
	f = fopen(path, "r");
	all = malloc(65536);
	size = f && all ? fread(all, 1, 65536, f) : 0;
	if (f) fclose(f);
	for (bad = 0, cut = 0; cut < size; cut++) {
		list_file(path, all, cut);
		if (ml_videos_load(path, &back)) { bad++; ml_videos_free(&back); }
	}
	CHECK(size > 100 && !bad, "cut short it is no list: %d lengths were", bad);
	list_file(path, "ZyperOS videos 1\t1\t1\t12\nMusic/a.mp3\0", 36);
	CHECK(!ml_videos_load(path, &back) && !back.n && !back.text, "nor with a path outside Videos");
	free(all);

	/* No Videos folder is a list too, and an empty one */
	memset(&none, 0, sizeof none);
	CHECK(ml_videos_save(path, &none) && ml_videos_load(path, &back) && !back.n && !back.folder, "a card with none");
	ml_videos_free(&back);
	ml_videos_free(&now);
}

/* Videos as people keep it: at any depth, shows by season folders or by
 * their files' numbers, films, and what is neither */
static void shows(void)
{
	char c[300], img[600], want[600];
	ml_lib l;
	int al, s, first, n, i;

	printf("shows, seasons and films at any depth\n");
	dir("scard");
	dir("scard/Videos");
	/* Season folders under TV, ten after nine, Specials last */
	put("TV/Night Ferry/Season 1/Night.Ferry.S01E10.1080p.WEB.x264-GRP.mkv");
	put("TV/Night Ferry/Season 1/Night.Ferry.S01E09.Low.Tide.1080p.WEB.x264-GRP.mkv");
	put("TV/Night Ferry/Season 2/01 Back Ashore.mkv");
	put("TV/Night Ferry/Specials/The Making of the Boat.mkv");
	put("TV/Night Ferry/Extras/Cast.mkv");
	put("TV/Night Ferry/poster.jpg");
	/* Numbers alone, one season */
	put("TV/Rusty/3. Rusty Learns to Whistle.mp4");
	put("TV/Rusty/1. Rusty Wakes Up.mp4");
	put("TV/Rusty/Bloopers.mp4");
	/* Season folders with the show's name, straight in Videos */
	put("Orbit Nine S01/Orbit Nine - 1x01 - Launch.mp4");
	put("Orbit.Nine.S02.720p/Orbit Nine - 2x01 - Return.mp4");
	/* A folder for each episode, as some downloads come */
	put("Clay.Harbor.S01E01.720p.HDTV-GRP/clay-101.mkv");
	put("Clay.Harbor.S01E02.720p.HDTV-GRP/clay-102.mkv");
	put("Clay.Harbor.S01E02.720p.HDTV-GRP/Sample/clay-102-sample.mkv");
	/* Two shows' files in one folder with a film */
	put("Mixed/Far.Hill.S01E01.mkv");
	put("Mixed/Far.Hill.S01E02.mkv");
	put("Mixed/Long.Road.S03E07.The.Bend.mkv");
	put("Mixed/A Film.mkv");
	/* Films: in a folder of their own, and one with a number in its name */
	put("Movies/Sintel (2010)/snt-1080.mkv");
	put("Movies/Sintel (2010)/cover.jpg");
	put("Movies/12 Angry Men.mkv");
	put("Movies/Wonder Woman 1984.mkv");
	put("Loose.Film.2012.1080p.x264.mkv");
	put("Season 1/One.mp4");
	put("Season 1/Two.mp4");
	put("Empty/Deeper/notes.txt");
	/* Seasons by their numbers alone, and a film whose name is one: the
	 * folder it is in, with a film or another folder beside it, is no show */
	put("TV/Salt Road/1/01 Out.mkv");
	put("TV/Salt Road/2/01 Back.mkv");
	put("TV/Fog Coast/1/01 Ebb.mkv");
	put("TV/Fog Coast/1/02 Flow.mkv");
	put("TV/Fog Coast/Letters/Letters.mkv");
	put("Numbers/9/9.mkv");
	put("Numbers/Tin Boats/Tin Boats.mkv");
	put("Alone/21/21.mkv");
	put("Alone/Paper Boats.mkv");
	/* A title that ends in Sample is a title */
	put("TV/Harbor Watch/Season 1/Harbor Watch - S01E01 - Low Tide.mkv");
	put("TV/Harbor Watch/Season 1/Harbor Watch - S01E02 - The Sample.mkv");
	put("Loose/Free Sample.mp4");
	put("Loose/A Kiln.mp4");
	/* A release's samples: films, never episodes, and never in no list */
	put("TV/Salt Flat/Salt.Flat.S01E01.mkv");
	put("TV/Salt Flat/Salt.Flat.S01E01-sample.mkv");
	put("TV/Salt Flat/Salt.Flat.S01E02.mkv");
	put("Loose/Glass Hill (2011)/Glass Hill (2011).mkv");
	put("Loose/Glass Hill (2011)/sample.mkv");
	/* Films with numbers in their names, in small folders */
	put("Launches/Apogee 13.mp4");
	put("Launches/Harlan's 11.mp4");
	put("Launches/Paper.mp4");
	put("Two Films/12 Quiet Men.mkv");
	put("Two Films/13 Going Home.mkv");
	put("Trilogy/Harlan's 11.mkv");
	put("Trilogy/Harlan's 12.mkv");
	put("Trilogy/Harlan's 13.mkv");
	put("One Number/7/7.mkv");
	/* Episodes by their numbers alone, all of one name */
	put("TV/Cooking/Cooking 04.mp4");
	put("TV/Cooking/Cooking 05.mp4");
	put("TV/Long Run/Long Run - 1071.mkv");
	put("TV/Long Run/Long Run - 1072.mkv");
	/* Two shows of one name: season folders beside each other, inside the
	 * name's own folder, and files in one folder; a year in the name */
	put("Remakes/Star Dock (1978) S01/Star Dock S01E01.mkv");
	put("Remakes/Star Dock (2003) S01/Star Dock S01E01.mkv");
	put("Remakes/Star Dock (2003) S02/Star Dock S02E01.mkv");
	put("Iron Bay/Iron Bay (1981) S01/Iron Bay S01E01.mkv");
	put("Iron Bay/Iron Bay (2005) S01/Iron Bay S01E01.mkv");
	put("Files/Old Fort (1990) S01E01.mkv");
	put("Files/Old Fort (2015) S01E01.mkv");
	put("Files/Old Fort (2015) S01E02.mkv");
	put("Years/Base 1999 S01/e01.mkv");
	put("Years/Base S01/e01.mkv");
	/* ...and one show, whose year only some of its folders say */
	put("Partly/Tin Moon S01/Tin Moon S01E01.mkv");
	/* A zero before the number, however the name is written */
	put("Part_Way/Part_Way_03.mkv");
	put("Part_Way/Part_Way_05.mkv");
	put("Late Tide/Late Tide 03 720p.mkv");
	put("Late Tide/Late Tide 05 720p.mkv");
	put("Partly/Tin Moon (2010) S02/Tin Moon S02E01.mkv");
	snprintf(c, sizeof c, "%s/scard", root);
	CHECK(ml_scan_card(c, &l), "the card scans");

	SHOW_IS("Night Ferry", "1.9 Low Tide|1.10 S01E10*|2.1 Back Ashore|0.-1 Cast|0.-1 The Making of the Boat");
	SHOW_IS("Rusty", "1.1 Rusty Wakes Up|1.3 Rusty Learns to Whistle|1.-1 Bloopers");
	SHOW_IS("Orbit Nine", "1.1 Launch|2.1 Return");
	SHOW_IS("Clay Harbor", "1.1 S01E01*|1.2 S01E02*");
	SHOW_IS("Far Hill", "1.1 S01E01*|1.2 S01E02*");
	SHOW_IS("Long Road", "3.7 The Bend");
	SHOW_IS("Season 1", "1.-1 One|1.-1 Two");
	SHOW_IS("Salt Road", "1.1 Out|2.1 Back");
	SHOW_IS("Fog Coast", "1.1 Ebb|1.2 Flow");
	CHECK(album_named(&l, "Numbers") < 0 && album_named(&l, "Alone") < 0 && album_named(&l, "9") >= 0 &&
	      album_named(&l, "21") >= 0 && album_named(&l, "Tin Boats") >= 0 && album_named(&l, "Paper Boats") >= 0,
	      "a film named by a number makes no show of the folder it is in");

	SHOW_IS("Harbor Watch", "1.1 Low Tide|1.2 The Sample");
	SHOW_IS("Salt Flat", "1.1 S01E01*|1.2 S01E02*");
	CHECK(film(&l, "Free Sample") && film(&l, "A Kiln") && film(&l, "Glass Hill") && film(&l, "Glass Hill Sample") &&
	      film(&l, "Salt Flat S01E01-sample"), "a title that ends in Sample, and a release's samples, are films");
	CHECK(film(&l, "Apogee 13") && film(&l, "Harlan's 11") && film(&l, "Paper") && film(&l, "12 Quiet Men") &&
	      film(&l, "13 Going Home") && film(&l, "Harlan's 13") && film(&l, "7"),
	      "films with numbers make no show of the folder they are in");
	SHOW_IS("Cooking", "1.4 S01E04*|1.5 S01E05*");
	SHOW_IS("Long Run", "1.1071 S01E1071*|1.1072 S01E1072*");
	SHOW_IS("Star Dock (1978)", "1.1 S01E01*");
	SHOW_IS("Star Dock (2003)", "1.1 S01E01*|2.1 S02E01*");
	SHOW_IS("Iron Bay (1981)", "1.1 S01E01*");
	SHOW_IS("Iron Bay (2005)", "1.1 S01E01*");
	SHOW_IS("Old Fort (1990)", "1.1 S01E01*");
	SHOW_IS("Old Fort (2015)", "1.1 S01E01*|1.2 S01E02*");
	SHOW_IS("Base 1999", "1.1 S01E01*");
	SHOW_IS("Base", "1.1 S01E01*");
	SHOW_IS("Part Way", "1.3 S01E03*|1.5 S01E05*");
	SHOW_IS("Late Tide", "1.3 S01E03*|1.5 S01E05*");
	SHOW_IS("Tin Moon", "1.1 S01E01*|2.1 S02E01*");

	al = album_named(&l, "Night Ferry");
	CHECK(ml_seasons(&l, al) == 3 && ml_season(&l, al, 2, &s, &first, &n) && s == 0 && first == 3 && n == 2 &&
	      ml_season(&l, al, 0, &s, &first, &n) && s == 1 && first == 0 && n == 2 &&
	      !ml_season(&l, al, 3, &s, &first, &n), "Night Ferry's seasons: 1, 2, Specials");
	CHECK(ml_album_of(&l, "Videos/TV/Night Ferry/Season 2/01 Back Ashore.mkv") == al,
	      "an episode of any season is in its show");
	ml_cover_base(c, &l, al, img, sizeof img);
	snprintf(want, sizeof want, "%s/Videos/TV/.media/Night Ferry", c);
	CHECK(!strcmp(img, want), "its cover is beside its folder: %s", img);
	snprintf(want, sizeof want, "%s/Videos/TV/Night Ferry/poster.jpg", c);
	CHECK(ml_folder_image(c, &l, al, img, sizeof img) && !strcmp(img, want), "its folder's poster: %s", img);

	al = album_named(&l, "Sintel");
	CHECK(al >= 0 && l.albums[al].solo && l.albums[al].year == 2010, "a film named by its folder with its year");
	if (al >= 0) {
		snprintf(want, sizeof want, "%s/Videos/Movies/Sintel (2010)/cover.jpg", c);
		CHECK(ml_folder_image(c, &l, al, img, sizeof img) && !strcmp(img, want), "its folder's cover: %s", img);
	}
	CHECK(album_named(&l, "12 Angry Men") >= 0 && album_named(&l, "Wonder Woman 1984") >= 0 &&
	      album_named(&l, "A Film") >= 0, "a number in a film's name stays");
	al = album_named(&l, "Loose Film");
	CHECK(al >= 0 && l.albums[al].year == 2012, "a release's tail off a film's name, its year kept");
	al = album_named(&l, "Far Hill");
	ml_cover_base(c, &l, al, img, sizeof img);
	snprintf(want, sizeof want, "%s/Videos/Mixed/.media/Far Hill", c);
	CHECK(!strcmp(img, want), "a show among others keeps its cover by its name: %s", img);

	CHECK(album_named(&l, "TV") < 0 && album_named(&l, "Movies") < 0 && album_named(&l, "Empty") < 0 &&
	      ml_count_kind(&l, ML_VIDEOS) == 49, "folders of folders are no cards: %d", ml_count_kind(&l, ML_VIDEOS));
	for (i = 0, n = 0; i < l.nartists; i++) {
		if (l.artists[i].first != n) break;
		n += l.artists[i].n;
	}
	CHECK(i == l.nartists && n == l.nalbums, "every album is under one folder, in the shelf's order");
	for (i = 0, n = 0; i < l.ntracks; i++) if (ml_album_of(&l, l.tracks[i].path) >= 0) n++;
	CHECK(n == l.ntracks, "every video is in an album: %d of %d", n, l.ntracks);
	CHECK(l.ntracks == nput, "every video on the card is in the library: %d of %d", l.ntracks, nput);
	kept(c, &l);
	ml_free(&l);
}

/* An artist can number a folder of videos just like a season. */
static void clips(void)
{
	char card[320];
	ml_lib l;

	snprintf(card, sizeof card, "%s/scard", root);
	for (int i = 1; i <= 6; i++) {
		char file[128];

		snprintf(file, sizeof file, "Music Videos/Artist/%02d Track %d.mp4", i, i);
		put(file);
	}
	CHECK(ml_scan_card(card, &l), "scan numbered music videos");
	int al = ml_album_of(&l, "Videos/Music Videos/Artist/01 Track 1.mp4");
	CHECK(al >= 0 && !l.albums[al].show && l.albums[al].n == 1, "numbered music videos are separate clips");
	if (al >= 0) {
		char artist[128];
		const ml_track *t = &l.tracks[l.albums[al].first];

		ml_clip_artist(t, artist, sizeof artist);
		CHECK(l.albums[al].clip && !l.albums[al].solo && !strcmp(artist, "Artist") &&
		      !strcmp(t->name, "Track 1"), "clip title and artist: %s / %s", t->name, artist);
	}
	ml_free(&l);

	put("Concert/Season 1/01 Episode.mp4");
	put("Concert/Season 1/Music Videos/01 Song.mp4");
	put("Tape Box/01 Echo - Night Train.mp4");
	put("Tape Box/02 Echo - Moon.mp4");
	put("Tape Box/Films/01 Film.mp4");
	put("Tape Box/Films/02 Movie.mp4");
	put("Tape Box/Ordinary/Deep/Thursday.mp4");
	put("Tape Box/Ordinary/Deep/Friday.mp4");
	put("Tape Box/Season 2/Visitor.mp4");
	put("Tape Box/Season 2/Bonus/Movie.mp4");
	ml_videos list;
	ml_folder_rule bonus = { .type = ML_FOLDER_FILMS, .rel = "Videos/Tape Box/Season 2/Bonus" };
	ml_folder_rule films = { .type = ML_FOLDER_FILMS, .rel = "Videos/Tape Box/Films", .next = &bonus };
	ml_folder_rule clips = { .type = ML_FOLDER_CLIPS, .rel = "Videos/Tape Box", .next = &films };

	ml_videos_read(card, &list);
	CHECK(ml_scan_card_typed(card, &list, &l, &clips), "folder choices on a cached list");
	al = ml_album_of(&l, "Videos/Concert/Season 1/Music Videos/01 Song.mp4");
	CHECK(al >= 0 && l.albums[al].clip, "a clip subfolder inside a season stays separate");
	al = ml_album_of(&l, "Videos/Tape Box/01 Echo - Night Train.mp4");
	CHECK(al >= 0 && l.albums[al].clip && !strcmp(l.albums[al].name, "Night Train"), "explicit music video");
	if (al >= 0) {
		char artist[128];

		ml_clip_artist(&l.tracks[l.albums[al].first], artist, sizeof artist);
		CHECK(!strcmp(artist, "Echo"), "artist from file, got %s", artist);
	}
	al = ml_album_of(&l, "Videos/Tape Box/Films/01 Film.mp4");
	CHECK(al >= 0 && l.albums[al].solo && !l.albums[al].clip, "a child folder overrides its parent");
	ml_free(&l);
	clips.type = ML_FOLDER_SHOW;
	CHECK(ml_scan_card_typed(card, &list, &l, &clips), "change folder type with same files");
	al = ml_album_of(&l, "Videos/Tape Box/01 Echo - Night Train.mp4");
	CHECK(al >= 0 && l.albums[al].show && l.albums[al].n == 3, "one show with its season after a folder change");
	CHECK(al >= 0 && ml_album_of(&l, "Videos/Tape Box/Season 2/Visitor.mp4") == al &&
	      l.tracks[l.albums[al].first].season == 2, "season belongs to the forced show");
	al = ml_album_of(&l, "Videos/Tape Box/Ordinary/Deep/Thursday.mp4");
	CHECK(al >= 0 && l.albums[al].show && l.albums[al].n == 2 &&
	      ml_album_of(&l, "Videos/Tape Box/Ordinary/Deep/Friday.mp4") == al,
	      "ordinary descendant folders inherit Shows");
	al = ml_album_of(&l, "Videos/Tape Box/Season 2/Bonus/Movie.mp4");
	CHECK(al >= 0 && l.albums[al].solo, "a closer choice takes priority under a season");
	ml_free(&l);
	CHECK(ml_scan_card_with(card, &list, &l), "return to automatic");
	al = ml_album_of(&l, "Videos/Tape Box/01 Echo - Night Train.mp4");
	CHECK(al >= 0 && !l.albums[al].clip, "no stale override");
	ml_videos_free(&list);
	ml_free(&l);
}

int main(void)
{
	char cmd[300];

	snprintf(root, sizeof root, "/tmp/mp4lib-check.XXXXXX");
	if (!mkdtemp(root)) { perror("mkdtemp"); return 1; }

	printf("mp4lib: the Music and Audiobooks folders\n");
	names();
	scan();
	orders();
	card();
	videos();
	links();
	shows();
	clips();

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (system(cmd) != 0) { }

	if (failures) {
		printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}
