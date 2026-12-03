/* A RADIUS client for the PPP logins (issue #36): an Access-Request (RFC
 * 2865) for each login a port's PPP hands over (ppp.h, check_cb), over UDP
 * to one server, its answer read in the daemon's loop and handed back.
 *
 *   PAP          User-Password, hidden as RFC 2865 5.2 has it
 *   CHAP-MD5     CHAP-Password and CHAP-Challenge (RFC 2865 5.3, 5.40)
 *   MS-CHAP v1   Microsoft's MS-CHAP-Challenge and MS-CHAP-Response (RFC
 *                2548); an accept may bring MS-CHAP-MPPE-Keys
 *   MS-CHAPv2    MS-CHAP-Challenge and MS-CHAP2-Response; an accept must
 *                bring MS-CHAP2-Success (the authenticator response for the
 *                caller), and may bring MS-MPPE-Send-Key and -Recv-Key
 *
 * Every request carries a Message-Authenticator (RFC 3579 3.2, HMAC-MD5),
 * first, as servers since the BlastRADIUS fixes want it; and NAS-Identifier
 * "v90d", NAS-IP-Address when the box knows its address, NAS-Port (the
 * telephone port), NAS-Port-Type Async, Service-Type Framed-User,
 * Framed-Protocol PPP and, when known, Called-Station-Id (the number
 * dialled). A reply counts only when its identifier, length, attributes,
 * Message-Authenticator (checked first; one is required unless the owner
 * turned that off for an old server: BlastRADIUS, CVE-2024-3596),
 * Response Authenticator and code are all
 * right; anything else is dropped as if it never came, and a reply that
 * never comes is sent again until the tries run out.
 *
 * The packet work is pure C99 (radius_build, radius_reply and the hiding
 * helpers, for the tests); the client (radius_t) owns one UDP socket
 * connected to the server, a request per port at a time, and is driven from
 * the daemon's loop (radius_poll). Nothing blocks, nothing is allocated.
 * Written for this project from the RFCs. */
#ifndef V90D_RADIUS_H
#define V90D_RADIUS_H
#include <stddef.h>
#include <stdint.h>
#include "ppp.h"

#define RADIUS_PORT        1812
#define RADIUS_MAX         4096  /* the longest packet (RFC 2865 section 3) */
#define RADIUS_REQ_MAX     512   /* the longest request we build */
#define RADIUS_SLOTS       4     /* requests in flight: a port has one at a time */
#define RADIUS_SECRET_MAX  64
#define RADIUS_PW_MAX      128   /* the longest User-Password (RFC 2865 5.2) */

/* codes */
#define RADIUS_ACCESS_REQUEST   1
#define RADIUS_ACCESS_ACCEPT    2
#define RADIUS_ACCESS_REJECT    3
#define RADIUS_ACCESS_CHALLENGE 11

/* what a request says besides the login */
typedef struct {
    const ppp_login_t *login;
    uint32_t    nas_ip;          /* NAS-IP-Address, host order; 0 = not sent */
    unsigned    nas_port;        /* NAS-Port: the telephone port, 1 or 2 */
    const char *called;          /* Called-Station-Id; NULL or "" = not sent */
} radius_req_t;

/* The verdict on a login (the same numbers as ppp_auth_done's) */
#define RADIUS_ACCEPT     PPP_LOGIN_ACCEPT
#define RADIUS_REJECT     PPP_LOGIN_REJECT
#define RADIUS_NO_ANSWER  PPP_LOGIN_NO_ANSWER
typedef struct {
    int      verdict;            /* RADIUS_* */
    int      code;               /* the reply's code, 0 when none came */
    int      no_success;         /* an MS-CHAPv2 Access-Accept without a usable
                                    MS-CHAP2-Success: counted as a reject */
    int      tries;              /* requests sent for this login */
    ppp_login_keys_t keys;       /* with an accept */
} radius_result_t;

/* ---- the packets (pure) ---- */

/* The Access-Request for q with identifier ident and Request
 * Authenticator ra (16 unpredictable octets) into out. Its length, or 0 if
 * it does not fit cap or the login cannot be sent (a password longer than
 * RADIUS_PW_MAX, a CHAP Value of the wrong length, an unknown method). */
size_t radius_build(uint8_t *out, size_t cap, uint8_t ident, const uint8_t ra[16],
                    const uint8_t *secret, size_t sl, const radius_req_t *q);
/* The reply pkt[0..n) to the request req (its identifier and Request
 * Authenticator) of a login by method (PPP_AUTH_*) whose CHAP Identifier
 * was chap_id: 0 and *r filled, or -1 when it is to be dropped (too short,
 * a length or an attribute out of bounds, another identifier, a code that
 * is no answer, a wrong Response Authenticator or Message-Authenticator,
 * or none of the latter with require_ma: the BlastRADIUS defence).
 * An Access-Challenge counts as a reject: we have no way to put it to the
 * caller (RFC 2865 4.4). */
int radius_reply(const uint8_t *pkt, size_t n, const uint8_t *req,
                 const uint8_t *secret, size_t sl, unsigned method, uint8_t chap_id,
                 int require_ma, radius_result_t *r);

/* HMAC-MD5 (RFC 2104), for the Message-Authenticator */
void radius_hmac_md5(const uint8_t *key, size_t kl, const uint8_t *d, size_t n, uint8_t out[16]);
/* RFC 2865 5.2: in[0..n) hidden with the secret and Request Authenticator
 * ra, zero-padded to a multiple of 16 (at least 16); the length, 0 if n is
 * over RADIUS_PW_MAX. radius_unhide undoes it in place of the same length
 * (a multiple of 16), as for RFC 2548's MS-CHAP-MPPE-Keys: -1 if n is not. */
size_t radius_hide(const uint8_t *in, size_t n, const uint8_t *secret, size_t sl,
                   const uint8_t ra[16], uint8_t *out);
int    radius_unhide(const uint8_t *in, size_t n, const uint8_t *secret, size_t sl,
                     const uint8_t ra[16], uint8_t *out);
/* RFC 2548 2.4.2 (MS-MPPE-Send-Key, -Recv-Key): the salt (2 octets, the
 * high bit set), then the key's length octet, the key and zero padding,
 * hidden with the secret, ra and the salt. radius_salt_hide gives the
 * attribute's string (its length, 0 if the key is over 240 octets);
 * radius_salt_unhide the key into key[0..cap) (its length, or -1 when the
 * string is malformed or the key would not fit). */
size_t radius_salt_hide(const uint8_t *key, size_t kl, const uint8_t *secret, size_t sl,
                        const uint8_t ra[16], uint16_t salt, uint8_t *out);
int    radius_salt_unhide(const uint8_t *in, size_t n, const uint8_t *secret, size_t sl,
                          const uint8_t ra[16], uint8_t *key, size_t cap);

/* ---- the client ---- */

/* the answer to a request of owner (radius_ask), or none in time */
typedef void (*radius_done_fn)(void *ctx, int owner, const radius_result_t *r);

typedef struct {
    int      used, owner, tries;
    uint32_t due;                /* when it is sent again or given up (ms) */
    unsigned method;
    uint8_t  chap_id;
    size_t   n;
    uint8_t  pkt[RADIUS_REQ_MAX];
} radius_slot_t;

typedef struct {
    int      fd;                 /* -1: off */
    uint32_t addr; uint16_t port;
    uint8_t  secret[RADIUS_SECRET_MAX]; size_t slen;
    uint32_t timeout_ms; int tries;
    int      require_ma;         /* a reply without a Message-Authenticator is dropped */
    uint8_t  next_id;
    radius_slot_t slot[RADIUS_SLOTS];
    radius_done_fn done; void *ctx;
    /* since radius_init: requests sent (resent ones too), replies taken,
     * datagrams dropped (late, forged, malformed) */
    uint32_t sent, taken, dropped;
} radius_t;

void radius_init(radius_t *r, radius_done_fn done, void *ctx);
/* The server (host-order address, UDP port), shared secret, the wait for an
 * answer and how many times a request is sent. A socket connected to the
 * server is opened, so that only its datagrams are read. Requests in flight
 * end at once as unanswered. 0, or -1 with errno when no socket could be
 * had (the client is then off: every radius_ask fails). require_ma: drop
 * a reply that has no Message-Authenticator (keep it on; off only for an
 * old server that cannot send one). */
int  radius_set(radius_t *r, uint32_t addr, uint16_t port, const uint8_t *secret, size_t sl,
                uint32_t timeout_ms, int tries, int require_ma);
/* Off: the socket closed, requests in flight end as unanswered. */
void radius_close(radius_t *r);
/* Send the login of q for owner (a port: its request in flight, if any, is
 * forgotten); ra is its Request Authenticator. 0, or -1 when it cannot be
 * sent at all (off, a login radius_build refuses): the caller decides then. */
int  radius_ask(radius_t *r, int owner, const radius_req_t *q, const uint8_t ra[16], uint32_t now_ms);
/* forget owner's request in flight, if any, without an answer */
void radius_cancel(radius_t *r, int owner);
/* Read what came, resend what is due, give up on what has had its tries.
 * Every few milliseconds. */
void radius_poll(radius_t *r, uint32_t now_ms);

#endif
