/*
 * DJI DUML protocol handling — packet framing, CRCs, channel decoding.
 *
 * Platform independent. Everything in here was derived from the RM330
 * behaviour and is shared by every backend.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef DJI_PROTOCOL_H
#define DJI_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>

/* TCP transport frame magic bytes */
extern const uint8_t DJI_TCP_MAGIC[4];
#define DJI_TCP_MAGIC_LEN 4

/* Port the RM330 streams RC data on */
#define RC_DATA_PORT    40007

/* DUML command identifiers for RC channel data */
#define RC_CMD_SET      0x06
#define RC_CMD_ID       0xAE

/* Maximum channels in a packet */
#define MAX_CHANNELS    16

/* Output range for the virtual joystick axes (symmetric around 0) */
#define OUT_MIN         -32767
#define OUT_MAX          32767

/*
 * Axis encoding: position and wrap counter are interleaved across
 * the 16-bit channel boundaries.
 *   position  = high byte of ch[N]       (0-255, the fast-moving byte)
 *   wrap_count = low byte of ch[N+1]     (center=4, counts position wraps)
 *   true_value = (wrap_count - 4) * 256 + position
 * Observed range: ±660 at full stick deflection.
 */
#define WRAP_CENTER     4
#define AXIS_RANGE      660.0


/*
 * Payload layout from cmd 0x06/0xAE (17 bytes):
 *
 *   Bytes 0-3: buttons and mode (parsed as int16 channels 0-1)
 *     Ch[0] (bytes 0-1): Button bitmask:
 *            32  = RTH / Flight Pause
 *            128 = Camera button half-press
 *            192 = Camera button full-press (128+64)
 *            256 = Record button
 *     Ch[1] (bytes 2-3): Mode + back buttons (additive bitmask):
 *            0/1/2 = Sport/Normal/Cinema mode switch
 *            +4    = Left back button (C1)
 *            +8    = Right back button (C2)
 *
 *   Bytes 4-16: axis data (byte-interleaved encoding)
 *     Each axis spans TWO adjacent bytes that cross int16 channel boundaries:
 *       position  = payload[2*ch + 1]  (high byte of ch[N], 0-255)
 *       wrap_count = payload[2*ch + 2] (low byte of ch[N+1], center=4)
 *       true_value = (wrap_count - 4) * 256 + position
 *     Range: ±660 at full deflection.
 *
 *     Ch[2]: Right stick horizontal  (pos=byte5,  wrap=byte6)
 *     Ch[3]: Right stick vertical    (pos=byte7,  wrap=byte8)
 *     Ch[4]: Left stick vertical     (pos=byte9,  wrap=byte10)
 *     Ch[5]: Left stick horizontal   (pos=byte11, wrap=byte12)
 *     Ch[6]: Left back wheel         (pos=byte13, wrap=byte14)
 *     Ch[7]: Right back wheel        (pos=byte15, wrap=byte16)
 */

/* Axis channel indices within the 0x06/0xAE payload */
#define CH_LH    5   /* Left Horizontal   */
#define CH_LV    4   /* Left Vertical     */
#define CH_RH    2   /* Right Horizontal  */
#define CH_RV    3   /* Right Vertical    */
#define CH_LW    6   /* Left back wheel   */
#define CH_RW    7   /* Right back wheel  */

/* Button channel */
#define BTN_CHANNEL      0
#define MODE_CHANNEL     1

/* Button bitmasks on Ch[0] */
#define BTN_RTH_MASK     0x0020   /* 32  */
#define BTN_CAM_H_MASK   0x0080   /* 128 - half press */
#define BTN_CAM_F_MASK   0x0040   /* 64  - full press adds this */
#define BTN_REC_MASK     0x0100   /* 256 */

/* Back button bitmasks on Ch[1] (above mode bits 0-1) */
#define BTN_C1_MASK      0x0004   /* 4 - left back button */
#define BTN_C2_MASK      0x0008   /* 8 - right back button */

/* 8 TCP header + 13 DUML (11 hdr + 2 CRC) */
#define KEEPALIVE_FRAME_LEN  21

/* ── Decoded controller state ─────────────────────────────────────── */

typedef struct {
    int lh, lv, rh, rv;       /* stick axes (scaled to ±32767) */
    int lw, rw;                /* back wheel axes */
    int mode;                  /* flight mode: 0=Sport, 1=Normal, 2=Cinema */
    int b_rth, b_rec;          /* RTH and Record buttons */
    int b_cam_h, b_cam_f;     /* Camera half/full press */
    int b_c1, b_c2;           /* C1/C2 back buttons */
    double hz;                 /* update rate */
    unsigned long errors;
    const char *ip;
} rc_state_t;

/* ── API ──────────────────────────────────────────────────────────── */

uint8_t  duml_crc8(const uint8_t *data, size_t len);
uint16_t duml_crc16(const uint8_t *data, size_t len);

/*
 * Build a DUML keepalive packet wrapped in a TCP transport frame.
 * Returns frame length written to buf, or -1 if buf is too small.
 */
int build_keepalive(uint8_t *buf, size_t buf_len, uint16_t seq);

/*
 * Parse TCP-framed DUML packets and extract RC channel data.
 * Returns number of channels found, or 0 if no RC packet.
 */
int parse_rc_channels(const uint8_t *data, size_t len,
                      int16_t *channels, int max_ch,
                      size_t *consumed,
                      uint8_t *raw_out, size_t raw_out_size,
                      size_t *raw_out_len);

/*
 * Decode a single axis from the raw payload.
 * Returns a scaled value in [OUT_MIN, OUT_MAX].
 */
int decode_axis(int ch_idx, const uint8_t *payload, size_t payload_len);

/*
 * Fill a state struct from a parsed packet. Axes come out of the raw
 * payload, buttons and mode out of the int16 channels.
 */
void decode_state(rc_state_t *st,
                  const int16_t *channels, int num_ch,
                  const uint8_t *payload, size_t payload_len);

#endif /* DJI_PROTOCOL_H */
