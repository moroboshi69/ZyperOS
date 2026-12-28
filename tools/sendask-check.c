/* What the system makes of the paths an app names for a send to another
 * handheld (src/sendask.h): on a card of folders made here.
 *
 *   sendask-check SCRATCH
 */
#include "sendask.h"
#include "cardask.h"
#include "cardown.h"
#include "leftover.h"
#include "zyrun.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
#define CK(ok, ...) do { if (ok) printf("  ok   "); else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static char root1[600], root2[600];

static void make(const char *root, const char *rel, bool folder)
{
	char path[900];
	int fd;

	snprintf(path, sizeof path, "%s/%s", root, rel);
	if (folder) { mkdir(path, 0755); return; }
	if ((fd = open(path, O_CREAT | O_WRONLY | O_TRUNC, 0644)) >= 0) { if (write(fd, "x", 1) != 1) fails++; close(fd); }
}

/* One path as the app names it, judged whole: mapped, then walked */
static enum sendask one(const char *seen, char *real, size_t cap)
{
	const char *rel;
	int card, top;
	enum sendask why = sendask_map(seen, &card, &rel);

	if (real) real[0] = '\0';
	if (why != SENDASK_OK) return why;
	if ((top = open(card == 2 ? root2 : root1, O_RDONLY | O_DIRECTORY)) < 0) return SENDASK_GONE;
	{
		char listed[SENDASK_PATH_MOST + 1];

		why = sendask_walk(top, rel, listed, sizeof listed);
		if (why == SENDASK_OK && real) snprintf(real, cap, "%s/%s", card == 2 ? root2 : root1, listed);
	}
	close(top);
	return why;
}

int main(int argc, char **argv)
{
	char real[900], want[900], list[4096], out[8192], path[900], listed[256], longname[300];
	struct sendgate gate;
	enum sendask why;
	size_t len, out_len;
	int i, n, top, taken;

	if (argc != 2) { fprintf(stderr, "usage: sendask-check SCRATCH\n"); return 2; }
	snprintf(root1, sizeof root1, "%s/card", argv[1]);
	snprintf(root2, sizeof root2, "%s/card2", argv[1]);
	mkdir(argv[1], 0755); mkdir(root1, 0755); mkdir(root2, 0755);
	make(root1, "Trip", true); make(root1, "Trip/day one.jpg", false); make(root1, "notes.txt", false);
	make(root1, "Roms", true); make(root1, "Roms/GBA", true); make(root1, "Roms/GBA/game.gba", false);
	make(root1, "ZyperOS", true); make(root1, "ZyperOS/zyperos.db", false);
	make(root1, "Apps", true); make(root1, "Apps/other", true); make(root1, "Apps/other/save", false);
	make(root1, "Developer", true); make(root1, ".userdata", true); make(root1, ".userdata/wifi", false);
	make(root1, "zyperos-logs.tar.gz", false); make(root1, "zyperos-no-start.txt", false);
	make(root1, "Save States", true); make(root1, "Save States/game.state", false); make(root1, "Emulators", true);
	make(root2, "Save States", true);
	/* Where the system keeps what a deleted folder's files left behind:
	 * other apps' save bytes can be in it */
	make(root1, LEFTOVER_TWINS, true); make(root1, LEFTOVER_TWINS "/.1.zyperos-kept", false);
	make(root1, "Trip/.day one.jpg.zyperos-kept", false);
	make(root2, "ZYPEROS-LOGS.TAR.GZ", false);
	make(root2, "Music", true); make(root2, "Music/song.mp3", false);
	make(root2, "Apps", true); make(root2, "Apps/theirs", false); make(root2, "ZyperOS", true); make(root2, "Developer", true);

	printf("a path as the app names it, to where it is\n");
	snprintf(want, sizeof want, "%s/Trip", root1);
	CK(one(ZYRUN_CARD "/Trip", real, sizeof real) == SENDASK_OK && !strcmp(real, want), "a folder of the card: %s", real);
	snprintf(want, sizeof want, "%s/Trip/day one.jpg", root1);
	CK(one(ZYRUN_CARD "/Trip/day one.jpg", real, sizeof real) == SENDASK_OK && !strcmp(real, want), "a file in it, a space in its name");
	snprintf(want, sizeof want, "%s/Music/song.mp3", root2);
	CK(one(ZYRUN_CARD2 "/Music/song.mp3", real, sizeof real) == SENDASK_OK && !strcmp(real, want), "a file of the second card");
	CK(one(ZYRUN_CARD "/Roms/GBA/game.gba", NULL, 0) == SENDASK_OK, "a game in a games folder");

	printf("what is refused, and nothing of it is opened\n");
	CK(one(ZYRUN_CARD, NULL, 0) == SENDASK_PLACE && one(ZYRUN_CARD "/", NULL, 0) == SENDASK_PLACE && one(ZYRUN_CARD2, NULL, 0) == SENDASK_PLACE,
	   "a card's own top is no file and no folder of it");
	CK(one("/etc/passwd", NULL, 0) == SENDASK_PLACE && one("Trip", NULL, 0) == SENDASK_PLACE && one("", NULL, 0) == SENDASK_PLACE &&
	   one(ZYRUN_CARD "x/Trip", NULL, 0) == SENDASK_PLACE && one("/media/Card 3/Trip", NULL, 0) == SENDASK_PLACE &&
	   one(ZYRUN_STAGE "/1/Trip", NULL, 0) == SENDASK_PLACE && one("/data/save", NULL, 0) == SENDASK_PLACE,
	   "a path that is under no card as the app has it: the system's, a relative one, a name that only starts as a card's, the stage, the app's own folder");
	CK(one(ZYRUN_CARD "/Trip/../ZyperOS/zyperos.db", NULL, 0) == SENDASK_NAME && one(ZYRUN_CARD "/../etc/passwd", NULL, 0) == SENDASK_NAME &&
	   one(ZYRUN_CARD "/Trip/./day one.jpg", NULL, 0) == SENDASK_NAME && one(ZYRUN_CARD "//Trip", NULL, 0) == SENDASK_NAME &&
	   one(ZYRUN_CARD "/Trip//day one.jpg", NULL, 0) == SENDASK_NAME && one(ZYRUN_CARD "/Trip/", NULL, 0) == SENDASK_NAME,
	   "a step back, a step that stays, an empty step and a slash at the end");
	CK(one(ZYRUN_CARD "/ZyperOS/zyperos.db", NULL, 0) == SENDASK_OWN && one(ZYRUN_CARD "/zyperos", NULL, 0) == SENDASK_OWN &&
	   one(ZYRUN_CARD "/Apps/other/save", NULL, 0) == SENDASK_OWN && one(ZYRUN_CARD "/APPS", NULL, 0) == SENDASK_OWN &&
	   one(ZYRUN_CARD "/Developer", NULL, 0) == SENDASK_OWN && one(ZYRUN_CARD "/.userdata/wifi", NULL, 0) == SENDASK_OWN,
	   "the system's own folders on the card, in any capitals: ZyperOS, Apps, Developer, a dot name");
	CK(cardown_top(LEFTOVER_TWINS) == CARDOWN_HIDDEN && !cardown_sent(LEFTOVER_TWINS) && !cardown_free(LEFTOVER_TWINS) &&
	   cardask_name_there(LEFTOVER_TWINS) == CARDASK_NAME_OWN && cardask_name_new(LEFTOVER_TWINS) != CARDASK_NAME_OK,
	   "the folder of kept files at a card's top (%s) is the system's: hidden in an app's view of the card, never sent, and no app's to make, rename or remove",
	   LEFTOVER_TWINS);
	CK(one(ZYRUN_CARD "/" LEFTOVER_TWINS, NULL, 0) == SENDASK_OWN && one(ZYRUN_CARD "/" LEFTOVER_TWINS "/.1.zyperos-kept", NULL, 0) == SENDASK_OWN &&
	   one(ZYRUN_CARD2 "/" LEFTOVER_TWINS "/.1.zyperos-kept", NULL, 0) == SENDASK_OWN,
	   "an app that names it, or a kept file in it, for a send is refused: another app's save bytes go nowhere");
	CK(one(ZYRUN_CARD "/Trip/.day one.jpg.zyperos-kept", NULL, 0) == SENDASK_NAME, "a kept file beside a file of the player's is a dot name: not sent either");
	CK(one(ZYRUN_CARD2 "/Apps/theirs", NULL, 0) == SENDASK_OWN && one(ZYRUN_CARD2 "/ZyperOS", NULL, 0) == SENDASK_OWN &&
	   one(ZYRUN_CARD2 "/developer", NULL, 0) == SENDASK_OWN, "and the same on the second card");
	CK(one(ZYRUN_CARD "/zyperos-logs.tar.gz", NULL, 0) == SENDASK_OWN && one(ZYRUN_CARD "/ZyperOS-Logs.tar.gz", NULL, 0) == SENDASK_OWN &&
	   one(ZYRUN_CARD "/zyperos-no-start.txt", NULL, 0) == SENDASK_OWN && one(ZYRUN_CARD2 "/zyperos-logs.tar.gz", NULL, 0) == SENDASK_OWN,
	   "a plain file the system wrote at a card's top under its own name: the saved logs, in any capitals, on both cards");
	CK(one(ZYRUN_CARD "/Save States/game.state", NULL, 0) == SENDASK_OWN && one(ZYRUN_CARD "/emulators", NULL, 0) == SENDASK_OWN &&
	   one(ZYRUN_CARD2 "/Save States", NULL, 0) == SENDASK_OWN,
	   "what no send takes from a card's top: the launcher's save states and where the system runs programs from");
	CK(one(ZYRUN_CARD "/Trip\\day", NULL, 0) == SENDASK_NAME && one(ZYRUN_CARD "/Trip /day one.jpg", NULL, 0) == SENDASK_NAME &&
	   one(ZYRUN_CARD "/Trip./day one.jpg", NULL, 0) == SENDASK_NAME && one(ZYRUN_CARD "/Trip/day one.jpg.", NULL, 0) == SENDASK_NAME,
	   "a name the sender refuses by its form: a backslash, a space or a dot at a name's end");
	memset(longname, 'n', 256);
	longname[256] = '\0';
	snprintf(path, sizeof path, ZYRUN_CARD "/%s", longname);
	CK(one(path, NULL, 0) == SENDASK_LONG, "a name of 256 bytes");
	{
		char deep[700] = ZYRUN_CARD;
		size_t at = strlen(deep);

		while (at < sizeof ZYRUN_CARD + 512) at += (size_t)snprintf(deep + at, sizeof deep - at, "/abcdefgh");
		CK(one(deep, NULL, 0) == SENDASK_LONG, "a path of more than 511 bytes under the card");
	}
	CK(one(ZYRUN_CARD "/Trip/.hidden", NULL, 0) == SENDASK_NAME, "a dot name below the top");
	CK(one(ZYRUN_CARD "/Trip/no such file", NULL, 0) == SENDASK_GONE && one(ZYRUN_CARD "/None/x", NULL, 0) == SENDASK_GONE,
	   "a name that is not there");
	CK(one(ZYRUN_CARD "/notes.txt/x", NULL, 0) == SENDASK_LINK, "a file where a folder must be");

	printf("a link, wherever it is\n");
	snprintf(path, sizeof path, "%s/out", root1);
	if (symlink("/etc", path) != 0) printf("  (no link could be made here: %s)\n", strerror(errno));
	snprintf(path, sizeof path, "%s/Trip/secret", root1);
	if (symlink("../ZyperOS/zyperos.db", path) != 0) printf("  (no link could be made here)\n");
	snprintf(path, sizeof path, "%s/shelf", root1);
	if (symlink("Apps", path) != 0) printf("  (no link could be made here)\n");
	CK(one(ZYRUN_CARD "/out/passwd", NULL, 0) == SENDASK_LINK && one(ZYRUN_CARD "/out", NULL, 0) == SENDASK_LINK,
	   "a link that leads out of the card: not gone through, and not sent itself");
	CK(one(ZYRUN_CARD "/Trip/secret", NULL, 0) == SENDASK_LINK && one(ZYRUN_CARD "/shelf/other/save", NULL, 0) == SENDASK_LINK,
	   "a link to the system's own, as a file's name and on the way");

	printf("a name is one its folder lists, or it is not there\n");
	/* A card finds an entry by a name its list does not have (vfat's short
	 * names, a dot at a name's end on exFAT and vfat). The rule goes by the
	 * list, as a change at a card's top does, and never by an entry's number */
	top = open(root1, O_RDONLY | O_DIRECTORY);
	CK(top >= 0 && sendask_listed(top, "Trip", listed) == 1 && !strcmp(listed, "Trip"), "a name as the list has it");
	CK(top >= 0 && sendask_listed(top, "TRIP", listed) == 1 && !strcmp(listed, "Trip"),
	   "a name in other capitals: the one entry that differs in capitals alone, in the list's own spelling");
	CK(top >= 0 && sendask_listed(top, "Trip.", listed) == 0 && sendask_listed(top, "TRIP~1", listed) == 0 &&
	   sendask_listed(top, "ZYPERO~1", listed) == 0 && sendask_listed(top, "Apps.", listed) == 0 &&
	   sendask_listed(top, "DEVELO~1", listed) == 0 && sendask_listed(top, "USERDA~1", listed) == 0,
	   "a short name and a name with a dot at its end are in no list: not there");
	if (top >= 0) close(top);
	CK(one(ZYRUN_CARD "/Apps./other/save", NULL, 0) != SENDASK_OK && one(ZYRUN_CARD "/ZYPERO~1/zyperos.db", NULL, 0) != SENDASK_OK &&
	   one(ZYRUN_CARD "/DEVELO~1", NULL, 0) != SENDASK_OK && one(ZYRUN_CARD "/ZYPERO~1.GZ", NULL, 0) != SENDASK_OK,
	   "so the system's own is not reached by another name for it, whatever the card would find");
	snprintf(want, sizeof want, "%s/Trip/day one.jpg", root1);
	why = one(ZYRUN_CARD "/TRIP/Day One.JPG", real, sizeof real);
	CK(why == SENDASK_GONE || (why == SENDASK_OK && !strcmp(real, want)),
	   "a path in other capitals is not there, or is the list's own spelling where the disk takes capitals as the same (%s)", sendask_text(why));
	make(root1, "Twin", true); make(root1, "twin", true);
	top = open(root1, O_RDONLY | O_DIRECTORY);
	if (top >= 0 && sendask_listed(top, "TWIN", listed) == 2)
		CK(one(ZYRUN_CARD "/TWIN", NULL, 0) == SENDASK_NAME && one(ZYRUN_CARD "/twin", NULL, 0) == SENDASK_OK,
		   "two names that differ in capitals alone: the one asked for by its own bytes, and neither for a third spelling");
	else
		printf("  skipped: two names that differ in capitals alone, this disk takes them as one\n");
	if (top >= 0) close(top);

	printf("what the app itself could not read\n");
	/* An app is user 0 with no capability: on a card with modes (a second
	 * card may be ext4) the mode's own bits count for it */
	make(root2, "Private", true); make(root2, "Private/letter.txt", false); make(root2, "Music/mine.mp3", false);
	snprintf(path, sizeof path, "%s/Music/mine.mp3", root2);
	chmod(path, 0600);
	CK(one(ZYRUN_CARD2 "/Music/mine.mp3", NULL, 0) == (geteuid() == 0 ? SENDASK_OK : SENDASK_CLOSED),
	   "a file of another user with mode 0600: closed to an app, so not sent");
	chmod(path, 0644);
	CK(one(ZYRUN_CARD2 "/Music/mine.mp3", NULL, 0) == SENDASK_OK, "the same file with mode 0644: taken");
	snprintf(path, sizeof path, "%s/Private", root2);
	chmod(path, 0700);
	CK(one(ZYRUN_CARD2 "/Private/letter.txt", NULL, 0) == (geteuid() == 0 ? SENDASK_OK : SENDASK_CLOSED) &&
	   one(ZYRUN_CARD2 "/Private", NULL, 0) == (geteuid() == 0 ? SENDASK_OK : SENDASK_CLOSED),
	   "a folder of another user with mode 0700: nothing in it, and not the folder itself");
	chmod(path, 0755);

	{
		/* The rule alone, on every kind of owner: an app is user 0 with no
		 * capability and no group but 0 */
		struct stat m = { 0 };
		int good = 0;

		m.st_uid = 1000; m.st_gid = 1000; m.st_mode = S_IFREG | 0600; good += !sendask_open_to_app(&m);
		m.st_mode = S_IFREG | 0604; good += sendask_open_to_app(&m);
		m.st_mode = S_IFREG | 0640; good += !sendask_open_to_app(&m);
		m.st_gid = 0; good += sendask_open_to_app(&m);
		m.st_uid = 0; m.st_mode = S_IFREG | 0400; good += sendask_open_to_app(&m);
		m.st_mode = S_IFREG | 0044; good += !sendask_open_to_app(&m);
		m.st_uid = 1000; m.st_gid = 1000; m.st_mode = S_IFDIR | 0700; good += !sendask_open_to_app(&m);
		m.st_mode = S_IFDIR | 0704; good += !sendask_open_to_app(&m);
		m.st_mode = S_IFDIR | 0705; good += sendask_open_to_app(&m);
		CK(good == 9, "the mode's rule: the owner's bits for user 0 alone, the group's for group 0, else everybody's; a folder to list and enter (%d of 9)", good);
	}
	/* What is IN a folder that was named is the sender's to ask, entry by
	 * entry (sendask_open_to_app): a folder open to an app may hold a file
	 * that is closed to it */
	make(root2, "Shared", true); make(root2, "Shared/open.txt", false); make(root2, "Shared/closed.txt", false);
	snprintf(path, sizeof path, "%s/Shared/closed.txt", root2);
	chmod(path, 0600);
	{
		struct stat in_it;

		CK(one(ZYRUN_CARD2 "/Shared", NULL, 0) == SENDASK_OK && stat(path, &in_it) == 0 &&
		   sendask_open_to_app(&in_it) == (in_it.st_uid == 0),
		   "a folder open to the app with a closed file in it: the folder is taken, and the rule the sender asks says no to that file");
	}

	printf("a file that changes between the question and the sending\n");
	CK(one(ZYRUN_CARD "/notes.txt", NULL, 0) == SENDASK_OK, "a file is judged good");
	snprintf(path, sizeof path, "%s/notes.txt", root1);
	unlink(path);
	if (symlink("ZyperOS/zyperos.db", path) != 0) printf("  (no link could be made here)\n");
	CK(one(ZYRUN_CARD "/notes.txt", NULL, 0) == SENDASK_LINK, "made a link to the system's own after it, it is refused when it is judged again: the sender judges each path again as it sends");
	unlink(path);
	CK(one(ZYRUN_CARD "/notes.txt", NULL, 0) == SENDASK_GONE, "and taken away, it is not there");
	make(root1, "notes.txt", false);

	printf("the list an app hands over\n");
	len = 0;
	len += (size_t)snprintf(list + len, sizeof list - len, "%s", ZYRUN_CARD "/Trip") + 1;
	len += (size_t)snprintf(list + len, sizeof list - len, "%s", ZYRUN_CARD2 "/Music/song.mp3") + 1;
	n = sendask_list(list, len, root1, root2, out, sizeof out, &out_len, &why);
	snprintf(want, sizeof want, "%s/Trip", root1);
	snprintf(real, sizeof real, "%s/Music/song.mp3", root2);
	CK(n == 2 && why == SENDASK_OK && !strcmp(out, want) && !strcmp(out + strlen(out) + 1, real) &&
	   out_len == strlen(want) + 1 + strlen(real) + 1,
	   "two paths: two real paths, a zero byte after each, in their order");
	len += (size_t)snprintf(list + len, sizeof list - len, "%s", ZYRUN_CARD "/Apps/other/save") + 1;
	n = sendask_list(list, len, root1, root2, out, sizeof out, &out_len, &why);
	CK(n == 0 && why == SENDASK_OWN && out_len == 0, "one bad path among good ones: none of the list is taken");
	n = sendask_list(list, len - 1 - strlen(ZYRUN_CARD "/Apps/other/save"), root1, NULL, out, sizeof out, &out_len, &why);
	CK(n == 0 && why == SENDASK_GONE, "a path of the second card with no second card in: none");
	n = sendask_list("", 0, root1, root2, out, sizeof out, &out_len, &why);
	CK(n == 0 && why == SENDASK_PLACE, "an empty list: none");
	len = 0;
	for (i = 0; i < SENDASK_MOST + 1; i++) len += (size_t)snprintf(list + len, sizeof list - len, "%s", ZYRUN_CARD "/Trip") + 1;
	n = sendask_list(list, len, root1, root2, out, sizeof out, &out_len, &why);
	CK(n == 0 && why == SENDASK_MANY, "%d paths, one over the most: none", SENDASK_MOST + 1);
	n = sendask_list(list, len - strlen(ZYRUN_CARD "/Trip") - 1, root1, root2, out, sizeof out, &out_len, &why);
	CK(n == SENDASK_MOST && why == SENDASK_OK, "%d paths, the most: all", SENDASK_MOST);
	memcpy(list, ZYRUN_CARD "/Trip", sizeof ZYRUN_CARD "/Trip" - 1);
	n = sendask_list(list, sizeof ZYRUN_CARD "/Trip" - 1, root1, root2, out, sizeof out, &out_len, &why);
	CK(n == 0 && why == SENDASK_NAME, "a last path with no zero byte after it: none, the list is not whole");
	n = sendask_list(list, len - strlen(ZYRUN_CARD "/Trip") - 1, root1, root2, out, 8, &out_len, &why);
	CK(n == 0 && why == SENDASK_LONG, "more than the room for the real paths: none");

	printf("an app that asks again and again\n");
	sendgate_init(&gate);
	CK(sendgate_take(&gate, 1000) && !sendgate_take(&gate, 1001) && !sendgate_take(&gate, 900000),
	   "one send at a time: while one is asked, no other is taken, however long it lasts");
	sendgate_end(&gate, 5000);
	CK(!sendgate_take(&gate, 5000 + SENDGATE_GAP_MS - 1) && sendgate_take(&gate, 5000 + SENDGATE_GAP_MS),
	   "and after its end not again inside %d ms", SENDGATE_GAP_MS);
	sendgate_end(&gate, 10000);
	for (i = 0, taken = 0; i < 100; i++) {
		if (sendgate_take(&gate, 10000 + i * 10)) { taken++; sendgate_end(&gate, 10000 + i * 10); }
	}
	CK(taken == 0, "a hundred asked in one second after an end: none is taken, so no page comes up");
	for (i = 0, taken = 0; i < 100; i++) {
		if (sendgate_take(&gate, 20000 + i * 1000)) { taken++; sendgate_end(&gate, 20000 + i * 1000 + 1); }
	}
	/* Each ends a millisecond after it was taken, so the next one taken is
	 * the first that is asked a whole gap after that */
	{
		const int every = (SENDGATE_GAP_MS + 1 + 999) / 1000;

		CK(taken == (100 + every - 1) / every,
		   "a hundred asked a second apart, each left at once: one every %d seconds is taken, %d in all", every, taken);
	}

	printf("the list on its way from an app: one path a record, then the send\n");
	{
		static struct sendask_got got;
		unsigned char rec[CARDASK_RECORD];
		struct cardask ask, back;
		char longest[CARDASK_SEND_PATH_MAX + 2];
		int i;

		memset(&ask, 0, sizeof ask);
		ask.what = CARDASK_SEND_PATH;
		ask.id = 5;
		strcpy(ask.a, "+");
		strcpy(ask.b, "/media/Card/Music/a song.mp3");
		CK(cardask_write(&ask, rec) && cardask_read(rec, &back) && back.what == CARDASK_SEND_PATH && back.id == 5 &&
		   !strcmp(back.b, "/media/Card/Music/a song.mp3"), "a path's record written and read, the path whole");
		memset(longest, 'a', sizeof longest - 1);
		longest[0] = '/';
		longest[CARDASK_SEND_PATH_MAX] = '\0';
		strcpy(ask.b, longest);
		CK(cardask_write(&ask, rec) && cardask_read(rec, &back) && strlen(back.b) == CARDASK_SEND_PATH_MAX, "the longest path a list may have fits a record");
		longest[CARDASK_SEND_PATH_MAX] = 'a';
		longest[CARDASK_SEND_PATH_MAX + 1] = '\0';
		strcpy(ask.b, longest);
		CK(!cardask_write(&ask, rec), "one byte more is no record");
		{
			/* The longest path under each card, as the app names it:
			 * through a record, into a list, and by the rule; and one
			 * byte more */
			static struct sendask_got one;
			char seen[CARDASK_SEND_PATH_MAX + 64];
			const char *tops[2] = { ZYRUN_CARD, ZYRUN_CARD2 }, *rel;
			int c, card, ok = 0, more = 0;

			for (c = 0; c < 2; c++) {
				const size_t top = strlen(tops[c]);

				memcpy(seen, tops[c], top);
				seen[top] = '/';
				memset(seen + top + 1, 'a', SENDASK_PATH_MOST + 1);
				seen[top + 1 + 5] = '/';
				seen[top + 1 + 200] = '/';
				seen[top + 1 + 400] = '/';
				seen[top + 1 + SENDASK_PATH_MOST] = '\0';
				strcpy(ask.b, seen);
				sendask_got_init(&one);
				sendask_got_add(&one, 5, seen);
				ok += cardask_write(&ask, rec) && cardask_read(rec, &back) && !strcmp(back.b, seen) && one.n == 1 && !one.over &&
				      sendask_map(seen, &card, &rel) == SENDASK_OK && card == c + 1 && strlen(rel) == SENDASK_PATH_MOST;
				seen[top + 1 + SENDASK_PATH_MOST] = 'a';
				seen[top + 1 + SENDASK_PATH_MOST + 1] = '\0';
				more += sendask_map(seen, &card, &rel) == SENDASK_LONG;
			}
			CK(ok == 2, "a path of %d bytes under the first card and under the second: its record is written and read, the list keeps it, the rule takes it",
			   SENDASK_PATH_MOST);
			CK(more == 2, "one byte more under either card: too long by the rule");
		}
		strcpy(ask.b, "/media/Card/x");
		ask.card = 1;
		CK(!cardask_write(&ask, rec), "a path's record names no card: the path says which");
		ask.card = 0;
		ask.b[0] = '\0';
		CK(!cardask_write(&ask, rec), "nor is there one with no path");
		strcpy(ask.b, "/media/Card/x");
		strcpy(ask.a, "++");
		CK(!cardask_write(&ask, rec), "nor one with more than its one sign");
		memset(&ask, 0, sizeof ask);
		ask.what = CARDASK_SEND;
		ask.id = 6;
		strcpy(ask.a, "12");
		CK(cardask_write(&ask, rec) && cardask_read(rec, &back) && back.what == CARDASK_SEND && cardask_send_count(&back) == 12,
		   "the send's record says how many paths its list has");
		strcpy(ask.a, "48");
		CK(cardask_send_count(&ask) == 48, "48 is the most");
		strcpy(ask.a, "49");
		CK(cardask_send_count(&ask) == 0, "49 is no count");
		strcpy(ask.a, "0");
		CK(cardask_send_count(&ask) == 0, "nor 0");
		strcpy(ask.a, "07");
		CK(cardask_send_count(&ask) == 0, "nor 07: a number is written one way");
		strcpy(ask.a, "1x");
		CK(cardask_send_count(&ask) == 0, "nor a number with a letter");
		strcpy(ask.a, "123");
		CK(!cardask_write(&ask, rec), "three digits are no record");
		strcpy(ask.a, "3");
		strcpy(ask.b, "x");
		CK(!cardask_write(&ask, rec), "a send's record carries no path");
		ask.b[0] = '\0';
		ask.what = CARDASK_MAKE;
		CK(cardask_send_count(&ask) == 0, "another kind of record has no count");
		CK(!strcmp(cardask_result_text(CARDASK_SEND_PART), "some were sent") && !strcmp(cardask_result_text(CARDASK_SEND_REFUSED), "the send was refused") &&
		   CARDASK_FAILED + 1 == CARDASK_RESULTS && CARDASK_SEND_PART == 32 && CARDASK_SEND_REFUSED == 34,
		   "the send's three other ends have their words and numbers of their own: no result of a card's change moved");

		sendask_got_init(&got);
		sendask_got_add(&got, 7, "/media/Card/a");
		sendask_got_add(&got, 7, "/media/Card/b c");
		CK(got.n == 2 && got.len == 14 + 16 && !memcmp(got.bytes, "/media/Card/a\0/media/Card/b c\0", got.len) &&
		   sendask_got_whole(&got, 7, 2) == SENDASK_OK, "two paths kept: the bytes the list's rule takes, a zero after each");
		CK(sendask_got_whole(&got, 7, 3) == SENDASK_GONE && sendask_got_whole(&got, 7, 1) == SENDASK_GONE && sendask_got_whole(&got, 7, 0) == SENDASK_GONE,
		   "a send that says another count than came: a record was lost, and a part of a list is never sent");
		CK(sendask_got_whole(&got, 8, 2) == SENDASK_GONE && sendask_got_whole(&got, 0, 2) == SENDASK_GONE,
		   "a send with another number than its list's, or with none: not that list's send");
		sendask_got_add(&got, 9, "/media/Card/z");
		CK(got.n == 1 && got.id == 9 && !strcmp(got.bytes, "/media/Card/z") && sendask_got_whole(&got, 9, 1) == SENDASK_OK &&
		   sendask_got_whole(&got, 7, 2) == SENDASK_GONE,
		   "a path with a new number begins a new list: what was left of a list that was never sent is not a part of the next");
		sendask_got_init(&got);
		CK(got.n == 0 && sendask_got_whole(&got, 1, 1) == SENDASK_GONE, "a send after no path at all is none");
		for (i = 0; i < SENDASK_MOST; i++) sendask_got_add(&got, 3, "/media/Card/a");
		CK(got.n == SENDASK_MOST && !got.over && sendask_got_whole(&got, 3, SENDASK_MOST) == SENDASK_OK, "%d paths are a list", SENDASK_MOST);
		sendask_got_add(&got, 3, "/media/Card/a");
		CK(got.n == SENDASK_MOST && got.over && sendask_got_whole(&got, 3, SENDASK_MOST) == SENDASK_MANY, "one more is not kept, and its send is refused as too many");
		sendask_got_init(&got);
		CK(!got.over && got.n == 0 && got.len == 0, "the next list starts clean");
	}

	printf("sendask: %d failed\n", fails);
	return fails != 0;
}
