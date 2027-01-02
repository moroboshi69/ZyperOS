/* SPDX-License-Identifier: GPL-3.0-only */
/* One file of the card's, for a phone on the same network, by a link that
 * nobody can guess (Album's Send to Phone, src/phone_screen.h).
 *
 *   http://<address>:<port>/to-phone/<16 letters and digits>
 *
 * goes on to the same with the file's name at its end, which the phone saves it
 * by, and there the file is. Any other path is not there. The link is made as
 * it opens and is nothing once it closes: no PIN, no list, nothing to write.
 *
 * There is one server (httpd.h), so File Transfer's makes way before this
 * (xs_make_way). Plain C, no SDL. */
#ifndef ZYPEROS_FILELINK_H
#define ZYPEROS_FILELINK_H

#include <stdbool.h>
#include <stddef.h>

/* What a phone calls that kind of file, by its name's end, and whether it is a
 * video; NULL for one it does not show */
const char *filelink_type(const char *path, bool *video);
/* False for a kind of file no phone shows, one that is not there, and where no
 * port could be had */
bool filelink_open(const char *path);
/* Also as another page takes the one server: the link is nothing then */
void filelink_close(void);
bool filelink_on(void);
/* The link, with the handheld's address, "192.168.1.20" */
void filelink_url(const char *address, char *out, size_t n);

/* Each pass: what came is answered. True while the file is on its way */
bool filelink_poll(void);
/* A phone got it to its end this many times */
int filelink_sent(void);

#endif
