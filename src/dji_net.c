/*
 * TCP transport to the RC plus network auto-discovery.
 *
 * SPDX-License-Identifier: MIT
 */

/* glibc hides usleep, MSG_NOSIGNAL and the IFF_ flags without this */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <poll.h>
#include <time.h>

#include "dji_protocol.h"
#include "dji_net.h"

/*
 * Linux can ask for a non-blocking socket in socket() and suppress SIGPIPE
 * per-send with MSG_NOSIGNAL. macOS has neither, so sockets get O_NONBLOCK
 * via fcntl and SIGPIPE gets suppressed once with SO_NOSIGPIPE instead.
 */
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static int set_nonblock(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

/*
 * Non-blocking TCP socket with SIGPIPE suppressed where the platform
 * wants it as a socket option rather than a send() flag.
 */
static int new_client_socket(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    if (set_nonblock(fd) < 0) {
        close(fd);
        return -1;
    }

#ifdef SO_NOSIGPIPE
    int nosig = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &nosig, sizeof(nosig));
#endif
    return fd;
}

/* ── Connection ───────────────────────────────────────────────────── */

void rc_conn_init(rc_conn_t *c, const char *ip, int port)
{
    memset(c, 0, sizeof(*c));
    snprintf(c->ip, sizeof(c->ip), "%s", ip);
    c->port = port;
    c->fd = -1;
    c->addr.sin_family = AF_INET;
    c->addr.sin_port = htons(port);
    inet_pton(AF_INET, ip, &c->addr.sin_addr);
}

/*
 * Establish a persistent TCP connection to the RC.
 * Non-blocking connect with poll(). Stores fd in rc_conn_t.
 * Returns 0 on success, -1 on failure.
 */
int rc_connect(rc_conn_t *c)
{
    if (c->fd >= 0) return 0;  /* already connected */

    int fd = new_client_socket();
    if (fd < 0) return -1;

    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    int rc = connect(fd, (struct sockaddr *)&c->addr, sizeof(c->addr));
    if (rc < 0 && errno != EINPROGRESS) {
        close(fd);
        return -1;
    }

    struct pollfd pfd = { .fd = fd, .events = POLLOUT };
    rc = poll(&pfd, 1, 100);  /* 100ms timeout for connect */
    if (rc <= 0) { close(fd); return -1; }

    int err = 0;
    socklen_t elen = sizeof(err);
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen);
    if (err != 0) { close(fd); return -1; }

    c->fd = fd;
    return 0;
}

/*
 * Close the persistent connection.
 */
void rc_disconnect(rc_conn_t *c)
{
    if (c->fd >= 0) {
        close(c->fd);
        c->fd = -1;
    }
}

/*
 * Read from the persistent connection using poll().
 * Returns bytes read (> 0), 0 on timeout (no data), -1 on error/disconnect.
 * On error, the connection is closed (fd set to -1).
 */
int rc_read(rc_conn_t *c, uint8_t *buf, size_t buf_len, int timeout_ms)
{
    if (c->fd < 0) return -1;
    if (buf_len == 0) return 0;   /* nowhere to put it, but nothing is wrong */

    struct pollfd pfd = { .fd = c->fd, .events = POLLIN };
    int rc = poll(&pfd, 1, timeout_ms);

    if (rc < 0)
        return (errno == EINTR) ? 0 : -1;
    if (rc == 0)
        return 0;  /* timeout, no data */

    /*
     * Drain before believing a hangup.
     *
     * macOS raises POLLHUP together with POLLIN when the RC has closed its
     * side but bytes are still sitting in the receive buffer. The RC does
     * close its side every so often, so checking the hangup bits first threw
     * away perfectly good packets and charged an error for each one — which
     * is what made the error counter climb the longer you flew.
     */
    if (pfd.revents & POLLIN) {
        ssize_t n = recv(c->fd, buf, buf_len, MSG_DONTWAIT);
        if (n > 0)
            return (int)n;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return 0;   /* spurious wakeup, nothing lost */
        /* n == 0 means the RC closed cleanly */
        rc_disconnect(c);
        return -1;
    }

    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
        rc_disconnect(c);
        return -1;
    }

    return 0;
}

/*
 * Send a DUML keepalive command on the persistent connection.
 * Returns 0 on success, -1 on error (connection closed).
 */
int rc_send_keepalive(rc_conn_t *c, uint16_t seq)
{
    if (c->fd < 0) return -1;

    uint8_t frame[KEEPALIVE_FRAME_LEN];
    build_keepalive(frame, sizeof(frame), seq);

    ssize_t n = send(c->fd, frame, KEEPALIVE_FRAME_LEN, MSG_NOSIGNAL);
    if (n < 0) {
        rc_disconnect(c);
        return -1;
    }
    return 0;
}

/* ── Network auto-discovery ──────────────────────────────────────── */

/*
 * Poke a connected socket and see if a DJI RC answers.
 *
 * The RC does not always start streaming on its own — it can sit quiet until
 * something asks it a question — so a passive listen misses it entirely.
 * Send the same keepalive the main loop uses and wait for a DUML frame back.
 * Returns 1 if the peer speaks DUML.
 */
static int probe_duml(int fd, int timeout_ms)
{
    uint8_t frame[KEEPALIVE_FRAME_LEN];
    int flen = build_keepalive(frame, sizeof(frame), 1);
    if (flen > 0)
        send(fd, frame, (size_t)flen, MSG_NOSIGNAL);

    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    if (poll(&pfd, 1, timeout_ms) <= 0)
        return 0;

    uint8_t buf[256];
    ssize_t n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
    return (n >= 8 && memcmp(buf, DJI_TCP_MAGIC, DJI_TCP_MAGIC_LEN) == 0);
}


/*
 * Scan a /24 subnet for hosts with RC_DATA_PORT open that speak DUML.
 * Scans in batches of BATCH_SIZE to avoid overwhelming the network.
 * Returns 1 if found (writes IP to out_ip), 0 if not found.
 */
#define SCAN_BATCH_SIZE 64

static int scan_subnet(uint32_t net_addr, uint32_t mask, int port,
                       char *out_ip, size_t out_len)
{
    uint32_t hostmask = ~ntohl(mask);
    int num_hosts = (int)(hostmask - 1);
    if (num_hosts <= 0 || num_hosts > 1022)  /* up to /22 */
        num_hosts = 1022;

    uint32_t base = ntohl(net_addr) & ntohl(mask);

    /* Skip our own IP */
    uint32_t self = ntohl(net_addr);
    int self_host = (int)(self - base);

    /* Scan high-to-low: DHCP typically assigns from the top of the range */
    for (int batch_end = num_hosts; batch_end >= 1; batch_end -= SCAN_BATCH_SIZE) {
        int batch_start = batch_end - SCAN_BATCH_SIZE + 1;
        if (batch_start < 1) batch_start = 1;
        struct pollfd fds[SCAN_BATCH_SIZE];
        uint32_t     addrs[SCAN_BATCH_SIZE];
        int count = 0;

        for (int i = batch_start; i <= batch_end; i++) {
            if (i == self_host) continue;

            uint32_t host_ip = htonl(base + (uint32_t)i);

            int fd = new_client_socket();
            if (fd < 0) continue;

            struct sockaddr_in addr = {0};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(port);
            addr.sin_addr.s_addr = host_ip;

            int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
            if (rc == 0) {
                /* Immediate connect (unlikely but handle it) */
                fds[count].fd = fd;
                fds[count].events = POLLIN;
                fds[count].revents = POLLOUT;
                addrs[count] = host_ip;
                count++;
                continue;
            }
            if (errno != EINPROGRESS) {
                close(fd);
                continue;
            }

            fds[count].fd = fd;
            fds[count].events = POLLOUT;
            addrs[count] = host_ip;
            count++;
        }

        if (count == 0) continue;

        /* Wait for connects in this batch (300ms — plenty for local network) */
        int ready = poll(fds, (nfds_t)count, 300);

        if (ready > 0) {
            for (int i = 0; i < count; i++) {
                if (!(fds[i].revents & POLLOUT)) continue;

                int err = 0;
                socklen_t elen = sizeof(err);
                getsockopt(fds[i].fd, SOL_SOCKET, SO_ERROR, &err, &elen);
                if (err != 0) continue;

                /* Port is open — read and check for DUML magic */
                struct in_addr a = { .s_addr = addrs[i] };
                fprintf(stderr, "    Port %d open on %s, checking DUML...\n",
                        port, inet_ntoa(a));

                if (probe_duml(fds[i].fd, 800)) {
                    snprintf(out_ip, out_len, "%s", inet_ntoa(a));
                    /* Clean up all sockets in this batch */
                    for (int j = 0; j < count; j++)
                        close(fds[j].fd);
                    return 1;
                }
                fprintf(stderr, "    No DUML response\n");
            }
        }

        for (int i = 0; i < count; i++)
            close(fds[i].fd);
    }

    return 0;
}

/*
 * Quick-check a single IP: connect to port and verify DUML magic.
 * Returns 1 if it's a DJI RC, 0 otherwise.
 */
static int rc_check_ip(const char *ip, int port)
{
    int fd = new_client_socket();
    if (fd < 0) return 0;

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, ip, &addr.sin_addr);

    int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
    if (rc < 0 && errno != EINPROGRESS) { close(fd); return 0; }

    struct pollfd pfd = { .fd = fd, .events = POLLOUT };
    rc = poll(&pfd, 1, 500);
    if (rc <= 0) { close(fd); return 0; }

    int err = 0;
    socklen_t elen = sizeof(err);
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen);
    if (err != 0) { close(fd); return 0; }

    /* Connected — prod it and verify DUML */
    int is_rc = probe_duml(fd, 800);
    close(fd);

    return is_rc;
}

/* Known default DJI RC addresses to try first */
static const char *known_rc_ips[] = {
    "192.168.7.251",   /* common DHCP assignment */
    "192.168.7.253",   /* common DHCP assignment on /22 networks */
    "192.168.42.2",    /* USB tethering default */
    "192.168.137.2",   /* Windows ICS default */
    NULL
};

/*
 * Auto-discover a DJI RC on the local network.
 * Strategy:
 *   1. Try known default DJI RC addresses (fast, covers most cases)
 *   2. Scan all local interface subnets
 * Returns 1 if found, 0 if not.
 */
int rc_discover(int port, char *out_ip, size_t out_len)
{
    /* Phase 1: try known defaults */
    fprintf(stderr, "  Trying known DJI RC addresses...\n");
    for (int i = 0; known_rc_ips[i]; i++) {
        fprintf(stderr, "    %s ... ", known_rc_ips[i]);
        if (rc_check_ip(known_rc_ips[i], port)) {
            fprintf(stderr, "found!\n");
            snprintf(out_ip, out_len, "%s", known_rc_ips[i]);
            return 1;
        }
        fprintf(stderr, "no\n");
    }

    /* Phase 2: scan all local subnets */
    fprintf(stderr, "  Scanning local subnets...\n");

    struct ifaddrs *ifas, *ifa;
    if (getifaddrs(&ifas) < 0) {
        perror("getifaddrs");
        return 0;
    }

    int found = 0;

    for (ifa = ifas; ifa && !found; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET)
            continue;
        if (ifa->ifa_flags & IFF_LOOPBACK)
            continue;
        if (!(ifa->ifa_flags & IFF_UP))
            continue;
        if (ifa->ifa_flags & IFF_POINTOPOINT)
            continue;   /* vpn / tunnel, the RC will never be there */
        if (!ifa->ifa_netmask)
            continue;   /* macOS reports interfaces without one */

        struct sockaddr_in *sin = (struct sockaddr_in *)ifa->ifa_addr;
        struct sockaddr_in *nmask = (struct sockaddr_in *)ifa->ifa_netmask;

        /* Skip link-local (169.254.x.x) */
        uint32_t ip_host = ntohl(sin->sin_addr.s_addr);
        if ((ip_host >> 16) == 0xA9FE)
            continue;

        int cidr = __builtin_popcount(ntohl(nmask->sin_addr.s_addr));
        if (cidr < 16) continue;

        char net_str[INET_ADDRSTRLEN];
        uint32_t net = sin->sin_addr.s_addr & nmask->sin_addr.s_addr;
        inet_ntop(AF_INET, &net, net_str, sizeof(net_str));

        fprintf(stderr, "    %s/%d on %s ...\n", net_str, cidr, ifa->ifa_name);

        found = scan_subnet(sin->sin_addr.s_addr, nmask->sin_addr.s_addr,
                            port, out_ip, out_len);
    }

    freeifaddrs(ifas);
    return found;
}

/* ── Adaptive keepalive pacing ─────────────────────────────────────── */

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

void rc_pacer_init(rc_pacer_t *p)
{
    /* open at the measured knee rather than easing into it */
    p->interval_ms  = KA_MIN_MS;
    p->good_windows = 0;
    rc_pacer_reconnected(p);
}

void rc_pacer_reconnected(rc_pacer_t *p)
{
    uint64_t t = now_ms();
    p->last_rx_ms      = t;
    p->last_ka_ms      = 0;      /* so the first prod goes out immediately */
    p->window_start_ms = t;
    p->window_packets  = 0;
    /* interval_ms deliberately survives — it is what we learned about the link */
}

void rc_pacer_on_packet(rc_pacer_t *p)
{
    p->last_rx_ms = now_ms();
    p->window_packets++;
}

/*
 * Re-judge the interval if a window has elapsed.
 *
 * Split out from rc_pacer_due() because that only gets called when a read
 * came back empty. On a link delivering steadily the pacer would then never
 * re-evaluate at all, which is the opposite of when you want it thinking.
 */
static void pacer_review(rc_pacer_t *p, uint64_t t)
{
    if (t - p->window_start_ms < PACE_WINDOW_MS)
        return;

    int got = p->window_packets;

    if (got == 0) {
        /* nothing came back at all — go straight to the floor, no walking */
        p->interval_ms  = KA_MIN_MS;
        p->good_windows = 0;
    } else if (got < PACE_TARGET_PKTS) {
        /*
         * Short of what this hardware manages. Prod harder, and immediately
         * — the measurements say a sagging rate wants more prodding, not
         * less. Any ground we relaxed goes back a step at a time.
         */
        int step = p->interval_ms / 4;
        if (step < KA_STEP_MS)
            step = KA_STEP_MS;
        p->interval_ms -= step;
        if (p->interval_ms < KA_MIN_MS)
            p->interval_ms = KA_MIN_MS;
        p->good_windows = 0;
    } else if (++p->good_windows >= PACE_RELAX_WINDOWS) {
        /*
         * Held target for several seconds running, so this link does not
         * need the hardest prodding. Give back one step; a single bad
         * window takes it straight back.
         */
        if (p->interval_ms < KA_CEIL_MS)
            p->interval_ms += KA_STEP_MS;
        p->good_windows = 0;
    }

    p->window_start_ms = t;
    p->window_packets  = 0;
}

void rc_pacer_tick(rc_pacer_t *p)
{
    pacer_review(p, now_ms());
}

int rc_pacer_due(rc_pacer_t *p)
{
    uint64_t t = now_ms();

    pacer_review(p, t);

    /*
     * Only prod once the stream has actually gone quiet — a connection that
     * is already delivering needs no help — and never faster than the
     * interval, so an unresponsive RC does not get hammered.
     */
    if (t - p->last_rx_ms < (uint64_t)p->interval_ms)
        return 0;
    if (t - p->last_ka_ms < (uint64_t)p->interval_ms)
        return 0;

    p->last_ka_ms = t;
    return 1;
}

int rc_pacer_poll_ms(const rc_pacer_t *p)
{
    /* wake often enough to honour the interval, but not spin */
    int ms = p->interval_ms / 2;
    if (ms < 2)  ms = 2;
    if (ms > 20) ms = 20;
    return ms;
}
