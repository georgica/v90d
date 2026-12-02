/* The telnet server with the Com Port Control Option (rfc2217.h). */
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "rfc2217.h"

static rfc2217_t T;
static uint8_t data[256], rep[1024];
static size_t dn, rn;

static void feed(const uint8_t *in, size_t n) { rfc2217_rx(&T, in, n, data, &dn, rep, &rn, sizeof rep); }
#define FEED(...) do { static const uint8_t m_[] = { __VA_ARGS__ }; feed(m_, sizeof m_); } while (0)
#define SAME(p, n, ...) do { static const uint8_t w_[] = { __VA_ARGS__ }; CHECK_EQ_I((int)(n), (int)sizeof w_); \
    CHECK((n) == sizeof w_ && memcmp((p), w_, sizeof w_) == 0); } while (0)

static void test_hello_and_negotiation(void)
{
    uint8_t h[32];
    size_t n;
    rfc2217_init(&T);
    n = rfc2217_hello(&T, h, sizeof h);
    SAME(h, n, 255, 251, 1, 255, 251, 3, 255, 251, 0, 255, 253, 3, 255, 253, 0);
    /* the answers to our own questions get no answer */
    FEED(255, 253, 1, 255, 253, 3, 255, 251, 3, 255, 251, 0, 255, 253, 0);
    CHECK_EQ_I((int)rn, 0); CHECK_EQ_I((int)dn, 0);
    CHECK_EQ_I(T.us[TN_ECHO], 1); CHECK_EQ_I(T.him[TN_BINARY], 1);
    /* the client offers the com port option: DO it, once */
    FEED(255, 251, 44);
    SAME(rep, rn, 255, 253, 44);
    FEED(255, 251, 44);
    CHECK_EQ_I((int)rn, 0);
    /* what we do not do is refused */
    FEED(255, 253, 24, 255, 251, 31);
    SAME(rep, rn, 255, 252, 24, 255, 254, 31);
    /* a DONT of one of ours: WONT, then quiet */
    FEED(255, 254, 1);
    SAME(rep, rn, 255, 252, 1);
    FEED(255, 254, 1);
    CHECK_EQ_I((int)rn, 0);
}

static void test_data(void)
{
    rfc2217_init(&T);
    /* NVT: CR NUL is a CR; CR LF stays; IAC IAC is one 255 */
    FEED('A', 'T', '\r', 0, 'x', '\r', '\n', 255, 255, 'y');
    SAME(data, dn, 'A', 'T', '\r', 'x', '\r', '\n', 255, 'y');
    /* a binary client's CR NUL is two octets */
    T.him[TN_BINARY] = 1;
    FEED('\r', 0);
    SAME(data, dn, '\r', 0);
    /* commands split across reads */
    rfc2217_init(&T);
    FEED('a', 255); SAME(data, dn, 'a');
    FEED(253); FEED(1, 'b');
    SAME(data, dn, 'b');
    SAME(rep, rn, 255, 251, 1);
}

static void test_tx(void)
{
    static const uint8_t in[] = { 1, 255, 2 };
    uint8_t out[8]; size_t taken, n;
    n = rfc2217_tx(in, 3, out, sizeof out, &taken);
    SAME(out, n, 1, 255, 255, 2); CHECK_EQ_I((int)taken, 3);
    n = rfc2217_tx(in, 3, out, 2, &taken);         /* no room for the doubled IAC: it waits */
    SAME(out, n, 1); CHECK_EQ_I((int)taken, 1);
}

static void test_comport(void)
{
    int ch;
    rfc2217_init(&T);
    /* not agreed yet: com port requests are ignored */
    FEED(255, 250, 44, 1, 0, 0, 0, 0, 255, 240);
    CHECK_EQ_I((int)rn, 0);
    FEED(255, 251, 44);
    /* SET-BAUDRATE 9600, and a query */
    FEED(255, 250, 44, 1, 0, 0, 0x25, 0x80, 255, 240);
    SAME(rep, rn, 255, 250, 44, 101, 0, 0, 0x25, 0x80, 255, 240);
    FEED(255, 250, 44, 1, 0, 0, 0, 0, 255, 240);
    SAME(rep, rn, 255, 250, 44, 101, 0, 0, 0x25, 0x80, 255, 240);
    /* data size, parity, stop size */
    FEED(255, 250, 44, 2, 7, 255, 240);
    SAME(rep, rn, 255, 250, 44, 102, 7, 255, 240);
    /* DTR off, on; a query */
    CHECK_EQ_I(rfc2217_dtr(&T, &ch), 1); CHECK_EQ_I(ch, 0);
    FEED(255, 250, 44, 5, 9, 255, 240);
    SAME(rep, rn, 255, 250, 44, 105, 9, 255, 240);
    CHECK_EQ_I(rfc2217_dtr(&T, &ch), 0); CHECK_EQ_I(ch, 1);
    CHECK_EQ_I(rfc2217_dtr(&T, &ch), 0); CHECK_EQ_I(ch, 0);
    FEED(255, 250, 44, 5, 7, 255, 240);
    SAME(rep, rn, 255, 250, 44, 105, 9, 255, 240);
    FEED(255, 250, 44, 5, 8, 255, 240);
    CHECK_EQ_I(rfc2217_dtr(&T, &ch), 1); CHECK_EQ_I(ch, 1);
    /* a baud rate with an IAC in it comes doubled, and goes back doubled */
    FEED(255, 250, 44, 1, 0, 0, 255, 255, 0, 255, 240);
    SAME(rep, rn, 255, 250, 44, 101, 0, 0, 255, 255, 0, 255, 240);
    /* suspend and resume: no answer */
    FEED(255, 250, 44, 8, 255, 240);
    CHECK_EQ_I(T.suspended, 1); CHECK_EQ_I((int)rn, 0);
    FEED(255, 250, 44, 9, 255, 240);
    CHECK_EQ_I(T.suspended, 0);
    /* purge, signature */
    FEED(255, 250, 44, 12, 3, 255, 240);
    SAME(rep, rn, 255, 250, 44, 112, 3, 255, 240);
    FEED(255, 250, 44, 0, 255, 240);
    CHECK((int)rn > 6 && rep[3] == 100 && memcmp(rep + 4, "v90d", 4) == 0);
    /* data around a subnegotiation is data */
    FEED('x', 255, 250, 44, 12, 1, 255, 240, 'y');
    SAME(data, dn, 'x', 'y');
}

static void test_modemstate(void)
{
    uint8_t o[16]; size_t n;
    rfc2217_init(&T);
    CHECK_EQ_I((int)rfc2217_modemstate(&T, 0, 0, o, sizeof o), 0);     /* no com port option */
    FEED(255, 251, 44);
    n = rfc2217_modemstate(&T, 0, 0, o, sizeof o);
    SAME(o, n, 255, 250, 44, 107, 0x30, 255, 240);                    /* the first: DSR, CTS */
    CHECK_EQ_I((int)rfc2217_modemstate(&T, 0, 0, o, sizeof o), 0);     /* nothing changed */
    n = rfc2217_modemstate(&T, 1, 0, o, sizeof o);
    SAME(o, n, 255, 250, 44, 107, 0xB8, 255, 240);                    /* DCD and its delta */
    n = rfc2217_modemstate(&T, 1, 1, o, sizeof o);
    SAME(o, n, 255, 250, 44, 107, 0xF0, 255, 240);                    /* RI on: no delta bit for it */
    n = rfc2217_modemstate(&T, 1, 0, o, sizeof o);
    SAME(o, n, 255, 250, 44, 107, 0xB4, 255, 240);                    /* RI off: trailing edge */
    /* the client's mask: only DCD */
    FEED(255, 250, 44, 11, 0x88, 255, 240);
    SAME(rep, rn, 255, 250, 44, 111, 0x88, 255, 240);
    n = rfc2217_modemstate(&T, 1, 0, o, sizeof o);                    /* the mask was new: sent again */
    SAME(o, n, 255, 250, 44, 107, 0x80, 255, 240);
    CHECK_EQ_I((int)rfc2217_modemstate(&T, 1, 1, o, sizeof o), 0);     /* RI is not in the mask */
    n = rfc2217_modemstate(&T, 0, 1, o, sizeof o);
    SAME(o, n, 255, 250, 44, 107, 0x08, 255, 240);
}

int main(void)
{
    test_hello_and_negotiation();
    test_data();
    test_tx();
    test_comport();
    test_modemstate();
    T_REPORT("rfc2217");
}
