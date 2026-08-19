/*
 * The HID joystick shape, shared by every backend that speaks HID.
 *
 * Both the macOS IOHIDUserDevice backend and the Linux USB gadget backend
 * publish the same descriptor and the same report, so they live here rather
 * than being copied into each. The uinput backend does not use this — it
 * describes its axes through the evdev ioctls instead.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef DJI_HID_REPORT_H
#define DJI_HID_REPORT_H

#include <stdint.h>
#include <stddef.h>

#include "dji_protocol.h"

/*
 * One 14 byte input report, laid out to mirror the Linux axis mapping:
 *
 *   bytes 0-1   X    left stick horizontal
 *   bytes 2-3   Y    left stick vertical
 *   bytes 4-5   Rx   right stick horizontal
 *   bytes 6-7   Ry   right stick vertical
 *   bytes 8-9   Z    left back wheel
 *   bytes 10-11 Rz   right back wheel
 *   byte 12     Slider   flight mode, 0=Sport 1=Normal 2=Cinema
 *   byte 13     buttons, bit 0 low: RTH, Record, Cam half, Cam full, C1, C2
 *
 * Axes are signed 16-bit so the ±32767 values the decoder already produces
 * go out untouched.
 */
#define HID_REPORT_LEN 14

extern const uint8_t hid_report_descriptor[];
extern const size_t  hid_report_descriptor_len;

/* pack controller state into a HID_REPORT_LEN byte report */
void hid_report_pack(uint8_t *report, const rc_state_t *st);

#endif /* DJI_HID_REPORT_H */
