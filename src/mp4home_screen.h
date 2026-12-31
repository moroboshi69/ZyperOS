/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MP4HOME_SCREEN_H
#define ZYPEROS_MP4HOME_SCREEN_H

#include "app.h"
#include "mp4home.h"

/* MP4's home: what was used last, over its sections. */
mp4_exit mp4_home(app *a);
/* The existing lists own their item numbers. For a clip, picked is its
 * track number, or -1 for Shuffle Clips. changed returns the folder path
 * to restore when a change requires the library to be read again. */
typedef enum { VD_CONTINUE, VD_ADDED, VD_SEARCH } video_dest;
mp4_exit video_destination(app *a, video_dest to);
mp4_exit video_clips(app *a, int picked);
mp4_exit video_folders(app *a, char changed[LIB_PATH], bool shot_type);
#endif
