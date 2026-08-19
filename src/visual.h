/*
 * ncurses controller display.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef DJI_VISUAL_H
#define DJI_VISUAL_H

#include "dji_protocol.h"

void visual_start(void);
void visual_stop(void);

/* Redraw the controller. */
void visual_draw(const rc_state_t *st);

/* Returns 1 if the user asked to quit. */
int  visual_poll_quit(void);

#endif /* DJI_VISUAL_H */
