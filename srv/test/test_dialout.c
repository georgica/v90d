/* The dial-out modem (dialout.h) through whole calls: AT commands from the
 * host, dial tone, DTMF (checked with the telephony layer's own receiver),
 * then libv90modem's answering modem over its 2-wire line model answers;
 * CONNECT, data both ways, +++, ATH. And what goes wrong: no dial tone, no
 * line, no carrier, a key while dialling, DTR. And the line interface's DC taken out
 * of what it hears (dialout_dcblock). */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "test.h"
#include "dialout.h"
#include "tel.h"
#include "v90modem_priv.h"
#include "v32line.h"
#include "v14.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define FS 8000
#define MS(ms) ((long)(ms) * FS / 1000)

static dialout_t D;
static answer_t A;
static v32line_t L;            /* the line of the call in progress */
static v14_t dte;
static char host[8192]; static size_t host_n;
static void to_host(void *ctx, const uint8_t *o, size_t n)
{
    (void)ctx;
    if (host_n + n < sizeof host) { memcpy(host + host_n, o, n); host_n += n; host[host_n] = 0; }
}
static void logline(void *ctx, const char *m) { (void)ctx; printf("    log: %s\n", m); }
static int16_t clip(double x) { long q = lrint(x); return (int16_t)(q > 32767 ? 32767 : q < -32768 ? -32768 : q); }
static double peer(void *u, double rx) { (void)u; return answer_tick(&A, clip(rx)); }
static void say(const char *s) { CHECK_EQ_I((int)dialout_host(&D, (const uint8_t *)s, strlen(s)), (int)strlen(s)); }

static void setup(void)
{
    dce_cfg_t c;
    dce_cfg_default(&c);
    c.modulations = V90M_MOD_V34 | V90M_MOD_V32BIS | V90M_MOD_V22 | V90M_MOD_V21;
    c.rx_linear = 1;
    dialout_init(&D, &c, to_host, logline, NULL);
    host_n = 0; host[0] = 0;
}

/* the exchange's dial tone: 350 + 440 Hz */
static int16_t dialtone(long n)
{
    return (int16_t)(2000 * sin(2 * M_PI * 350 * n / FS) + 2000 * sin(2 * M_PI * 440 * n / FS));
}

/* A whole call: dial tone while the box is off hook and dialling, digits
 * collected, then the far modem (`modes`) on the line. Returns the digits. */
static void call(unsigned modes, const char *number, char *digits)
{
    v32line_cfg lc; answer_cfg ac; tel_dtmf dt;
    int16_t rx = 0; long n; size_t nd = 0; int answered = 0;
    memset(&lc, 0, sizeof lc);
    lc.mulaw = 1; lc.seed = 9; lc.delay = 80; lc.loss_db = 6;
    lc.near_db = 15; lc.far_db = 20; lc.c_near_db = 15; lc.c_far_db = 20;
    lc.noise_a_dbm0 = lc.noise_c_dbm0 = -50;
    v32line_init(&L, &lc);
    v14_init(&dte);
    memset(&ac, 0, sizeof ac);
    ac.level = 3000; ac.modes = modes; ac.getbit = v14_getbit; ac.putbit = v14_putbit; ac.user = &dte;
    answer_init(&A, &ac);
    tel_dtmf_init(&dt);
    {
        char cmd[64];
        snprintf(cmd, sizeof cmd, "ATDT%s\r", number);
        say(cmd);
    }
    for (n = 0; n < MS(40000); n++) {
        int line = DIALOUT_LINE_PRESENT | (D.hook ? DIALOUT_LINE_OFFHOOK : 0);
        uint8_t tx = dialout_tick(&D, line, rx);
        int16_t lin = v90m_g711_decode(0, tx);
        if (!answered) {
            int k = tel_dtmf_rx(&dt, lin);
            if (k && nd < 31) digits[nd++] = (char)k;
            rx = D.hook ? dialtone(n) : 0;
            if (D.state == DIALOUT_CONNECTING) answered = 1;    /* the exchange puts the far end through */
            if (D.state == DIALOUT_IDLE && n > MS(100)) break;
        } else {
            rx = v32line_tick(&L, lin, peer, NULL);
            if (D.state == DIALOUT_ONLINE || D.state == DIALOUT_IDLE) break;
        }
    }
    digits[nd] = 0;
}

/* n samples more of the call in progress, the far end's DTE echoing what it gets when echo is set */
static void run(long samples, int echo)
{
    long n;
    int16_t rx = 0;
    for (n = 0; n < samples; n++) {
        int line = DIALOUT_LINE_PRESENT | (D.hook ? DIALOUT_LINE_OFFHOOK : 0);
        uint8_t tx = dialout_tick(&D, line, rx);
        rx = v32line_tick(&L, v90m_g711_decode(0, tx), peer, NULL);
        if (echo && n % 80 == 0) {
            uint8_t b[64]; int k = v14_read(&dte, b, sizeof b);
            if (k > 0) v14_write(&dte, b, k);
        }
    }
}

static void test_connect_and_data(void)
{
    char digits[32], want[64];
    uint8_t far[64]; int k;
    printf("  a V.34 answerer:\n");
    setup();
    say("ATE0V1\r");
    CHECK(strstr(host, "OK") != NULL);
    host_n = 0; host[0] = 0;
    say("ATI6\r");                                         /* no call yet */
    CHECK(strstr(host, "No call yet") != NULL);
    host_n = 0;
    call(V8_MOD_V34 | V8_MOD_V32 | V8_MOD_V22 | V8_MOD_V21, "0123456789*#", digits);
    printf("    digits heard: %s; to the host: %s\n", digits, host);
    CHECK(strcmp(digits, "0123456789*#") == 0);
    CHECK_EQ_I(D.state, DIALOUT_ONLINE);
    CHECK(strstr(host, "CONNECT ") != NULL);
    CHECK_EQ_I(dialout_dcd(&D), 1);
    CHECK_EQ_I(D.ds.modulation, V90M_CONN_V34);
    CHECK(strstr(host, "/V34\r\n") != NULL);             /* \V1, the default: the long form */
    /* data both ways; what the far DTE made of the training is not data */
    run(MS(500), 0);
    while (v14_read(&dte, far, sizeof far) > 0) ;
    host_n = 0; host[0] = 0;
    say("hello, board");
    run(MS(1500), 0);
    k = v14_read(&dte, far, sizeof far - 1);
    far[k > 0 ? k : 0] = 0;
    printf("    the far end got \"%s\" (%d octets)\n", (char *)far, k);
    CHECK(k == 12 && memcmp(far, "hello, board", 12) == 0);
    v14_write(&dte, (const uint8_t *)"welcome", 7);
    run(MS(1500), 0);
    CHECK(strstr(host, "welcome") != NULL);
    /* +++ with the guard time either side: commands, the call stays */
    host_n = 0; host[0] = 0;
    run(MS(1100), 0);
    say("+++");
    run(MS(1200), 0);
    CHECK_EQ_I(D.state, DIALOUT_ONLINE_CMD);
    CHECK(strstr(host, "OK") != NULL);
    CHECK_EQ_I(dialout_dcd(&D), 1);
    /* back on line, and again out */
    host_n = 0; host[0] = 0;
    say("AT\\V0O\r");                                      /* \V0: the rate alone */
    CHECK_EQ_I(D.state, DIALOUT_ONLINE);
    CHECK(strstr(host, "CONNECT") != NULL);
    CHECK(strchr(host, '/') == NULL);
    /* "+++" inside the data is data */
    say("a+++b");
    run(MS(1500), 0);
    CHECK_EQ_I(D.state, DIALOUT_ONLINE);
    run(MS(1100), 0);
    say("+++");
    run(MS(1200), 0);
    CHECK_EQ_I(D.state, DIALOUT_ONLINE_CMD);
    /* ATI6 in the call: this call so far, both rates, no end yet */
    host_n = 0; host[0] = 0;
    say("ATI6\r");
    printf("    ATI6 in the call:%s", host);
    snprintf(want, sizeof want, "Speed           %d/%d\r\n", D.ds.rx_bitrate, D.ds.bitrate);
    CHECK(D.ds.rx_bitrate > 0 && strstr(host, want) != NULL);            /* from / to the far end */
    CHECK(strstr(host, "Current call") != NULL);
    CHECK(strstr(host, "Chars sent") != NULL);
    CHECK(strstr(host, "Disconnect reason") == NULL);
    CHECK(strstr(host, "OK") != NULL);
    CHECK_EQ_I(D.state, DIALOUT_ONLINE_CMD);
    /* ATH: an orderly end, OK, on hook */
    host_n = 0; host[0] = 0;
    say("ATH\r");
    run(MS(6000), 0);
    printf("    after ATH: %s\n", host);
    CHECK_EQ_I(D.state, DIALOUT_IDLE);
    CHECK_EQ_I(D.hook, 0);
    CHECK(strstr(host, "OK") != NULL);
    CHECK_EQ_I(dialout_dcd(&D), 0);
    /* ATI6 after it: the last call, and why it ended */
    host_n = 0; host[0] = 0;
    say("ATI6\r");
    printf("    ATI6 after it:%s", host);
    CHECK(strstr(host, "Last call") != NULL);
    CHECK(strstr(host, "Modulation      V.34") != NULL);
    CHECK(strstr(host, "Disconnect reason is ") != NULL);
    CHECK(strstr(host, "SNR ") != NULL);

    /* its line of history: dialed by us, V.34, ended by ATH, its start-up */
    CHECK_EQ_I((int)D.calls_ended, 1);
    CHECK_EQ_I(D.call.outgoing, 1);
    CHECK_EQ_I(D.call.tel_result, ST_TEL_DIALED);
    CHECK(strcmp(D.call.dialed, "0123456789*#") == 0);
    CHECK_EQ_I(D.call.modulation, ST_MOD_V34);
    CHECK(D.call.down_bps >= 2400 && D.call.up_bps >= 2400);
    CHECK_EQ_I(D.call.end, ST_END_LOCAL);
    CHECK(D.call.duration_s >= 8);
    CHECK_EQ_I(D.call.neg.valid, 1);
    CHECK_EQ_I(D.call.neg.data_reached, 1);
    CHECK(D.call.neg.offered & (1u << ST_MOD_V34));
    CHECK(!(D.call.neg.offered & (1u << ST_MOD_V90)));     /* AT+MS: V.34 and below */
    CHECK(D.call.neg.n_events > 0);
    printf("    its line: %s down %u up %u, %u s, V.8 %s, JM %s, last on %s\n", D.call.dialed,
           (unsigned)D.call.down_bps, (unsigned)D.call.up_bps, (unsigned)D.call.duration_s,
           D.call.neg.used_v8 ? "yes" : "no", D.call.neg.far_menu ? "came" : "did not come", D.call.neg.trying);
}

static void test_far_hangs_up_and_dtr(void)
{
    char digits[32];
    printf("  a V.32bis answerer, then DTR:\n");
    setup();
    call(V8_MOD_V32 | V8_MOD_V22 | V8_MOD_V21, "5", digits);
    CHECK_EQ_I(D.state, DIALOUT_ONLINE);
    /* the host drops DTR (&D2): the call ends, on hook */
    host_n = 0; host[0] = 0;
    dialout_dtr(&D, 0);
    run(MS(6000), 0);
    CHECK_EQ_I(D.state, DIALOUT_IDLE);
    CHECK_EQ_I(D.hook, 0);
    /* with &D0 DTR is ignored */
    say("AT&D0\r");
    CHECK_EQ_I(D.dtr_mode, 0);
}

static void test_failures(void)
{
    long n;
    printf("  failures:\n");
    /* no dial tone */
    setup();
    say("ATDT123\r");
    for (n = 0; n < MS(6000) && D.state != DIALOUT_IDLE; n++) dialout_tick(&D, DIALOUT_LINE_PRESENT | DIALOUT_LINE_OFFHOOK, 0);
    CHECK_EQ_I(D.state, DIALOUT_IDLE); CHECK_EQ_I(D.hook, 0);
    CHECK(strstr(host, "NO DIALTONE") != NULL);
    CHECK_EQ_I((int)D.calls_ended, 0);          /* no modem ran: no line of history */
    /* no line at all */
    host_n = 0; host[0] = 0;
    say("ATDT123\r");
    for (n = 0; n < MS(2000) && D.state != DIALOUT_IDLE; n++) dialout_tick(&D, DIALOUT_LINE_OFFHOOK, 0);
    CHECK(n < MS(1500));
    CHECK(strstr(host, "NO DIALTONE") != NULL);
    /* nobody answers: NO CARRIER after S7 seconds */
    host_n = 0; host[0] = 0;
    say("ATS7=5DT1\r");
    for (n = 0; n < MS(20000) && D.state != DIALOUT_IDLE; n++)
        dialout_tick(&D, DIALOUT_LINE_PRESENT | DIALOUT_LINE_OFFHOOK, D.state == DIALOUT_DIALTONE ? dialtone(n) : 0);
    printf("    nobody answers: %s (%.1f s)\n", host, n / (double)FS);
    CHECK_EQ_I(D.state, DIALOUT_IDLE);
    CHECK(strstr(host, "NO CARRIER") != NULL);
    CHECK(n < MS(17000));
    CHECK_EQ_I((int)D.calls_ended, 1);
    CHECK(strcmp(D.call.dialed, "1") == 0);
    CHECK_EQ_I(D.call.end, ST_END_TRAIN_FAILED);
    CHECK_EQ_I(D.call.modulation, ST_MOD_NONE);
    CHECK_EQ_I(D.call.down_bps, 0);
    CHECK_EQ_I(D.call.neg.valid, 1); CHECK_EQ_I(D.call.neg.data_reached, 0);
    /* a key while dialling gives up */
    host_n = 0; host[0] = 0;
    say("ATDT1234567890\r");
    for (n = 0; n < MS(800); n++) dialout_tick(&D, DIALOUT_LINE_PRESENT | DIALOUT_LINE_OFFHOOK, dialtone(n));
    CHECK_EQ_I(D.state, DIALOUT_DIALING);
    say("x");
    for (n = 0; n < MS(100); n++) dialout_tick(&D, DIALOUT_LINE_PRESENT, 0);
    CHECK_EQ_I(D.state, DIALOUT_IDLE); CHECK_EQ_I(D.hook, 0);
    CHECK(strstr(host, "NO CARRIER") != NULL);
}

static void test_commands(void)
{
    setup();
    say("AT\r");
    CHECK(strcmp(host, "AT\r\n\r\nOK\r\n") == 0);
    host_n = 0; host[0] = 0;
    say("ATE0\r"); host_n = 0; host[0] = 0;
    say("ats7=30s7?\r");
    CHECK(strstr(host, "030") != NULL && strstr(host, "OK") != NULL);
    host_n = 0; host[0] = 0;
    say("ATV0\r");
    CHECK(strcmp(host, "0\r") == 0);
    host_n = 0; host[0] = 0;
    say("ATQX\r");                          /* X0 is taken; Q... */
    say("ATV1Q0J\r");
    CHECK(strstr(host, "ERROR") != NULL);
    host_n = 0; host[0] = 0;
    say("A/");                              /* the last line again */
    CHECK(strstr(host, "ERROR") != NULL);
    host_n = 0; host[0] = 0;
    say("AT&FE0\rATI3\r");
    CHECK(strstr(host, "HT813") != NULL);
    /* +MS: the modulation selection */
    host_n = 0; host[0] = 0;
    say("AT+MS?\r");
    CHECK(strstr(host, "+MS: V34") != NULL);
    host_n = 0; host[0] = 0;
    say("AT+MS=v34\r");
    CHECK(strstr(host, "OK") != NULL);
    CHECK_EQ_I((int)D.mods, (int)(V90M_MOD_V34 | V90M_MOD_V32BIS | V90M_MOD_V22 | V90M_MOD_V21));
    host_n = 0; host[0] = 0;
    say("AT+MS=V34,1,300,33600\r");         /* V.250's other fields: taken */
    CHECK(strstr(host, "OK") != NULL);
    host_n = 0; host[0] = 0;
    say("AT+MS=K56\r");
    CHECK(strstr(host, "ERROR") != NULL);
    say("AT+MS=V34\r");
    host_n = 0; host[0] = 0;
    say("ATO\r");                            /* no call to go back to */
    CHECK(strstr(host, "ERROR") != NULL);
    /* RING, and S0 answers */
    host_n = 0; host[0] = 0;
    {
        long n;
        for (n = 0; n < MS(1500); n++) dialout_tick(&D, DIALOUT_LINE_PRESENT | (n < MS(1000) ? DIALOUT_LINE_RINGING : 0), 0);
        CHECK(strstr(host, "RING") != NULL);
        CHECK_EQ_I(D.state, DIALOUT_IDLE);
        say("ATS0=2\r");
        for (n = 0; n < MS(1500); n++) dialout_tick(&D, DIALOUT_LINE_PRESENT | (n < MS(1000) ? DIALOUT_LINE_RINGING : 0), 0);
        CHECK_EQ_I(D.state, DIALOUT_CONNECTING);
        CHECK_EQ_I(D.hook, 1);
        CHECK_EQ_I(D.answering, 1);
    }
}

/* the line interface's offset out (dialout_dcblock): the HT813's Si3050
 * gives -20 on a quiet line, -190 with its 5 Hz high-pass */
static void test_dcblock(void)
{
    int64_t dc = 0;
    long n;
    double m = 0, p_in = 0, p_out = 0;
    int16_t v = 0;
    printf("  the line's DC out:\n");
    /* a quiet line at -20: nothing left within a second */
    for (n = 0; n < FS; n++) v = dialout_dcblock(&dc, -20);
    printf("    -20 for 1 s: %d\n", v);
    CHECK_EQ_I(v, 0);
    /* -190 under a 300 Hz tone: the mean goes, the tone stays */
    dc = 0;
    for (n = 0; n < 3 * FS; n++) {
        double x = 2000 * sin(2 * M_PI * 300 * n / FS);
        v = dialout_dcblock(&dc, (int16_t)lrint(x - 190));
        if (n >= 2 * FS) { m += v; p_in += x * x; p_out += (double)v * v; }
    }
    m /= FS;
    printf("    -190 under a 300 Hz tone, the third second: mean %.2f, the tone %.3f dB\n", m, 10 * log10(p_out / p_in));
    CHECK(fabs(m) < 1);
    CHECK(fabs(10 * log10(p_out / p_in)) < 0.01);
    /* full scale either way stays in range */
    dc = (int64_t)200 * 65536;
    CHECK_EQ_I(dialout_dcblock(&dc, -32768), -32768);
    dc = (int64_t)-200 * 65536;
    CHECK_EQ_I(dialout_dcblock(&dc, 32767), 32767);
}

int main(void)
{
    test_dcblock();
    test_commands();
    test_failures();
    test_connect_and_data();
    test_far_hangs_up_and_dtr();
    T_REPORT("dialout");
}
