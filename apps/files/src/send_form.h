/* SPDX-License-Identifier: MIT */
/* send_form.h: whether the app has the row Send to a Handheld (FILES_SEND).
 *
 * It has it where zyper.h has the call the row needs: files and folders of a
 * card offered to another ZyperOS handheld by the system (Share Games).
 * zyper.h says so with ZY_SEND_MOST. Built with a zyper.h from before the
 * call, the app has no row and names nothing of it. */
#ifndef FILES_SEND_FORM_H
#define FILES_SEND_FORM_H

#include <zyper/zyper.h>

#ifdef ZY_SEND_MOST
#define FILES_SEND
#endif

#endif
