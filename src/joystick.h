/*
 * Virtual joystick backend interface.
 *
 * Exactly one backend is compiled in per platform: uinput on Linux,
 * IOHIDUserDevice on macOS. Everything above this line is shared.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef DJI_JOYSTICK_H
#define DJI_JOYSTICK_H

#include "dji_protocol.h"

typedef struct joystick joystick_t;

/*
 * Create the virtual joystick. Returns NULL on failure, having already
 * printed something useful to stderr.
 */
joystick_t *joystick_open(void);

/* Push the current controller state out to the device. */
void joystick_update(joystick_t *js, const rc_state_t *st);

/* Tear the device down. Safe to call with NULL. */
void joystick_close(joystick_t *js);

/* What this build talks to, for startup messages. */
const char *joystick_backend_name(void);

#endif /* DJI_JOYSTICK_H */
