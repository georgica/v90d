/* The dial-out modem in the daemon: the HT813's FXO line (/dev/v90fxo,
 * v90line.c) driven by dialout.h, and a TCP port on the LAN where a host
 * reaches it, telnet with the Com Port Control Option (rfc2217.h). One host
 * at a time; another that connects meanwhile is told so and closed. Only on
 * the LAN interface: a dial-up caller of the box cannot reach it.
 * Daemon only. Ours; written for this project. */
#ifndef V90D_DIALSVC_H
#define V90D_DIALSVC_H
#include <stdint.h>
#include "dce.h"

#define DIALSVC_PORT 2217           /* the TCP port, after the RFC (the bench shell is on 23) */
/* (Measured on the HT813, LINE cabled to its own PHONE jack: the echo of
 * what we send comes back 289..307 samples later, most of it at 295, the
 * driver's buffering. Telling the calling modem so through echo_delay
 * broke its Phase 2 timing, which takes that delay as half each way: the
 * echo is made small at the Si3050 instead.) */

/* Open the FXO line and listen on port (0 = DIALSVC_PORT) on the LAN
 * interface. base: the modem settings. 0, or -1 (logged) when there is no
 * such line. */
int  dialsvc_open(const char *dev, uint16_t port, const dce_cfg_t *base);
/* the line's descriptor for poll(), -1 when not open */
int  dialsvc_fd(void);
/* the line's block is due: read it, run the modem, answer it */
void dialsvc_block(void);
/* every block: the TCP side */
void dialsvc_poll(uint32_t now_ms);
void dialsvc_stop(void);
/* The line's polarity is reversed: negate what it gives. V.34 and below do
 * not mind; V.90's downstream is the server's codewords, sign and all.
 * Measured on the HT813 against its own FXS: the server's samples arrive
 * negated (4.6 dB down, flat to 3.4 kHz, 40-47 dB SNR). */
void dialsvc_invert(int on);
/* bring-up: record the next call on the line into path (dialsvc.c, capture) */
void dialsvc_capture(const char *path);

#endif
