/* The dial-out modem in the daemon (dialsvc.h). Ours; written for this project. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <time.h>
#include "daemon.h"
#include "dialsvc.h"
#include "dialout.h"
#include "rfc2217.h"
#include "config.h"

#define BLOCK   80
#define OUTQ    16384               /* to the host, already escaped */

static dialout_t D;
static status_t hist;                /* the dial-out modem's calls (dialsvc_status) */
static uint32_t calls_seen;
static rfc2217_t T;
/* the listeners: [0] telnet / RFC 2217, [1] raw */
static int lfd = -1, lst[2] = { -1, -1 }, cfd = -1, hook_sent = -1;
static int craw;                    /* the host came on the raw port */
static uint16_t lport[2];           /* 0: that service is off (cfg [dialout]) */
static const char *const KIND[2] = { "telnet, RFC 2217", "raw" };
static uint8_t outq[OUTQ]; static size_t out_n;
static int out_lost;
static uint32_t listen_retry_ms;
static const char *cap_path; static int cap_fd = -1; static long cap_n;
static int invert;                  /* dialsvc_invert: the line's samples negated */

void dialsvc_invert(int on) { invert = on != 0; }
#define CAP_BLOCKS 6000             /* 60 s of a call: 1.4 MB */

void dialsvc_capture(const char *path) { cap_path = path; }

/* bring-up: what the line gave and what we sent, per block, while off hook
 * (the daemon's -w format: "V90DLIN1", then 160 octets of linear samples
 * and 80 codewords per block); one call, until the file is taken away */
static void capture(const uint8_t *b, const uint8_t *tx, int offhook)
{
    if (!cap_path) return;
    if (offhook && cap_fd < 0 && cap_n == 0) {
        cap_fd = open(cap_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (cap_fd >= 0 && write(cap_fd, "V90DLIN1", 8) != 8) cap_n = CAP_BLOCKS;
    }
    if (cap_fd >= 0 && offhook && cap_n < CAP_BLOCKS) {
        if (write(cap_fd, b + 1, 2 * BLOCK) < 0 || write(cap_fd, tx, BLOCK) < 0) cap_n = CAP_BLOCKS;
        cap_n++;
    }
    if (!offhook && cap_fd >= 0) { close(cap_fd); cap_fd = -1; logf_(CFG_LOG_INFO, "dial-out: %ld blocks recorded in %s", cap_n, cap_path); }
    if (!offhook && cap_n && access(cap_path, F_OK) != 0) cap_n = 0;
}

static void enqueue(const uint8_t *p, size_t n)
{
    if (cfd < 0) return;
    if (n > OUTQ - out_n) { n = OUTQ - out_n; out_lost = 1; }
    memcpy(outq + out_n, p, n);
    out_n += n;
}

/* the modem's octets for the host: as they are on the raw port, IAC
 * doubled on the way into the queue on the telnet one */
static void to_host(void *ctx, const uint8_t *p, size_t n)
{
    uint8_t b[512];
    (void)ctx;
    if (craw) { enqueue(p, n); return; }
    while (n && cfd >= 0) {
        size_t taken, k = rfc2217_tx(p, n, b, sizeof b, &taken);
        enqueue(b, k);
        p += taken; n -= taken;
    }
}

static void log_line(void *ctx, const char *m) { (void)ctx; logf_(CFG_LOG_INFO, "%s", m); }

static int nonblock(int fd)
{
    int fl = fcntl(fd, F_GETFL);
    return fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ? -1 : 0;
}

static int listen_lan(uint16_t port)
{
    struct sockaddr_in sa;
    int fd, one = 1;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (nonblock(fd) < 0 || setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) < 0) goto fail;
#ifdef SO_BINDTODEVICE
    /* the LAN only: never a dial-up caller (their ppp interfaces) */
    if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, lan_if, (socklen_t)(strlen(lan_if) + 1)) < 0) goto fail;
#else
    goto fail;                      /* no way to keep the callers out: no listener */
#endif
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) < 0 || listen(fd, 2) < 0) goto fail;
    return fd;
fail:
    { int e = errno; close(fd); errno = e; }
    return -1;
}

/* the driver's own path, samples (dialsvc.h), or -1 when it does not say */
static int driver_delay(const char *dev)
{
    char path[128], text[16];
    const char *name = strrchr(dev, '/');
    int fd, v = -1;
    ssize_t n;
    name = name ? name + 1 : dev;
    if ((size_t)snprintf(path, sizeof path, "/sys/class/misc/%s/device/echo_delay", name) >= sizeof path) return -1;
    if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return -1;
    n = read(fd, text, sizeof text - 1);
    close(fd);
    if (n > 0) {
        char *end;
        long l;
        text[n] = 0;
        l = strtol(text, &end, 10);
        if (end != text && l >= 0 && l < 4000) v = (int)l;
    }
    return v;
}

int dialsvc_open(const char *dev, const dce_cfg_t *base)
{
    dce_cfg_t cfg = *base;
    int dd;
    lfd = open(dev, O_RDWR | O_CLOEXEC);
    if (lfd < 0) { logf_(CFG_LOG_WARN, "dial-out: %s: %s", dev, strerror(errno)); return -1; }
    if (write(lfd, "u", 1) != 1) logf_(CFG_LOG_WARN, "dial-out: cannot set the law: %s", strerror(errno));
    dd = driver_delay(dev);
    cfg.echo_delay = dd >= 0 && DIALSVC_LIB_TAKES_DELAY ? dd : 0;
    if (dd < 0) logf_(CFG_LOG_INFO, "dial-out: the driver does not say its delay: echo canceller from 0");
    else if (!DIALSVC_LIB_TAKES_DELAY) logf_(CFG_LOG_INFO, "dial-out: the driver's path is %d samples; libv90modem %d.%d.%d cannot take it (0.7.8 can): echo canceller from 0",
                                             dd, V90M_VERSION_MAJOR, V90M_VERSION_MINOR, V90M_VERSION_PATCH);
    else logf_(CFG_LOG_INFO, "dial-out: echo canceller from %d samples (the driver's own path)", dd);
    dialout_init(&D, &cfg, to_host, log_line, NULL);
    status_init(&hist);
    calls_seen = D.calls_ended;
    hook_sent = -1;
    logf_(CFG_LOG_INFO, "dial-out modem on %s; its TCP ports as the settings say", dev);
    return 0;
}

void dialsvc_apply(const cfg_t *c)
{
    const int want[2] = { c->do_rfc2217_port, c->do_raw_port };
    int k;

    if (lfd < 0) return;
    for (k = 0; k < 2; k++) {
        if (want[k] == lport[k]) continue;
        if (lst[k] >= 0) { close(lst[k]); lst[k] = -1; }
        lport[k] = (uint16_t)want[k];
        if (!lport[k]) { logf_(CFG_LOG_INFO, "dial-out modem: %s off", KIND[k]); continue; }
        lst[k] = listen_lan(lport[k]);
        if (lst[k] < 0) logf_(CFG_LOG_WARN, "dial-out: cannot listen on %s port %u: %s (trying again)", lan_if, lport[k], strerror(errno));
        else logf_(CFG_LOG_INFO, "dial-out modem: TCP port %u on %s (%s)", lport[k], lan_if, KIND[k]);
    }
}

int dialsvc_in_use(void) { return lfd >= 0 && (D.hook || D.in_call); }

int dialsvc_fd(void) { return lfd; }

/* the call that has just ended, into the history; the time it began is
 * the clock's (when it is set) less how long the modem ran */
static void record_call(void)
{
    st_call_t h = D.call;
    time_t t = time(NULL);
    calls_seen = D.calls_ended;
    h.start_time = t > 1600000000 ? (uint32_t)t - h.duration_s : 0;
    status_add_call(&hist, &h);
    logf_(CFG_LOG_INFO, "dial-out: call's log: /calls/log?port=%d&call=%lu", STATUS_PORT_FXO,
          (unsigned long)hist.calls_total);
}

const status_t *dialsvc_status(void) { return &hist; }

void dialsvc_block(void)
{
    uint8_t b[1 + 2 * BLOCK], tx[BLOCK];
    ssize_t r = read(lfd, b, sizeof b);
    int i;
    if (r != (ssize_t)sizeof b) {
        if (r < 0 && (errno == EAGAIN || errno == EINTR)) return;
        logf_(CFG_LOG_ERROR, "dial-out: the line gave %ld octets (%s): closed", (long)r, r < 0 ? strerror(errno) : "short");
        close(lfd); lfd = -1;
        return;
    }
    for (i = 0; i < BLOCK; i++) {
        int16_t s = (int16_t)(b[1 + 2 * i] | b[2 + 2 * i] << 8);
        tx[i] = dialout_tick(&D, b[0], invert ? (int16_t)(s == -32768 ? 32767 : -s) : s);
    }
    if (write(lfd, tx, BLOCK) != BLOCK) logf_(CFG_LOG_WARN, "dial-out: line write: %s", strerror(errno));
    capture(b, tx, D.hook);
    if (D.calls_ended != calls_seen) record_call();
    if (D.hook != hook_sent) {
        char c = D.hook ? 'H' : 'h';
        if (write(lfd, &c, 1) == 1) hook_sent = D.hook;
    }
}

static void client_gone(const char *why)
{
    logf_(CFG_LOG_INFO, "dial-out: the host has gone (%s)", why);
    close(cfd); cfd = -1; out_n = 0;
    dialout_host_gone(&D);
}

void dialsvc_poll(uint32_t now_ms)
{
    uint8_t in[512], data[512], rep[512 * 4];
    size_t dn, rn;
    int fd, ch, k;

    if (lfd < 0) return;
    if (((lport[0] && lst[0] < 0) || (lport[1] && lst[1] < 0)) && (int32_t)(now_ms - listen_retry_ms) >= 0) {
        listen_retry_ms = now_ms + 10000;   /* the LAN may come up later */
        for (k = 0; k < 2; k++)
            if (lport[k] && lst[k] < 0 && (lst[k] = listen_lan(lport[k])) >= 0)
                logf_(CFG_LOG_INFO, "dial-out modem: TCP port %u on %s (%s)", lport[k], lan_if, KIND[k]);
    }
    /* a host connecting, on either port */
    for (k = 0; k < 2; k++) {
        if (lst[k] < 0 || (fd = accept(lst[k], NULL, NULL)) < 0) continue;
        if (cfd >= 0) {
            static const char busy[] = "\r\nThe dial-out modem is in use.\r\n";
            if (write(fd, busy, sizeof busy - 1) < 0) { /* nothing more to say */ }
            close(fd);
        } else if (nonblock(fd) < 0) {
            close(fd);
        } else {
            int one = 1;
            uint8_t h[32];
            (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
            cfd = fd; out_n = 0; out_lost = 0; craw = k == 1;
            rfc2217_init(&T);
            if (!craw) enqueue(h, rfc2217_hello(&T, h, sizeof h));
            logf_(CFG_LOG_INFO, "dial-out: a host connected (%s)", KIND[k]);
        }
    }
    if (cfd < 0) return;
    /* from the host: as much as the modem can take */
    {
        size_t room = dialout_room(&D);
        ssize_t r;
        if (room > sizeof in) room = sizeof in;
        r = room ? read(cfd, in, room) : 0;
        if (r == 0 && room) { client_gone("closed"); return; }
        if (r < 0 && errno != EAGAIN && errno != EINTR) { client_gone(strerror(errno)); return; }
        if (r > 0 && craw) (void)dialout_host(&D, in, (size_t)r);
        else if (r > 0) {
            rfc2217_rx(&T, in, (size_t)r, data, &dn, rep, &rn, sizeof rep);
            enqueue(rep, rn);
            if (dn) (void)dialout_host(&D, data, dn);
        }
    }
    /* the control lines: on the telnet port only (raw has none; the host
     * closing the connection is its hang-up) */
    if (!craw) {
        uint8_t ms[16];
        int dtr = rfc2217_dtr(&T, &ch);
        if (ch) dialout_dtr(&D, dtr);
        enqueue(ms, rfc2217_modemstate(&T, dialout_dcd(&D), dialout_ri(&D), ms, sizeof ms));
    }
    if (out_lost) { logf_(CFG_LOG_WARN, "dial-out: the host does not keep up: octets lost"); out_lost = 0; }
    /* to the host */
    if (out_n && !T.suspended) {
        ssize_t w = write(cfd, outq, out_n);
        if (w < 0 && errno != EAGAIN && errno != EINTR) { client_gone(strerror(errno)); return; }
        if (w > 0) { memmove(outq, outq + w, out_n - (size_t)w); out_n -= (size_t)w; }
    }
}

void dialsvc_stop(void)
{
    if (cfd >= 0) close(cfd);
    if (lst[0] >= 0) close(lst[0]);
    if (lst[1] >= 0) close(lst[1]);
    if (lfd >= 0) { if (write(lfd, "h", 1) < 0) { /* going down anyway */ } close(lfd); }
    cfd = lst[0] = lst[1] = lfd = -1;
}
