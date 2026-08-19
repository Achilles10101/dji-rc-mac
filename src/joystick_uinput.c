/*
 * Linux virtual joystick backend — uinput.
 *
 * SPDX-License-Identifier: MIT
 */

/* glibc hides usleep, MSG_NOSIGNAL and the IFF_ flags without this */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/uinput.h>

#include "joystick.h"

struct joystick {
    int        fd;
    rc_state_t last;
    int        primed;
};

static int uinput_setup_abs(int fd, int code, int min, int max)
{
    struct uinput_abs_setup abs = {0};
    abs.code = code;
    abs.absinfo.minimum = min;
    abs.absinfo.maximum = max;
    return ioctl(fd, UI_ABS_SETUP, &abs);
}

static void uinput_emit(int fd, int type, int code, int value)
{
    struct input_event ev = {0};
    ev.type  = type;
    ev.code  = code;
    ev.value = value;
    if (write(fd, &ev, sizeof(ev)) < 0)
        perror("uinput write");
}

joystick_t *joystick_open(void)
{
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        perror("open /dev/uinput");
        fprintf(stderr, "Run as root, or give your user access to /dev/uinput.\n");
        return NULL;
    }

    ioctl(fd, UI_SET_EVBIT,  EV_ABS);
    ioctl(fd, UI_SET_EVBIT,  EV_KEY);

    /* 4 stick axes + 2 wheel axes */
    ioctl(fd, UI_SET_ABSBIT, ABS_X);
    ioctl(fd, UI_SET_ABSBIT, ABS_Y);
    ioctl(fd, UI_SET_ABSBIT, ABS_RX);
    ioctl(fd, UI_SET_ABSBIT, ABS_RY);
    ioctl(fd, UI_SET_ABSBIT, ABS_Z);        /* left back wheel */
    ioctl(fd, UI_SET_ABSBIT, ABS_RZ);       /* right back wheel */

    /* Flight mode as axis (0=Sport, 1=Normal, 2=Cinema) */
    ioctl(fd, UI_SET_ABSBIT, ABS_MISC);

    /*
     * Buttons — these are just btn 0-5 in most software:
     *   btn 0 = RTH/Pause,  btn 1 = Record
     *   btn 2 = Cam half,   btn 3 = Cam full  (same button, paired)
     *   btn 4 = C1 back-L,  btn 5 = C2 back-R (back buttons, paired)
     */
    ioctl(fd, UI_SET_KEYBIT, BTN_TRIGGER);    /* btn 0: RTH / Pause */
    ioctl(fd, UI_SET_KEYBIT, BTN_THUMB);      /* btn 1: Record */
    ioctl(fd, UI_SET_KEYBIT, BTN_THUMB2);     /* btn 2: Camera half-press */
    ioctl(fd, UI_SET_KEYBIT, BTN_TOP);        /* btn 3: Camera full-press */
    ioctl(fd, UI_SET_KEYBIT, BTN_TOP2);       /* btn 4: C1 left back */
    ioctl(fd, UI_SET_KEYBIT, BTN_PINKIE);     /* btn 5: C2 right back */
    ioctl(fd, UI_SET_KEYBIT, BTN_JOYSTICK);

    uinput_setup_abs(fd, ABS_X,    OUT_MIN, OUT_MAX);
    uinput_setup_abs(fd, ABS_Y,    OUT_MIN, OUT_MAX);
    uinput_setup_abs(fd, ABS_RX,   OUT_MIN, OUT_MAX);
    uinput_setup_abs(fd, ABS_RY,   OUT_MIN, OUT_MAX);
    uinput_setup_abs(fd, ABS_Z,    OUT_MIN, OUT_MAX);  /* left wheel */
    uinput_setup_abs(fd, ABS_RZ,   OUT_MIN, OUT_MAX);  /* right wheel */
    uinput_setup_abs(fd, ABS_MISC, 0, 2);              /* mode switch */

    struct uinput_setup setup = {0};
    snprintf(setup.name, UINPUT_MAX_NAME_SIZE, "DJI RC RM330");
    setup.id.bustype = BUS_VIRTUAL;
    setup.id.vendor  = 0x2CA3;
    setup.id.product = 0x1023;
    setup.id.version = 1;

    if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 ||
        ioctl(fd, UI_DEV_CREATE) < 0) {
        perror("uinput setup");
        close(fd);
        return NULL;
    }

    usleep(200000);

    joystick_t *js = calloc(1, sizeof(*js));
    if (!js) {
        ioctl(fd, UI_DEV_DESTROY);
        close(fd);
        return NULL;
    }
    js->fd = fd;
    return js;
}

/*
 * Only write what actually moved.
 *
 * The sticks change on nearly every packet, the buttons hardly ever, so
 * emitting all thirteen codes every time spent twelve syscalls to say
 * nothing. Buttons now cost exactly one write on the packet where they
 * change and nothing in between, which keeps them out of the way of the
 * axis updates. HID devices report on change anyway, so this is also the
 * more conventional behaviour.
 */
static int emit_changed(int fd, int type, int code, int value, int previous, int primed)
{
    if (primed && value == previous)
        return 0;
    uinput_emit(fd, type, code, value);
    return 1;
}

void joystick_update(joystick_t *js, const rc_state_t *st)
{
    if (!js) return;

    const rc_state_t *o = &js->last;
    int p = js->primed;
    int changed = 0;

    changed |= emit_changed(js->fd, EV_ABS, ABS_X,    st->lh,   o->lh,   p);
    changed |= emit_changed(js->fd, EV_ABS, ABS_Y,    st->lv,   o->lv,   p);
    changed |= emit_changed(js->fd, EV_ABS, ABS_RX,   st->rh,   o->rh,   p);
    changed |= emit_changed(js->fd, EV_ABS, ABS_RY,   st->rv,   o->rv,   p);
    changed |= emit_changed(js->fd, EV_ABS, ABS_Z,    st->lw,   o->lw,   p);
    changed |= emit_changed(js->fd, EV_ABS, ABS_RZ,   st->rw,   o->rw,   p);
    changed |= emit_changed(js->fd, EV_ABS, ABS_MISC, st->mode, o->mode, p);

    changed |= emit_changed(js->fd, EV_KEY, BTN_TRIGGER, st->b_rth,   o->b_rth,   p);
    changed |= emit_changed(js->fd, EV_KEY, BTN_THUMB,   st->b_rec,   o->b_rec,   p);
    changed |= emit_changed(js->fd, EV_KEY, BTN_THUMB2,  st->b_cam_h, o->b_cam_h, p);
    changed |= emit_changed(js->fd, EV_KEY, BTN_TOP,     st->b_cam_f, o->b_cam_f, p);
    changed |= emit_changed(js->fd, EV_KEY, BTN_TOP2,    st->b_c1,    o->b_c1,    p);
    changed |= emit_changed(js->fd, EV_KEY, BTN_PINKIE,  st->b_c2,    o->b_c2,    p);

    if (changed)
        uinput_emit(js->fd, EV_SYN, SYN_REPORT, 0);

    js->last   = *st;
    js->primed = 1;
}

void joystick_close(joystick_t *js)
{
    if (!js) return;
    ioctl(js->fd, UI_DEV_DESTROY);
    close(js->fd);
    free(js);
}

const char *joystick_backend_name(void)
{
    return "uinput";
}
