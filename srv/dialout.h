/* A Hayes-style modem on an FXO line (the HT813's LINE jack): the box as the
 * customer's modem, not the ISP's.
 *
 *     the host (a terminal or dial-up program, over TCP: raw, or rfc2217.h)
 *         <-> AT commands, result codes, then data
 *     dialout (this): call progress, dialling, the call
 *         <-> the call (dce/): libv90modem's calling modem (or answering,
 *             ATA), V.42 as negotiated, octets with no PPP (dce raw mode)
 *     the FXO line: hook, 16-bit linear samples in, G.711 codewords out
 *
 * The commands are the common Hayes set: A, D (T and P both dial DTMF;
 * ',' pauses S8 seconds; W waits for dial tone; other letters ignored),
 * E, H, I (I6: the call's link diagnostics), L, M, O, Q, S (Sn=v, Sn?),
 * V, X, Z, &C, &D, &F, &K, &S, &W (accepted), A/ (the last line again),
 * +MS=V92|V90|V34|V32B|V22B|V21
 * (V.250's modulation selection: that one and those below it, as far as
 * the base configuration allows; +MS? tells; the default is V34: see
 * dialout.c, defaults). "+++" with a guard time of S12
 * fiftieths of a second either side goes from data back to commands. \V1
 * (the default) gives the single-line "CONNECT 49333/ARQ/V90/LAPM/V42BIS"
 * (no ARQ and LAPM without V.42), \V0 "CONNECT 49333" alone. With
 * &D2 (the default) the host dropping DTR hangs up; &D0 ignores it.
 *
 * The calling modem offers what the owner's base configuration allows
 * (dce_cfg_t.modulations; dce's calling role is V.34, V.32bis, V.22bis,
 * V.22 and V.21 so far). The line is analogue at our end: an answering
 * call (ATA) cannot be V.90.
 *
 * dialout_tick() once per 8 kHz sample is the only clock. Portable C99,
 * integer only, no allocation, no globals. A dialout_t holds a whole call
 * object (dce_t, about 160 kB): make it static. Ours; written for this
 * project. */
#ifndef V90D_DIALOUT_H
#define V90D_DIALOUT_H
#include <stddef.h>
#include <stdint.h>
#include "dce.h"
#include "status.h"

/* the line's status bits, as the FXO driver gives them (v90line.c) */
#define DIALOUT_LINE_OFFHOOK  0x01
#define DIALOUT_LINE_RINGING  0x02
#define DIALOUT_LINE_PRESENT  0x04

#define DIALOUT_CMD_MAX   64        /* one command line */
#define DIALOUT_TXQ       4096      /* octets from the host waiting for the line */
#define DIALOUT_NUM_MAX   40

typedef void (*dialout_out_fn)(void *ctx, const uint8_t *oct, size_t n);
typedef void (*dialout_log_fn)(void *ctx, const char *msg);

enum {
    DIALOUT_IDLE = 0,           /* on hook, commands */
    DIALOUT_DIALTONE,           /* off hook, waiting for dial tone */
    DIALOUT_DIALING,
    DIALOUT_CONNECTING,         /* the modem is starting */
    DIALOUT_ONLINE,             /* data */
    DIALOUT_ONLINE_CMD,         /* the call is up, commands (after +++) */
    DIALOUT_HANGUP              /* ending the call */
};

typedef struct {
    dce_t       dce;
    dce_cfg_t   base;           /* the owner's modem settings */
    dce_status_t ds;
    dialout_out_fn out; dialout_log_fn log; void *ctx;
    int         state;
    int         hook;           /* what the line should do: 1 off hook */
    int         in_call;        /* the call object is running */
    int         answering;      /* this call was ATA */
    int         gave_up;        /* the call was given up (a key, no carrier in time): NO CARRIER at its end */
    int         silent;         /* no result codes until the call has ended (the host has gone) */
    /* the command line */
    char        cmd[DIALOUT_CMD_MAX + 1], last[DIALOUT_CMD_MAX + 1];
    size_t      cmd_n;
    int         at;             /* 0 nothing, 1 'A' seen, 2 "AT" (or "A/") */
    int         echo, verbose, quiet, dtr_mode;
    int         detail;         /* AT\V: 1 the long CONNECT (modulation, V.42), 0 the rate alone */
    uint8_t     s[40];          /* S registers */
    unsigned    mods;           /* AT+MS: the modulations offered, within base's (V90M_MOD_*) */
    /* dialling */
    char        num[DIALOUT_NUM_MAX + 1];
    size_t      ni;
    uint32_t    st_n;           /* samples in the current state or step */
    int         step;           /* within dialling: 0 tone, 1 gap, 2 pause, 3 wait for dial tone */
    int         f1, f2;         /* the tone being sent, Hz */
    uint32_t    ph1, ph2;
    int64_t     pow;            /* received power, this 10 ms */
    int         pow_n, heard_ms;    /* samples in pow; ms of dial tone heard running */
    uint32_t    deadline;       /* samples left for this state */
    /* data */
    uint8_t     txq[DIALOUT_TXQ]; size_t tx_head, tx_n;
    int         plus;           /* '+' of an escape seen */
    uint32_t    idle_n;         /* samples since the host's last octet */
    uint32_t    plus_n;         /* samples since the third '+' */
    int         rate;           /* the CONNECT rate */
    unsigned long chars_tx, chars_rx;   /* the host's octets to / from the line, this call (ATI6) */
    int         snr_db10;       /* the call's last SNR, 0.1 dB; -1 none (ATI6) */
    int         ec_seen, comp_seen; /* the call had LAPM; its compression: 0 none, 1 V.42bis, 2 V.44
                                   (ATI6: the status forgets both when the link closes) */
    /* ringing */
    int         ring_was, rings;
    uint32_t    ring_quiet;     /* samples since the line last rang */
    int64_t     dc;             /* the line's DC, Q16 (dialout_dcblock) */
    /* the calls: one line of history as each ends (its start_time is 0:
     * dialout has no clock; the owner sets it) */
    unsigned    offered;        /* V90M_MOD_*: what this call's modem offered */
    uint32_t    calls_ended;    /* counts up as each call ends: call is new */
    st_call_t   call;
} dialout_t;

/* The A/D's offset out of a received sample, before anything hears it: a
 * one pole high-pass at 0.62 Hz (2^-11 a sample), state *dc (Q16, 0 to
 * start), settled within a second of a change. A phone line passes
 * nothing near DC, so whatever DC the samples have is the line
 * interface's own: the HT813's Si3050 gives some -20 (-190, drifting, with
 * its 5 Hz receive high-pass in place of the 200 Hz one), and a V.90
 * receiver, whose equaliser has a large gain near DC to undo the line's
 * high-passes, turns that into a constant error that no tap takes out
 * (V.90 at 30666 bit/s at best on that line; 37333 to 42666 without it). */
int16_t dialout_dcblock(int64_t *dc, int16_t rx);
/* base: the modem settings (modulations, law, levels, V.42); dialout sets
 * originate, raw_rx and its context per call. out: octets for the host.
 * log (may be NULL): one line per event worth a log. */
void    dialout_init(dialout_t *d, const dce_cfg_t *base, dialout_out_fn out, dialout_log_fn log, void *ctx);
/* Octets from the host. Returns how many were taken: in data mode only as
 * many as the queue has room for (dialout_room); the rest later. */
size_t  dialout_host(dialout_t *d, const uint8_t *in, size_t n);
size_t  dialout_room(const dialout_t *d);
/* One sample: the line's status bits (DIALOUT_LINE_*) and the sample
 * received (16-bit, on the G.711 tables' scale); returns the codeword to
 * send (mu-law or A-law as base.alaw). d->hook says what the hook should be. */
uint8_t dialout_tick(dialout_t *d, int line, int16_t rx);
/* the host's DTR (RFC 2217 SET-CONTROL; a host that never says is on) */
void    dialout_dtr(dialout_t *d, int on);
/* the host went away: hang up, and the settings back to the defaults */
void    dialout_host_gone(dialout_t *d);
/* carrier, for the host's DCD */
int     dialout_dcd(const dialout_t *d);
/* the line rings now, for the host's RI */
int     dialout_ri(const dialout_t *d);

#endif
