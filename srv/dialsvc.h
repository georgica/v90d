/* The dial-out modem in the daemon: the HT813's FXO line (/dev/v90fxo,
 * v90line.c) driven by dialout.h, and two TCP ports where a host on the
 * network reaches it: one raw (the octets as they are, as a COM-over-TCP
 * bridge sends them), one telnet with the Com Port Control Option
 * (rfc2217.h), for DTR, DCD and RI too. Each is off until the owner gives
 * it a port (Modem (FXO), cfg [dialout]). One host at a time on either;
 * another that connects meanwhile is told so and closed. Only on the
 * Ethernet: a dial-up caller of the box cannot reach it.
 * Daemon only. Ours; written for this project. */
#ifndef V90D_DIALSVC_H
#define V90D_DIALSVC_H
#include <stdint.h>
#include "dce.h"
#include "config.h"
#include "status.h"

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

/* Open the FXO line. base: the modem settings (its echo_delay is set
 * here, from the driver). No TCP port is open until dialsvc_apply. 0, or
 * -1 (logged) when there is no such line. */
int  dialsvc_open(const char *dev, const dce_cfg_t *base);
/* The owner's settings ([dialout]), at start and whenever they change:
 * the TCP ports open and close at once (a host already connected stays
 * until it leaves). The modem's own settings (modulations and the rest)
 * are the host's, by AT commands. Nothing without an open line. */
void dialsvc_apply(const cfg_t *c);
/* The dial-out modem's calls, each as it ended, with its negotiation log
 * (for the page of calls; httpd_status_fxo). Empty until dialsvc_open. */
const status_t *dialsvc_status(void);
/* the line is off hook or a call is under way (no flash writes now) */
int  dialsvc_in_use(void);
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
