/* Telnet server with the Com Port Control Option (rfc2217.h). Ours; written
 * for this project. */
#include <string.h>
#include "rfc2217.h"

/* client to server com port commands; the server's answer is the same + 100 */
enum { CP_SIGNATURE = 0, CP_BAUD = 1, CP_DATASIZE = 2, CP_PARITY = 3, CP_STOPSIZE = 4, CP_CONTROL = 5,
       CP_NOTIFY_LS = 6, CP_NOTIFY_MS = 7, CP_SUSPEND = 8, CP_RESUME = 9, CP_LS_MASK = 10,
       CP_MS_MASK = 11, CP_PURGE = 12 };
enum { S_DATA = 0, S_IAC, S_VERB, S_SB, S_SB_IAC };

static const char SIGNATURE[] = "v90d dial-out modem";

typedef struct { uint8_t *p; size_t n, cap; } buf_t;
static void put(buf_t *b, uint8_t c) { if (b->n < b->cap) b->p[b->n++] = c; }
static void put3(buf_t *b, uint8_t v, uint8_t o) { if (b->n + 3 <= b->cap) { put(b, TN_IAC); put(b, v); put(b, o); } }
/* a value inside a subnegotiation: IAC doubled */
static void put_sb(buf_t *b, uint8_t c) { put(b, c); if (c == TN_IAC) put(b, TN_IAC); }

static int ours(uint8_t o) { return o == TN_ECHO || o == TN_SGA || o == TN_BINARY; }
static int theirs(uint8_t o) { return o == TN_SGA || o == TN_BINARY || o == TN_COMPORT; }

void rfc2217_init(rfc2217_t *t)
{
    memset(t, 0, sizeof *t);
    t->dtr = 1; t->rts = 1;
    t->baud = 115200; t->datasize = 8; t->parity = 1; t->stopsize = 1; t->flow = 1;
    t->ms_mask = 0xFF; t->ls_mask = 0;
}

size_t rfc2217_hello(rfc2217_t *t, uint8_t *out, size_t cap)
{
    buf_t b = { out, 0, cap };
    static const uint8_t will[] = { TN_ECHO, TN_SGA, TN_BINARY }, doo[] = { TN_SGA, TN_BINARY };
    size_t i;
    for (i = 0; i < sizeof will; i++) { put3(&b, TN_WILL, will[i]); t->asked_us[will[i]] = 1; }
    for (i = 0; i < sizeof doo; i++) { put3(&b, TN_DO, doo[i]); t->asked_him[doo[i]] = 1; }
    return b.n;
}

/* RFC 1143's rule in short: answer only what changes something, and an
 * answer to our own question gets none */
static void verb(rfc2217_t *t, uint8_t v, uint8_t o, buf_t *rep)
{
    int known = o < RFC2217_OPTS;
    switch (v) {
    case TN_DO:
        if (known && ours(o)) {
            if (!t->us[o] && !t->asked_us[o]) put3(rep, TN_WILL, o);
            t->us[o] = 1; t->asked_us[o] = 0;
        } else put3(rep, TN_WONT, o);
        break;
    case TN_DONT:
        if (known && (t->us[o] || t->asked_us[o])) {
            if (t->us[o] && !t->asked_us[o]) put3(rep, TN_WONT, o);
            t->us[o] = 0; t->asked_us[o] = 0;
        }
        break;
    case TN_WILL:
        if (known && theirs(o)) {
            if (!t->him[o] && !t->asked_him[o]) put3(rep, TN_DO, o);
            t->him[o] = 1; t->asked_him[o] = 0;
        } else put3(rep, TN_DONT, o);
        break;
    case TN_WONT:
        if (known && (t->him[o] || t->asked_him[o])) {
            if (t->him[o] && !t->asked_him[o]) put3(rep, TN_DONT, o);
            t->him[o] = 0; t->asked_him[o] = 0;
        }
        break;
    }
}

static void cp_reply(buf_t *rep, uint8_t cmd, const uint8_t *v, size_t n)
{
    size_t i;
    put(rep, TN_IAC); put(rep, TN_SB); put(rep, TN_COMPORT); put(rep, (uint8_t)(cmd + 100));
    for (i = 0; i < n; i++) put_sb(rep, v[i]);
    put(rep, TN_IAC); put(rep, TN_SE);
}

static void comport(rfc2217_t *t, const uint8_t *sb, size_t n, buf_t *rep)
{
    uint8_t cmd, v[4];
    if (n < 1) return;
    cmd = sb[0];
    switch (cmd) {
    case CP_SIGNATURE:
        cp_reply(rep, cmd, (const uint8_t *)SIGNATURE, sizeof SIGNATURE - 1);
        break;
    case CP_BAUD:
        if (n >= 5) {
            uint32_t b = (uint32_t)sb[1] << 24 | (uint32_t)sb[2] << 16 | (uint32_t)sb[3] << 8 | sb[4];
            if (b) t->baud = b;
        }
        v[0] = (uint8_t)(t->baud >> 24); v[1] = (uint8_t)(t->baud >> 16); v[2] = (uint8_t)(t->baud >> 8); v[3] = (uint8_t)t->baud;
        cp_reply(rep, cmd, v, 4);
        break;
    case CP_DATASIZE: case CP_PARITY: case CP_STOPSIZE: {
        uint8_t *f = cmd == CP_DATASIZE ? &t->datasize : cmd == CP_PARITY ? &t->parity : &t->stopsize;
        if (n >= 2 && sb[1]) *f = sb[1];
        cp_reply(rep, cmd, f, 1);
        break;
    }
    case CP_CONTROL: {
        uint8_t c = n >= 2 ? sb[1] : 0, r = c;
        switch (c) {
        case 0: r = t->flow; break;
        case 1: case 2: case 3: t->flow = c; break;
        case 4: r = 6; break;                       /* break: off */
        case 5: case 6: r = 6; break;               /* no break to send on a modem line */
        case 7: r = t->dtr ? 8 : 9; break;
        case 8: case 9:
            if (t->dtr != (c == 8)) { t->dtr = c == 8; t->dtr_changed = 1; }
            break;
        case 10: r = t->rts ? 11 : 12; break;
        case 11: case 12: t->rts = c == 11; break;
        default: break;                             /* the inbound flow settings: taken as they are */
        }
        cp_reply(rep, cmd, &r, 1);
        break;
    }
    case CP_SUSPEND: t->suspended = 1; break;      /* no answer to these two */
    case CP_RESUME: t->suspended = 0; break;
    case CP_LS_MASK: case CP_MS_MASK:
        if (n >= 2) { if (cmd == CP_LS_MASK) t->ls_mask = sb[1]; else { t->ms_mask = sb[1]; t->ms_sent = 0; } }
        cp_reply(rep, cmd, cmd == CP_LS_MASK ? &t->ls_mask : &t->ms_mask, 1);
        break;
    case CP_PURGE:
        cp_reply(rep, cmd, n >= 2 ? &sb[1] : (const uint8_t *)"\1", 1);
        break;
    default:
        break;                                      /* server-to-client commands, and unknown ones */
    }
}

void rfc2217_rx(rfc2217_t *t, const uint8_t *in, size_t n, uint8_t *data, size_t *data_n,
                uint8_t *rep, size_t *rep_n, size_t rep_cap)
{
    buf_t r = { rep, 0, rep_cap };
    size_t i, dn = 0;
    for (i = 0; i < n; i++) {
        uint8_t c = in[i];
        switch (t->st) {
        case S_DATA:
            if (c == TN_IAC) { t->st = S_IAC; break; }
            /* NVT: a CR from a client that is not binary comes as CR NUL or CR LF */
            if (t->cr && c == 0) { t->cr = 0; break; }
            t->cr = c == '\r' && !t->him[TN_BINARY];
            data[dn++] = c;
            break;
        case S_IAC:
            t->st = S_DATA;
            if (c == TN_IAC) { data[dn++] = c; t->cr = 0; }
            else if (c == TN_DO || c == TN_DONT || c == TN_WILL || c == TN_WONT) { t->verb = c; t->st = S_VERB; }
            else if (c == TN_SB) { t->sb_n = 0; t->sb_over = 0; t->st = S_SB; }
            /* NOP, GA, AYT and the rest: nothing to do */
            break;
        case S_VERB:
            verb(t, t->verb, c, &r);
            t->st = S_DATA;
            break;
        case S_SB:
            if (c == TN_IAC) { t->st = S_SB_IAC; break; }
            if (t->sb_n < RFC2217_SB_MAX) t->sb[t->sb_n++] = c; else t->sb_over = 1;
            break;
        case S_SB_IAC:
            if (c == TN_IAC) {                      /* a doubled IAC: data of the subnegotiation */
                if (t->sb_n < RFC2217_SB_MAX) t->sb[t->sb_n++] = c; else t->sb_over = 1;
                t->st = S_SB;
            } else if (c == TN_SE) {
                if (!t->sb_over && t->sb_n >= 1 && t->sb[0] == TN_COMPORT && t->him[TN_COMPORT])
                    comport(t, t->sb + 1, t->sb_n - 1, &r);
                t->st = S_DATA;
            } else {
                t->st = S_DATA;                     /* broken: drop the subnegotiation */
            }
            break;
        }
    }
    *data_n = dn;
    *rep_n = r.n;
}

size_t rfc2217_tx(const uint8_t *in, size_t n, uint8_t *out, size_t cap, size_t *taken)
{
    size_t i, o = 0;
    for (i = 0; i < n; i++) {
        if (in[i] == TN_IAC) { if (o + 2 > cap) break; out[o++] = TN_IAC; out[o++] = TN_IAC; }
        else { if (o + 1 > cap) break; out[o++] = in[i]; }
    }
    *taken = i;
    return o;
}

size_t rfc2217_modemstate(rfc2217_t *t, int dcd, int ri, uint8_t *out, size_t cap)
{
    buf_t b = { out, 0, cap };
    uint8_t s = (uint8_t)(RFC2217_MS_DSR | RFC2217_MS_CTS | (dcd ? RFC2217_MS_DCD : 0) | (ri ? RFC2217_MS_RI : 0));
    uint8_t changed = (uint8_t)((t->ms_last ^ s) & 0xF0);
    if (!t->him[TN_COMPORT] || cap < 10) return 0;
    if (t->ms_sent && !(changed & t->ms_mask)) { t->ms_last = s; return 0; }
    if (t->ms_sent) {
        if (changed & RFC2217_MS_DCD) s |= RFC2217_MS_DDCD;
        if ((changed & RFC2217_MS_RI) && !ri) s |= RFC2217_MS_TERI;
    }
    t->ms_last = (uint8_t)(s & 0xF0);
    t->ms_sent = 1;
    s &= t->ms_mask;
    put(&b, TN_IAC); put(&b, TN_SB); put(&b, TN_COMPORT); put(&b, CP_NOTIFY_MS + 100);
    put_sb(&b, s);
    put(&b, TN_IAC); put(&b, TN_SE);
    return b.n;
}

int rfc2217_dtr(rfc2217_t *t, int *changed)
{
    *changed = t->dtr_changed;
    t->dtr_changed = 0;
    return t->dtr;
}
