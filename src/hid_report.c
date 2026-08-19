/*
 * HID report descriptor and packing.
 *
 * SPDX-License-Identifier: MIT
 */

#include "hid_report.h"

const uint8_t hid_report_descriptor[] = {
    0x05, 0x01,        /* usage page: generic desktop     */
    0x09, 0x04,        /* usage: joystick                 */
    0xA1, 0x01,        /* collection: application         */

    0x05, 0x01,        /*   usage page: generic desktop   */
    0x09, 0x01,        /*   usage: pointer                */
    0xA1, 0x00,        /*   collection: physical          */
    0x09, 0x30,        /*     usage: X                    */
    0x09, 0x31,        /*     usage: Y                    */
    0x09, 0x33,        /*     usage: Rx                   */
    0x09, 0x34,        /*     usage: Ry                   */
    0x09, 0x32,        /*     usage: Z                    */
    0x09, 0x35,        /*     usage: Rz                   */
    0x16, 0x01, 0x80,  /*     logical minimum: -32767     */
    0x26, 0xFF, 0x7F,  /*     logical maximum: 32767      */
    0x75, 0x10,        /*     report size: 16             */
    0x95, 0x06,        /*     report count: 6             */
    0x81, 0x02,        /*     input: data, var, abs       */
    0xC0,              /*   end collection                */

    0x09, 0x36,        /*   usage: slider                 */
    0x15, 0x00,        /*   logical minimum: 0            */
    0x25, 0x02,        /*   logical maximum: 2            */
    0x75, 0x08,        /*   report size: 8                */
    0x95, 0x01,        /*   report count: 1               */
    0x81, 0x02,        /*   input: data, var, abs         */

    0x05, 0x09,        /*   usage page: button            */
    0x19, 0x01,        /*   usage minimum: button 1       */
    0x29, 0x06,        /*   usage maximum: button 6       */
    0x15, 0x00,        /*   logical minimum: 0            */
    0x25, 0x01,        /*   logical maximum: 1            */
    0x75, 0x01,        /*   report size: 1                */
    0x95, 0x06,        /*   report count: 6               */
    0x81, 0x02,        /*   input: data, var, abs         */
    0x75, 0x01,        /*   report size: 1                */
    0x95, 0x02,        /*   report count: 2               */
    0x81, 0x03,        /*   input: const, var, abs (pad)  */

    0xC0               /* end collection                  */
};

const size_t hid_report_descriptor_len = sizeof(hid_report_descriptor);

/* little endian int16 into the report */
static void put_axis(uint8_t *report, int index, int value)
{
    if (value < OUT_MIN) value = OUT_MIN;
    if (value > OUT_MAX) value = OUT_MAX;

    int16_t v = (int16_t)value;
    report[index * 2]     = (uint8_t)(v & 0xFF);
    report[index * 2 + 1] = (uint8_t)((v >> 8) & 0xFF);
}

void hid_report_pack(uint8_t *report, const rc_state_t *st)
{
    put_axis(report, 0, st->lh);
    put_axis(report, 1, st->lv);
    put_axis(report, 2, st->rh);
    put_axis(report, 3, st->rv);
    put_axis(report, 4, st->lw);
    put_axis(report, 5, st->rw);

    report[12] = (uint8_t)(st->mode & 0x03);

    report[13] = (uint8_t)((st->b_rth   ? 1 << 0 : 0) |
                           (st->b_rec   ? 1 << 1 : 0) |
                           (st->b_cam_h ? 1 << 2 : 0) |
                           (st->b_cam_f ? 1 << 3 : 0) |
                           (st->b_c1    ? 1 << 4 : 0) |
                           (st->b_c2    ? 1 << 5 : 0));
}
