/*
 * DJI RC (RM330) Network Joystick Driver
 *
 * Reads stick/wheel data from a DJI RC smart controller over WiFi
 * by connecting to its internal TCP service on port 40007, and hands
 * the decoded state to whichever virtual joystick backend this platform
 * builds with (uinput on Linux, IOHIDUserDevice on macOS).
 *
 * Protocol:
 *   - TCP connection to port 40007 on the RC's IP
 *   - Controller sends DJI TCP-framed DUML packets on connect
 *   - RC channel data: cmd_set=0x06, cmd_id=0xAE
 *   - Axis data uses byte-interleaved encoding across 16-bit channel boundaries:
 *     position = high byte of ch[N], wrap counter = low byte of ch[N+1]
 *     true_value = (wrap - 4) * 256 + position, range ±660
 *   - Driver maintains a persistent TCP connection with DUML keepalive
 *     commands sent periodically to sustain data flow (~9 Hz vs ~5 Hz passive)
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
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <signal.h>
#include <getopt.h>
#include <time.h>

#include "dji_protocol.h"
#include "dji_net.h"
#include "joystick.h"
#include "visual.h"

static volatile sig_atomic_t g_running = 1;

static void signal_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* ── Usage ────────────────────────────────────────────────────────── */

static void usage(const char *prog)
{
    fprintf(stderr,
        "Usage: %s [OPTIONS] [RC_IP]\n"
        "\n"
        "DJI RC (RM330) network joystick driver.\n"
        "Connects to the RC over WiFi and creates a virtual joystick.\n"
        "If no IP is given, auto-scans the local network for the RC.\n"
        "\n"
        "Arguments:\n"
        "  RC_IP              IP address of the DJI RC (auto-detected if omitted)\n"
        "\n"
        "Options:\n"
        "  -p, --port PORT    TCP port [default: 40007]\n"
        "  -d, --debug        Print live axis values\n"
        "  -t, --test         Test mode: print values without creating joystick\n"
        "  -R, --raw          Raw mode: show ALL channel values (for mapping)\n"
        "  -V, --visual       Visual mode: ncurses controller display\n"
        "  -h, --help         Show this help\n"
        "\n"
        "Examples:\n"
        "  %s                         # auto-detect RC, create joystick\n"
        "  %s 192.168.7.251           # specify IP\n"
        "  %s -V                      # visual mode\n"
        "  %s -d 192.168.7.251        # debug output\n"
        "  %s -t 192.168.7.251        # test without creating a joystick\n",
        prog, prog, prog, prog, prog, prog);
}

/* ── Main ─────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    const char *rc_ip = NULL;
    int port = RC_DATA_PORT;
    bool debug = false;
    bool test_mode = false;
    bool raw_mode = false;
    bool visual_mode = false;
    static struct option long_opts[] = {
        {"port",   required_argument, NULL, 'p'},
        {"debug",  no_argument,       NULL, 'd'},
        {"test",   no_argument,       NULL, 't'},
        {"raw",    no_argument,       NULL, 'R'},
        {"visual", no_argument,       NULL, 'V'},
        {"help",   no_argument,       NULL, 'h'},
        {NULL, 0, NULL, 0}
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "p:dtRVh", long_opts, NULL)) != -1) {
        switch (opt) {
        case 'p': port = atoi(optarg); break;
        case 'd': debug = true; break;
        case 't': test_mode = true; debug = true; break;
        case 'R': raw_mode = true; test_mode = true; debug = true; break;
        case 'V': visual_mode = true; test_mode = true; break;
        case 'h': usage(argv[0]); return 0;
        default:  usage(argv[0]); return 1;
        }
    }

    static char discovered_ip[64];

    if (optind < argc) {
        rc_ip = argv[optind];
    } else {
        fprintf(stderr, "No IP specified — scanning local network for DJI RC...\n");
        if (rc_discover(port, discovered_ip, sizeof(discovered_ip))) {
            rc_ip = discovered_ip;
            fprintf(stderr, "Found DJI RC at %s\n\n", rc_ip);
        } else {
            fprintf(stderr, "No DJI RC found on the local network.\n");
            fprintf(stderr, "Make sure the RC is powered on and connected to WiFi.\n");
            fprintf(stderr, "You can also specify the IP manually:\n");
            fprintf(stderr, "  %s 192.168.7.253\n", argv[0]);
            return 1;
        }
    }

    struct sigaction sa = {0};
    sa.sa_handler = signal_handler;
    sigaction(SIGINT,  &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* Create virtual joystick (unless test mode) */
    joystick_t *js = NULL;
    if (!test_mode) {
        fprintf(stderr, "Creating virtual joystick (%s)...\n", joystick_backend_name());
        js = joystick_open();
        if (!js) {
            fprintf(stderr, "Failed to create the virtual joystick.\n");
            return 1;
        }
        fprintf(stderr, "Virtual joystick 'DJI RC RM330' created.\n");
    }

    fprintf(stderr, "Connecting to DJI RC at %s:%d\n", rc_ip, port);
    fprintf(stderr, "Ctrl+C to stop.\n\n");

    if (visual_mode)
        visual_start();

    /* Connection state */
    rc_conn_t conn;
    rc_conn_init(&conn, rc_ip, port);

    int16_t channels[MAX_CHANNELS];
    uint8_t raw_payload[64];
    size_t  raw_payload_len = 0;
    unsigned long polls = 0, reads = 0, errors = 0, reconnects = 0;

    /* Stream accumulation buffer for persistent connection */
    uint8_t stream_buf[8192];
    size_t  stream_len = 0;

    /* Keepalive state — pacing adapts to how well the link is holding up */
    uint16_t keepalive_seq = 1;
    rc_pacer_t pacer;
    rc_pacer_init(&pacer);

    struct timespec t_start;
    clock_gettime(CLOCK_MONOTONIC, &t_start);

    while (g_running) {
        /* Ensure we have a connection */
        if (conn.fd < 0) {
            stream_len = 0;  /* reset buffer on reconnect */
            rc_pacer_reconnected(&pacer);
            if (rc_connect(&conn) < 0) {
                if (visual_mode && visual_poll_quit())
                    g_running = 0;
                usleep(100000);  /* 100ms backoff before retry */
                continue;
            }
            /* Send first keepalive immediately on connect to trigger data */
            rc_send_keepalive(&conn, keepalive_seq++);
        }

        polls++;

        /* Read data with short timeout for fast response */
        int n = rc_read(&conn, stream_buf + stream_len,
                        sizeof(stream_buf) - stream_len,
                        rc_pacer_poll_ms(&pacer));
        if (n < 0) {
            /*
             * The RC closes its side from time to time. That is a reconnect,
             * not a fault, so it is counted separately — but the pacer still
             * hears about it and eases off.
             */
            reconnects++;
            stream_len = 0;
            continue;  /* fd already closed by rc_read */
        }
        if (n == 0) {
            /* Nothing waiting — prod the RC if the pacer says it is time */
            if (rc_pacer_due(&pacer)) {
                if (rc_send_keepalive(&conn, keepalive_seq++) < 0) {
                    errors++;
                    continue;
                }
            }
            if (visual_mode && visual_poll_quit())
                g_running = 0;
            continue;
        }
        stream_len += (size_t)n;

        /* Drain any additional data available right now */
        for (int i = 0; i < 3 && stream_len < sizeof(stream_buf) - 512; i++) {
            int more = rc_read(&conn, stream_buf + stream_len,
                               sizeof(stream_buf) - stream_len, 5);
            if (more <= 0) break;
            stream_len += (size_t)more;
        }

        /* Parse all complete packets from the accumulation buffer */
        size_t consumed = 0;
        int num_ch = parse_rc_channels(stream_buf, stream_len,
                                       channels, MAX_CHANNELS, &consumed,
                                       raw_payload, sizeof(raw_payload),
                                       &raw_payload_len);

        /* Compact buffer: remove consumed bytes */
        if (consumed > 0 && consumed < stream_len) {
            memmove(stream_buf, stream_buf + consumed, stream_len - consumed);
            stream_len -= consumed;
        } else if (consumed >= stream_len) {
            stream_len = 0;
        }

        /* Prevent buffer from growing unbounded with unparseable data */
        if (stream_len > sizeof(stream_buf) - 512) {
            stream_len = 0;  /* flush if nearly full with junk */
        }

        if (num_ch == 0)
            continue;

        reads++;
        rc_pacer_on_packet(&pacer);
        rc_pacer_tick(&pacer);   /* review here too, not just when idle */

        rc_state_t st = {0};
        decode_state(&st, channels, num_ch, raw_payload, raw_payload_len);

        struct timespec t_now;
        clock_gettime(CLOCK_MONOTONIC, &t_now);
        double elapsed = (t_now.tv_sec - t_start.tv_sec)
                       + (t_now.tv_nsec - t_start.tv_nsec) / 1e9;
        st.hz     = (elapsed > 0.1) ? reads / elapsed : 0;
        st.errors = errors;
        st.ip     = rc_ip;

        joystick_update(js, &st);

        /* Display */
        if (visual_mode) {
            static struct timespec last_draw = {0};
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            long ms_since = (now.tv_sec - last_draw.tv_sec) * 1000
                          + (now.tv_nsec - last_draw.tv_nsec) / 1000000;
            if (ms_since >= 33) {
                visual_draw(&st);
                last_draw = now;
            }
            if (visual_poll_quit())
                g_running = 0;
        } else if (debug) {
            if (raw_mode) {
                fprintf(stderr, "\rRAW: ");
                for (size_t i = 0; i < raw_payload_len; i++)
                    fprintf(stderr, "%3d ", raw_payload[i]);
                fprintf(stderr, "\n INT: ");
                for (int i = 0; i < num_ch; i++)
                    fprintf(stderr, "[%d]%+6d ", i, channels[i]);
                fprintf(stderr, "\n DEC: RH:%+4d RV:%+4d LV:%+4d LH:%+4d LW:%+4d RW:%+4d",
                        st.rh, st.rv, st.lv, st.lh, st.lw, st.rw);
                fprintf(stderr, "  %.0fHz   \033[2A", st.hz);
            } else {
                fprintf(stderr,
                    "\rLH:%+6d LV:%+6d RH:%+6d RV:%+6d LW:%+6d RW:%+6d  "
                    "BTN[%s%s%s%s%s%s] M:%d  "
                    "%.0fHz ka:%dms rc:%lu err:%lu  ",
                    st.lh, st.lv, st.rh, st.rv, st.lw, st.rw,
                    st.b_rth   ? "RTH "  : "",
                    st.b_rec   ? "REC "  : "",
                    st.b_cam_h ? "CAMh " : "",
                    st.b_cam_f ? "CAMf " : "",
                    st.b_c1    ? "C1 "   : "",
                    st.b_c2    ? "C2 "   : "",
                    st.mode, st.hz, pacer.interval_ms, reconnects, st.errors);
            }
        }
    }

    if (visual_mode)
        visual_stop();

    if (debug) fprintf(stderr, "\n");

    struct timespec t_end;
    clock_gettime(CLOCK_MONOTONIC, &t_end);
    double total_secs = (t_end.tv_sec - t_start.tv_sec)
                      + (t_end.tv_nsec - t_start.tv_nsec) / 1e9;
    double final_hz = (total_secs > 0.1) ? reads / total_secs : 0;
    fprintf(stderr,
            "Shutting down... (%.1fs, %.0f Hz, %lu polls, %lu reads, "
            "%lu reconnects, %lu errors)\n",
            total_secs, final_hz, polls, reads, reconnects, errors);

    rc_disconnect(&conn);
    joystick_close(js);

    return 0;
}
