/* The RADIUS client (srv/radius.h): the packets against the RFCs' own
 * examples, hostile replies, and the client against a server on 127.0.0.1
 * (srv/test/radsrv.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test.h"
#include "radius.h"
#include "radsrv.h"

static void hex(const char *h, uint8_t *o, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned v = 0; sscanf(h + 2 * i, "%2x", &v); o[i] = (uint8_t)v;
    }
}

static const uint8_t SECRET[] = "xyzzy5461";
#define SL (sizeof SECRET - 1)

/* RFC 2104 section 2 and RFC 2202's MD5 cases */
static void test_hmac(void)
{
    uint8_t k[16], d[16], want[16];
    memset(k, 0x0b, 16);
    radius_hmac_md5(k, 16, (const uint8_t *)"Hi There", 8, d);
    hex("9294727a3638bb1c13f48ef8158bfc9d", want, 16);
    CHECK(memcmp(d, want, 16) == 0);
    radius_hmac_md5((const uint8_t *)"Jefe", 4, (const uint8_t *)"what do ya want for nothing?", 28, d);
    hex("750c783e6ab0b503eaa86e310a5db738", want, 16);
    CHECK(memcmp(d, want, 16) == 0);
    {   /* a key longer than a block is hashed first (RFC 2202 test 6) */
        uint8_t big[80];
        memset(big, 0xaa, sizeof big);
        radius_hmac_md5(big, 80, (const uint8_t *)"Test Using Larger Than Block-Size Key - Hash Key First", 54, d);
        hex("6b1ab7fe4bd7bf8f0b62e6ce61b9d0cd", want, 16);
        CHECK(memcmp(d, want, 16) == 0);
    }
}

/* RFC 2865 section 7.1: nemo's Access-Request, its User-Password, and the
 * Access-Accept with its Response Authenticator */
static const char rfc_req[] =
    "010000380f403f9473978057bd83d5cb98f4227a01066e656d6f02120dbe708d93d413ce3196e43f782a0aee"
    "0406c0a801100506 00000003";
static const char rfc_acc[] =
    "0200002686fe220e7624ba2a1005f6bf9b55e0b20606000000010f06000000000e06c0a80103";

static void test_rfc2865(void)
{
    uint8_t req[56], acc[38], hid[16], back[16];
    radius_result_t r;
    char clean[sizeof rfc_req];
    size_t i, k = 0;
    for (i = 0; rfc_req[i]; i++) if (rfc_req[i] != ' ') clean[k++] = rfc_req[i];
    clean[k] = 0;
    hex(clean, req, sizeof req);
    hex(rfc_acc, acc, sizeof acc);
    /* "arctangent" hidden with the request's authenticator */
    CHECK_EQ_I((int)radius_hide((const uint8_t *)"arctangent", 10, SECRET, SL, req + 4, hid), 16);
    CHECK(memcmp(hid, req + 28, 16) == 0);
    CHECK_EQ_I(radius_unhide(hid, 16, SECRET, SL, req + 4, back), 0);
    CHECK(memcmp(back, "arctangent\0\0\0\0\0\0", 16) == 0);
    /* the accept reads as one, and fails with a bit changed anywhere */
    /* the RFC's accept has no Message-Authenticator: dropped unless the
     * owner allows that (an old server), and then it reads as an accept */
    CHECK_EQ_I(radius_reply(acc, sizeof acc, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    CHECK_EQ_I(radius_reply(acc, sizeof acc, req, SECRET, SL, PPP_AUTH_PAP, 0, 0, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    CHECK_EQ_I(r.code, RADIUS_ACCESS_ACCEPT);
    for (i = 0; i < sizeof acc; i++) {
        if (i == 2 || i == 3) continue;     /* the length: covered below */
        acc[i] ^= 0x10;
        CHECK_EQ_I(radius_reply(acc, sizeof acc, req, SECRET, SL, PPP_AUTH_PAP, 0, 0, &r), -1);
        acc[i] ^= 0x10;
    }
    /* another secret, another request */
    CHECK_EQ_I(radius_reply(acc, sizeof acc, req, (const uint8_t *)"xyzzy5462", SL, PPP_AUTH_PAP, 0, 0, &r), -1);
    req[5] ^= 1;
    CHECK_EQ_I(radius_reply(acc, sizeof acc, req, SECRET, SL, PPP_AUTH_PAP, 0, 0, &r), -1);
    req[5] ^= 1;
    /* padding past the Length is not read; a Length past the datagram is no packet */
    {
        uint8_t pad[64];
        memcpy(pad, acc, sizeof acc); memset(pad + sizeof acc, 0xee, sizeof pad - sizeof acc);
        CHECK_EQ_I(radius_reply(pad, sizeof pad, req, SECRET, SL, PPP_AUTH_PAP, 0, 0, &r), 0);
        CHECK_EQ_I(radius_reply(acc, sizeof acc - 1, req, SECRET, SL, PPP_AUTH_PAP, 0, 0, &r), -1);
        CHECK_EQ_I(radius_reply(acc, 19, req, SECRET, SL, PPP_AUTH_PAP, 0, 0, &r), -1);
    }
    /* the password hiding over more than one block, and its bound */
    {
        uint8_t pw[RADIUS_PW_MAX + 1], h[RADIUS_PW_MAX], b2[RADIUS_PW_MAX];
        for (i = 0; i < sizeof pw; i++) pw[i] = (uint8_t)(i * 7 + 1);
        CHECK_EQ_I((int)radius_hide(pw, 33, SECRET, SL, req + 4, h), 48);
        CHECK_EQ_I(radius_unhide(h, 48, SECRET, SL, req + 4, b2), 0);
        CHECK(memcmp(b2, pw, 33) == 0 && b2[33] == 0 && b2[47] == 0);
        CHECK_EQ_I((int)radius_hide(pw, RADIUS_PW_MAX, SECRET, SL, req + 4, h), RADIUS_PW_MAX);
        CHECK_EQ_I((int)radius_hide(pw, RADIUS_PW_MAX + 1, SECRET, SL, req + 4, h), 0);
        CHECK_EQ_I((int)radius_hide(pw, 0, SECRET, SL, req + 4, h), 16);
        CHECK_EQ_I(radius_unhide(h, 15, SECRET, SL, req + 4, b2), -1);
    }
}

/* RFC 2548 2.4.2: the salted key, there and back; a wrong authenticator
 * or salt gives another key, a bad length none */
static void test_salt(void)
{
    uint8_t ra[16], key[16], s[64], back[240];
    int i, kl;
    for (i = 0; i < 16; i++) { ra[i] = (uint8_t)(0xa0 + i); key[i] = (uint8_t)(i * 13 + 5); }
    CHECK_EQ_I((int)radius_salt_hide(key, 16, SECRET, SL, ra, 0x0123, s), 34);
    CHECK(s[0] & 0x80);                         /* the salt's high bit */
    kl = radius_salt_unhide(s, 34, SECRET, SL, ra, back, sizeof back);
    CHECK_EQ_I(kl, 16);
    CHECK(memcmp(back, key, 16) == 0);
    ra[3] ^= 1;
    kl = radius_salt_unhide(s, 34, SECRET, SL, ra, back, sizeof back);
    CHECK(kl != 16 || memcmp(back, key, 16) != 0);
    ra[3] ^= 1;
    s[1] ^= 1;
    kl = radius_salt_unhide(s, 34, SECRET, SL, ra, back, sizeof back);
    CHECK(kl != 16 || memcmp(back, key, 16) != 0);
    s[1] ^= 1;
    CHECK_EQ_I(radius_salt_unhide(s, 33, SECRET, SL, ra, back, sizeof back), -1);
    CHECK_EQ_I(radius_salt_unhide(s, 2, SECRET, SL, ra, back, sizeof back), -1);
    CHECK_EQ_I(radius_salt_unhide(s, 34, SECRET, SL, ra, back, 8), -1);    /* would not fit */
    /* a longer key spans blocks */
    {
        uint8_t k2[40], s2[64];
        for (i = 0; i < 40; i++) k2[i] = (uint8_t)(255 - i);
        CHECK_EQ_I((int)radius_salt_hide(k2, 40, SECRET, SL, ra, 0x7fff, s2), 50);
        CHECK_EQ_I(radius_salt_unhide(s2, 50, SECRET, SL, ra, back, sizeof back), 40);
        CHECK(memcmp(back, k2, 40) == 0);
    }
}

static const radsrv_user_t users[] = { { "zed", "elsewhere" }, { "nemo", "arctangent" } };

/* a request for this login, as the client builds it, with its own checks */
static size_t mk_req(uint8_t *out, const ppp_login_t *l, uint8_t id, const uint8_t ra[16], const char *called)
{
    radius_req_t q;
    q.login = l; q.nas_ip = 0xC0A80102u; q.nas_port = 2; q.called = called;
    return radius_build(out, RADIUS_REQ_MAX, id, ra, SECRET, SL, &q);
}

static void test_build(void)
{
    uint8_t ra[16], req[RADIUS_REQ_MAX], c[RADIUS_REQ_MAX], d[16];
    ppp_login_t l;
    size_t n, vl;
    const uint8_t *v;
    int i;

    for (i = 0; i < 16; i++) ra[i] = (uint8_t)(i * 17);
    memset(&l, 0, sizeof l);
    l.method = PPP_AUTH_PAP; l.id = 9;
    l.user = (const uint8_t *)"nemo"; l.ulen = 4;
    l.value = (const uint8_t *)"arctangent"; l.vlen = 10;
    n = mk_req(req, &l, 42, ra, "5551234");
    CHECK(n > 20);
    CHECK_EQ_I(req[0], 1); CHECK_EQ_I(req[1], 42);
    CHECK_EQ_I((int)(((size_t)req[2] << 8) | req[3]), (int)n);
    CHECK(memcmp(req + 4, ra, 16) == 0);
    /* the Message-Authenticator first, and right */
    CHECK_EQ_I(req[20], 80); CHECK_EQ_I(req[21], 18);
    memcpy(c, req, n); memset(c + 22, 0, 16);
    radius_hmac_md5(SECRET, SL, c, n, d);
    CHECK(memcmp(d, req + 22, 16) == 0);
    v = radsrv_attr(req, n, 1, 0, &vl);
    CHECK(v && vl == 4 && memcmp(v, "nemo", 4) == 0);
    v = radsrv_attr(req, n, 2, 0, &vl);
    CHECK(v && vl == 16);
    if (v) {
        uint8_t back[16];
        radius_unhide(v, 16, SECRET, SL, ra, back);
        CHECK(memcmp(back, "arctangent", 10) == 0);
    }
    v = radsrv_attr(req, n, 4, 0, &vl);  CHECK(v && vl == 4 && v[0] == 192 && v[3] == 2);
    v = radsrv_attr(req, n, 32, 0, &vl); CHECK(v && vl == 4 && memcmp(v, "v90d", 4) == 0);
    v = radsrv_attr(req, n, 5, 0, &vl);  CHECK(v && vl == 4 && v[3] == 2);
    v = radsrv_attr(req, n, 61, 0, &vl); CHECK(v && vl == 4 && v[3] == 0);
    v = radsrv_attr(req, n, 6, 0, &vl);  CHECK(v && vl == 4 && v[3] == 2);
    v = radsrv_attr(req, n, 7, 0, &vl);  CHECK(v && vl == 4 && v[3] == 1);
    v = radsrv_attr(req, n, 30, 0, &vl); CHECK(v && vl == 7 && memcmp(v, "5551234", 7) == 0);
    /* no address, no number: neither attribute */
    {
        radius_req_t q; q.login = &l; q.nas_ip = 0; q.nas_port = 1; q.called = "";
        n = radius_build(req, sizeof req, 1, ra, SECRET, SL, &q);
        CHECK(n > 20 && !radsrv_attr(req, n, 4, 0, &vl) && !radsrv_attr(req, n, 30, 0, &vl));
        CHECK(radsrv_attr(req, n, 32, 0, &vl) != NULL);
    }
    /* what cannot be sent */
    {
        uint8_t big[RADIUS_PW_MAX + 1];
        memset(big, 'x', sizeof big);
        l.value = big; l.vlen = sizeof big;
        CHECK_EQ_I((int)mk_req(req, &l, 1, ra, NULL), 0);
        l.vlen = 10; l.ulen = 0;
        CHECK_EQ_I((int)mk_req(req, &l, 1, ra, NULL), 0);
        l.ulen = 4; l.method = PPP_AUTH_CHAP; l.vlen = 15; l.clen = 16; l.challenge = ra;
        CHECK_EQ_I((int)mk_req(req, &l, 1, ra, NULL), 0);
        l.method = PPP_AUTH_MSCHAPV2; l.vlen = 49; l.clen = 8;
        CHECK_EQ_I((int)mk_req(req, &l, 1, ra, NULL), 0);
        l.method = 99;
        CHECK_EQ_I((int)mk_req(req, &l, 1, ra, NULL), 0);
        CHECK_EQ_I((int)radius_build(req, 30, 1, ra, SECRET, SL, &(radius_req_t){ &l, 0, 1, NULL }), 0);
    }
}

/* each method through the codec against the test server's answers */
static void test_methods(void)
{
    radsrv_t f;
    uint8_t ra[16], req[RADIUS_REQ_MAX], rep[RADIUS_MAX], chal[16], val[49], h[16];
    static const uint8_t peer[16] = { 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 6 };
    ppp_login_t l;
    radius_result_t r;
    size_t n, m;
    int i;

    memset(&f, 0, sizeof f);
    f.secret = (const char *)SECRET; f.users = users; f.n_users = 2;
    for (i = 0; i < 16; i++) { ra[i] = (uint8_t)(0x31 * i + 7); chal[i] = (uint8_t)(0x5a ^ i); }
    memset(&l, 0, sizeof l);
    l.user = (const uint8_t *)"zed"; l.ulen = 3;

    /* PAP: right and wrong */
    l.method = PPP_AUTH_PAP; l.value = (const uint8_t *)"elsewhere"; l.vlen = 9;
    n = mk_req(req, &l, 3, ra, NULL);
    m = radsrv_answer(&f, req, n, rep);
    CHECK_EQ_I(f.bad_ma, 0);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    l.value = (const uint8_t *)"elsewhera";
    n = mk_req(req, &l, 4, ra, NULL);
    m = radsrv_answer(&f, req, n, rep);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_REJECT); CHECK_EQ_I(r.code, RADIUS_ACCESS_REJECT);
    /* an answer to another request (its identifier) is not ours */
    req[1]++;
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), -1);

    /* CHAP-MD5 */
    l.method = PPP_AUTH_CHAP; l.id = 0x77; l.challenge = chal; l.clen = 16;
    {
        ppp_md5_t md;
        ppp_md5_init(&md); ppp_md5_update(&md, &l.id, 1); ppp_md5_update(&md, (const uint8_t *)"elsewhere", 9);
        ppp_md5_update(&md, chal, 16); ppp_md5_final(&md, val);
    }
    l.value = val; l.vlen = 16;
    n = mk_req(req, &l, 5, ra, NULL);
    m = radsrv_answer(&f, req, n, rep);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    CHECK_EQ_I(r.keys.has_keys, 0);
    val[3] ^= 1;
    n = mk_req(req, &l, 6, ra, NULL);
    m = radsrv_answer(&f, req, n, rep);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_REJECT);

    /* MS-CHAPv2: the Success and the keys, as the user table would make them */
    l.method = PPP_AUTH_MSCHAPV2; l.id = 0x21;
    memcpy(val, peer, 16); memset(val + 16, 0, 8);
    ppp_mschap2_nt_response(chal, peer, l.user, 3, (const uint8_t *)"elsewhere", 9, val + 24);
    val[48] = 0;
    l.value = val; l.vlen = 49;
    n = mk_req(req, &l, 7, ra, NULL);
    m = radsrv_answer(&f, req, n, rep);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    CHECK_EQ_I(r.keys.has_resp, 1);
    CHECK_EQ_I(r.keys.has_keys, 1);
    {
        uint8_t want[42], s[16], rv[16];
        ppp_mschap2_auth_response((const uint8_t *)"elsewhere", 9, val + 24, peer, chal, l.user, 3, want);
        CHECK(memcmp(r.keys.auth_resp, want, 42) == 0);
        ppp_mppe_master_keys((const uint8_t *)"elsewhere", 9, val + 24, 16, s, rv);
        CHECK(memcmp(r.keys.send, s, 16) == 0 && memcmp(r.keys.recv, rv, 16) == 0);
    }
    /* the Success for another CHAP identifier is not taken: counted as a reject */
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, (uint8_t)(l.id + 1), 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_REJECT); CHECK_EQ_I(r.no_success, 1);
    /* an accept without the Success is no use for MS-CHAPv2 */
    f.no_success = 1;
    m = radsrv_answer(&f, req, n, rep);
    f.no_success = 0;
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_REJECT); CHECK_EQ_I(r.no_success, 1);
    /* without the keys: accepted, but no MPPE */
    f.no_keys = 1;
    m = radsrv_answer(&f, req, n, rep);
    f.no_keys = 0;
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT); CHECK_EQ_I(r.keys.has_keys, 0);
    /* without a Message-Authenticator: dropped (BlastRADIUS), unless the
     * owner allowed it for an old server */
    f.no_ma = 1;
    m = radsrv_answer(&f, req, n, rep);
    f.no_ma = 0;
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), -1);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 0, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    /* the request as the server sees it: MS-CHAP2-Response is Ident,
     * Flags 0, the peer challenge, 8 zeros, the NT-Response */
    {
        size_t vl;
        const uint8_t *v = radsrv_attr(req, n, 26, 25, &vl);
        CHECK(v && vl == 50 && v[0] == 0x21 && v[1] == 0 && memcmp(v + 2, peer, 16) == 0 && memcmp(v + 26, val + 24, 24) == 0);
        v = radsrv_attr(req, n, 26, 11, &vl);
        CHECK(v && vl == 16 && memcmp(v, chal, 16) == 0);
    }

    /* MS-CHAP v1: the NT hash's hash and the LAN Manager key */
    l.method = PPP_AUTH_MSCHAPV1; l.id = 0x13; l.clen = 8;
    memset(val, 0, sizeof val);
    ppp_lm_password_hash((const uint8_t *)"elsewhere", 9, h);
    ppp_mschap1_response(chal, h, val);
    ppp_nt_password_hash((const uint8_t *)"elsewhere", 9, h);
    ppp_mschap1_response(chal, h, val + 24);
    val[48] = 1;
    n = mk_req(req, &l, 8, ra, NULL);
    m = radsrv_answer(&f, req, n, rep);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    CHECK_EQ_I(r.keys.has_keys, 1);
    {
        uint8_t hh[16], lm[16];
        ppp_md4(h, 16, hh);
        ppp_lm_password_hash((const uint8_t *)"elsewhere", 9, lm);
        CHECK(memcmp(r.keys.nt_key, hh, 16) == 0 && memcmp(r.keys.lm_key, lm, 8) == 0);
    }
    /* an Access-Challenge is a reject to us */
    f.mode = RADSRV_CHALLENGE;
    m = radsrv_answer(&f, req, n, rep);
    f.mode = RADSRV_ANSWER;
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, l.method, l.id, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_REJECT); CHECK_EQ_I(r.code, RADIUS_ACCESS_CHALLENGE);
}

/* A reply put together by hand: code, the attributes, sealed with or
 * without a Message-Authenticator first */
static size_t seal_reply(uint8_t *o, int code, const uint8_t *req, const uint8_t *attrs, size_t an, int with_ma)
{
    size_t n = 20, ma = 0;
    o[0] = (uint8_t)code; o[1] = req[1];
    if (with_ma) { static const uint8_t z[16]; ma = n + 2; radsrv_put(o, &n, 80, z, 16); }
    if (an) memcpy(o + n, attrs, an);
    n += an;
    radsrv_seal(o, n, ma, req, (const char *)SECRET);
    return n;
}

static void test_hostile(void)
{
    uint8_t ra[16], req[RADIUS_REQ_MAX], rep[RADIUS_MAX];
    ppp_login_t l;
    radius_result_t r;
    size_t n, m;
    int i;

    for (i = 0; i < 16; i++) ra[i] = (uint8_t)(i + 100);
    memset(&l, 0, sizeof l);
    l.method = PPP_AUTH_PAP; l.user = (const uint8_t *)"nemo"; l.ulen = 4;
    l.value = (const uint8_t *)"arctangent"; l.vlen = 10;
    n = mk_req(req, &l, 77, ra, NULL);
    CHECK(n > 0);

    /* well formed, with and without a Message-Authenticator */
    m = seal_reply(rep, 2, req, (const uint8_t *)"\x12\x05" "hi\x00", 5, 1);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), 0);
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    m = seal_reply(rep, 2, req, (const uint8_t *)"\x12\x05" "hi\x00", 5, 0);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);   /* required by default */
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 0, &r), 0);    /* an old server allowed */
    CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    /* attributes out of bounds, though the authenticator fits them */
    m = seal_reply(rep, 2, req, (const uint8_t *)"\x12\x09hi", 4, 1);     /* past the end */
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    m = seal_reply(rep, 2, req, (const uint8_t *)"\x12\x01hi", 4, 1);     /* shorter than its header */
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    m = seal_reply(rep, 2, req, (const uint8_t *)"\x12\x00", 2, 0);       /* zero: would loop */
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    m = seal_reply(rep, 2, req, (const uint8_t *)"\x12", 1, 0);           /* half a header */
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    /* two Message-Authenticators, or one of the wrong length */
    {
        uint8_t a[18]; memset(a, 0, sizeof a); a[0] = 80; a[1] = 18;
        m = seal_reply(rep, 2, req, a, 18, 1);
        CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
        a[1] = 17;
        m = seal_reply(rep, 2, req, a, 17, 0);
        CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    }
    /* a Message-Authenticator that is wrong while the Response
     * Authenticator is right (the server's fault, or a forgery) */
    m = seal_reply(rep, 2, req, NULL, 0, 1);
    rep[22] ^= 1;
    {   /* re-seal the Response Authenticator over the broken one */
        ppp_md5_t md;
        memcpy(rep + 4, req + 4, 16);
        ppp_md5_init(&md); ppp_md5_update(&md, rep, m); ppp_md5_update(&md, SECRET, SL); ppp_md5_final(&md, rep + 4);
    }
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 0, &r), -1);   /* a bad one: always */
    /* codes that answer nothing */
    m = seal_reply(rep, 1, req, NULL, 0, 1);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    m = seal_reply(rep, 4, req, NULL, 0, 1);
    CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_PAP, 0, 1, &r), -1);
    /* a Microsoft attribute whose own lengths are wrong: walked no further,
     * never read out of bounds; an MS-CHAPv2 accept without a Success */
    {
        static const uint8_t bad[] = { 26, 12, 0, 0, 1, 0x37, 26, 200, 1, 'S', '=', 'x',
                                       26, 9, 0, 0, 1, 0x37, 16, 1, 0,
                                       26, 8, 0, 0, 1, 0x37, 17, 0 };
        m = seal_reply(rep, 2, req, bad, sizeof bad, 1);
        CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_MSCHAPV2, 1, 1, &r), 0);
        CHECK_EQ_I(r.verdict, RADIUS_REJECT); CHECK_EQ_I(r.no_success, 1); CHECK_EQ_I(r.keys.has_keys, 0);
    }
    /* a Success with no hex in it */
    {
        uint8_t a[6 + 2 + 43];
        a[0] = 26; a[1] = sizeof a; a[2] = 0; a[3] = 0; a[4] = 1; a[5] = 0x37; a[6] = 26; a[7] = 45;
        a[8] = 1; memcpy(a + 9, "S=", 2); memset(a + 11, 'G', 40);
        m = seal_reply(rep, 2, req, a, sizeof a, 1);
        CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_MSCHAPV2, 1, 1, &r), 0);
        CHECK_EQ_I(r.verdict, RADIUS_REJECT);
        memset(a + 11, 'a', 40);
        m = seal_reply(rep, 2, req, a, sizeof a, 1);
        CHECK_EQ_I(radius_reply(rep, m, req, SECRET, SL, PPP_AUTH_MSCHAPV2, 1, 1, &r), 0);
        CHECK_EQ_I(r.verdict, RADIUS_ACCEPT);
    }
    /* random noise, and random damage to a good reply: never taken */
    srand(7);
    m = seal_reply(rep, 2, req, (const uint8_t *)"\x12\x05" "hi\x00", 5, 1);
    for (i = 0; i < 20000; i++) {
        uint8_t z[RADIUS_MAX];
        size_t zn = (size_t)(rand() % 120), k;
        if (i % 2) {
            for (k = 0; k < zn; k++) z[k] = (uint8_t)rand();
            if (zn > 3) { z[1] = req[1]; z[0] = (uint8_t)(2 + rand() % 2); }
        } else {
            memcpy(z, rep, m); zn = m;
            for (k = 0; k < 1 + (size_t)(rand() % 3); k++) z[rand() % m] ^= (uint8_t)(1 + rand() % 255);
            if (memcmp(z, rep, m) == 0) continue;
        }
        if (radius_reply(z, zn, req, SECRET, SL, PPP_AUTH_MSCHAPV2, 1, 1, &r) == 0) {
            CHECK(0);
            break;
        }
    }
}

/* the client against the server on 127.0.0.1 */
static int done_n, done_owner;
static radius_result_t done_r;
static void on_done(void *ctx, int owner, const radius_result_t *r)
{
    (void)ctx;
    done_n++; done_owner = owner; done_r = *r;
}

static void test_client(void)
{
    radsrv_t f;
    radius_t c;
    radius_req_t q;
    ppp_login_t l;
    uint8_t ra[16];
    uint32_t now = 0xfffff000u;         /* the clock wraps on the way */
    int i;

    memset(&f, 0, sizeof f);
    f.secret = (const char *)SECRET; f.users = users; f.n_users = 2;
    CHECK_EQ_I(radsrv_open(&f), 0);
    radius_init(&c, on_done, NULL);
    memset(&l, 0, sizeof l);
    l.method = PPP_AUTH_PAP; l.user = (const uint8_t *)"nemo"; l.ulen = 4;
    l.value = (const uint8_t *)"arctangent"; l.vlen = 10;
    q.login = &l; q.nas_ip = 0; q.nas_port = 1; q.called = "5551234";
    for (i = 0; i < 16; i++) ra[i] = (uint8_t)(i * 3);
    /* off: nothing can be asked */
    CHECK_EQ_I(radius_ask(&c, 0, &q, ra, now), -1);
    CHECK_EQ_I(radius_set(&c, 0x7f000001u, f.port, SECRET, SL, 3000, 2, 1), 0);

    /* answered */
    CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), 0);
    radsrv_poll(&f);
    CHECK_EQ_I(f.seen, 1);
    CHECK_EQ_I(f.bad_ma, 0);
    radius_poll(&c, now += 10);
    CHECK_EQ_I(done_n, 1); CHECK_EQ_I(done_owner, 1);
    CHECK_EQ_I(done_r.verdict, RADIUS_ACCEPT); CHECK_EQ_I(done_r.tries, 1);

    /* rejected */
    l.value = (const uint8_t *)"arctangenT";
    CHECK_EQ_I(radius_ask(&c, 0, &q, ra, now), 0);
    radsrv_poll(&f);
    radius_poll(&c, now += 10);
    CHECK_EQ_I(done_n, 2); CHECK_EQ_I(done_owner, 0);
    CHECK_EQ_I(done_r.verdict, RADIUS_REJECT);

    /* not answered: sent again after the timeout, given up after the tries */
    f.mode = RADSRV_SILENT;
    CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), 0);
    radsrv_poll(&f);
    CHECK_EQ_I(f.seen, 3);
    radius_poll(&c, now += 2990);
    radsrv_poll(&f);
    CHECK_EQ_I(f.seen, 3); CHECK_EQ_I(done_n, 2);
    radius_poll(&c, now += 10);             /* 3 s: again, the same packet */
    {
        uint8_t first[RADIUS_MAX]; size_t fn = f.last_n;
        memcpy(first, f.last, fn);
        radsrv_poll(&f);
        CHECK_EQ_I(f.seen, 4);
        CHECK(f.last_n == fn && memcmp(f.last, first, fn) == 0);
    }
    radius_poll(&c, now += 2999);
    CHECK_EQ_I(done_n, 2);
    radius_poll(&c, now += 1);              /* 6 s: given up */
    CHECK_EQ_I(done_n, 3); CHECK_EQ_I(done_owner, 1);
    CHECK_EQ_I(done_r.verdict, RADIUS_NO_ANSWER); CHECK_EQ_I(done_r.tries, 2);
    radsrv_poll(&f);
    CHECK_EQ_I(f.seen, 4);

    /* the second try answered */
    CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), 0);
    radsrv_poll(&f);                        /* the first, lost */
    f.mode = RADSRV_ANSWER;
    radius_poll(&c, now += 3000);
    radsrv_poll(&f);
    radius_poll(&c, now += 10);
    CHECK_EQ_I(done_n, 4); CHECK_EQ_I(done_r.verdict, RADIUS_REJECT); CHECK_EQ_I(done_r.tries, 2);

    /* a port's new login replaces its old one: the old answer is dropped */
    l.value = (const uint8_t *)"arctangent";
    CHECK_EQ_I(radius_ask(&c, 0, &q, ra, now), 0);
    CHECK_EQ_I(radius_ask(&c, 0, &q, ra, now), 0);
    radsrv_poll(&f);
    radius_poll(&c, now += 10);
    CHECK_EQ_I(done_n, 5); CHECK_EQ_I(done_r.verdict, RADIUS_ACCEPT);
    CHECK_EQ_I(c.dropped, 1);
    /* both ports at once, and a cancel */
    CHECK_EQ_I(radius_ask(&c, 0, &q, ra, now), 0);
    CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), 0);
    radius_cancel(&c, 0);
    radsrv_poll(&f);
    radius_poll(&c, now += 10);
    CHECK_EQ_I(done_n, 6); CHECK_EQ_I(done_owner, 1);
    radius_poll(&c, now += 10000);
    CHECK_EQ_I(done_n, 6);

    /* a forged answer (another secret) is dropped; the request runs on */
    {
        radsrv_t g = f;
        g.secret = "not-the-secret";
        CHECK_EQ_I(radius_ask(&c, 0, &q, ra, now), 0);
        {
            uint8_t qq[RADIUS_MAX], o[RADIUS_MAX];
            struct sockaddr_in from; socklen_t fl = sizeof from;
            ssize_t k = recvfrom(f.fd, qq, sizeof qq, 0, (struct sockaddr *)&from, &fl);
            size_t on;
            CHECK(k > 0);
            on = radsrv_answer(&g, qq, (size_t)k, o);
            CHECK(sendto(f.fd, o, on, 0, (struct sockaddr *)&from, fl) == (ssize_t)on);
            radius_poll(&c, now += 10);
            CHECK_EQ_I(done_n, 6);
            CHECK_EQ_I(c.dropped, 3);
            on = radsrv_answer(&f, qq, (size_t)k, o);
            CHECK(sendto(f.fd, o, on, 0, (struct sockaddr *)&from, fl) == (ssize_t)on);
            radius_poll(&c, now += 10);
            CHECK_EQ_I(done_n, 7); CHECK_EQ_I(done_r.verdict, RADIUS_ACCEPT);
        }
    }

    /* the settings again as they are: a request in flight goes on; changed:
     * it ends as unanswered, at once */
    CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), 0);
    CHECK_EQ_I(radius_set(&c, 0x7f000001u, f.port, SECRET, SL, 3000, 2, 1), 0);
    CHECK_EQ_I(done_n, 7);
    CHECK_EQ_I(radius_set(&c, 0x7f000001u, f.port, SECRET, SL, 2000, 2, 1), 0);
    CHECK_EQ_I(done_n, 8); CHECK_EQ_I(done_r.verdict, RADIUS_NO_ANSWER);
    radsrv_poll(&f);
    CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), 0);
    radius_close(&c);
    CHECK_EQ_I(done_n, 9); CHECK_EQ_I(done_r.verdict, RADIUS_NO_ANSWER);
    CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), -1);

    /* a server that answers without a Message-Authenticator: its answers
     * are dropped, so the login runs out its tries (the local list then);
     * taken only once the owner allows it for an old server */
    {
        uint32_t d0;
        radsrv_poll(&f);                    /* (what the last test left) */
        f.no_ma = 1;
        CHECK_EQ_I(radius_set(&c, 0x7f000001u, f.port, SECRET, SL, 1000, 2, 1), 0);
        d0 = c.dropped;
        CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), 0);
        radsrv_poll(&f);
        radius_poll(&c, now += 10);
        CHECK_EQ_I(done_n, 9); CHECK_EQ_I((int)(c.dropped - d0), 1);
        radius_poll(&c, now += 1000);
        radsrv_poll(&f);
        radius_poll(&c, now += 10);
        CHECK_EQ_I((int)(c.dropped - d0), 2);
        radius_poll(&c, now += 1000);
        CHECK_EQ_I(done_n, 10); CHECK_EQ_I(done_r.verdict, RADIUS_NO_ANSWER);
        CHECK_EQ_I(radius_set(&c, 0x7f000001u, f.port, SECRET, SL, 1000, 2, 0), 0);
        CHECK_EQ_I(radius_ask(&c, 1, &q, ra, now), 0);
        radsrv_poll(&f);
        radius_poll(&c, now += 10);
        CHECK_EQ_I(done_n, 11); CHECK_EQ_I(done_r.verdict, RADIUS_ACCEPT);
        f.no_ma = 0;
        radius_close(&c);
    }
    close(f.fd);
}

int main(void)
{
    test_hmac();
    test_rfc2865();
    test_salt();
    test_build();
    test_methods();
    test_hostile();
    test_client();
    T_REPORT("radius");
}
