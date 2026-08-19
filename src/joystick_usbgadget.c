/*
 * Linux USB gadget joystick backend — /dev/hidg0.
 *
 * This is the backend for running the driver on a Raspberry Pi wired to the
 * machine that wants the joystick. The Pi does everything the desktop build
 * does — joins the wifi, finds the RC, speaks DUML, decodes — and then puts
 * the result out as a real USB HID gamepad rather than a virtual one.
 *
 * The point is that nothing on the other end has to cooperate. The host sees
 * ordinary USB hardware, so there is no driver to install, no entitlement to
 * be granted, and nothing that a future OS release can take away. That is
 * the whole reason this backend exists: macOS will not let an unprivileged
 * process create a virtual HID device, so we stop asking it to and bring a
 * device that is already real.
 *
 * The gadget itself is set up out of band, in configfs, by
 * pi/dji-rc-gadget.sh. By the time this runs, /dev/hidg0 is just a file
 * descriptor that takes 14 byte reports.
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#include "joystick.h"
#include "hid_report.h"

/* overridable so the write path can be exercised against a plain file */
#ifndef HIDG_PATH
#define HIDG_PATH "/dev/hidg0"
#endif

struct joystick {
    int     fd;
    uint8_t report[HID_REPORT_LEN];
    uint8_t last[HID_REPORT_LEN];
    int     primed;
};

/*
 * Write one report.
 *
 * Non-blocking on purpose. This sits directly in the RC read loop, and the
 * loop is also what drives the keepalive pacer — block here because the host
 * is asleep or slow to drain the endpoint and the pacing falls apart, which
 * costs real packets from the RC. Reports are whole snapshots of the
 * controller, so a dropped one is not damage; the next one replaces it.
 *
 * Returns 0 if the report went out, -1 if it did not.
 */
static int write_report(joystick_t *js)
{
    ssize_t n = write(js->fd, js->report, HID_REPORT_LEN);
    if (n == HID_REPORT_LEN)
        return 0;

    /*
     * Everything below is a normal condition rather than a failure, so it
     * complains once and carries on. Unplugging the cable, or the host
     * suspending, must not take the driver down — the RC side is still
     * perfectly healthy and should keep running so it is ready when the
     * cable comes back.
     */
    static int complained = 0;

    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        /* host is not draining the endpoint, skip this one */
        return -1;
    }

    if (n < 0 && errno == EINTR)
        return -1;

    if (!complained) {
        if (n < 0 && (errno == ESHUTDOWN || errno == ENODEV))
            fprintf(stderr, "\nUSB host went away; still running, will "
                            "resume when it comes back.\n");
        else if (n < 0)
            fprintf(stderr, "\nWrite to %s failed: %s\n",
                    HIDG_PATH, strerror(errno));
        else
            fprintf(stderr, "\nShort write to %s (%zd of %d bytes).\n",
                    HIDG_PATH, n, HID_REPORT_LEN);
        complained = 1;
    }
    return -1;
}

/*
 * Send the packed report and remember it if it made it out.
 *
 * Only remembering it on success matters: record it after a failed write and
 * a dropped report followed by a still stick never gets retried, so the
 * gamepad stays at a stale position until something else moves.
 */
static void emit(joystick_t *js)
{
    if (write_report(js) == 0) {
        memcpy(js->last, js->report, HID_REPORT_LEN);
        js->primed = 1;
    }
}

joystick_t *joystick_open(void)
{
    int fd = open(HIDG_PATH, O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "Failed to open %s: %s\n", HIDG_PATH, strerror(errno));
        if (errno == ENOENT)
            fprintf(stderr,
                "The USB gadget has not been set up. Check that\n"
                "dji-rc-gadget.service ran, and that dwc2 is enabled in\n"
                "config.txt and cmdline.txt (see pi/install.sh).\n");
        else if (errno == EACCES)
            fprintf(stderr, "Writing to it needs root — try again with sudo.\n");
        return NULL;
    }

    joystick_t *js = calloc(1, sizeof(*js));
    if (!js) {
        close(fd);
        return NULL;
    }
    js->fd = fd;

    /*
     * Push one neutral report so the device shows up with sane values
     * before the RC sends anything, and remember it, so the first real
     * update from a controller sitting at centre is recognised as
     * unchanged rather than sent a second time.
     */
    emit(js);
    return js;
}

void joystick_update(joystick_t *js, const rc_state_t *st)
{
    if (!js) return;

    hid_report_pack(js->report, st);

    /*
     * Axes and buttons share one report here, so buttons ride along for free
     * — but an unchanged report is pure overhead, and a HID device is meant
     * to report on change anyway. Skip it when nothing moved.
     */
    if (js->primed && memcmp(js->report, js->last, HID_REPORT_LEN) == 0)
        return;

    emit(js);
}

void joystick_close(joystick_t *js)
{
    if (!js) return;
    if (js->fd >= 0)
        close(js->fd);
    free(js);
}

const char *joystick_backend_name(void)
{
    return "USB HID gadget";
}
