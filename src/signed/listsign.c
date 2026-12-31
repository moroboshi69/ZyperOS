/* SPDX-License-Identifier: GPL-3.0-only */
/* See listsign.h. This was update/manifest.c's own until the app store's
 * list needed the same check (appcat_kept.c, beside this file). */
#include "listsign.h"

#include <stdio.h>
#include <string.h>

#include <openssl/evp.h>
#include <openssl/pem.h>

bool listsign_keyid_ok(const char *id)
{
	int i;

	if (!id) return false;
	for (i = 0; i < LISTSIGN_KEYID; i++)
		if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) return false;
	return id[LISTSIGN_KEYID] == '\0';
}

bool listsign_sig_from_b64(const char *b64, size_t n, unsigned char sig[LISTSIGN_SIG])
{
	unsigned char buf[96];
	int got;

	/* 64 bytes are 88 characters with two '=' of padding; EVP_DecodeBlock
	 * counts the padding as two zero bytes, which are dropped here */
	if (!b64 || n != LISTSIGN_B64 || b64[86] != '=' || b64[87] != '=') return false;
	got = EVP_DecodeBlock(buf, (const unsigned char *)b64, (int)n);
	if (got != 66) return false;
	memcpy(sig, buf, LISTSIGN_SIG);
	return true;
}

void listsign_sig_to_b64(const unsigned char sig[LISTSIGN_SIG], char out[LISTSIGN_B64 + 1])
{
	/* EVP_EncodeBlock writes the 88 characters and a NUL */
	EVP_EncodeBlock((unsigned char *)out, sig, LISTSIGN_SIG);
	out[LISTSIGN_B64] = '\0';
}

static EVP_PKEY *read_key(const char *path)
{
	FILE *f = fopen(path, "r");
	EVP_PKEY *k;

	if (!f) return NULL;
	k = PEM_read_PUBKEY(f, NULL, NULL, NULL);
	fclose(f);
	if (k && EVP_PKEY_id(k) != EVP_PKEY_ED25519) { EVP_PKEY_free(k); k = NULL; }
	return k;
}

static bool key_id_of(EVP_PKEY *k, char out[LISTSIGN_KEYID + 1])
{
	static const char hx[] = "0123456789abcdef";
	unsigned char raw[32], d[32];
	size_t n = sizeof raw;
	unsigned int dn = 0;
	int i;

	if (EVP_PKEY_get_raw_public_key(k, raw, &n) != 1 || n != 32) return false;
	if (EVP_Digest(raw, 32, d, &dn, EVP_sha256(), NULL) != 1) return false;
	for (i = 0; i < LISTSIGN_KEYID / 2; i++) {
		out[2 * i] = hx[d[i] >> 4];
		out[2 * i + 1] = hx[d[i] & 15];
	}
	out[LISTSIGN_KEYID] = '\0';
	return true;
}

bool listsign_key_id(const char *pem_path, char out[LISTSIGN_KEYID + 1])
{
	EVP_PKEY *k = pem_path ? read_key(pem_path) : NULL;
	bool ok = k && key_id_of(k, out);

	EVP_PKEY_free(k);
	return ok;
}

listsign_result listsign_verify(const void *body, size_t len, const unsigned char sig[LISTSIGN_SIG],
                                const char *keyid, const char *keys_dir)
{
	char path[512], id[LISTSIGN_KEYID + 1];
	EVP_PKEY *k;
	EVP_MD_CTX *ctx;
	bool ok;

	/* An id that is no id names no key: it is never made part of a path */
	if (!keys_dir || !listsign_keyid_ok(keyid)) return LISTSIGN_NO_KEY;
	if (snprintf(path, sizeof path, "%s/%s.pem", keys_dir, keyid) >= (int)sizeof path) return LISTSIGN_NO_KEY;
	k = read_key(path);
	if (!k) return LISTSIGN_NO_KEY;
	/* The file's name is only where to look: the key inside must be the one
	 * the list names */
	if (!key_id_of(k, id) || strcmp(id, keyid)) {
		EVP_PKEY_free(k);
		return LISTSIGN_OTHER_KEY;
	}
	ctx = EVP_MD_CTX_new();
	ok = ctx && EVP_DigestVerifyInit(ctx, NULL, NULL, NULL, k) == 1 &&
	     EVP_DigestVerify(ctx, sig, LISTSIGN_SIG, (const unsigned char *)body, len) == 1;
	EVP_MD_CTX_free(ctx);
	EVP_PKEY_free(k);
	return ok ? LISTSIGN_OK : LISTSIGN_NO_MATCH;
}
