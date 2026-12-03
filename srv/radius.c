/* A RADIUS client for the PPP logins. See radius.h. */
#define _GNU_SOURCE
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include "radius.h"
#include "ppp_md5.h"

/* attribute types (RFC 2865, 2869, 3579) */
#define A_USER_NAME        1
#define A_USER_PASSWORD    2
#define A_CHAP_PASSWORD    3
#define A_NAS_IP_ADDRESS   4
#define A_NAS_PORT         5
#define A_SERVICE_TYPE     6
#define A_FRAMED_PROTOCOL  7
#define A_VENDOR_SPECIFIC  26
#define A_CALLED_STATION   30
#define A_NAS_IDENTIFIER   32
#define A_CHAP_CHALLENGE   60
#define A_NAS_PORT_TYPE    61
#define A_MESSAGE_AUTH     80
/* Microsoft's (RFC 2548), vendor 311 */
#define MS_VENDOR          311u
#define MS_CHAP_RESPONSE   1
#define MS_CHAP_MPPE_KEYS  12
#define MS_CHAP_CHALLENGE  11
#define MS_MPPE_SEND_KEY   16
#define MS_MPPE_RECV_KEY   17
#define MS_CHAP2_RESPONSE  25
#define MS_CHAP2_SUCCESS   26

#define NAS_ID "v90d"

/* compare without an early exit */
static int same(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    while (n--) d |= (uint8_t)(*a++ ^ *b++);
    return d == 0;
}

static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = p;
    while (n--) *v++ = 0;
}

void radius_hmac_md5(const uint8_t *key, size_t kl, const uint8_t *d, size_t n, uint8_t out[16])
{
    uint8_t k[64], pad[64], inner[16];
    ppp_md5_t m;
    size_t i;

    memset(k, 0, sizeof k);
    if (kl > 64) {                      /* RFC 2104: a long key is hashed first */
        ppp_md5_init(&m); ppp_md5_update(&m, key, kl); ppp_md5_final(&m, k);
    } else if (kl) {
        memcpy(k, key, kl);
    }
    for (i = 0; i < 64; i++) pad[i] = (uint8_t)(k[i] ^ 0x36);
    ppp_md5_init(&m); ppp_md5_update(&m, pad, 64); ppp_md5_update(&m, d, n); ppp_md5_final(&m, inner);
    for (i = 0; i < 64; i++) pad[i] = (uint8_t)(k[i] ^ 0x5c);
    ppp_md5_init(&m); ppp_md5_update(&m, pad, 64); ppp_md5_update(&m, inner, 16); ppp_md5_final(&m, out);
    wipe(k, sizeof k); wipe(pad, sizeof pad); wipe(inner, sizeof inner); wipe(&m, sizeof m);
}

/* MD5(secret, a[0..an), b[0..bn)) */
static void md5_sab(const uint8_t *s, size_t sl, const uint8_t *a, size_t an,
                    const uint8_t *b, size_t bn, uint8_t out[16])
{
    ppp_md5_t m;
    ppp_md5_init(&m);
    ppp_md5_update(&m, s, sl);
    ppp_md5_update(&m, a, an);
    if (bn) ppp_md5_update(&m, b, bn);
    ppp_md5_final(&m, out);
    wipe(&m, sizeof m);
}

size_t radius_hide(const uint8_t *in, size_t n, const uint8_t *secret, size_t sl,
                   const uint8_t ra[16], uint8_t *out)
{
    uint8_t b[16];
    size_t len = n ? (n + 15) / 16 * 16 : 16, i, k;

    if (n > RADIUS_PW_MAX) return 0;
    memset(out, 0, len);
    memcpy(out, in, n);
    /* c(1) = p(1) xor MD5(S + RA); c(i) = p(i) xor MD5(S + c(i-1)) */
    for (i = 0; i < len; i += 16) {
        if (i == 0) md5_sab(secret, sl, ra, 16, NULL, 0, b);
        else md5_sab(secret, sl, out + i - 16, 16, NULL, 0, b);
        for (k = 0; k < 16; k++) out[i + k] ^= b[k];
    }
    wipe(b, sizeof b);
    return len;
}

int radius_unhide(const uint8_t *in, size_t n, const uint8_t *secret, size_t sl,
                  const uint8_t ra[16], uint8_t *out)
{
    uint8_t b[16];
    size_t i, k;

    if (n == 0 || n % 16) return -1;
    for (i = 0; i < n; i += 16) {
        /* the key stream comes from the hidden text, so work from in */
        if (i == 0) md5_sab(secret, sl, ra, 16, NULL, 0, b);
        else md5_sab(secret, sl, in + i - 16, 16, NULL, 0, b);
        for (k = 0; k < 16; k++) out[i + k] = (uint8_t)(in[i + k] ^ b[k]);
    }
    wipe(b, sizeof b);
    return 0;
}

size_t radius_salt_hide(const uint8_t *key, size_t kl, const uint8_t *secret, size_t sl,
                        const uint8_t ra[16], uint16_t salt, uint8_t *out)
{
    uint8_t b[16], a[2];
    size_t len = (1 + kl + 15) / 16 * 16, i, k;

    if (kl > 239) return 0;             /* a Microsoft attribute holds 247 octets */
    a[0] = (uint8_t)((salt >> 8) | 0x80); a[1] = (uint8_t)salt;
    out[0] = a[0]; out[1] = a[1];
    memset(out + 2, 0, len);
    out[2] = (uint8_t)kl;
    memcpy(out + 3, key, kl);
    /* b(1) = MD5(S + R + A), c(1) = p(1) xor b(1); b(i) = MD5(S + c(i-1)) */
    for (i = 0; i < len; i += 16) {
        if (i == 0) md5_sab(secret, sl, ra, 16, a, 2, b);
        else md5_sab(secret, sl, out + 2 + i - 16, 16, NULL, 0, b);
        for (k = 0; k < 16; k++) out[2 + i + k] ^= b[k];
    }
    wipe(b, sizeof b);
    return 2 + len;
}

int radius_salt_unhide(const uint8_t *in, size_t n, const uint8_t *secret, size_t sl,
                       const uint8_t ra[16], uint8_t *key, size_t cap)
{
    uint8_t p[256], b[16];
    size_t i, k, len;
    int r = -1;

    if (n < 2 + 16 || (n - 2) % 16 || n - 2 > sizeof p) return -1;
    len = n - 2;
    for (i = 0; i < len; i += 16) {
        if (i == 0) md5_sab(secret, sl, ra, 16, in, 2, b);
        else md5_sab(secret, sl, in + 2 + i - 16, 16, NULL, 0, b);
        for (k = 0; k < 16; k++) p[i + k] = (uint8_t)(in[2 + i + k] ^ b[k]);
    }
    if (p[0] <= len - 1 && p[0] <= cap) {
        memcpy(key, p + 1, p[0]);
        r = p[0];
    }
    wipe(p, sizeof p); wipe(b, sizeof b);
    return r;
}

/* ---- building a request ---- */

typedef struct { uint8_t *p; size_t n, cap; int bad; } wr_t;

static void attr(wr_t *w, uint8_t t, const uint8_t *v, size_t n)
{
    if (n > 253 || w->n + 2 + n > w->cap) { w->bad = 1; return; }
    w->p[w->n] = t; w->p[w->n + 1] = (uint8_t)(n + 2);
    if (n) memcpy(w->p + w->n + 2, v, n);
    w->n += 2 + n;
}

static void attr32(wr_t *w, uint8_t t, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
    attr(w, t, b, 4);
}

/* a Microsoft vendor-specific attribute holding one of its own */
static void ms_attr(wr_t *w, uint8_t vt, const uint8_t *v, size_t n)
{
    uint8_t b[253];
    if (n > sizeof b - 6) { w->bad = 1; return; }
    b[0] = (uint8_t)(MS_VENDOR >> 24); b[1] = (uint8_t)(MS_VENDOR >> 16);
    b[2] = (uint8_t)(MS_VENDOR >> 8);  b[3] = (uint8_t)MS_VENDOR;
    b[4] = vt; b[5] = (uint8_t)(n + 2);
    memcpy(b + 6, v, n);
    attr(w, A_VENDOR_SPECIFIC, b, n + 6);
}

size_t radius_build(uint8_t *out, size_t cap, uint8_t ident, const uint8_t ra[16],
                    const uint8_t *secret, size_t sl, const radius_req_t *q)
{
    static const uint8_t zero[16];
    const ppp_login_t *l = q->login;
    uint8_t v[RADIUS_PW_MAX + 2];
    size_t ma, n;
    wr_t w;

    if (!l || cap < 20 || l->ulen == 0 || l->ulen > 253) return 0;
    w.p = out; w.cap = cap > RADIUS_MAX ? RADIUS_MAX : cap; w.n = 20; w.bad = 0;
    out[0] = RADIUS_ACCESS_REQUEST; out[1] = ident;
    memcpy(out + 4, ra, 16);
    /* the Message-Authenticator first (BlastRADIUS, CVE-2024-3596): its
     * value is filled in last, over the whole packet */
    ma = w.n + 2;
    attr(&w, A_MESSAGE_AUTH, zero, 16);
    attr(&w, A_USER_NAME, l->user, l->ulen);
    switch (l->method) {
    case PPP_AUTH_PAP:
        if (l->vlen > RADIUS_PW_MAX) return 0;
        n = radius_hide(l->value, l->vlen, secret, sl, ra, v);
        attr(&w, A_USER_PASSWORD, v, n);
        break;
    case PPP_AUTH_CHAP:
        /* RFC 2865 5.3: the CHAP Identifier, then the 16-octet answer */
        if (l->vlen != 16 || l->clen != 16) return 0;
        v[0] = l->id;
        memcpy(v + 1, l->value, 16);
        attr(&w, A_CHAP_PASSWORD, v, 17);
        attr(&w, A_CHAP_CHALLENGE, l->challenge, 16);
        break;
    case PPP_AUTH_MSCHAPV1:
        /* RFC 2548 2.1.3: Ident, Flags, LM-Response[24], NT-Response[24];
         * PPP's Value is LM[24], NT[24], Flags[1] (RFC 2433) */
        if (l->vlen != 49 || l->clen != 8) return 0;
        ms_attr(&w, MS_CHAP_CHALLENGE, l->challenge, 8);
        v[0] = l->id; v[1] = (uint8_t)(l->value[48] & 1);
        memcpy(v + 2, l->value, 48);
        ms_attr(&w, MS_CHAP_RESPONSE, v, 50);
        break;
    case PPP_AUTH_MSCHAPV2:
        /* RFC 2548 2.3.2: Ident, Flags (0), Peer-Challenge[16],
         * Reserved[8], Response[24]; PPP's Value is the same three, then
         * Flags (RFC 2759 4) */
        if (l->vlen != 49 || l->clen != 16) return 0;
        ms_attr(&w, MS_CHAP_CHALLENGE, l->challenge, 16);
        v[0] = l->id; v[1] = 0;
        memcpy(v + 2, l->value, 48);
        ms_attr(&w, MS_CHAP2_RESPONSE, v, 50);
        break;
    default:
        return 0;
    }
    wipe(v, sizeof v);
    if (q->nas_ip) attr32(&w, A_NAS_IP_ADDRESS, q->nas_ip);
    attr(&w, A_NAS_IDENTIFIER, (const uint8_t *)NAS_ID, sizeof NAS_ID - 1);
    attr32(&w, A_NAS_PORT, q->nas_port);
    attr32(&w, A_NAS_PORT_TYPE, 0);         /* Async */
    attr32(&w, A_SERVICE_TYPE, 2);          /* Framed-User */
    attr32(&w, A_FRAMED_PROTOCOL, 1);       /* PPP */
    if (q->called && q->called[0] && strlen(q->called) <= 253)
        attr(&w, A_CALLED_STATION, (const uint8_t *)q->called, strlen(q->called));
    if (w.bad) return 0;
    out[2] = (uint8_t)(w.n >> 8); out[3] = (uint8_t)w.n;
    radius_hmac_md5(secret, sl, out, w.n, out + ma);
    return w.n;
}

/* ---- reading a reply ---- */

static int hex40(const uint8_t *s)
{
    int i;
    for (i = 0; i < 40; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'A' && s[i] <= 'F') || (s[i] >= 'a' && s[i] <= 'f')))
            return 0;
    return 1;
}

int radius_reply(const uint8_t *pkt, size_t n, const uint8_t *req,
                 const uint8_t *secret, size_t sl, unsigned method, uint8_t chap_id,
                 int require_ma, radius_result_t *r)
{
    uint8_t md[16];
    ppp_md5_t m;
    size_t len, at, ma = 0;
    int code, send_ok = 0, recv_ok = 0, v1_ok = 0, success = 0;

    memset(r, 0, sizeof *r);
    if (n < 20) return -1;
    len = ((size_t)pkt[2] << 8) | pkt[3];
    /* octets past the Length are padding (RFC 2865 3); fewer is no packet */
    if (len < 20 || len > n || len > RADIUS_MAX) return -1;
    if (pkt[1] != req[1]) return -1;
    /* where the Message-Authenticator is: the attributes are only walked
     * for their bounds here, nothing in them is read yet */
    for (at = 20; at < len; at += pkt[at + 1]) {
        if (len - at < 2 || pkt[at + 1] < 2 || pkt[at + 1] > len - at) return -1;
        if (pkt[at] == A_MESSAGE_AUTH) {
            if (pkt[at + 1] != 18 || ma) return -1;
            ma = at + 2;
        }
    }
    /* BlastRADIUS (CVE-2024-3596): the Response Authenticator is MD5 and can
     * be forged by a man in the middle with a chosen-prefix collision; the
     * HMAC-MD5 Message-Authenticator cannot. So it comes first, and a reply
     * without one counts only where the owner allowed it (an old server). */
    if (!ma && require_ma) return -1;
    if (ma) {
        /* RFC 3579 3.2: HMAC-MD5 of the reply with the Request
         * Authenticator in place and the attribute's value zero */
        uint8_t c[RADIUS_MAX];
        memcpy(c, pkt, len);
        memcpy(c + 4, req + 4, 16);
        memset(c + ma, 0, 16);
        radius_hmac_md5(secret, sl, c, len, md);
        if (!same(md, pkt + ma, 16)) return -1;
    }
    /* Response Authenticator: MD5(Code, Identifier, Length, the Request
     * Authenticator, the attributes, the secret) */
    ppp_md5_init(&m);
    ppp_md5_update(&m, pkt, 4);
    ppp_md5_update(&m, req + 4, 16);
    ppp_md5_update(&m, pkt + 20, len - 20);
    ppp_md5_update(&m, secret, sl);
    ppp_md5_final(&m, md);
    if (!same(md, pkt + 4, 16)) return -1;
    code = pkt[0];
    if (code != RADIUS_ACCESS_ACCEPT && code != RADIUS_ACCESS_REJECT && code != RADIUS_ACCESS_CHALLENGE)
        return -1;
    r->code = code;
    r->verdict = RADIUS_REJECT;
    if (code != RADIUS_ACCESS_ACCEPT) return 0;

    /* what MS-CHAP's logins need from an accept */
    for (at = 20; at < len; at += pkt[at + 1]) {
        const uint8_t *a = pkt + at;
        size_t al = a[1], k;
        if (a[0] != A_VENDOR_SPECIFIC || al < 2 + 4 + 2) continue;
        if ((((uint32_t)a[2] << 24) | ((uint32_t)a[3] << 16) | ((uint32_t)a[4] << 8) | a[5]) != MS_VENDOR)
            continue;
        for (k = 6; k + 2 <= al; k += a[k + 1]) {
            const uint8_t *v = a + k + 2;
            size_t vl;
            if (a[k + 1] < 2 || a[k + 1] > al - k) break;      /* the rest of it is not to be read */
            vl = (size_t)a[k + 1] - 2;
            switch (a[k]) {
            case MS_CHAP2_SUCCESS:
                /* Ident, then "S=" and 40 hex digits (RFC 2548 2.3.3) */
                if (method == PPP_AUTH_MSCHAPV2 && vl >= 43 && v[0] == chap_id &&
                    v[1] == 'S' && v[2] == '=' && hex40(v + 3)) {
                    memcpy(r->keys.auth_resp, v + 1, 42);
                    success = 1;
                }
                break;
            case MS_MPPE_SEND_KEY: case MS_MPPE_RECV_KEY:
                if (method == PPP_AUTH_MSCHAPV2) {
                    uint8_t key[240];
                    int kl = radius_salt_unhide(v, vl, secret, sl, req + 4, key, sizeof key);
                    if (kl >= 16) {
                        if (a[k] == MS_MPPE_SEND_KEY) { memcpy(r->keys.send, key, 16); send_ok = 1; }
                        else { memcpy(r->keys.recv, key, 16); recv_ok = 1; }
                    }
                    wipe(key, sizeof key);
                }
                break;
            case MS_CHAP_MPPE_KEYS:
                /* RFC 2548 2.4.1: LM-Key[8], NT-Key[16], padding, hidden
                 * as a User-Password */
                if (method == PPP_AUTH_MSCHAPV1 && vl >= 32 && vl % 16 == 0) {
                    uint8_t p[256];
                    if (radius_unhide(v, vl, secret, sl, req + 4, p) == 0) {
                        memcpy(r->keys.lm_key, p, 8);
                        memcpy(r->keys.nt_key, p + 8, 16);
                        v1_ok = 1;
                    }
                    wipe(p, sizeof p);
                }
                break;
            default:
                break;
            }
        }
    }
    r->verdict = RADIUS_ACCEPT;
    if (method == PPP_AUTH_MSCHAPV2) {
        if (!success) { r->verdict = RADIUS_REJECT; r->no_success = 1; }
        r->keys.has_resp = (uint8_t)success;
        r->keys.has_keys = (uint8_t)(send_ok && recv_ok);
    } else if (method == PPP_AUTH_MSCHAPV1) {
        r->keys.has_keys = (uint8_t)v1_ok;
    }
    if (!r->keys.has_keys) {
        wipe(r->keys.send, sizeof r->keys.send); wipe(r->keys.recv, sizeof r->keys.recv);
        wipe(r->keys.lm_key, sizeof r->keys.lm_key); wipe(r->keys.nt_key, sizeof r->keys.nt_key);
    }
    return 0;
}

/* ---- the client ---- */

void radius_init(radius_t *r, radius_done_fn done, void *ctx)
{
    memset(r, 0, sizeof *r);
    r->fd = -1;
    r->done = done; r->ctx = ctx;
}

/* end every request in flight as unanswered */
static void give_up_all(radius_t *r)
{
    int i;
    for (i = 0; i < RADIUS_SLOTS; i++) {
        radius_slot_t *s = &r->slot[i];
        radius_result_t res;
        if (!s->used) continue;
        s->used = 0;
        memset(&res, 0, sizeof res);
        res.verdict = RADIUS_NO_ANSWER; res.tries = s->tries;
        wipe(s->pkt, sizeof s->pkt);
        if (r->done) r->done(r->ctx, s->owner, &res);
    }
}

void radius_close(radius_t *r)
{
    give_up_all(r);
    if (r->fd >= 0) close(r->fd);
    r->fd = -1;
    r->addr = 0; r->port = 0;
    wipe(r->secret, sizeof r->secret); r->slen = 0;
}

int radius_set(radius_t *r, uint32_t addr, uint16_t port, const uint8_t *secret, size_t sl,
               uint32_t timeout_ms, int tries, int require_ma)
{
    struct sockaddr_in sa;
    int fd;

    if (sl > RADIUS_SECRET_MAX) sl = RADIUS_SECRET_MAX;
    if (tries < 1) tries = 1;
    if (timeout_ms < 100) timeout_ms = 100;
    /* the same as before: nothing to do, and the logins in flight go on */
    if (r->fd >= 0 && r->addr == addr && r->port == port && r->slen == sl &&
        same(r->secret, secret, sl) && r->timeout_ms == timeout_ms && r->tries == tries &&
        r->require_ma == (require_ma != 0))
        return 0;
    radius_close(r);
    fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(addr);
    sa.sin_port = htons(port);
    /* connected: the kernel hands us only the server's own datagrams */
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    r->fd = fd;
    r->addr = addr; r->port = port;
    memcpy(r->secret, secret, sl); r->slen = sl;
    r->timeout_ms = timeout_ms; r->tries = tries;
    r->require_ma = require_ma != 0;
    return 0;
}

void radius_cancel(radius_t *r, int owner)
{
    int i;
    for (i = 0; i < RADIUS_SLOTS; i++)
        if (r->slot[i].used && r->slot[i].owner == owner) {
            r->slot[i].used = 0;
            wipe(r->slot[i].pkt, sizeof r->slot[i].pkt);
        }
}

static void send_slot(radius_t *r, radius_slot_t *s, uint32_t now)
{
    /* a failure (no route yet, an ICMP error from the last one) is as a
     * datagram lost: the next try, or no answer */
    (void)!send(r->fd, s->pkt, s->n, 0);
    s->tries++;
    r->sent++;
    s->due = now + r->timeout_ms;
}

int radius_ask(radius_t *r, int owner, const radius_req_t *q, const uint8_t ra[16], uint32_t now_ms)
{
    radius_slot_t *s = NULL;
    int i, k;
    uint8_t id = 0;

    if (r->fd < 0 || !q->login) return -1;
    radius_cancel(r, owner);
    for (i = 0; i < RADIUS_SLOTS && !s; i++) if (!r->slot[i].used) s = &r->slot[i];
    if (!s) return -1;
    /* an identifier no request in flight has */
    for (k = 0; k < 256; k++) {
        id = r->next_id++;
        for (i = 0; i < RADIUS_SLOTS; i++) if (r->slot[i].used && r->slot[i].pkt[1] == id) break;
        if (i == RADIUS_SLOTS) break;
    }
    s->n = radius_build(s->pkt, sizeof s->pkt, id, ra, r->secret, r->slen, q);
    if (!s->n) return -1;
    s->used = 1; s->owner = owner; s->tries = 0;
    s->method = q->login->method; s->chap_id = q->login->id;
    send_slot(r, s, now_ms);
    return 0;
}

void radius_poll(radius_t *r, uint32_t now_ms)
{
    uint8_t buf[RADIUS_MAX];
    int i, k;

    if (r->fd < 0) return;
    for (k = 0; k < 16; k++) {
        ssize_t n = recv(r->fd, buf, sizeof buf, 0);
        radius_slot_t *s = NULL;
        radius_result_t res;
        if (n < 0) break;               /* nothing more (or an ICMP error: the retries see to it) */
        for (i = 0; i < RADIUS_SLOTS && !s; i++)
            if (r->slot[i].used && n >= 2 && r->slot[i].pkt[1] == buf[1]) s = &r->slot[i];
        if (!s || radius_reply(buf, (size_t)n, s->pkt, r->secret, r->slen, s->method, s->chap_id, r->require_ma, &res) < 0) {
            r->dropped++;
            continue;
        }
        r->taken++;
        res.tries = s->tries;
        s->used = 0;
        wipe(s->pkt, sizeof s->pkt);
        if (r->done) r->done(r->ctx, s->owner, &res);
        wipe(&res, sizeof res);
    }
    for (i = 0; i < RADIUS_SLOTS; i++) {
        radius_slot_t *s = &r->slot[i];
        if (!s->used || (int32_t)(now_ms - s->due) < 0) continue;
        if (s->tries < r->tries) { send_slot(r, s, now_ms); continue; }
        {
            radius_result_t res;
            memset(&res, 0, sizeof res);
            res.verdict = RADIUS_NO_ANSWER; res.tries = s->tries;
            s->used = 0;
            wipe(s->pkt, sizeof s->pkt);
            if (r->done) r->done(r->ctx, s->owner, &res);
        }
    }
}
