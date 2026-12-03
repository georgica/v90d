/* The daemon's RADIUS client. See radsvc.h. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "daemon.h"
#include "radius.h"
#include "radsvc.h"

static radius_t R;
static int inited, on, rnd_fd = -1;
static uint32_t now, nas_ip;
static cfg_t was;                       /* the [radius] in force, for the log */
static struct {
    srv_t   *s;
    uint32_t serial;                    /* of the login in flight */
    unsigned method;
} P[CFG_PORTS];

static const char *who(int port, char buf[12])
{
    buf[0] = 0;
    if (n_ports > 1) snprintf(buf, 12, "port %u: ", (unsigned)(port + 1) % 10u);
    return buf;
}

static const char *method_name(unsigned m)
{
    return m == PPP_AUTH_PAP ? "PAP" : m == PPP_AUTH_CHAP ? "CHAP"
         : m == PPP_AUTH_MSCHAPV1 ? "MS-CHAP v1" : m == PPP_AUTH_MSCHAPV2 ? "MS-CHAPv2" : "?";
}

static const char *addr_str(uint32_t a, char buf[16])
{
    snprintf(buf, 16, "%u.%u.%u.%u", (unsigned)(a >> 24), (unsigned)(a >> 16) & 255u,
             (unsigned)(a >> 8) & 255u, (unsigned)a & 255u);
    return buf;
}

/* 16 unpredictable octets for a Request Authenticator (RFC 2865 3): from
 * the system's generator, or none, and then the login is not sent */
static int random16(uint8_t out[16])
{
    size_t got = 0;
    if (rnd_fd < 0) rnd_fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    while (rnd_fd >= 0 && got < 16) {
        ssize_t n = read(rnd_fd, out + got, 16 - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return got == 16 ? 0 : -1;
}

/* the name the peer gave, quoted and printable, for the log: none when the
 * login failed on a name that is nobody's (it may be a password typed in
 * the wrong field; ppp.c keeps it out of peer_name then) */
static void name_of(const srv_t *s, char out[PPP_NAME_MAX + 4])
{
    ppp_status_t ps;
    ppp_get_status(&s->dce.ppp, &ps);
    if (ps.peer_name[0]) snprintf(out, PPP_NAME_MAX + 4, "\"%s\" ", ps.peer_name);
    else out[0] = 0;
}

/* the server's verdict (or none) on port owner's login */
static void on_answer(void *ctx, int owner, const radius_result_t *r)
{
    char w[12], name[PPP_NAME_MAX + 4];
    uint32_t serial;
    srv_t *s;
    (void)ctx;
    if (owner < 0 || owner >= CFG_PORTS || !P[owner].s) return;
    s = P[owner].s;
    serial = P[owner].serial;
    P[owner].serial = 0;
    if (!serial || srv_login_pending(s) != serial) {
        /* the caller went, or logged in again, while the server thought */
        logf_(CFG_LOG_DEBUG, "%sRADIUS: an answer for a login that is over", who(owner, w));
        return;
    }
    if (r->no_success)
        logf_(CFG_LOG_WARN, "%sRADIUS: an Access-Accept for MS-CHAPv2 without MS-CHAP2-Success:"
              " taken as a reject (the caller would refuse our answer)", who(owner, w));
    srv_login_done(s, serial, r->verdict, &r->keys);
    name_of(s, name);
    logf_(CFG_LOG_INFO, "%slogin %s(%s): %s%s", who(owner, w), name, method_name(P[owner].method),
          status_login_text(srv_login_how(s)),
          r->verdict == RADIUS_ACCEPT && (P[owner].method == PPP_AUTH_MSCHAPV1 || P[owner].method == PPP_AUTH_MSCHAPV2)
          && !r->keys.has_keys ? "; the server sent no MPPE keys: no encryption for this call" : "");
    if (r->verdict == RADIUS_NO_ANSWER)
        logf_(CFG_LOG_WARN, "%sRADIUS: no answer from the server after %d tries", who(owner, w), r->tries);
}

/* a port's PPP hands over a login (srv_login_fn) */
static int on_login(void *ctx, srv_t *s, const ppp_login_t *l)
{
    radius_req_t q;
    uint8_t ra[16];
    char w[12];
    int port = (int)(intptr_t)ctx;
    (void)s;
    if (!on || port < 0 || port >= CFG_PORTS) return PPP_CHECK_LOCAL;
    /* what was dialled goes as Called-Station-Id */
    q.login = l; q.nas_ip = nas_ip; q.nas_port = (unsigned)port + 1u; q.called = s->tel.dialed;
    if (random16(ra) < 0) {
        logf_(CFG_LOG_WARN, "%sRADIUS: no random numbers for the request: the local list decides", who(port, w));
        return PPP_CHECK_LOCAL;
    }
    if (radius_ask(&R, port, &q, ra, now) < 0) {
        logf_(CFG_LOG_WARN, "%sRADIUS: this %s login cannot be sent (no socket, or too long):"
              " the local list decides", who(port, w), method_name(l->method));
        return PPP_CHECK_LOCAL;
    }
    P[port].serial = l->serial;
    P[port].method = l->method;
    logf_(CFG_LOG_DEBUG, "%sRADIUS: a %s login sent", who(port, w), method_name(l->method));
    return PPP_CHECK_PENDING;
}

static void init_once(void)
{
    if (inited) return;
    inited = 1;
    radius_init(&R, on_answer, NULL);
}

void radsvc_attach(srv_t *s, int port)
{
    init_once();
    if (port < 0 || port >= CFG_PORTS) return;
    P[port].s = s;
    srv_set_login_check(s, on_login, (void *)(intptr_t)port);
}

void radsvc_apply(const cfg_t *c)
{
    char a[16];
    int want = c->radius_on && c->radius_addr && c->radius_secret[0];
    int same = want == on && c->radius_addr == was.radius_addr && c->radius_port == was.radius_port
               && strcmp(c->radius_secret, was.radius_secret) == 0
               && c->radius_timeout == was.radius_timeout && c->radius_tries == was.radius_tries
               && c->radius_require_ma == was.radius_require_ma;
    init_once();
    if (!want) {
        if (on) logf_(CFG_LOG_INFO, "RADIUS off: the local list alone decides the logins");
        radius_close(&R);
        on = 0;
        memset(&was, 0, sizeof was);
        return;
    }
    if (radius_set(&R, c->radius_addr, (uint16_t)c->radius_port, (const uint8_t *)c->radius_secret,
                   strlen(c->radius_secret), (uint32_t)c->radius_timeout * 1000u, c->radius_tries,
                   c->radius_require_ma) < 0) {
        logf_(CFG_LOG_WARN, "RADIUS: no socket for %s:%d (%s): the local list decides the logins",
              addr_str(c->radius_addr, a), c->radius_port, strerror(errno));
        on = 0;
        memset(&was, 0, sizeof was);
        return;
    }
    if (!same && !c->radius_require_ma)
        logf_(CFG_LOG_WARN, "RADIUS: answers without a Message-Authenticator are taken (require_message_authenticator"
              " = off): a forged one can let a caller in (BlastRADIUS, CVE-2024-3596)");
    if (!same)
        logf_(CFG_LOG_INFO, "RADIUS: each login goes to %s:%d first (%d s, %d tries); a reject or no"
              " answer leaves it to the local list", addr_str(c->radius_addr, a), c->radius_port,
              c->radius_timeout, c->radius_tries);
    on = 1;
    was = *c;
}

void radsvc_set_nas(uint32_t lan_addr) { nas_ip = lan_addr; }

void radsvc_poll(uint32_t now_ms)
{
    now = now_ms;
    if (inited) radius_poll(&R, now_ms);
}

void radsvc_stop(void)
{
    if (inited) radius_close(&R);
    on = 0;
    if (rnd_fd >= 0) close(rnd_fd);
    rnd_fd = -1;
}
