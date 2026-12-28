/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_EVCODE_H
#define ZYPEROS_EVCODE_H

/* The kernel's input codes a handheld's profile maps (dev_input,
 * src/device/profile.h), as Linux's input-event-codes.h numbers them, here
 * with no Linux header so the profiles stay plain data that the host build
 * and the checks link on a Mac too. A device file, which has Linux's, holds
 * every one to it (src/device/evcode_linux.h). */

/* The types, and the reports' end and overflow */
#define EVC_EV_SYN             0x00
#define EVC_EV_KEY             0x01
#define EVC_EV_ABS             0x03
#define EVC_SYN_REPORT         0
#define EVC_SYN_DROPPED        3

/* EV_KEY: a keyboard's (src/outpad.h) */
#define EVC_KEY_ESC            1
#define EVC_KEY_MINUS          12
#define EVC_KEY_EQUAL          13
#define EVC_KEY_BACKSPACE      14
#define EVC_KEY_Q              16
#define EVC_KEY_W              17
#define EVC_KEY_E              18
#define EVC_KEY_R              19
#define EVC_KEY_LEFTBRACE      26
#define EVC_KEY_RIGHTBRACE     27
#define EVC_KEY_ENTER          28
#define EVC_KEY_A              30
#define EVC_KEY_S              31
#define EVC_KEY_Z              44
#define EVC_KEY_X              45
#define EVC_KEY_M              50
#define EVC_KEY_LEFTSHIFT      42
#define EVC_KEY_RIGHTSHIFT     54
#define EVC_KEY_SPACE          57
#define EVC_KEY_CAPSLOCK       58
#define EVC_KEY_KPENTER        96
#define EVC_KEY_KPSLASH        98
#define EVC_KEY_UP             103
#define EVC_KEY_LEFT           105
#define EVC_KEY_RIGHT          106
#define EVC_KEY_DOWN           108

/* and the handhelds' own */
#define EVC_KEY_VOLUMEDOWN     114
#define EVC_KEY_VOLUMEUP       115
#define EVC_KEY_POWER          116
#define EVC_KEY_HOMEPAGE       172
#define EVC_BTN_SOUTH          0x130
#define EVC_BTN_EAST           0x131
#define EVC_BTN_C              0x132
#define EVC_BTN_NORTH          0x133
#define EVC_BTN_WEST           0x134
#define EVC_BTN_TL             0x136
#define EVC_BTN_TR             0x137
#define EVC_BTN_TL2            0x138
#define EVC_BTN_TR2            0x139
#define EVC_BTN_SELECT         0x13a
#define EVC_BTN_START          0x13b
#define EVC_BTN_MODE           0x13c
#define EVC_BTN_THUMBL         0x13d
#define EVC_BTN_THUMBR         0x13e
#define EVC_BTN_DPAD_UP        0x220
#define EVC_BTN_DPAD_DOWN      0x221
#define EVC_BTN_DPAD_LEFT      0x222
#define EVC_BTN_DPAD_RIGHT     0x223
#define EVC_BTN_TRIGGER_HAPPY1 0x2c0
#define EVC_BTN_TRIGGER_HAPPY2 0x2c1
#define EVC_BTN_TRIGGER_HAPPY3 0x2c2

/* EV_ABS */
#define EVC_ABS_X              0x00
#define EVC_ABS_Y              0x01
#define EVC_ABS_RX             0x03
#define EVC_ABS_RY             0x04
#define EVC_ABS_Z              0x02
#define EVC_ABS_RZ             0x05
#define EVC_ABS_HAT0X          0x10
#define EVC_ABS_HAT0Y          0x11

#endif
