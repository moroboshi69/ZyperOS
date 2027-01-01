/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DIATOM_NETPLAY_H
#define DIATOM_NETPLAY_H

#include <signal.h>
#include "diatom.h"

/* An isolated process, never a resident RUN. The four words after
 * --zypernet identify the role, system, mode and private broker socket. */
bool diatom_radio_attach(diatom_core *core, const char *path, unsigned seat);
int diatom_netplay(char **args, const char *library, const char *path, long limit,
                   diatom_policy *policy, diatom_port_caps *caps,
                   const volatile sig_atomic_t *stop);
void diatom_net_display(diatom_core *core, const struct retro_system_av_info *av);
void diatom_net_present(void);
bool diatom_net_home(bool home);
uint16_t diatom_env_local_pad(void);
uint16_t diatom_env_local_controls(int16_t *x, int16_t *y, int16_t *rx, int16_t *ry);
void diatom_on_video(const void *data, unsigned w, unsigned h, size_t pitch);
void diatom_on_audio_batch_store(const int16_t *data, size_t frames);

#endif
