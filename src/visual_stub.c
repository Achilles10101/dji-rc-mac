/*
 * Stand-in for the ncurses display, for builds without it.
 *
 * The Pi runs this thing headless as a service, where the only dependency
 * worth having is libc — pulling ncurses in to draw a controller nobody is
 * looking at is not worth the install step. Building with -DDJI_RC_VISUAL=OFF
 * swaps visual.c for this, which keeps main.c free of ifdefs.
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>

#include "visual.h"

void visual_start(void)
{
    fprintf(stderr, "This build has no visual display "
                    "(configured with -DDJI_RC_VISUAL=OFF).\n");
}

void visual_stop(void) { }

void visual_draw(const rc_state_t *st)
{
    (void)st;
}

int visual_poll_quit(void)
{
    return 0;
}
