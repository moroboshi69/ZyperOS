/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zypernet/launcher/page.c for tools/zypernet/page-check.py, which is the site:
 * page-check DIR [end]. "end" leaves before the answer. */
#include "zypernet/launcher/page.h"
#include "net.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	if (argc < 2) return 2;
	mp_page_ask(argv[1]);
	if (mp_page_there()) return 3;          /* never at once, and it did not wait */
	if (argc > 2) usleep(300000);
	for (int i = 0; argc == 2 && i < 250 && !mp_page_there(); i++) usleep(10000);
	puts(mp_page_there() ? "there" : "no");
	mp_page_end();
	return mp_page_there();
}
