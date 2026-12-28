/* SPDX-License-Identifier: GPL-3.0-only */
/* The signature at the end of a signed text list. System Update's release
 * lists (update/manifest.c, docs/updates.md) and the app store's list
 * (src/appcat.h, docs/apps.md) end the same way:
 *
 *     ...the list's own lines...
 *     end <count>
 *     sign <key id> <base64 Ed25519 signature>
 *
 * The signature is Ed25519 over every byte up to and including the end
 * line's newline. A key's id is the first 16 hex digits of the SHA-256 of
 * its raw 32-byte public half. The keys a handheld trusts are PEM files in a
 * folder of its system image, each named <key id>.pem, where the card cannot
 * change them.
 *
 * This file is that check and nothing else, written once for both lists: it
 * knows no line of either, and not whose a folder of keys is. Each reader
 * finds its own sign line and names its own folder; System Update's keys and
 * the store's are never the same folder (src/appcat.h says why).
 *
 * It is the one file of the two readers that needs OpenSSL (libcrypto). */
#ifndef ZYPEROS_LISTSIGN_H
#define ZYPEROS_LISTSIGN_H

#include <stdbool.h>
#include <stddef.h>

#define LISTSIGN_KEYID  16   /* hex digits */
#define LISTSIGN_SIG    64   /* bytes */
#define LISTSIGN_B64    88   /* a signature in base64: 86 characters and "==" */

/* A key id as a sign line may name one: 16 of 0-9 and a-f, then the NUL.
 * It becomes part of a file's name, so nothing else is ever taken for one. */
bool listsign_keyid_ok(const char *id);

/* A sign line's signature from its base64, `n` characters at `b64`: 88 of
 * them, the last two "=", for 64 bytes. False for anything else. */
bool listsign_sig_from_b64(const char *b64, size_t n, unsigned char sig[LISTSIGN_SIG]);

/* And back: the 88 characters a signature is written as, then a NUL. Two
 * texts can decode to one signature, since the last character before the
 * "==" carries four bits nobody reads; a reader that must refuse every
 * changed byte compares what it was given with this. */
void listsign_sig_to_b64(const unsigned char sig[LISTSIGN_SIG], char out[LISTSIGN_B64 + 1]);

/* The key id of the Ed25519 public key in a PEM file. False for a file that
 * is not there or holds no such key. */
bool listsign_key_id(const char *pem_path, char out[LISTSIGN_KEYID + 1]);

typedef enum {
	LISTSIGN_OK,
	LISTSIGN_NO_KEY,      /* <keys_dir>/<keyid>.pem is not there, or is no Ed25519 key */
	LISTSIGN_OTHER_KEY,   /* the file holds a key of another id than its name */
	LISTSIGN_NO_MATCH,    /* the key did not sign these bytes */
} listsign_result;

/* Whether `sig` is key `keyid`'s signature of the `len` bytes at `body`,
 * with the key read from <keys_dir>/<keyid>.pem. The file's name is only
 * where to look: the key inside must be the one named. */
listsign_result listsign_verify(const void *body, size_t len, const unsigned char sig[LISTSIGN_SIG],
                                const char *keyid, const char *keys_dir);

#endif
