/* v90d/cfg - status struct helpers and its HTML and JSON renderers.
 * See status.h. Everything goes through the bounded builder in sbuf.h. */
#include <string.h>
#include "status.h"
#include "sbuf.h"
#include "page.h"

int page_consoles_tab;      /* page.h */
int page_fxo_tab;           /* page.h */
void (*page_side)(sbuf_t *b); /* page.h; status_side */
const char *page_model;     /* page.h; status_model */
int page_theme;             /* page.h; httpd.c, from the theme cookie */
char page_mark[9];          /* page.h; httpd_init */

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* names: machine form for JSON, display form for HTML */
static const char *const line_names[]  = { "idle", "ringing", "negotiating", "connected", "hanging up" };
static const char *const mod_json[]    = { "none", "v90", "v34", "v32bis", "v22bis", "v22", "v21", "v92", "bell103", "bell212a", "x2", "k56flex", "v23", "hst" };
static const char *const mod_html[]    = { "none", "V.90", "V.34", "V.32bis", "V.22bis", "V.22", "V.21", "V.92", "Bell 103", "Bell 212A", "x2", "K56flex", "V.23", "HST" };
static const char *const v42_json[]    = { "off", "detect", "lapm", "async" };
static const char *const v42_html[]    = { "off", "detecting", "LAPM", "async fallback" };
static const char *const ppp_names[]   = { "dead", "establish", "authenticate", "network",
                                           "running", "terminate" };
static const char *const end_json[]    = { "none", "caller_hangup", "carrier_lost", "train_failed",
                                           "auth_failed", "ppp_closed", "echo_timeout", "local",
                                           "error", "retrain_failed" };
static const char *const end_html[]    = { "-", "caller hung up", "carrier lost", "negotiation failed",
                                           "authentication failed", "closed by peer",
                                           "echo timeout", "cleared locally", "error", "retrain failed" };
static const char *const tel_json[]    = { "answered", "busy", "wrong_number", "abandoned",
                                           "dropped", "session_limit", "idle", "dialed" };
static const char *const tel_html[]    = { "answered", "busy", "wrong number", "abandoned",
                                           "line dropped", "session limit", "idle timeout", "dialed" };

static const char *const login_text[ST_LOGIN_COUNT] = {
    "none", "local list accepted", "local list rejected", "RADIUS accepted",
    "RADIUS rejected, local list accepted", "RADIUS rejected, local list rejected",
    "RADIUS did not answer, local list accepted", "RADIUS did not answer, local list rejected" };
static const char *const login_json[ST_LOGIN_COUNT] = {
    "none", "local_accept", "local_reject", "radius_accept", "radius_reject_local_accept",
    "radius_reject_local_reject", "radius_silent_local_accept", "radius_silent_local_reject" };

static const char *name_of(const char *const *names, int count, long v)
{
    return (v >= 0 && v < count) ? names[v] : "unknown";
}

void status_init(status_t *s)
{
    memset(s, 0, sizeof *s);
}

void status_add_call(status_t *s, const st_call_t *call)
{
    s->call_next %= STATUS_MAX_CALLS;
    if (s->n_calls > STATUS_MAX_CALLS) s->n_calls = STATUS_MAX_CALLS;
    s->calls[s->call_next] = *call;
    s->calls[s->call_next].number = s->calls_total + 1u;
    s->call_next = (s->call_next + 1u) % STATUS_MAX_CALLS;
    if (s->n_calls < STATUS_MAX_CALLS) s->n_calls++;
    s->calls_total++;
}

static unsigned kept(const status_t *s)
{
    return s->n_calls > STATUS_MAX_CALLS ? STATUS_MAX_CALLS : s->n_calls;
}

const st_call_t *status_call(const status_t *s, unsigned i)
{
    if (i >= kept(s)) return NULL;
    return &s->calls[(s->call_next % STATUS_MAX_CALLS + STATUS_MAX_CALLS - 1u - i) % STATUS_MAX_CALLS];
}

/* ---- pieces --------------------------------------------------------------- */

/* UTC date and time of t (seconds since 1970) with the given separators.
 * Day count to civil date by the era method: shift the epoch to 1 March
 * 0000 so that leap days fall at the end of a 400-year cycle. */
static void put_time(sbuf_t *b, uint32_t t, char sep, const char *tail)
{
    uint32_t days = t / 86400u, sod = t % 86400u;
    uint32_t z = days + 719468u;
    uint32_t era = z / 146097u;
    uint32_t doe = z - era * 146097u;                                   /* 0..146096 */
    uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);          /* from 1 March */
    uint32_t mp = (5u * doy + 2u) / 153u;
    uint32_t d = doy - (153u * mp + 2u) / 5u + 1u;
    uint32_t m = mp < 10u ? mp + 3u : mp - 9u;
    uint32_t y = yoe + era * 400u + (m <= 2u ? 1u : 0u);

    sb_pad(b, y, 4); sb_putc(b, '-'); sb_pad(b, m, 2); sb_putc(b, '-'); sb_pad(b, d, 2);
    sb_putc(b, sep);
    sb_pad(b, sod / 3600u, 2); sb_putc(b, ':');
    sb_pad(b, sod / 60u % 60u, 2); sb_putc(b, ':');
    sb_pad(b, sod % 60u, 2);
    sb_puts(b, tail);
}

/* H:MM:SS */
static void put_hms(sbuf_t *b, uint32_t sec, int pad_hours)
{
    if (pad_hours) sb_pad(b, sec / 3600u, 2); else sb_u64(b, sec / 3600u);
    sb_putc(b, ':'); sb_pad(b, sec / 60u % 60u, 2);
    sb_putc(b, ':'); sb_pad(b, sec % 60u, 2);
}

/* octets from outside, at most max of them, stopping at NUL */
static void html_text(sbuf_t *b, const char *z, size_t max)
{
    sb_html(b, z, max, 0);
}

/* The same as a JSON string with its quotes. Besides what JSON demands,
 * < > & are written as \u escapes so the text stays inert if somebody
 * pastes it into a page, and 8-bit octets become \u00HH (the name is an
 * octet string, not known to be UTF-8). */
static void json_text(sbuf_t *b, const char *z, size_t max)
{
    size_t i;
    sb_putc(b, '"');
    for (i = 0; i < max && z[i]; i++) {
        unsigned ch = (unsigned char)z[i];
        if (ch == '"' || ch == '\\') { sb_putc(b, '\\'); sb_putc(b, (char)ch); }
        else if (ch < 0x20 || ch > 0x7e || ch == '<' || ch == '>' || ch == '&') {
            sb_puts(b, "\\u00"); sb_hex2(b, ch);
        }
        else sb_putc(b, (char)ch);
    }
    sb_putc(b, '"');
}

/* ---- JSON ----------------------------------------------------------------- */

static void j_key(sbuf_t *b, const char *k)
{
    sb_putc(b, '"'); sb_puts(b, k); sb_puts(b, "\":");
}

static void j_num(sbuf_t *b, const char *k, uint64_t v, const char *tail)
{
    j_key(b, k); sb_u64(b, v); sb_puts(b, tail);
}

static void j_str(sbuf_t *b, const char *k, const char *v, const char *tail)
{
    j_key(b, k); sb_putc(b, '"'); sb_puts(b, v); sb_putc(b, '"'); sb_puts(b, tail);
}

static void j_ip(sbuf_t *b, const char *k, uint32_t a, const char *tail)
{
    j_key(b, k);
    if (a) { sb_putc(b, '"'); sb_ip(b, a); sb_putc(b, '"'); }
    else sb_puts(b, "null");
    sb_puts(b, tail);
}

static const char *const comp_json[] = { "none", "deflate", "mppc", "unknown", "mppe" };

int status_render_json(const status_t *s, char *buf, size_t cap)
{
    sbuf_t b;
    unsigned i, n = kept(s);

    sb_init(&b, buf, cap);
    sb_putc(&b, '{');
    j_num(&b, "uptime_s", s->uptime_s, ",");
    {
        static const char *const t[] = { "\"internet\",", "\"archive\",", "\"dreamcast\",", "\"saturn\",", "\"webtv\"," };
        j_key(&b, "service"); sb_puts(&b, s->service >= 1 && s->service <= 4 ? t[s->service] : t[0]);
    }
    j_key(&b, "v92"); sb_puts(&b, s->v92 ? "true," : "false,");
    j_key(&b, "ppp_compression"); sb_puts(&b, s->ppp_compression ? "true," : "false,");
    j_key(&b, "ppp_encryption"); sb_puts(&b, s->ppp_encryption ? "true," : "false,");
    j_str(&b, "line", name_of(line_names, COUNT(line_names), (long)s->line), ",");
    j_str(&b, "modulation", name_of(mod_json, COUNT(mod_json), (long)s->modulation), ",");
    j_num(&b, "down_bps", s->down_bps, ",");
    j_num(&b, "up_bps", s->up_bps, ",");
    j_num(&b, "rtd_ms", s->rtd_ms, ",");
    j_key(&b, "rx_level_dbm0"); sb_fix1(&b, s->rx_level_x10); sb_putc(&b, ',');
    j_key(&b, "snr_db"); sb_fix1(&b, s->snr_x10); sb_putc(&b, ',');
    j_str(&b, "v42", name_of(v42_json, COUNT(v42_json), (long)s->v42), ",");
    j_key(&b, "compression"); sb_puts(&b, s->compression ? "true," : "false,");

    j_key(&b, "ppp"); sb_putc(&b, '{');
    j_str(&b, "phase", name_of(ppp_names, COUNT(ppp_names), (long)s->ppp), ",");
    j_key(&b, "peer_name"); json_text(&b, s->peer_name, sizeof s->peer_name); sb_putc(&b, ',');
    j_ip(&b, "peer_ip", s->peer_ip, ",");
    j_ip(&b, "local_ip", s->local_ip, ",");
    j_str(&b, "comp_tx", name_of(comp_json, COUNT(comp_json), (long)s->ppp_comp_tx), ",");
    j_str(&b, "comp_rx", name_of(comp_json, COUNT(comp_json), (long)s->ppp_comp_rx), ",");
    j_num(&b, "comp_tx_in", s->comp_tx_in, ",");
    j_num(&b, "comp_tx_out", s->comp_tx_out, ",");
    j_num(&b, "comp_rx_in", s->comp_rx_in, ",");
    j_num(&b, "comp_rx_out", s->comp_rx_out, "},");

    j_key(&b, "counters"); sb_putc(&b, '{');
    j_num(&b, "rx_octets", s->rx_octets, ",");
    j_num(&b, "tx_octets", s->tx_octets, ",");
    j_num(&b, "rx_packets", s->rx_packets, ",");
    j_num(&b, "tx_packets", s->tx_packets, ",");
    j_num(&b, "rx_errors", s->rx_errors, ",");
    j_num(&b, "tx_errors", s->tx_errors, "},");

    j_num(&b, "calls_total", s->calls_total, ",");
    j_key(&b, "calls"); sb_putc(&b, '[');
    for (i = 0; i < n; i++) {
        const st_call_t *c = status_call(s, i);
        if (i) sb_putc(&b, ',');
        sb_putc(&b, '{');
        j_num(&b, "number", c->number, ",");
        j_key(&b, "log"); sb_puts(&b, c->neg.valid ? "true," : "false,");
        j_key(&b, "start");
        if (c->start_time) { sb_putc(&b, '"'); put_time(&b, c->start_time, 'T', "Z\","); }
        else sb_puts(&b, "null,");
        j_num(&b, "start_unix", c->start_time, ",");
        j_num(&b, "duration_s", c->duration_s, ",");
        j_key(&b, "dialed"); json_text(&b, c->dialed, sizeof c->dialed); sb_putc(&b, ',');
        j_str(&b, "tel_result", name_of(tel_json, COUNT(tel_json), (long)c->tel_result), ",");
        j_str(&b, "modulation", name_of(mod_json, COUNT(mod_json), (long)c->modulation), ",");
        j_num(&b, "down_bps", c->down_bps, ",");
        j_num(&b, "up_bps", c->up_bps, ",");
        j_str(&b, "end", name_of(end_json, COUNT(end_json), (long)c->end), "}");
    }
    sb_puts(&b, "]}\n");
    return sb_end(&b);
}

/* ---- HTML ----------------------------------------------------------------- */

static void h_open(sbuf_t *b, const char *label)
{
    sb_puts(b, "<tr><th>"); sb_puts(b, label); sb_puts(b, "</th><td>");
}

static void h_close(sbuf_t *b) { sb_puts(b, "</td></tr>\n"); }

static void h_str(sbuf_t *b, const char *label, const char *v)
{
    h_open(b, label); sb_puts(b, v); h_close(b);
}

static void h_num(sbuf_t *b, const char *label, uint64_t v, const char *unit)
{
    h_open(b, label); sb_u64(b, v); sb_puts(b, unit); h_close(b);
}

/* One direction of PPP compression: the algorithm and, once something has
 * gone through it, what it made of it (plain octets, the octets on the
 * link, and the ratio cut to one decimal). */
static void h_comp(sbuf_t *b, const char *label, int alg, uint64_t plain, uint64_t packed, const char *verb)
{
    h_open(b, label);
    if (alg == ST_COMP_MPPE) {
        /* MPPE encrypts, it does not compress: there is no ratio to show */
        sb_puts(b, "MPPE (encrypted)");
    } else if (alg != ST_COMP_DEFLATE && alg != ST_COMP_MPPC) {
        sb_puts(b, "no");
    } else {
        sb_puts(b, alg == ST_COMP_DEFLATE ? "Deflate" : "MPPC");
        if (plain && packed) {
            uint64_t r = plain / packed >= 1000u ? 9999u : plain * 10u / packed;
            sb_puts(b, ": "); sb_u64(b, plain); sb_puts(b, " octets "); sb_puts(b, verb);
            sb_puts(b, " as "); sb_u64(b, packed);
            sb_puts(b, " ("); sb_fix1(b, (int32_t)r); sb_puts(b, " to 1)");
        }
    }
    h_close(b);
}

static void h_fix(sbuf_t *b, const char *label, int32_t v, const char *unit)
{
    h_open(b, label); sb_fix1(b, v); sb_puts(b, unit); h_close(b);
}

static void h_ip(sbuf_t *b, const char *label, uint32_t a)
{
    h_open(b, label);
    if (a) sb_ip(b, a); else sb_putc(b, '-');
    h_close(b);
}


static int render(const status_t *s, const status_t *const *ports, int sel, char *buf, size_t cap);

/* how a call ended: the far end of a call we placed is no caller */
static const char *end_text(const st_call_t *c, int json)
{
    if (c->outgoing && c->end == ST_END_CALLER_HANGUP) return json ? "far_end_hangup" : "far end hung up";
    return json ? name_of(end_json, COUNT(end_json), (long)c->end) : name_of(end_html, COUNT(end_html), (long)c->end);
}

/* a port as the page of calls names it: 1, 2, or the dial-out modem's line */
static void put_port(sbuf_t *b, int port)
{
    if (port == STATUS_PORT_FXO) sb_puts(b, "FXO"); else sb_u64(b, (uint64_t)port);
}

/* one row of a table of calls; port: 1, 2 or STATUS_PORT_FXO in a first
 * cell, 0 for none */
static void put_call(sbuf_t *b, const st_call_t *c, int port)
{
    sb_puts(b, "<tr><td>");
    if (port) { put_port(b, port); sb_puts(b, "</td><td>"); }
    if (c->start_time) put_time(b, c->start_time, ' ', ""); else sb_putc(b, '-');
    sb_puts(b, "</td><td>");
    put_hms(b, c->duration_s, 0);
    sb_puts(b, "</td><td>");
    if (c->dialed[0]) html_text(b, c->dialed, sizeof c->dialed); else sb_putc(b, '-');
    sb_puts(b, "</td><td>");
    sb_puts(b, name_of(tel_html, COUNT(tel_html), (long)c->tel_result));
    sb_puts(b, "</td><td>");
    sb_puts(b, name_of(mod_html, COUNT(mod_html), (long)c->modulation));
    sb_puts(b, "</td><td>");
    sb_u64(b, c->down_bps);
    sb_puts(b, "</td><td>");
    sb_u64(b, c->up_bps);
    sb_puts(b, "</td><td>");
    sb_puts(b, end_text(c, 0));
    if (port) {                 /* the page of calls: the way to the call's log */
        sb_puts(b, "</td><td>");
        if (c->neg.valid) {
            sb_puts(b, "<a href=\"/calls/log?port="); sb_u64(b, (uint64_t)port);
            sb_puts(b, "&amp;call="); sb_u64(b, c->number); sb_puts(b, "\" data-pop>Log</a>");
        } else sb_putc(b, '-');
    }
    sb_puts(b, "</td></tr>\n");
}

/* p= and q= of the BBS page's address. q keeps letters (in lower case)
 * and digits only, 32 of them, so it can go into the page as it is. */
static void bbs_query(const char *query, size_t n, char q[33], int *page)
{
    size_t i = 0, k = 0;
    q[0] = 0; *page = 1;
    while (query && i < n) {
        size_t v = i, e;
        while (v < n && query[v] != '=' && query[v] != '&') v++;
        e = v;
        while (e < n && query[e] != '&') e++;
        if (v - i == 1 && query[i] == 'p' && v < e) {
            long p = 0; size_t j;
            for (j = v + 1; j < e && query[j] >= '0' && query[j] <= '9' && p < 100000; j++) p = p * 10 + (query[j] - '0');
            *page = j == e && p >= 1 && p < 100000 ? (int)p : 1;
        } else if (v - i == 1 && query[i] == 'q' && v < e) {
            size_t j;
            for (k = 0, j = v + 1; j < e && k < 32; j++) {
                char ch = query[j];
                if (ch == '%') { j += 2; continue; }            /* an escaped octet is no letter or digit we keep */
                if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
                if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) q[k++] = ch;
            }
            q[k] = 0;
        }
        i = e + 1;
    }
}
static void bbs_link(sbuf_t *b, int page, const char *q, const char *text)
{
    sb_puts(b, "<a href=\"/bbs?p="); sb_i32(b, (int32_t)page);
    if (q[0]) { sb_puts(b, "&amp;q="); sb_puts(b, q); }
    sb_puts(b, "\">"); if (text) sb_puts(b, text); else sb_i32(b, (int32_t)page); sb_puts(b, "</a>");
}
/* the way through the pages: First, Previous, the pages around this one
 * (and the first and the last, with an ellipsis for a gap), Next, Last.
 * pages 0: how many is not known (a page past the end). */
#define BBS_NAV_ROOM 1400               /* the most this writes, with the longest search */
static void bbs_pages(sbuf_t *b, int page, int pages, const char *q)
{
    int p, lo = page - 2, hi = page + 2;
    if (pages <= 1 && page <= 1 && !q[0]) return;
    sb_puts(b, "<p class=\"sw pg\">");
    if (page > 1) { bbs_link(b, 1, q, "&laquo; First"); sb_puts(b, " "); bbs_link(b, page - 1 < pages || !pages ? page - 1 : pages, q, "&lsaquo; Previous"); sb_puts(b, " "); }
    if (pages >= 1 && page <= pages) {
        if (lo < 1) lo = 1;
        if (hi > pages) hi = pages;
        if (lo > 1) { bbs_link(b, 1, q, NULL); sb_puts(b, lo > 2 ? " <span>&hellip;</span> " : " "); }
        for (p = lo; p <= hi; p++) {
            if (p == page) { sb_puts(b, "<b>"); sb_i32(b, (int32_t)p); sb_puts(b, "</b>"); }
            else bbs_link(b, p, q, NULL);
            sb_puts(b, " ");
        }
        if (hi < pages) { sb_puts(b, hi < pages - 1 ? "<span>&hellip;</span> " : ""); bbs_link(b, pages, q, NULL); sb_puts(b, " "); }
        if (page < pages) { bbs_link(b, page + 1, q, "Next &rsaquo;"); sb_puts(b, " "); bbs_link(b, pages, q, "Last &raquo;"); sb_puts(b, " "); }
    }
    if (q[0]) sb_puts(b, "<a href=\"/bbs\">All boards</a>");
    sb_puts(b, "</p>\n");
}

int status_render_bbs(status_bbs_rows rows, void *ctx, const char *query, size_t qlen, char *buf, size_t cap)
{
    sbuf_t b; int shown = 0, left = 0, page, pages = 0; char q[33];
    static const char tail_room[] = "</table></div>\n"
                                    "<p>The boards are those of the <a href=\"https://www.telnetbbsguide.com\">Telnet BBS Guide</a>; the box fetches its list from <a href=\"https://netstalgia.online\">Netstalgia</a> once a day.</p></section>\n" PAGE_END;

    bbs_query(query, qlen, q, &page);
    sb_init(&b, buf, cap);
    page_top(&b, "bbs", "", PAGE_TAB_BBS, NULL);
    sb_puts(&b, "<section><h2>Bulletin boards</h2>\n"
                "<p>Every board has a telephone number of its own: <b>227</b> (BBS on the keys of a telephone) and seven digits, "
                "the board's name on the same keys. Dial it from a terminal program on any phone port of the box, whatever the port's service, "
                "and the box joins the call to that board: <b>227 835 3422</b> is Telehack.</p>\n"
                "<p><b>1 800 227 3425</b> (1 800 BBS DIAL) is the operator: the box asks <code>BBS:</code>. "
                "Type a board's name or number as the table gives it, or <code>?</code> and part of a name to search.</p>\n"
                "<p>Both numbers work with or without a 1 in front. The modem connects without PPP, the box reaches the board over telnet, "
                "and when the board logs you off the line is dropped.</p>\n"
                "<p>Set the terminal program to 8 data bits, no parity, 1 stop bit and ANSI. "
                "The port's own number is still the dial-up connection.</p>\n");
    if (rows && !b.ovf && b.cap - b.len > sizeof tail_room + 600) {
        size_t at; int skip = (page - 1) * STATUS_BBS_PAGE;
        sb_puts(&b, "<form method=\"get\" action=\"/bbs\"><p><input type=\"text\" name=\"q\" size=\"24\" maxlength=\"32\" value=\"");
        sb_puts(&b, q);
        sb_puts(&b, "\"> <input type=\"submit\" value=\"Search\"> <small>part of a name or of a number</small></p></form>\n<p>");
        at = b.len;
        sb_puts(&b, "Boards 0000000 to 0000000 of 0000000</p>\n"
                    "<div class=\"x\"><table>\n<tr><th>Board</th><th>Name at the prompt</th><th>Number</th></tr>\n");
        if (!b.ovf) {
            size_t rows_at = b.len, n = b.cap - b.len > sizeof tail_room + BBS_NAV_ROOM
                ? rows(ctx, q, skip, STATUS_BBS_PAGE, b.p + b.len, b.cap - b.len - sizeof tail_room - BBS_NAV_ROOM, &shown, &left) : 0;
            /* the count line in front, now that it is known */
            sbuf_t c; char line[80]; size_t ln;
            sb_init(&c, line, sizeof line);
            if (shown) { sb_puts(&c, "Boards "); sb_i32(&c, (int32_t)(skip + 1)); sb_puts(&c, " to "); sb_i32(&c, (int32_t)(skip + shown));
                         sb_puts(&c, " of "); sb_i32(&c, (int32_t)(skip + shown + left));
                         pages = (skip + shown + left + STATUS_BBS_PAGE - 1) / STATUS_BBS_PAGE; }
            else if (left < 0) sb_puts(&c, "The boards are shown while no call is in progress: try again in a moment.");
            else sb_puts(&c, q[0] ? "No board answers that search." : "No boards here.");
            sb_puts(&c, "</p>\n");
            ln = c.len;
            {   /* put the real line where the placeholder is and close the gap */
                static const char rest[] = "<div class=\"x\"><table>\n<tr><th>Board</th><th>Name at the prompt</th><th>Number</th></tr>\n";
                size_t rl = sizeof rest - 1;
                memmove(b.p + at + ln + rl, b.p + rows_at, n);
                memcpy(b.p + at, line, ln); memcpy(b.p + at + ln, rest, rl);
                b.len = at + ln + rl + n;
            }
        }
        if (!shown) sb_puts(&b, "<tr><td colspan=\"3\">none</td></tr>\n");
        sb_puts(&b, "</table></div>\n");
        bbs_pages(&b, page, pages, q);
        sb_puts(&b, "<p>The boards are those of the <a href=\"https://www.telnetbbsguide.com\">Telnet BBS Guide</a>; the box fetches its list from <a href=\"https://netstalgia.online\">Netstalgia</a> once a day.</p>");
    } else sb_puts(&b, "<p>The list of boards is not there.</p>");
    sb_puts(&b, "</section>\n" PAGE_END);
    return b.ovf ? -1 : (int)b.len;
}

/* The head of the page of calls: read again by the browser only without
 * script (with it, /ui.js does that, and waits while a call's log is open),
 * and the style of the window that log opens in. */
#define CALLS_HEAD \
    "<noscript><meta http-equiv=\"refresh\" content=\"15\"></noscript>\n" \
    "<style>" \
    ".ov{position:fixed;top:0;right:0;bottom:0;left:0;z-index:20;padding:5vh 16px;" \
    "background:rgba(10,14,22,.6);overflow:auto}" \
    ".pop{max-width:760px;margin:0 auto;background:var(--pn);border:1px solid var(--ln);" \
    "border-radius:2px;box-shadow:0 12px 40px rgba(0,0,0,.4);overflow:hidden}" \
    ".pop textarea{display:block;width:100%;height:60vh;padding:12px 14px;border:0;resize:vertical;" \
    "background:var(--pn);color:var(--fg);font:13px/1.5 ui-monospace,monospace;white-space:pre}" \
    ".pop p{display:flex;justify-content:flex-end;align-items:center;gap:10px;margin:0;" \
    "padding:12px 14px;border-top:1px solid var(--ln)}" \
    ".pop p span{margin-right:auto;color:var(--mu)}" \
    ".pop input[type=button]{padding:9px 26px;font-weight:700;letter-spacing:.08em;" \
    "text-transform:uppercase;background:var(--lk);border:1px solid var(--hd);color:#fff;cursor:pointer}" \
    ".pop input.no[type=button]{background:var(--sf);border-color:#7d8a94;color:var(--fg)}" \
    "</style>\n"

int status_render_calls(const status_t *const ports[STATUS_PORTS], char *buf, size_t cap)
{
    sbuf_t b;
    unsigned at[STATUS_PORTS] = { 0 }, have[STATUS_PORTS], rows;
    int p;

    for (p = 0; p < STATUS_PORTS; p++) have[p] = ports[p] ? kept(ports[p]) : 0;
    sb_init(&b, buf, cap);
    page_top(&b, "calls", CALLS_HEAD, PAGE_TAB_CALLS, NULL);
    sb_puts(&b, "<section id=\"calls\"><h2>Call history</h2>\n<div class=\"x\"><table>\n"
                "<tr><th>Port</th><th>Start (UTC)</th><th>Duration</th><th>Dialed</th><th>Result</th>"
                "<th>Modulation</th><th>Down bit/s</th><th>Up bit/s</th><th>Ended</th><th>Negotiation</th></tr>\n");
    /* each port's calls are newest first already: take the newest head
     * (the lower port when two began in the same second) */
    for (rows = 0; rows < STATUS_HISTORY; rows++) {
        int q = -1;
        for (p = 0; p < STATUS_PORTS; p++)
            if (at[p] < have[p] && (q < 0 || status_call(ports[p], at[p])->start_time >
                                             status_call(ports[q], at[q])->start_time)) q = p;
        if (q < 0) break;
        put_call(&b, status_call(ports[q], at[q]), q + 1);
        at[q]++;
    }
    if (rows == 0) sb_puts(&b, "<tr><td colspan=\"10\">none yet</td></tr>\n");
    sb_puts(&b, "</table></div>\n<p>The last ");
    sb_u64(&b, STATUS_HISTORY);
    sb_puts(&b, ports[2] ? " calls of the ports and of the dial-out modem (FXO), newest first."
                         : " calls of both ports, newest first.");
    sb_puts(&b, " They are kept in memory: a restart of the box empties the list.</p>"
                "</section>\n" PAGE_END);
    return sb_end(&b);
}

/* ---- the negotiation log of one call --------------------------------------- */

static const char *known(const char *name) { return name ? name : "unknown"; }

/* the names of what was offered, fastest first */
static void offered_list(sbuf_t *b, uint32_t offered, int json)
{
    static const st_mod_t order[] = { ST_MOD_V92, ST_MOD_V90, ST_MOD_X2, ST_MOD_K56FLEX, ST_MOD_V34, ST_MOD_V32BIS,
                                      ST_MOD_HST, ST_MOD_V22BIS, ST_MOD_V22, ST_MOD_BELL212A, ST_MOD_V23, ST_MOD_V21, ST_MOD_BELL103 };
    int i, n = 0;
    for (i = 0; i < COUNT(order); i++) {
        if (!(offered & (1u << order[i]))) continue;
        if (n++) sb_puts(b, json ? "," : ", ");
        if (json) sb_putc(b, '"');
        sb_puts(b, json ? mod_json[order[i]] : mod_html[order[i]]);
        if (json) sb_putc(b, '"');
    }
    if (!n && !json) sb_puts(b, "nothing");
}

/* V.8's modes (Table 4/V.8) and PCM modem availability */
typedef struct { uint32_t bit; const char *text, *key; } v8_name_t;
static const v8_name_t v8_modes[] = {
    { ST_V8_V34, "V.34", "v34" }, { ST_V8_V34HD, "V.34 half-duplex", "v34hd" }, { ST_V8_V32, "V.32bis", "v32" },
    { ST_V8_V22, "V.22bis", "v22" }, { ST_V8_V17, "V.17", "v17" }, { ST_V8_V29, "V.29", "v29" },
    { ST_V8_V27TER, "V.27ter", "v27ter" }, { ST_V8_V26TER, "V.26ter", "v26ter" }, { ST_V8_V26BIS, "V.26bis", "v26bis" },
    { ST_V8_V23, "V.23", "v23" }, { ST_V8_V23HD, "V.23 half-duplex", "v23hd" }, { ST_V8_V21, "V.21", "v21" }
};
static const v8_name_t v8_pcm[] = {
    { ST_V8_PCM_ANALOG, "PCM (Analog)", "analog" }, { ST_V8_PCM_DIGITAL, "PCM (Digital)", "digital" },
    { ST_V8_PCM_V91, "V.91", "v91" }
};
/* why the modem is on a modulation: in the summary, in a line, in JSON */
static const char *const basis_text[] = { "", "our fallback, nothing heard from the caller",
                                          "the caller's signal heard", "chosen by V.8",
                                          "V.92 Quick Connect" };
static const char *const basis_text_out[] = { "", "our fallback, nothing heard from the far end",
                                              "the far end's signal heard", "chosen by V.8",
                                              "V.92 Quick Connect" };
static const char *const basis_tag[]  = { "", "fallback", "heard", "V.8", "QC" };
static const char *const basis_json[] = { "none", "trying", "heard", "v8", "qc" };

/* the names of the bits set; returns how many */
static int v8_list(sbuf_t *b, const v8_name_t *t, int n, uint32_t bits, int json)
{
    int i, k = 0;
    for (i = 0; i < n; i++) {
        if (!(bits & t[i].bit)) continue;
        if (k++) sb_puts(b, json ? "," : ", ");
        if (json) { sb_putc(b, '"'); sb_puts(b, t[i].key); sb_putc(b, '"'); }
        else sb_puts(b, t[i].text);
    }
    return k;
}

static void v8_menu(sbuf_t *b, uint32_t modes, uint32_t pcm, int json)
{
    if (json) {
        sb_puts(b, "{\"modes\":["); v8_list(b, v8_modes, COUNT(v8_modes), modes, 1);
        sb_puts(b, "],\"pcm\":["); v8_list(b, v8_pcm, COUNT(v8_pcm), pcm, 1);
        sb_puts(b, "]}");
        return;
    }
    if (!v8_list(b, v8_modes, COUNT(v8_modes), modes, 0)) sb_puts(b, "none");
    if (pcm) { sb_puts(b, "; "); v8_list(b, v8_pcm, COUNT(v8_pcm), pcm, 0); }
}

/* seconds with one fraction digit */
static void put_seconds(sbuf_t *b, uint32_t ms)
{
    sb_u64(b, ms / 1000u); sb_putc(b, '.'); sb_putc(b, (char)('0' + (int)(ms / 100u % 10u)));
}

static void call_log_text(sbuf_t *b, const st_call_t *c, int port)
{
    const st_neg_t *g = &c->neg;
    unsigned i, n = g->n_events > STATUS_NEG_EVENTS ? STATUS_NEG_EVENTS : g->n_events;
    if (port == STATUS_PORT_FXO) sb_puts(b, "Dial-out modem (FXO)");
    else { sb_puts(b, "Port "); sb_u64(b, (uint64_t)port); }
    sb_puts(b, ", call "); sb_u64(b, c->number);
    if (c->start_time) { sb_puts(b, ", "); put_time(b, c->start_time, ' ', " UTC"); }
    sb_puts(b, "\nDialed: ");
    if (c->dialed[0]) {             /* digits from outside: printable ASCII only */
        for (i = 0; i < sizeof c->dialed && c->dialed[i]; i++)
            sb_putc(b, c->dialed[i] >= 0x20 && c->dialed[i] <= 0x7e ? c->dialed[i] : '?');
    } else sb_putc(b, '-');
    sb_puts(b, "\nResult: "); sb_puts(b, name_of(tel_html, COUNT(tel_html), (long)c->tel_result));
    sb_puts(b, "\nEnded: "); sb_puts(b, end_text(c, 0));
    sb_puts(b, " after "); put_hms(b, c->duration_s, 0);
    sb_puts(b, "\nLogin: "); sb_puts(b, status_login_text(c->login));
    sb_puts(b, "\n\nOffered: "); offered_list(b, g->offered, 0);
    if (c->outgoing) {          /* we called: the CM was ours, the JM the far end's */
        sb_puts(b, "\nV.8 used: "); sb_puts(b, g->used_v8 ? "yes" : "no");
        if (g->far_menu) {      /* (the library tells the menus once the JM has come) */
            sb_puts(b, "\nOur V.8 menu (CM): "); v8_menu(b, g->cm_modes, g->cm_pcm, 0);
            sb_puts(b, "\nThe far end's joint menu (JM): "); v8_menu(b, g->jm_modes, g->jm_pcm, 0);
        } else sb_puts(b, "\nThe far end's joint menu (JM): none came back");
    } else {
        sb_puts(b, "\nCaller used V.8: "); sb_puts(b, g->used_v8 ? "yes" : "no");
        sb_puts(b, "\nCaller's V.8 menu (CM): ");
        if (g->far_menu) {
            v8_menu(b, g->cm_modes, g->cm_pcm, 0);
            sb_puts(b, "\nOur joint menu (JM): "); v8_menu(b, g->jm_modes, g->jm_pcm, 0);
        } else sb_puts(b, g->quick_connect ? "none (V.92 Quick Connect)" : "not received");
    }
    sb_puts(b, "\nFurthest stage: "); sb_puts(b, known(g->stage));
    sb_puts(b, "\nModulation chosen: "); sb_puts(b, known(g->modulation));
    sb_puts(b, "\nLast on: ");
    if (g->basis > ST_BASIS_NONE && g->basis < COUNT(basis_text)) {
        sb_puts(b, known(g->trying)); sb_puts(b, " (");
        sb_puts(b, (c->outgoing ? basis_text_out : basis_text)[g->basis]); sb_putc(b, ')');
    } else sb_puts(b, "nothing");
    sb_puts(b, "\nData mode reached: "); sb_puts(b, g->data_reached ? "yes" : "no");
    sb_puts(b, "\nModem error: "); sb_puts(b, known(g->error));
    sb_puts(b, c->outgoing ? "\n\nTimeline (seconds after the modem started, once dialed, up to data mode)\n"
                           : "\n\nTimeline (seconds after the answer, up to data mode)\n");
    for (i = 0; i < n; i++) {
        const st_neg_event_t *e = &g->events[i];
        if (g->dropped && i == n - 1u) { sb_puts(b, "  ... "); sb_u64(b, g->dropped); sb_puts(b, " changes not kept\n"); }
        sb_puts(b, "  "); put_seconds(b, e->at_ms);
        sb_puts(b, "  stage "); sb_puts(b, known(e->stage));
        sb_puts(b, ", modulation "); sb_puts(b, known(e->modulation));
        sb_puts(b, ", V.8 "); sb_puts(b, e->used_v8 ? "yes" : "no");
        if (e->basis > ST_BASIS_NONE && e->basis < COUNT(basis_tag)) {
            sb_puts(b, ", on "); sb_puts(b, known(e->trying));
            sb_puts(b, " ("); sb_puts(b, basis_tag[e->basis]); sb_putc(b, ')');
        }
        sb_putc(b, '\n');
    }
    if (!n) sb_puts(b, "  nothing: the call ended before the modem ran\n");
}

static void call_log_json(sbuf_t *b, const st_call_t *c, int port)
{
    const st_neg_t *g = &c->neg;
    unsigned i, n = g->n_events > STATUS_NEG_EVENTS ? STATUS_NEG_EVENTS : g->n_events;
    sb_putc(b, '{');
    j_num(b, "port", (uint64_t)port, ",");
    j_num(b, "number", c->number, ",");
    j_key(b, "outgoing"); sb_puts(b, c->outgoing ? "true," : "false,");
    j_num(b, "start_unix", c->start_time, ",");
    j_num(b, "duration_s", c->duration_s, ",");
    j_key(b, "dialed"); json_text(b, c->dialed, sizeof c->dialed); sb_putc(b, ',');
    j_str(b, "tel_result", name_of(tel_json, COUNT(tel_json), (long)c->tel_result), ",");
    j_str(b, "end", end_text(c, 1), ",");
    j_str(b, "login", name_of(login_json, COUNT(login_json), (long)c->login), ",");
    j_key(b, "offered"); sb_putc(b, '['); offered_list(b, g->offered, 1); sb_puts(b, "],");
    j_key(b, "used_v8"); sb_puts(b, g->used_v8 ? "true," : "false,");
    j_key(b, "quick_connect"); sb_puts(b, g->quick_connect ? "true," : "false,");
    j_key(b, "v8_menu");
    if (g->far_menu) {
        sb_puts(b, "{\"cm\":"); v8_menu(b, g->cm_modes, g->cm_pcm, 1);
        sb_puts(b, ",\"jm\":"); v8_menu(b, g->jm_modes, g->jm_pcm, 1);
        sb_puts(b, "},");
    } else sb_puts(b, "null,");
    j_str(b, "stage", known(g->stage), ",");
    j_str(b, "modulation", known(g->modulation), ",");
    j_str(b, "trying", known(g->trying), ",");
    j_str(b, "basis", name_of(basis_json, COUNT(basis_json), (long)g->basis), ",");
    j_key(b, "data_reached"); sb_puts(b, g->data_reached ? "true," : "false,");
    j_str(b, "error", known(g->error), ",");
    j_num(b, "events_dropped", g->dropped, ",");
    j_key(b, "events"); sb_putc(b, '[');
    for (i = 0; i < n; i++) {
        const st_neg_event_t *e = &g->events[i];
        if (i) sb_putc(b, ',');
        sb_putc(b, '{');
        j_num(b, "at_ms", e->at_ms, ",");
        j_str(b, "stage", known(e->stage), ",");
        j_str(b, "modulation", known(e->modulation), ",");
        j_key(b, "used_v8"); sb_puts(b, e->used_v8 ? "true," : "false,");
        j_str(b, "trying", known(e->trying), ",");
        j_str(b, "basis", name_of(basis_json, COUNT(basis_json), (long)e->basis), "}");
    }
    sb_puts(b, "]}\n");
}

const char *status_login_text(int login)
{
    return name_of(login_text, COUNT(login_text), (long)login);
}

int status_render_call_log(const status_t *const ports[STATUS_PORTS], int port, uint32_t number, int json,
                           char *buf, size_t cap)
{
    const st_call_t *c = NULL;
    sbuf_t b;
    unsigned i;
    if (port >= 1 && port <= STATUS_PORTS && ports[port - 1])
        for (i = 0; (c = status_call(ports[port - 1], i)) != NULL && c->number != number; i++) { }
    if (!c || !c->neg.valid) return STATUS_NO_CALL;
    sb_init(&b, buf, cap);
    if (json) call_log_json(&b, c, port); else call_log_text(&b, c, port);
    return sb_end(&b);
}

int status_render_html(const status_t *s, char *buf, size_t cap)
{
    return render(s, NULL, 0, buf, cap);
}

int status_render_ports(const status_t *const ports[2], int sel, char *buf, size_t cap)
{
    sel = sel == 1;
    return render(ports[sel], ports, sel, buf, cap);
}

/* a line in a box of its own, as a router shows a port: its state in the
 * title bar, then the call on it, or the last one */
static void line_box(sbuf_t *b, const status_t *s, const char *title)
{
    static const char *const state[] = { "On hook", "Ringing", "Training", "Connected", "Hanging up" };
    static const char *const svc[] = { "Internet", "Archive (Protoweb)", "Dreamcast", "Saturn", "WebTV" };
    unsigned l = (unsigned)s->line < COUNT(state) ? (unsigned)s->line : 0u;
    const st_call_t *last = status_call(s, 0);

    sb_puts(b, "<section><h2"); if (!l) sb_puts(b, " class=\"id\"");
    sb_puts(b, ">"); sb_puts(b, title); sb_puts(b, "<span class=\"b s"); sb_u64(b, l); sb_puts(b, "\">");
    sb_puts(b, state[l]); sb_puts(b, "</span></h2>\n<table>\n");
    h_str(b, "Service", s->service >= 1 && s->service <= 4 ? svc[s->service] : svc[0]);
    if (s->modulation) {
        h_str(b, "Modulation", name_of(mod_html, COUNT(mod_html), (long)s->modulation));
        h_open(b, "Rx / Tx Rate"); sb_u64(b, s->down_bps); sb_puts(b, " / "); sb_u64(b, s->up_bps);
        sb_puts(b, " bit/s"); h_close(b);
        h_open(b, "Error Control"); sb_puts(b, name_of(v42_html, COUNT(v42_html), (long)s->v42));
        if (s->compression) sb_puts(b, ", V.42bis");
        h_close(b);
        h_fix(b, "Receive SNR", s->snr_x10, " dB");
        h_open(b, "User Name");
        if (s->peer_name[0]) html_text(b, s->peer_name, sizeof s->peer_name); else sb_putc(b, '-');
        h_close(b);
        h_ip(b, "IP Address", s->peer_ip);
    } else if (last) {
        h_open(b, "Last Connection"); sb_puts(b, name_of(mod_html, COUNT(mod_html), (long)last->modulation));
        sb_puts(b, ", "); sb_u64(b, last->down_bps); sb_puts(b, " / "); sb_u64(b, last->up_bps);
        sb_puts(b, " bit/s"); h_close(b);
        h_open(b, "Last Duration"); put_hms(b, last->duration_s, 0); h_close(b);
        h_str(b, "How It Ended", name_of(end_html, COUNT(end_html), (long)last->end));
    } else {
        h_str(b, "Last Connection", "none yet");
    }
    h_num(b, "Calls", s->calls_total, "");
    sb_puts(b, "</table></section>\n");
}

/* the last calls of the box, both lines together, newest first */
#define RECENT_CALLS 5
static void recent(sbuf_t *b, const status_t *const *ports, const status_t *s)
{
    const status_t *p[2];
    unsigned at[2] = { 0, 0 }, have[2], rows;
    p[0] = ports ? ports[0] : s; p[1] = ports ? ports[1] : NULL;
    have[0] = kept(p[0]); have[1] = p[1] ? kept(p[1]) : 0;
    sb_puts(b, "<section><h2>Recent Calls<a href=\"/calls\">Full log</a></h2>\n<div class=\"x\"><table>\n"
               "<tr><th>Time</th><th>Line</th><th>Modulation</th><th>Rx / Tx (bit/s)</th><th>Duration</th>"
               "<th>Disconnect Reason</th></tr>\n");
    for (rows = 0; rows < RECENT_CALLS && (at[0] < have[0] || at[1] < have[1]); rows++) {
        const st_call_t *c;
        int k;
        if (at[0] >= have[0]) k = 1;
        else if (at[1] >= have[1]) k = 0;
        else k = status_call(p[1], at[1])->start_time > status_call(p[0], at[0])->start_time;
        c = status_call(p[k], at[k]++);
        sb_puts(b, "<tr><td>");
        if (c->start_time) {
            uint32_t sod = c->start_time % 86400u;
            sb_pad(b, sod / 3600u, 2); sb_putc(b, ':'); sb_pad(b, sod / 60u % 60u, 2);
        } else sb_putc(b, '-');
        sb_puts(b, "</td><td>"); sb_u64(b, (uint64_t)(k + 1));
        sb_puts(b, "</td><td>"); sb_puts(b, name_of(mod_html, COUNT(mod_html), (long)c->modulation));
        sb_puts(b, "</td><td>"); sb_u64(b, c->down_bps); sb_puts(b, " / "); sb_u64(b, c->up_bps);
        sb_puts(b, "</td><td>"); put_hms(b, c->duration_s, 0);
        sb_puts(b, "</td><td>");
        sb_puts(b, c->tel_result != ST_TEL_ANSWERED ? name_of(tel_html, COUNT(tel_html), (long)c->tel_result)
                                                    : name_of(end_html, COUNT(end_html), (long)c->end));
        sb_puts(b, "</td></tr>\n");
    }
    if (rows == 0) sb_puts(b, "<tr><td colspan=\"6\">none yet</td></tr>\n");
    sb_puts(b, "</table></div></section>\n");
}

/* The top of every page's left column (page.h, page_side): the box's lamps
 * and its lines at a glance, from the lines status_side was given. */
static const status_t *side_p[2];
static void lamp(sbuf_t *b, const char *cls, const char *name)
{
    sb_puts(b, "<span class=\"led\"><i"); if (cls) { sb_puts(b, " class=\""); sb_puts(b, cls); sb_putc(b, '"'); }
    sb_puts(b, "></i>"); sb_puts(b, name); sb_puts(b, "</span>");
}
static void glance(sbuf_t *b, const status_t *s, const char *name)
{
    static const char *const state[] = { "on hook", "ringing", "training", "connected", "hanging up" };
    sb_puts(b, "<div class=\"sl\"><span>"); sb_puts(b, name); sb_puts(b, "</span><span>");
    if (s->modulation && s->line == ST_LINE_CONNECTED) {
        sb_puts(b, "<strong>"); sb_fix1(b, (int32_t)(s->down_bps / 100u)); sb_puts(b, "k</strong> ");
        sb_puts(b, name_of(mod_html, COUNT(mod_html), (long)s->modulation));
    } else sb_puts(b, state[(unsigned)s->line < COUNT(state) ? (unsigned)s->line : 0u]);
    sb_puts(b, "</span></div>");
}
static void side(sbuf_t *b)
{
    const status_t *s = side_p[0];
    int i, n = side_p[1] ? 2 : 1;
    sb_puts(b, "<div class=\"pn\" role=\"img\" aria-label=\"The box's lamps\"><small>");
    sb_puts(b, page_model ? page_model : "v90d");
    sb_puts(b, " FRONT PANEL</small><div class=\"fp\">");
    lamp(b, "gr", "PWR"); lamp(b, "gr", "LAN");
    for (i = 0; i < n; i++)
        lamp(b, side_p[i]->line == ST_LINE_IDLE ? NULL : "la", i ? "PH 2" : n == 2 ? "PH 1" : "PHONE");
    sb_puts(b, "</div></div><p>At a glance</p><div class=\"pn\">");
    for (i = 0; i < n; i++) glance(b, side_p[i], n == 1 ? "Line" : i ? "Line 2" : "Line 1");
    sb_puts(b, "<div class=\"sl\"><span>Calls</span><span>");
    sb_u64(b, (uint64_t)s->calls_total + (n == 2 ? side_p[1]->calls_total : 0u));
    sb_puts(b, "</span></div><div class=\"sl\"><span>Up time</span><span>");
    if (s->uptime_s >= 86400u) { sb_u64(b, s->uptime_s / 86400u); sb_puts(b, "d "); }
    put_hms(b, s->uptime_s % 86400u, 1);
    sb_puts(b, "</span></div></div>");
}

void status_side(const status_t *port1, const status_t *port2)
{
    side_p[0] = port1; side_p[1] = port1 ? port2 : NULL;
    page_side = port1 ? side : NULL;
}
void status_model(const char *model) { page_model = model; }
/* the page about line *s; ports: both lines of a two-port box, or NULL.
 * Laid out as a router's status page: each line in a box of its own with
 * its state in the title bar, the last calls of the box, the box itself
 * and a word of help; then everything else about line *s (the ports'
 * switch picks which). */
static int render(const status_t *s, const status_t *const *ports, int sel, char *buf, size_t cap)
{
    sbuf_t b;

    sb_init(&b, buf, cap);
    page_top(&b, "status", "<meta http-equiv=\"refresh\" content=\"5\">\n", 0, NULL);

    sb_puts(&b, "<div class=\"g\">\n");
    if (ports) { line_box(&b, ports[0], "Line 1"); line_box(&b, ports[1], "Line 2"); }
    else line_box(&b, s, "Line");
    sb_puts(&b, "</div>\n");
    recent(&b, ports, s);

    sb_puts(&b, "<div class=\"g\">\n<section><h2>System</h2>\n<table>\n");
    h_str(&b, "Firmware", V90D_VERSION);
    if (page_model) h_str(&b, "Model", page_model);
    h_open(&b, "Up Time");
    sb_u64(&b, s->uptime_s / 86400u); sb_puts(&b, (s->uptime_s / 86400u) == 1u ? " day, " : " days, ");
    put_hms(&b, s->uptime_s % 86400u, 1);
    h_close(&b);
    sb_puts(&b, "</table></section>\n<section class=\"hp\"><h2>Help...</h2>\n"
                "<p><b>Rx / Tx Rate</b> is the speed toward the caller and from the caller, in bits a second.</p>\n"
                "<p>This page refreshes every 5 seconds. Each call's start-up is in its log, on the Call Log page.</p>\n"
                "</section>\n</div>\n");

    if (ports) {
        sb_puts(&b, "<p class=\"sw\">");
        sb_puts(&b, sel ? "<a href=\"/\">Port 1</a> <b>Port 2</b>" : "<b>Port 1</b> <a href=\"/port2\">Port 2</a>");
        sb_puts(&b, "</p>\n");
    }
    sb_puts(&b, "<section><h2>Line</h2>\n<table>\n");
    h_str(&b, "State", name_of(line_names, COUNT(line_names), (long)s->line));
    h_str(&b, "Modulation", name_of(mod_html, COUNT(mod_html), (long)s->modulation));
    h_num(&b, "Downstream", s->down_bps, " bit/s");
    h_num(&b, "Upstream", s->up_bps, " bit/s");
    h_num(&b, "Round-trip delay", s->rtd_ms, " ms");
    h_fix(&b, "Receive level", s->rx_level_x10, " dBm0");
    h_fix(&b, "Receive SNR", s->snr_x10, " dB");
    h_str(&b, "V.42", name_of(v42_html, COUNT(v42_html), (long)s->v42));
    h_str(&b, "Compression", s->compression ? "on" : "off");
    sb_puts(&b, "</table></section>\n");

    sb_puts(&b, "<div class=\"g\">\n<section><h2>PPP</h2>\n<table>\n");
    h_str(&b, "Phase", name_of(ppp_names, COUNT(ppp_names), (long)s->ppp));
    h_open(&b, "Peer name"); html_text(&b, s->peer_name, sizeof s->peer_name); h_close(&b);
    h_ip(&b, "Peer address", s->peer_ip);
    h_ip(&b, "Local address", s->local_ip);
    h_comp(&b, "Compressed to caller", s->ppp_comp_tx, s->comp_tx_in, s->comp_tx_out, "sent");
    h_comp(&b, "Compressed from caller", s->ppp_comp_rx, s->comp_rx_out, s->comp_rx_in, "received");
    h_str(&b, "V.92", s->v92 ? "on" : "off");
    h_str(&b, "PPP compression", s->ppp_compression ? "on" : "off");
    h_str(&b, "PPP encryption", s->ppp_encryption ? "when the caller asks (MPPE)" : "none (no login on this port)");
    sb_puts(&b, "</table></section>\n");

    sb_puts(&b, "<section><h2>Counters</h2>\n<table>\n");
    h_num(&b, "Octets received", s->rx_octets, "");
    h_num(&b, "Octets sent", s->tx_octets, "");
    h_num(&b, "Packets received", s->rx_packets, "");
    h_num(&b, "Packets sent", s->tx_packets, "");
    h_num(&b, "Receive errors", s->rx_errors, "");
    h_num(&b, "Transmit errors", s->tx_errors, "");
    sb_puts(&b, "</table></section>\n</div>\n");

    sb_puts(&b, "<div class=\"bb\"><a href=\"/calls\">Call Log</a><a href=\"/line\">Line Settings</a></div>\n");
    sb_puts(&b, PAGE_END);
    return sb_end(&b);
}
