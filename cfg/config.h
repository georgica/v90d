/* v90d/cfg - configuration file format and loader.
 *
 * FILE FORMAT
 *
 * Plain ASCII text, one item per line, at most CFG_LINE_MAX characters per
 * line and CFG_FILE_MAX bytes per file. Line ends are LF or CR LF.
 *
 *   # comment            a line whose first non-blank character is # or ;
 *   [section]            opens a section: network, ppp, modem, modem2, line,
 *                        line2, status, log, system, services, dialout,
 *                        radius
 *   key = value          sets a key of the open section
 *
 * Blanks around section names, keys and values are ignored. There are no
 * trailing comments: everything after the = belongs to the value. Every key
 * may appear once, except `user` and `service`, which may appear up to CFG_MAX_USERS
 * and CFG_MAX_SERVICES times. Unknown sections, unknown keys, repeated keys and malformed values
 * are errors; nothing is silently ignored. A key that is absent keeps its
 * default (shown below).
 *
 *   [network]
 *   lan = dhcp                dhcp | static. With dhcp, address and netmask
 *                             are kept but not used.
 *   address = 192.168.1.2     LAN address of the box (static mode)
 *   netmask = 255.255.255.0   LAN netmask (static mode), contiguous, /1../30
 *   gateway = none            default route (static mode): an address in the
 *                             LAN's network, or `none`
 *   ppp_local = 10.64.64.1    our end of the PPP link
 *   ppp_peer = 10.64.64.2     address handed to the dial-in peer on port 1
 *   ppp_peer2 = 10.64.64.3    the same for port 2; a different address
 *   dns1 = 9.9.9.9            DNS servers offered in IPCP; `none` to omit
 *   dns2 = 1.1.1.1
 *   nat = on                  on | off: masquerade the peer behind the LAN
 *
 *   [ppp]
 *   auth = none               none | pap | chap. pap and chap need a user.
 *   mru = 1500                68..1500
 *   echo_interval = 30        seconds between LCP echo requests, 0 = off,
 *                             at most 3600; any frame from the caller
 *                             counts as an answer; none on a WebTV port
 *   compression = on          on | off: PPP compression (CCP) with callers
 *                             that ask for it, Deflate or MPPC
 *   (no encryption key since 0.14: a caller that asks for MPPE gets it
 *   when it logs in with MS-CHAPv2, which auth = chap offers first; any
 *   other is served in the clear. An older file's encryption and
 *   encryption2 lines are read and ignored.)
 *   user = NAME SECRET        one line per user. NAME is 1..63 octets,
 *                             SECRET 0..64 octets.
 *
 *   NAME and SECRET are either bare words (printable ASCII without blanks,
 *   double quote or backslash) or double-quoted strings. Inside quotes the
 *   escapes are \" \\ and \xHH (two hex digits, not 00), so any octet
 *   except NUL can be written. The bare word <redacted> is refused as a
 *   secret: it is what the redacted dump prints.
 *
 *   [modem]
 *   modulations = v90, v34, v32bis, v22bis, v22, v21
 *                             comma separated, no repeats; v32bis
 *                             covers V.32 as well
 *   max_downstream = 56000    bit/s, 300..56000
 *   max_upstream = 33600      bit/s, 300..48000; more than 33600 is only
 *                             reached with V.92 (v92 = on)
 *   tx_level = -12            transmit level in dBm0, -30..-6
 *   v42 = on                  on | off
 *   v42bis = on               on | off; on needs v42 = on
 *   v92 = on                  on | off: offer V.92 PCM upstream to callers
 *                             whose modem asks for it. Has an effect only
 *                             with v90 in modulations.
 *   x2 = off                  on | off (default off): offer x2 (U.S.
 *                             Robotics' 56k of 1997) to a caller whose modem
 *                             does it. Answering only, needs v34 in
 *                             modulations. May be on for both ports; the
 *                             daemon still serves only one heavy call (x2 or
 *                             k56) at a time (x2 data mode takes most of the
 *                             CPU).
 *   k56 = off                 on | off (default off): offer K56flex (the
 *                             1996 56k, experimental) to a caller whose modem
 *                             does it. Answering only, needs v34 in
 *                             modulations. Shares the one heavy call at a
 *                             time with x2.
 *   bell103 = on              on | off (default on): answer a caller that
 *                             starts as a Bell 103 modem (300 bit/s, no V.8)
 *   bell212a = on             on | off (default on): answer a Bell 212A
 *                             caller (1200 bit/s, after the Bell answer tone);
 *                             only with v22 or v22bis in modulations
 *   v23 = off                 on | off (default off): V.23 (1200 bit/s one
 *                             way, 75 the other; Minitel, Prestel), we send
 *                             the 1200. A caller without V.8 gets it only
 *                             after the V.22 and V.21 waits (some 28 s)
 *                             unless both are off. Experimental.
 *   mnp = off                 on | off (default off): MNP error control
 *                             (V.42 Annex A) for a caller that asks for it
 *                             with an LR; needs v42 = on
 *   hst = off                 on | off (default off): answer U.S. Robotics
 *                             HST callers (9600 and up one way, 450 or 300
 *                             back, MNP). Answering only, needs v42 = on;
 *                             turns MNP on for the call. Experimental.
 *   rings = 1                rings before answer, 1..10
 *   law = ulaw                ulaw | alaw
 *
 *   [line]
 *   number = any              the number callers must dial: 1..20 characters
 *                             from 0-9 * #, or `any` (every number connects)
 *   tones = us                us | eu: dial tone, ringback and busy cadences
 *   busy_chance = 0           0..100, percent of calls that get a busy signal
 *                             instead of an answer
 *   drop_mean = 0             0..10080, mean minutes of connect time before
 *                             the line drops at random, 0 = never
 *   session_limit = 0         0..10080 minutes, hard limit of one call,
 *                             0 = none
 *   idle_timeout = 0          0..10080 minutes without IP traffic before we
 *                             hang up, 0 = none
 *
 *   [modem2] and [line2]
 *   The box has two telephone ports. [modem] and [line] are port 1;
 *   [modem2] and [line2] take the same keys with the same defaults for
 *   port 2. Everything else (network, ppp with its users, status, log) is
 *   shared by both ports, except ppp_peer2, which gives
 *   port 2 its own PPP peer address.
 *
 *   [status]
 *   listen = lan              lan | off: HTTP status server on the LAN side
 *   port = 80                 1..65535
 *   admin_password = ""       0..64 octets, one bare word or quoted string
 *                             as for a user secret. Empty (also written as
 *                             nothing after the =): the settings page is
 *                             open to anyone on the LAN. Otherwise it asks
 *                             for user `admin` and this password.
 *
 *   [log]
 *   level = info              error | warn | info | debug
 *
 *   [services]
 *   Numbers that connect a caller straight to a service on the internet,
 *   on a port of any service: no PPP, the call carries octets.
 *   netstalgia = on           on | off: also answer the numbers of
 *                             Netstalgia's signed list of services, which
 *                             the box fetches once a day (srv/svc.h)
 *   service = NUMBER HOST:PORT MODE NAME
 *                             one line per number, up to CFG_MAX_SERVICES:
 *                             NUMBER is 3..15 digits as dialled (an 11-digit
 *                             one with a 1 in front also answers without
 *                             it, and the other way round); HOST is 1..63
 *                             of letters, digits, '.' and '-', not starting
 *                             with '-'; PORT 1..65535; MODE raw (the octets
 *                             both ways as they are) or telnet (the box
 *                             says "Calling NAME ..." and speaks telnet);
 *                             NAME is the rest of the line, 1..47 printable
 *                             ASCII characters. A number may not be one of
 *                             the box's own (1 800 227 3425, the 227 board
 *                             numbers) or a port's number, and is listed
 *                             once. The owner's numbers come before
 *                             Netstalgia's. The host may be on the LAN.
 *
 *   [dialout]
 *   The dial-out modem on the HT813's LINE (FXO) jack (srv/dialsvc.h): a
 *   computer on the network reaches it over TCP and finds a Hayes modem.
 *   Both ports are off until the owner turns them on. A box without an FXO
 *   keeps the section and ignores it.
 *   raw_port = 0              TCP port of the raw service (the octets as
 *                             they are), 1..65535; 0 = off
 *   rfc2217_port = 0          TCP port of telnet with the Com Port Control
 *                             Option (RFC 2217), 1..65535; 0 = off. Neither
 *                             may be the other's or the status port.
 *   The modem's own settings (modulations and the rest) are the host's, by
 *   AT commands.
 *
 *   [radius]
 *   The PPP logins checked by a RADIUS server (RFC 2865; srv/radius.h)
 *   before the user list: PAP, CHAP-MD5, MS-CHAP v1 and v2, MPPE keys from
 *   the server. The server is asked first; when it accepts, the caller is
 *   in. When it rejects, or does not answer within timeout x tries
 *   seconds, the users of [ppp] decide, so a user listed there can always
 *   log in. A WebTV port's built-in login is never asked about.
 *   enabled = off             on | off. on needs a server and a secret; it
 *                             also lets auth = pap | chap stand with no user
 *   server = none             the server's IPv4 address, or none
 *   port = 1812               1..65535
 *   secret = ""               the shared secret, 0..64 octets written as a
 *                             user secret is; redacted in a dump as the admin
 *                             password is
 *   timeout = 3               seconds for an answer, 1..10
 *   tries = 2                 times a request is sent, 1..5
 *   require_message_authenticator = on
 *                             on | off: drop a reply that has no
 *                             Message-Authenticator (RFC 3579), the defence
 *                             against BlastRADIUS (CVE-2024-3596). Keep it on;
 *                             off only for an old server that cannot send one
 *
 * Numbers are plain decimal without leading zeros. Addresses are dotted
 * quads without leading zeros.
 *
 * No allocation: cfg_t is a fixed-size struct owned by the caller. Loading
 * reads the file with blocking read() and is meant for start-up, before the
 * sample clock runs. Saving blocks too (write, fsync, rename). */
#ifndef V90D_CFG_CONFIG_H
#define V90D_CFG_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#define CFG_MAX_USERS   16
#define CFG_NAME_MAX    63     /* longest user name (same as PPP_NAME_MAX) */
#define CFG_SECRET_MAX  64     /* longest secret (same as PPP_SECRET_MAX) and
                                  longest admin password */
#define CFG_NUMBER_MAX  20     /* longest phone number */
#define CFG_MAX_SERVICES 16    /* [services] service lines */
#define CFG_SVC_NUMBER_MIN 3   /* a service's number: digits only */
#define CFG_SVC_NUMBER_MAX 15
#define CFG_SVC_HOST_MAX 63
#define CFG_SVC_NAME_MAX 47
#define CFG_RADIUS_PORT 1812   /* [radius] port's default */
#define CFG_PATH_MAX    255    /* longest path cfg_save takes */
#define CFG_LINE_MAX    640    /* longest line, without the line end */
#define CFG_FILE_MAX    16384  /* largest file cfg_load reads */
#define CFG_ERR_MAX     200    /* an error buffer of this size never truncates
                                  for file names up to 60 characters */
/* cfg_write output never exceeds these (including the NUL) */
#define CFG_TEXT_MAX          13312  /* with secrets */
#define CFG_TEXT_REDACTED_MAX 9216   /* secrets redacted */

/* return values */
#define CFG_OK        0
#define CFG_DEFAULTS  1     /* cfg_load: file does not exist, defaults used */
#define CFG_ERR      (-1)

/* modulation bits */
/* modulation bits, fastest first; the order of the list in the file */
#define CFG_MOD_V90     1u
#define CFG_MOD_V34     2u
#define CFG_MOD_V32BIS  4u     /* V.32bis and V.32 */
#define CFG_MOD_V22BIS  8u
#define CFG_MOD_V22    16u
#define CFG_MOD_V21    32u
#define CFG_MOD_ALL    63u
#define CFG_MOD_COUNT   6

enum { CFG_AUTH_NONE = 0, CFG_AUTH_PAP = 1, CFG_AUTH_CHAP = 2 }; /* = PPP_AUTH_* */
enum { CFG_LAW_ULAW = 0, CFG_LAW_ALAW = 1 };
enum { CFG_TONES_US = 0, CFG_TONES_EU = 1 };
/* service: what a caller on the port gets.
 *   internet   the Internet as it is
 *   archive    web, FTP and names go to the gateway on this box (arch/): the
 *              web as it was, from Protoweb
 *   dreamcast  for a Sega Dreamcast: the port's number and the PPP login as
 *              always, but no PPP compression and no V.92, the DNS servers
 *              of the game revival projects are handed out and the packets
 *              are mended on the way (srv/console.h). Not tried with a real
 *              console.
 *   saturn     two consoles that would telephone each other (the Sega
 *              Saturn's NetLink modem), joined over the network: what is
 *              dialled says who waits and who calls whom, the port's number
 *              and the PPP settings play no part, the call carries the
 *              octets of the game (srv/saturn.h). Not tried with a real
 *              console. */
enum { CFG_SERVICE_INTERNET = 0, CFG_SERVICE_ARCHIVE = 1, CFG_SERVICE_DREAMCAST = 2, CFG_SERVICE_SATURN = 3,
       CFG_SERVICE_WEBTV = 4,       /* a WebTV / MSN TV box: every call goes to its server (webtv_server; srv.h, srv_webtv) */
       CFG_SERVICE_COUNT = 5 };
enum { CFG_LISTEN_OFF = 0, CFG_LISTEN_LAN = 1 };
enum { CFG_LOG_ERROR = 0, CFG_LOG_WARN = 1, CFG_LOG_INFO = 2, CFG_LOG_DEBUG = 3 };

/* a number that connects straight to a service ([services], srv/svc.h) */
enum { CFG_SVC_RAW = 0, CFG_SVC_TELNET = 1 };
typedef struct {
    char     number[CFG_SVC_NUMBER_MAX + 1];
    char     host[CFG_SVC_HOST_MAX + 1];
    char     name[CFG_SVC_NAME_MAX + 1];
    uint16_t port;
    uint8_t  mode;              /* CFG_SVC_* */
} cfg_service_t;

typedef struct {
    char name[CFG_NAME_MAX + 1];      /* NUL terminated, never empty */
    char secret[CFG_SECRET_MAX + 1];  /* NUL terminated, may be empty */
} cfg_user_t;

/* what port 2 has of its own: [modem2], [line2] and ppp_peer2 */
typedef struct {
    uint32_t   ppp_peer;
    unsigned   modulations;
    int        max_down, max_up, tx_level, v42, v42bis, v92, x2, k56, rings, law;
    int        bell103, bell212a, v23, mnp, hst;
    char       line_number[CFG_NUMBER_MAX + 1];
    int        line_tones, busy_chance, drop_mean_min, session_limit_min, idle_timeout_min;
    int        service;
    int        dc_iwango;       /* 0/1, for the dreamcast service: the VPN that the IWANGO games' servers are behind (srv/main.c, OpenVPN) */
    int        sat_match;       /* 0/1, for the saturn service: pair players through the match server (srv/saturn.h); off = direct only */
    int        dc_now, dc_lan, dc_upnp;    /* 0/1, for the dreamcast service: report to Dreamcast Now; the console
                                            * as a host on the LAN; ask the router for the game ports (UPnP) */
} cfg_port_t;

#define CFG_PORTS 2

/* IPv4 addresses are in host byte order: 192.168.1.2 is 0xC0A80102. */
typedef struct {
    /* [network] */
    int        lan_dhcp;        /* 1 = DHCP client, 0 = static */
    uint32_t   lan_addr;
    uint32_t   lan_netmask;
    uint32_t   lan_gateway;     /* static mode; 0 = none */
    uint32_t   ppp_local;
    uint32_t   ppp_peer;
    uint32_t   dns[2];          /* 0 = none */
    int        nat;
    int        ipv6;            /* 1 = IPv6 on the LAN port (an address from router advertisements; #7) */
    int        dns_relay;       /* 1 = the callers' name server is the box (srv/dnsrelay.h), which asks
                                   dns[] (or the system's) and answers no IPv6 addresses; 0 = dns[] itself */
    /* [ppp] */
    int        auth;            /* CFG_AUTH_* */
    int        mru;
    int        echo_interval;   /* seconds, 0 = off */
    int        compression;     /* 1 = PPP compression (CCP: Deflate, MPPC) is negotiated */
    int        old_encryption;  /* read only: an older file had encryption or encryption2 = on
                                   (required), which 0.14 no longer offers; never written */
    int        n_users;
    cfg_user_t users[CFG_MAX_USERS];
    /* [modem] */
    unsigned   modulations;     /* CFG_MOD_* bits */
    int        max_down;        /* bit/s */
    int        max_up;          /* bit/s */
    int        tx_level;        /* dBm0 */
    int        v42;
    int        v42bis;
    int        v92;             /* 1 = offer V.92 PCM upstream to V.92 callers (needs v90 in modulations to matter) */
    int        x2;              /* 1 = offer x2 (U.S. Robotics' 56k of 1997) to callers whose modem does it (answering only, needs v34 in modulations; may be on for both ports, but the daemon serves one heavy call at a time) */
    int        k56;             /* 1 = offer K56flex (the 1996 56k, experimental) to callers whose modem does it (answering only, needs v34 in modulations; shares the one heavy call at a time with x2) */
    int        bell103;         /* 1 = answer Bell 103 callers (default 1) */
    int        bell212a;        /* 1 = answer Bell 212A callers (default 1; only with V.22 / V.22bis on) */
    int        v23;             /* 1 = offer V.23 (default 0, experimental) */
    int        mnp;             /* 1 = MNP error control for a caller's LR (default 0; needs v42) */
    int        hst;             /* 1 = answer HST callers (default 0, experimental; needs v42; MNP on for the call) */
    int        rings;
    int        law;             /* CFG_LAW_* */
    /* [line] */
    char       line_number[CFG_NUMBER_MAX + 1];  /* "" = any number connects */
    int        line_tones;      /* CFG_TONES_* */
    int        busy_chance;     /* percent, 0..100 */
    int        drop_mean_min;   /* minutes, 0 = never */
    int        session_limit_min;   /* minutes, 0 = none */
    int        idle_timeout_min;    /* minutes, 0 = none */
    int        service;         /* CFG_SERVICE_* */
    int        dc_iwango;       /* 0/1, for the dreamcast service: the VPN that the IWANGO games' servers are behind (srv/main.c, OpenVPN) */
    int        sat_match;       /* 0/1, for the saturn service: pair players through the match server (srv/saturn.h); off = direct only */
    int        dc_now, dc_lan, dc_upnp;    /* 0/1, for the dreamcast service: report to Dreamcast Now; the console
                                            * as a host on the LAN; ask the router for the game ports (UPnP) */
    /* [status] */
    int        status_listen;   /* CFG_LISTEN_* */
    int        status_port;
    char       admin_password[CFG_SECRET_MAX + 1];  /* "" = settings open */
    /* [log] */
    int        log_level;       /* CFG_LOG_* */
    /* [services] */
    int        svc_netstalgia;  /* 1 = answer the numbers of Netstalgia's list too */
    int        svc_menu;        /* 1 = the terminal menu on the Internet service (term/tmenu.h): a
                                   terminal program gets it, Dial-Up Networking still goes straight to PPP */
    int        webtv_server;    /* CFG_WTV_*: where a WebTV box's service goes (srv/webtv.h) */
    uint32_t   webtv_addr;      /* CFG_WTV_OTHER: the owner's server, host order */
    int        n_services;
    cfg_service_t services[CFG_MAX_SERVICES];
    /* [dialout] */
    int        do_raw_port;     /* 0 = off */
    int        do_rfc2217_port; /* 0 = off */
    /* [system] */
    int        update_check;    /* 1 = check GitHub daily for a newer release and offer it on the Firmware page; off = never phone home */
    /* [radius] */
    int        radius_on;       /* 1 = each PPP login goes to the RADIUS server first (srv/radius.h) */
    uint32_t   radius_addr;     /* the server, host order; 0 = none */
    int        radius_port;
    char       radius_secret[CFG_SECRET_MAX + 1];   /* the shared secret, "" = none */
    int        radius_timeout;  /* seconds to wait for an answer, 1..10 */
    int        radius_tries;    /* times a request is sent, 1..5 */
    int        radius_require_ma;   /* 1 = a reply without a Message-Authenticator is dropped (BlastRADIUS) */
    /* port 2; the [modem] and [line] fields above and ppp_peer are port 1 */
    cfg_port_t port2;
} cfg_t;

/* Fill *c with the defaults. Zeroes the whole struct first, so two configs
 * with equal settings compare equal with memcmp. */
void cfg_default(cfg_t *c);

/* Check ranges and cross-field rules of a config however it was built.
 * 0 if valid; CFG_ERR and a message in err otherwise. */
int cfg_validate(const cfg_t *c, char *err, size_t errsz);

/* Parse len bytes of config text. `name` is only used in messages. Starts
 * from the defaults. Returns CFG_OK, or CFG_ERR with err holding
 * "name:line: what is wrong" (or "name: what is wrong" for a rule broken by
 * defaults alone). On error *c holds the defaults, never a half-read file.
 * err may be NULL if errsz is 0. */
int cfg_parse(cfg_t *c, const char *name, const char *text, size_t len,
              char *err, size_t errsz);

/* Read and parse a file. A file that does not exist is not an error:
 * *c gets the defaults and CFG_DEFAULTS is returned. Any other failure
 * (unreadable, too large, invalid) returns CFG_ERR with a message. */
int cfg_load(cfg_t *c, const char *path, char *err, size_t errsz);

/* Write the effective config in canonical form: every key, fixed order,
 * loadable by cfg_parse when with_secrets is nonzero. With with_secrets 0
 * each user secret and a non-empty admin password are printed as
 * <redacted> (and the text is deliberately not loadable). Never writes more
 * than cap bytes, always NUL terminates when cap > 0. Returns the length
 * without the NUL, or -1 if cap is too small. */
int cfg_write(const cfg_t *c, int with_secrets, char *buf, size_t cap);

/* Store the config in a file so that a crash or power cut leaves either
 * the old file or the new one: the canonical text with secrets goes to
 * "<path>.tmp" (mode 0600), is synced, and is renamed over path. A config
 * that does not pass cfg_validate is not written. path is at most
 * CFG_PATH_MAX characters. Returns CFG_OK, or CFG_ERR with "path: what is
 * wrong" in err; the temporary is removed on failure and path is left as
 * it was. Blocks on the file system: not for the sample loop. */
int cfg_save(const cfg_t *c, const char *path, char *err, size_t errsz);

/* The configuration as one port's server wants it: *out is *c with, for
 * port 1 (the second port; port 0 is the first), the [modem2], [line2],
 * ppp_peer2 values in the fields of [modem], [line] and ppp_peer. */
void cfg_for_port(const cfg_t *c, int port, cfg_t *out);

/* One service, as the value of a service line ("NUMBER HOST:PORT MODE
 * NAME", blanks between the words, the name the rest), into *e. 0, or -1
 * and why in *why (a short phrase). Checks the form only, not the
 * numbers the box keeps for itself (cfg_svc_number_taken). */
int cfg_svc_parse(const char *v, size_t n, cfg_service_t *e, const char **why);
/* Does dialled call the service number listed? The same digits, or one of
 * them 11 digits with a 1 in front and the other the 10 behind it. */
int cfg_svc_number_match(const char *listed, const char *dialed);
/* Dialling so far: 2 = dialed calls listed (cfg_svc_number_match), 1 =
 * dialed begins a number that would, 0 = neither. */
int cfg_svc_number_begins(const char *listed, const char *dialed);
/* 1 if number is one the box answers by itself: 1 800 227 3425 and the
 * board numbers 227 + seven digits (srv/bbs.h), with or without a 1 */
int cfg_svc_number_taken(const char *number);

/* One dotted IPv4 address, nothing around it, into host byte order.
 * Returns 0, or -1 if v is not one. */
int cfg_parse_ip(const char *v, uint32_t *out);
/* [services] webtv_server: WebTV Redialed (followed by its name, srv/webtv.h),
 * HackTV's public minisrv, ZefieTV, or an IPv4 address of the owner's */
enum { CFG_WTV_REDIALED = 0, CFG_WTV_HACKTV = 1, CFG_WTV_ZEFIE = 2, CFG_WTV_OTHER = 3, CFG_WTV_COUNT = 4 };
#define CFG_WTV_REDIALED_ADDR 0x1F616496u  /* 31.97.100.150: WebTV Redialed until its name is looked up */
#define CFG_WTV_HACKTV_ADDR   0x47F479EAu  /* 71.244.121.234: HackTV Public Minisrv */
#define CFG_WTV_ZEFIE_ADDR    0xD87EE8ABu  /* 216.126.232.171: ZefieTV */
/* the server's fixed address, host order; 0 for WebTV Redialed (looked up) */
uint32_t cfg_webtv_fixed(const cfg_t *c);
/* 1 when the address can be a WebTV server: not 0/8, loopback, multicast
 * or above, nor one of the boxes' own old addresses (10.0.0.1, 10.0.0.2,
 * 10.0.128.1, 10.0.1.129: sent there, they would come back); an address on
 * the home network is fine */
int cfg_webtv_usable(uint32_t a);
/* the server's name, for the log and the pages ("Other" for an address) */
const char *cfg_webtv_name(int server);

#endif
