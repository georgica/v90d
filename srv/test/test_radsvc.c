/* The daemon's RADIUS client end to end: whole calls (a V.22bis caller
 * dialling, its PPP logging in) against the server core, with the
 * daemon's RADIUS glue (srv/radsvc.c) asking a RADIUS server on a UDP
 * socket on 127.0.0.1 in this process (radsrv.h). The order of the owner's
 * issue #36: the server first; its reject, or no answer in time, leaves the
 * login to the local user list. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "test.h"
#include "srv.h"
#include "radsvc.h"
#include "radsrv.h"
#include "caller.h"
#include "channel.h"

#define FS 8000
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* what radsvc.c takes from the daemon */
int n_ports = 1;
static long now, sent_at, decided_at;
static char logbuf[16384];
static size_t log_n;
void logf_(int level, const char *fmt, ...)
{
    va_list ap;
    int k;
    (void)level;
    if (log_n >= sizeof logbuf - 2) return;
    va_start(ap, fmt);
    k = vsnprintf(logbuf + log_n, sizeof logbuf - log_n - 1, fmt, ap);
    va_end(ap);
    if (k < 0) return;
    log_n += (size_t)k < sizeof logbuf - log_n - 1 ? (size_t)k : sizeof logbuf - log_n - 2;
    logbuf[log_n++] = '\n'; logbuf[log_n] = 0;
    /* when a login went to the server, and when it was decided (sample clock) */
    if (strstr(logbuf + log_n - (size_t)k - 1, "login sent")) sent_at = now;
    if (strncmp(logbuf + log_n - (size_t)k - 1, "login ", 6) == 0) decided_at = now;
}
static int logged(const char *s) { return strstr(logbuf, s) != NULL; }

static srv_t S;
static caller_t C;
static channel_t CH;
static radsrv_t F;
static int hook, modem_on;
static uint8_t s_tx = 0xFF;
static double c_tx;


static void lan_rx(void *ctx, const uint8_t *p, size_t n) { (void)ctx; (void)p; (void)n; }
static void cli_rx(void *ctx, const uint8_t *p, size_t n) { (void)ctx; (void)p; (void)n; }

static void line_init(void)
{
    static const double one[1] = { 1.0 };
    channel_cfg cc;
    memset(&cc, 0, sizeof cc);
    cc.ds_noise_dbfs = cc.us_noise_dbfs = -60; cc.ds_taps = one; cc.ds_ntaps = 1; cc.us_taps = one; cc.us_ntaps = 1;
    cc.echo_gain = 0.15; cc.echo_delay = 21; cc.full_scale = 32124.0; cc.seed = 3;
    channel_init(&CH, &cc);
    hook = 0; modem_on = 0; s_tx = 0xFF; c_tx = 0;
}

/* one sample; every 10 ms the daemon's loop and the RADIUS server get theirs */
static void step(double tone)
{
    double crx; uint8_t srv_rx; int16_t x;
    channel_tick(&CH, s_tx, hook ? c_tx : 0.0, &crx, &srv_rx);
    if (!hook) srv_rx = 0xFF;
    s_tx = srv_tick(&S, hook, srv_rx);
    x = (int16_t)lround(crx);
    if (modem_on) c_tx = caller_tick_pcm(&C, x, s_tx);
    else c_tx = tone;
    if (++now % 80 == 0) {
        radsrv_poll(&F);
        radsvc_poll((uint32_t)(now / 8));
    }
}
static void run_ms(int ms) { long i; for (i = 0; i < (long)ms * 8; i++) step(0); }

static void dial(const char *num)
{
    static const char keys[] = "123A456B789C*0#D";
    static const double rowf[4] = { 697, 770, 852, 941 }, colf[4] = { 1209, 1336, 1477, 1633 };
    for (; *num; num++) {
        int idx = (int)(strchr(keys, *num) - keys), i;
        for (i = 0; i < 70 * 8; i++)
            step(2500 * sin(2 * M_PI * rowf[idx / 4] * i / FS) + 2500 * sin(2 * M_PI * colf[idx % 4] * i / FS));
        run_ms(70);
    }
}

static void base_cfg(cfg_t *c, int auth)
{
    cfg_default(c);
    strcpy(c->line_number, "5551234");
    c->rings = 0;
    c->auth = auth;
    c->n_users = 1; strcpy(c->users[0].name, "alice"); strcpy(c->users[0].secret, "wonderland");
    c->modulations = CFG_MOD_V22BIS | CFG_MOD_V22 | CFG_MOD_V21;
    c->radius_on = 1; c->radius_addr = 0x7f000001u; c->radius_port = F.port;
    strcpy(c->radius_secret, "testing123");
    c->radius_timeout = 1; c->radius_tries = 2;
}

/* a whole call up to IP (or to its end): the time IP came up after the
 * answer in ms, or -1 */
static long call(unsigned accept, const char *user, const char *pass)
{
    caller_cfg_t cc;
    long i, t0;
    hook = 1; run_ms(400);
    dial("5551234");
    for (i = 0; i < 6000L * 8 && S.tel.state != TEL_ANSWERED; i++) step(0);
    CHECK_EQ_I(S.tel.state, TEL_ANSWERED);
    caller_cfg_default(&cc);
    cc.ppp.user = user; cc.ppp.pass = pass; cc.ppp.accept_auth = accept;
    cc.ppp.want_dns = 1;
    cc.ip_rx = cli_rx;
    caller_init(&C, &cc);
    modem_on = 1;
    t0 = now;
    for (i = 0; i < 40000L * 8; i++) {
        if (srv_ip_up(&S) && C.ppp_on && C.ppp.ip_up) return (now - t0) / 8;
        if (S.tel.state != TEL_ANSWERED) return -1;
        step(0);
    }
    return -1;
}

static void hang_up(void)
{
    if (modem_on) caller_hangup(&C);
    modem_on = 0; hook = 0; c_tx = 0;
    run_ms(800);
}

static int last_login(void)
{
    const st_call_t *h = status_call(&S.status, 0);
    return h ? h->login : -100;
}

static const radsrv_user_t users[] = { { "zed", "elsewhere" }, { "alice", "not-the-local-one" } };

static void test_calls(void)
{
    cfg_t c;
    long ms;
    int seen;
    size_t vl;
    const uint8_t *v;

    memset(&F, 0, sizeof F);
    F.secret = "testing123"; F.users = users; F.n_users = 2;
    CHECK_EQ_I(radsrv_open(&F), 0);

    base_cfg(&c, CFG_AUTH_PAP);
    line_init();
    srv_init(&S, &c, 77, lan_rx, NULL);
    srv_set_clock(&S, 1700000000u);
    radsvc_attach(&S, 0);
    radsvc_set_nas(0xC0A80102u);
    radsvc_apply(&c);
    CHECK(logged("RADIUS: each login goes to 127.0.0.1:"));
    run_ms(200);

    /* 1. PAP, a user the server knows and the box does not: in */
    ms = call(PPPC_AUTH_PAP, "zed", "elsewhere");
    printf("  PAP, RADIUS accepted: IP up %.2f s after the answer\n", ms / 1000.0);
    CHECK(ms > 0);
    CHECK_EQ_I(F.seen, 1); CHECK_EQ_I(F.bad_ma, 0);
    CHECK(strcmp(S.status.peer_name, "zed") == 0);
    CHECK(logged("login \"zed\" (PAP): RADIUS accepted\n"));
    CHECK(decided_at - sent_at <= 20L * 8);            /* at once: the next 10 ms */
    /* what the box told the server about the call */
    v = radsrv_attr(F.last, F.last_n, 30, 0, &vl); CHECK(v && vl == 7 && memcmp(v, "5551234", 7) == 0);
    v = radsrv_attr(F.last, F.last_n, 5, 0, &vl);  CHECK(v && vl == 4 && v[3] == 1);
    v = radsrv_attr(F.last, F.last_n, 4, 0, &vl);  CHECK(v && vl == 4 && v[0] == 192 && v[3] == 2);
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_RADIUS_OK);

    /* 2. rejected there, and the local list has alice: in */
    ms = call(PPPC_AUTH_PAP, "alice", "wonderland");
    CHECK(ms > 0);
    CHECK_EQ_I(F.seen, 2);
    CHECK(logged("login \"alice\" (PAP): RADIUS rejected, local list accepted\n"));
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_REJECT_LOCAL_OK);

    /* 3. rejected there and here: the call ends, as a wrong password does */
    ms = call(PPPC_AUTH_PAP, "zed", "nothing");
    CHECK_EQ_I(ms, -1);
    run_ms(2000);
    CHECK_EQ_I(F.seen, 3);
    CHECK(logged("(PAP): RADIUS rejected, local list rejected\n"));
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_REJECT_LOCAL_BAD);
    {
        const st_call_t *h = status_call(&S.status, 0);
        CHECK(h && h->end == ST_END_AUTH_FAILED);
    }

    /* 4. no answer: asked twice, a second apart, then the local list */
    F.mode = RADSRV_SILENT;
    seen = F.seen;
    ms = call(PPPC_AUTH_PAP, "alice", "wonderland");
    printf("  PAP, RADIUS silent: IP up %.2f s after the answer\n", ms / 1000.0);
    CHECK(ms > 0);
    CHECK_EQ_I(F.seen - seen, 2);
    CHECK(logged("login \"alice\" (PAP): RADIUS did not answer, local list accepted\n"));
    CHECK(logged("RADIUS: no answer from the server after 2 tries"));
    /* the user list was asked only once the server had had its two seconds */
    printf("  RADIUS silent: decided %.2f s after the login was sent\n", (decided_at - sent_at) / 8000.0);
    CHECK(decided_at - sent_at >= 1990L * 8 && decided_at - sent_at <= 2020L * 8);   /* (the loop's 10 ms clock) */
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_SILENT_LOCAL_OK);
    F.mode = RADSRV_ANSWER;

    /* 4a. a server that answers without a Message-Authenticator: its
     * accept for zed is dropped (BlastRADIUS), so zed, whom the list does
     * not know, is refused after the tries ... */
    F.no_ma = 1;
    seen = F.seen;
    ms = call(PPPC_AUTH_PAP, "zed", "elsewhere");
    CHECK_EQ_I(ms, -1);
    run_ms(2000);
    CHECK_EQ_I(F.seen - seen, 2); CHECK_EQ_I(F.answered >= 2, 1);
    CHECK(logged("(PAP): RADIUS did not answer, local list rejected\n"));
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_SILENT_LOCAL_BAD);
    /* ... and let in once the owner allows such a server */
    c.radius_require_ma = 0;
    radsvc_apply(&c);
    CHECK(logged("answers without a Message-Authenticator are taken"));
    ms = call(PPPC_AUTH_PAP, "zed", "elsewhere");
    CHECK(ms > 0);
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_RADIUS_OK);
    c.radius_require_ma = 1;
    radsvc_apply(&c);
    F.no_ma = 0;

    /* 5. CHAP-MD5, accepted there (the port offers CHAP; this caller can
     * do nothing else) */
    c.auth = CFG_AUTH_CHAP;
    srv_reconfigure(&S, &c);
    radsvc_apply(&c);
    ms = call(PPPC_AUTH_CHAP, "zed", "elsewhere");
    CHECK(ms > 0);
    CHECK(logged("login \"zed\" (CHAP): RADIUS accepted\n"));
    v = radsrv_attr(F.last, F.last_n, 60, 0, &vl); CHECK(v && vl == 16);
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_RADIUS_OK);

    /* 6. MS-CHAPv2, accepted there: the caller gets the server's
     * authenticator response, MPPE is keyed from the server's keys */
    ms = call(PPPC_AUTH_MSCHAPV2, "zed", "elsewhere");
    CHECK(ms > 0);
    CHECK(logged("login \"zed\" (MS-CHAPv2): RADIUS accepted\n"));
    {
        const uint8_t *chal = radsrv_attr(F.last, F.last_n, 26, 11, &vl);
        const uint8_t *rsp = radsrv_attr(F.last, F.last_n, 26, 25, &vl);
        CHECK(chal && rsp);
        if (chal && rsp) {
            uint8_t want[42], snd[16], rcv[16];
            ppp_mschap2_auth_response((const uint8_t *)"elsewhere", 9, rsp + 26, rsp + 2, chal,
                                      (const uint8_t *)"zed", 3, want);
            CHECK(memcmp(C.ppp.auth_msg, want, 42) == 0);
            ppp_mppe_master_keys((const uint8_t *)"elsewhere", 9, rsp + 26, 16, snd, rcv);
            CHECK_EQ_I(S.dce.ppp.mppe_have, 1);
            CHECK(memcmp(S.dce.ppp.mppe_send, snd, 16) == 0 && memcmp(S.dce.ppp.mppe_recv, rcv, 16) == 0);
        }
    }
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_RADIUS_OK);
    /* ... and rejected there: alice's own password here, with her keys */
    ms = call(PPPC_AUTH_MSCHAPV2, "alice", "wonderland");
    CHECK(ms > 0);
    CHECK(logged("login \"alice\" (MS-CHAPv2): RADIUS rejected, local list accepted\n"));
    CHECK(memcmp(C.ppp.auth_msg, "S=", 2) == 0);
    hang_up();

    /* 7. RADIUS turned off: the server is not asked */
    c.radius_on = 0;
    srv_reconfigure(&S, &c);
    radsvc_apply(&c);
    CHECK(logged("RADIUS off"));
    seen = F.seen;
    ms = call(PPPC_AUTH_CHAP, "alice", "wonderland");
    CHECK(ms > 0);
    CHECK_EQ_I(F.seen, seen);
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_LOCAL_OK);
    /* and a user only the server knows cannot get in */
    ms = call(PPPC_AUTH_CHAP, "zed", "elsewhere");
    CHECK_EQ_I(ms, -1);
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_LOCAL_BAD);

    /* 8. a WebTV port's box: its built-in login never goes to the server */
    c.radius_on = 1;
    c.service = CFG_SERVICE_WEBTV;
    srv_reconfigure(&S, &c);
    radsvc_apply(&c);
    seen = F.seen;
    ms = call(PPPC_AUTH_PAP, "anybox", "anything");
    CHECK(ms > 0);
    CHECK_EQ_I(F.seen, seen);
    hang_up();
    CHECK_EQ_I(last_login(), ST_LOGIN_LOCAL_OK);

    radsvc_stop();
    close(F.fd);
}

int main(void)
{
    test_calls();
    printf("%s", logbuf);           /* what the daemon would have logged */
    T_REPORT("radsvc");
}
