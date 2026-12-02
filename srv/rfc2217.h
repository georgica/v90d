/* The server side of telnet (RFC 854) with the Com Port Control Option
 * (RFC 2217), for the dial-out modem (dialout.h): a host on the network
 * sees a modem on a serial port. A virtual serial port driver that speaks
 * RFC 2217 makes it a COM port; a plain telnet client gets the AT dialogue.
 *
 * What we do: WILL ECHO and WILL SGA (a telnet client goes to character
 * mode and leaves the echo to the modem's E setting), BINARY both ways,
 * and DO COM-PORT-OPTION when the client offers it. Of the client's com
 * port requests every one is answered as the RFC asks (its code + 100):
 * the line settings are taken and reported back but change nothing (the
 * line's rate is the modem's); DTR (SET-CONTROL 8 / 9) is passed on;
 * FLOWCONTROL-SUSPEND / RESUME stop and start what we send; the modem state
 * (DCD, RI; DSR and CTS always on) is sent as NOTIFY-MODEMSTATE whenever a
 * bit in the client's mask changes. Everything else is refused.
 *
 * Portable C99, no allocation, no globals. Ours; written for this project. */
#ifndef V90D_RFC2217_H
#define V90D_RFC2217_H
#include <stddef.h>
#include <stdint.h>

#define TN_IAC  255
#define TN_DONT 254
#define TN_DO   253
#define TN_WONT 252
#define TN_WILL 251
#define TN_SB   250
#define TN_SE   240
#define TN_BINARY 0
#define TN_ECHO   1
#define TN_SGA    3
#define TN_COMPORT 44

#define RFC2217_OPTS 45             /* options 0..44 are tracked */
#define RFC2217_SB_MAX 16
#define RFC2217_REPLY_MAX 64        /* the most one octet in can make us answer */

/* NOTIFY-MODEMSTATE bits */
#define RFC2217_MS_DCD   0x80
#define RFC2217_MS_RI    0x40
#define RFC2217_MS_DSR   0x20
#define RFC2217_MS_CTS   0x10
#define RFC2217_MS_DDCD  0x08
#define RFC2217_MS_TERI  0x04       /* RI went off */
#define RFC2217_MS_DDSR  0x02
#define RFC2217_MS_DCTS  0x01

typedef struct {
    int      st;                    /* where in a command we are */
    uint8_t  verb;
    uint8_t  sb[RFC2217_SB_MAX]; size_t sb_n; int sb_over;
    int      cr;                    /* the client's last data octet was a CR (and it is not binary) */
    uint8_t  us[RFC2217_OPTS], him[RFC2217_OPTS];   /* options in force: ours, the client's */
    uint8_t  asked_us[RFC2217_OPTS], asked_him[RFC2217_OPTS];   /* we asked, no answer yet */
    int      dtr, rts;              /* as the client set them (on until it says) */
    int      dtr_changed;           /* DTR changed since the owner last looked (rfc2217_dtr) */
    int      suspended;             /* FLOWCONTROL-SUSPEND: send no data until RESUME */
    uint32_t baud;
    uint8_t  datasize, parity, stopsize, flow;
    uint8_t  ms_mask, ls_mask;
    int      ms_sent; uint8_t ms_last;
} rfc2217_t;

void   rfc2217_init(rfc2217_t *t);
/* what to send as soon as the client has connected */
size_t rfc2217_hello(rfc2217_t *t, uint8_t *out, size_t cap);
/* n octets from the client: the data among them to data[0..*data_n) (room
 * for n), our answers to rep[0..*rep_n) (what does not fit in rep_cap is
 * dropped: give RFC2217_REPLY_MAX per octet to be sure). */
void   rfc2217_rx(rfc2217_t *t, const uint8_t *in, size_t n, uint8_t *data, size_t *data_n,
                  uint8_t *rep, size_t *rep_n, size_t rep_cap);
/* data for the client, IAC doubled: up to cap octets out; *taken of in used */
size_t rfc2217_tx(const uint8_t *in, size_t n, uint8_t *out, size_t cap, size_t *taken);
/* the modem's state: a NOTIFY-MODEMSTATE to send when the client takes the
 * com port option and a bit it asked for changed; else 0 octets */
size_t rfc2217_modemstate(rfc2217_t *t, int dcd, int ri, uint8_t *out, size_t cap);
/* DTR as the client set it; *changed = 1 once after each change */
int    rfc2217_dtr(rfc2217_t *t, int *changed);

#endif
