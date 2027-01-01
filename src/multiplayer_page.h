/* SPDX-License-Identifier: GPL-3.0-only */
/* Whether the handheld's network leads to the guest's page on the site
 * (MP_PAGE, src/multiplayer.h).
 *
 * Nothing else here knows that. The launcher calls Wi-Fi a way to the internet
 * as soon as it is joined (net_internet), also when its line is dead, the page
 * is down or a hotel's own page is in the way. So the page itself is asked
 * for, once in each session that waits for a browser on Wi-Fi. The request has
 * the page's address and what every download of ours says, and nothing of the
 * session. Until it is answered, and for every answer but the page's own 200,
 * the code on the screen is the handheld's page (mp_code). */
#ifndef ZYPEROS_MULTIPLAYER_PAGE_H
#define ZYPEROS_MULTIPLAYER_PAGE_H

#include <stdbool.h>

/* Ask, with the session's own folder for the answer. It never waits. */
void mp_page_ask(const char *dir);
/* Once a frame: true from the moment that the page has answered */
bool mp_page_there(void);
/* Nobody waits for it any more. Before the folder goes. */
void mp_page_end(void);

#endif
