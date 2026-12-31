/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What plastron's jackswitch takes from alsa-lib, over a sound card with the
 * controls tools/jackswitch-check.c gives it: the names, the values written
 * and the write that is refused. The calls are alsa-lib's, by its header. */
#ifndef JACKSWITCH_CHECK_ASOUNDLIB_H
#define JACKSWITCH_CHECK_ASOUNDLIB_H

#include <errno.h>
#include <stdbool.h>
#include <string.h>

typedef struct { bool open; } snd_ctl_t;
typedef struct { const char *name; } snd_ctl_elem_id_t;
typedef struct { const char *name; unsigned int item; } snd_ctl_elem_info_t;
typedef struct { const char *name; int value; } snd_ctl_elem_value_t;
#define SND_CTL_ELEM_IFACE_MIXER 2

/* A control: its value, and a mux's items (NULL ends them) */
typedef struct { const char *name; int value; const char *items[4]; } c_ctl;
static c_ctl c_ctls[4];
/* The writes that go through before the card the file is open on is gone, -1
 * for all of them. An open gets the card as it is then */
static int c_writes_left = -1;
static int c_opens, c_writes;

static c_ctl *c_find(const char *name)
{
	for (size_t i = 0; i < sizeof(c_ctls) / sizeof(c_ctls[0]); i++)
		if (c_ctls[i].name && !strcmp(c_ctls[i].name, name))
			return &c_ctls[i];
	return NULL;
}

static int snd_ctl_open(snd_ctl_t **ctl, const char *name, int mode)
{
	static snd_ctl_t card;

	(void)mode;
	if (strcmp(name, "hw:0"))
		return -ENODEV;
	c_opens++;
	*ctl = &card;
	return 0;
}

#define snd_ctl_elem_id_alloca(p)    (*(p) = &(snd_ctl_elem_id_t){ 0 })
#define snd_ctl_elem_info_alloca(p)  (*(p) = &(snd_ctl_elem_info_t){ 0 })
#define snd_ctl_elem_value_alloca(p) (*(p) = &(snd_ctl_elem_value_t){ 0 })
static void snd_ctl_elem_id_set_interface(snd_ctl_elem_id_t *id, int i) { (void)id; (void)i; }
static void snd_ctl_elem_id_set_name(snd_ctl_elem_id_t *id, const char *name) { id->name = name; }
static void snd_ctl_elem_info_set_id(snd_ctl_elem_info_t *info, const snd_ctl_elem_id_t *id) { info->name = id->name; }
static void snd_ctl_elem_info_set_item(snd_ctl_elem_info_t *info, unsigned int item) { info->item = item; }
static void snd_ctl_elem_value_set_id(snd_ctl_elem_value_t *v, const snd_ctl_elem_id_t *id) { v->name = id->name; }
static void snd_ctl_elem_value_set_enumerated(snd_ctl_elem_value_t *v, unsigned int i, unsigned int item) { (void)i; v->value = (int)item; }
static void snd_ctl_elem_value_set_boolean(snd_ctl_elem_value_t *v, unsigned int i, long on) { (void)i; v->value = on != 0; }

static int snd_ctl_elem_info(snd_ctl_t *ctl, snd_ctl_elem_info_t *info)
{
	(void)ctl;
	return c_find(info->name) ? 0 : -ENOENT;
}

static unsigned int snd_ctl_elem_info_get_items(const snd_ctl_elem_info_t *info)
{
	unsigned int n = 0;

	while (c_find(info->name)->items[n])
		n++;
	return n;
}

static const char *snd_ctl_elem_info_get_item_name(const snd_ctl_elem_info_t *info)
{
	return c_find(info->name)->items[info->item];
}

static int snd_ctl_elem_write(snd_ctl_t *ctl, snd_ctl_elem_value_t *v)
{
	c_ctl *c = c_find(v->name);

	(void)ctl;
	if (!c)
		return -ENOENT;
	if (!c_writes_left)
		return -ENODEV;
	if (c_writes_left > 0)
		c_writes_left--;
	c->value = v->value;
	c_writes++;
	return 1;
}

#endif
