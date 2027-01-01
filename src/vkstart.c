/* SPDX-License-Identifier: GPL-3.0-only */
#include "vkstart.h"

#include <stdio.h>
#include <string.h>

#include "db.h"

/* The option that chooses what a game draws with, of each core drawn with
 * Vulkan, and its value for OpenGL ES: PPSSPP's
 * (mk/patches/ppsspp-shared-swapchain.patch) and arqN64's
 * (mk/patches/arq_n64-shared-pictures.patch). Both say "vulkan" for Vulkan. */
#define VK_ON "vulkan"
static const struct { const char *opt, *off; } VK_OPTION[] = {
	{ "ppsspp_backend",   "opengl" },
	{ "arq_n64_renderer", "gl" },
};

static bool row(const char *tag, const char *file, char *key, size_t n)
{
	return tag && file && snprintf(key, n, "novulkan.%s.%s", tag, file) < (int)n;
}

void vkstart_note(const char *tag, const char *file, const char *version)
{
	char key[600];

	if (row(tag, file, key, sizeof key)) db_set_str(db_dev(), key, version);
}

bool vkstart_forget(const char *tag, const char *file)
{
	char key[600];

	return row(tag, file, key, sizeof key) && db_del(db_dev(), key);
}

bool vkstart_failed(const char *tag, const char *file, const char *version)
{
	char key[600], at[64];

	if (!row(tag, file, key, sizeof key)) return false;
	db_get_str(db_dev(), key, at, sizeof at, "");
	if (!at[0]) return false;
	if (!strcmp(at, version)) return true;
	db_del(db_dev(), key);
	return false;
}

/* The option's value for OpenGL ES when `value` asks for Vulkan, else NULL */
static const char *asks_vulkan(const char *opt, const char *value)
{
	if (!opt || !value || strcmp(value, VK_ON)) return NULL;
	for (size_t i = 0; i < sizeof VK_OPTION / sizeof *VK_OPTION; i++)
		if (!strcmp(opt, VK_OPTION[i].opt)) return VK_OPTION[i].off;
	return NULL;
}

const char *vkstart_shown(const char *tag, const char *file, const char *version,
                          const char *opt, const char *value)
{
	const char *off = asks_vulkan(opt, value);

	return off && vkstart_failed(tag, file, version) ? off : value;
}

bool vkstart_picked(const char *tag, const char *file, const char *opt, const char *value)
{
	return !asks_vulkan(opt, value) || vkstart_forget(tag, file);
}
