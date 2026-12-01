/* The dial-out modem in the daemon: the HT813's FXO line (/dev/v90fxo,
 * v90line.c) driven by dialout.h, and two TCP ports on the LAN where a host
 * reaches it: one raw (the octets as they are, as a COM-over-TCP bridge
 * sends them), one telnet with the Com Port Control Option (rfc2217.h), for
 * DTR, DCD and RI too. One host at a time on either; another that connects
 * meanwhile is told so and closed. Only on the LAN interface: a dial-up
 * caller of the box cannot reach it.
 * Daemon only. Ours; written for this project. */
#ifndef V90D_DIALSVC_H
#define V90D_DIALSVC_H
#include <stdint.h>
#include "dce.h"

#define DIALSVC_PORT     2217       /* telnet / RFC 2217, after the RFC (the bench shell is on 23) */
#define DIALSVC_RAW_PORT 2218       /* raw TCP */
/* Where the calling modem's echo canceller (12 ms long) starts: samples
 * from a codeword handed to the line until its echo can come back
 * (v90m_cfg.echo_delay). The line's driver says how long its own path is
 * (v90line: its pump and TDM FIFOs, 264 samples; the attribute
 * echo_delay of the device's parent, /sys/class/misc/<name>/device), and
 * the canceller starts there: the codec's own delay and the line's come
 * on top and fall inside it (the HT813's echo peaks at 294..295, its
 * first 1 % at 291, its last 1 % past 362). Left at 0 the canceller never
 * reached it and the receiver stopped near 30 dB SNR (V.34 19200 down,
 * V.90 cleared down in Phase 4: no CP fitted); placed, V.34 runs at 28800
 * both ways and V.90 connects. 0 when the driver does not say, and with
 * libv90modem before 0.7.8, which cannot take a delay over 203 samples
 * (its Phase 2 never sends the reversal it owes). */
#define DIALSVC_LIB_TAKES_DELAY (V90M_VERSION_MAJOR > 0 || V90M_VERSION_MINOR > 7 || \
                                 (V90M_VERSION_MINOR == 7 && V90M_VERSION_PATCH >= 8))

/* Open the FXO line and listen on the LAN interface: telnet / RFC 2217 on
 * port (0 = DIALSVC_PORT), raw on raw_port (0 = DIALSVC_RAW_PORT). base:
 * the modem settings (its echo_delay is set here, from the driver). 0, or
 * -1 (logged) when there is no such line. */
int  dialsvc_open(const char *dev, uint16_t port, uint16_t raw_port, const dce_cfg_t *base);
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
