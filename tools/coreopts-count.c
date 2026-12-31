/* SPDX-License-Identifier: GPL-3.0-only */
/* How many options a libretro core declares (tools/coreopt-max-check.py): the
 * core opened and its retro_set_environment and retro_init called, with no
 * game, its last declaration counted in whichever of libretro's formats it
 * comes. Prints "N", or "none" for a core that declared nothing by then.
 *
 *     coreopts-count CORE.so
 */
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>

#include "../diatom/src/libretro.h"

static int count = -1;

#define COUNT(first, type) do { \
		const type *p_ = (first); \
		for (count = 0; p_ && p_->key; p_++) count++; \
	} while (0)

static void quiet(enum retro_log_level level, const char *fmt, ...) { (void)level; (void)fmt; }

static bool env(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
		*(unsigned *)data = 2;
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
		COUNT(((struct retro_core_options_v2 *)data)->definitions, struct retro_core_option_v2_definition);
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
		COUNT(((struct retro_core_options_v2_intl *)data)->us->definitions,
		      struct retro_core_option_v2_definition);
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
		COUNT((struct retro_core_option_definition *)data, struct retro_core_option_definition);
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
		COUNT(((struct retro_core_options_intl *)data)->us, struct retro_core_option_definition);
		return true;
	case RETRO_ENVIRONMENT_SET_VARIABLES:
		COUNT((struct retro_variable *)data, struct retro_variable);
		return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback *)data)->log = quiet;
		return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char **)data = "/tmp";
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return true;
	default:
		return false;
	}
}

int main(int argc, char **argv)
{
	void (*set_env)(retro_environment_t);
	void (*init)(void);
	void *h;

	if (argc != 2) return 2;
	alarm(20);
	if (!(h = dlopen(argv[1], RTLD_LAZY))) {
		printf("not loaded: %s\n", dlerror());
		return 1;
	}
	*(void **)&set_env = dlsym(h, "retro_set_environment");
	*(void **)&init = dlsym(h, "retro_init");
	if (!set_env || !init) {
		printf("not loaded: no retro_set_environment or retro_init\n");
		return 1;
	}
	set_env(env);
	init();
	if (count < 0) printf("\nnone\n");
	else printf("\n%d\n", count);
	fflush(stdout);
	_exit(0);   /* past the core's own ends, which nothing here needs */
}
