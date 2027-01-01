/* SPDX-License-Identifier: GPL-3.0-only */
/* Tailscale: tailnet/'s program (src/meshsvc.h) */
#include <stddef.h>

#include "i18n.h"
#include "meshrule.h"
#include "meshsvc.h"

static void args(const char **argv, int max, const char *sock, const char *dir, const char *name, char *buf, int n)
{
	int i = 0;

	(void)buf; (void)n;
	if (max < 7) { argv[0] = NULL; return; }
	argv[i++] = "--socket"; argv[i++] = sock;
	argv[i++] = "--dir";    argv[i++] = dir;
	argv[i++] = "--name";   argv[i++] = name;
	argv[i] = NULL;
}

const mesh_service meshsvc_tailscale = {
	.id = "tailscale",
	.name = "Tailscale",
	.account = "Tailscale",
	.maker = "Tailscale",
	.pic = "macos",
	.end = ".ts.net",
	.program = "/usr/bin/zyper-tailscale",
	.env = "ZYPEROS_TAILSCALE",
	.args = args,
	.state = "signed-in",
	.by_link = true,
	.token = meshrule_key,
	.s_token = S_MESH_AUTH_KEY,
	.s_bad = S_MESH_KEY_BAD,
	.s_refused = S_MESH_KEY_REFUSED,
};
