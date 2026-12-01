/* The FXO port of the HT813: a Silicon Labs Si3050 voice DAA (system side)
 * with its line-side part (the unit reads line-side ID 3), on the line's
 * SPI bus with the same control octets as the ProSLIC (0x60 read, 0x20
 * write: proslic.h, ps_bus). Found on chip select 1 of the HT813, its reset
 * on EGPIO18 (BOARDS.md, "The HT813").
 *
 * What it does here: probe, the general set-up, a country's line
 * termination and hybrid (daa_cfg.country), ring validation, 16-bit linear PCM at a start
 * count, the line side powered; then hook switch and line status. Ring
 * cadence and caller ID are left for later.
 *
 * Written for this project from the Si3050 data sheet, the register values
 * read on the unit, and the register values the stock firmware writes
 * (facts, not code). Plain C99, no allocation; builds in the kernel and on
 * the host. */
#ifndef V90D_FW_DAA_H
#define V90D_FW_DAA_H
#include "proslic.h"

enum {
    DAA_CTL1 = 1, DAA_CTL2 = 2, DAA_IRQEN = 3, DAA_IRQ = 4, DAA_DAACTL1 = 5,
    DAA_DAACTL2 = 6, DAA_SRC = 7, DAA_REV = 11, DAA_LCS = 12, DAA_LSREV = 13,
    DAA_INTL1 = 16, DAA_DCTERM = 26, DAA_LVS = 29, DAA_ACTERM = 30, DAA_DAACTL5 = 31,
    DAA_PCM = 33, DAA_TXS_LO = 34, DAA_TXS_HI = 35, DAA_RXS_LO = 36, DAA_RXS_HI = 37, DAA_HYB1 = 45,
    DAA_RNGVAL = 24, DAA_THRESH = 44, DAA_SPARK = 59
};
/* DAA_DAACTL1 */
#define DAA_OH      0x01        /* off hook */
#define DAA_ONHM    0x08        /* on-hook line monitor */
/* DAA_DAACTL2 */
#define DAA_PDL     0x10        /* line side powered down */
/* DAA_IRQ: interrupt sources, set whatever the mask; cleared by writing 0 */
#define DAA_RDTI    0x01        /* ring */
#define DAA_POLI    0x80        /* polarity reversal */
/* DAA_RNGVAL */
#define DAA_RNGV    0x80        /* ring validation: only a ringing-frequency signal
                                   of some length is a ring (registers 22..24's
                                   reset limits), not a polarity reversal */
/* DAA_PCM */
#define DAA_PCME    0x20
#define DAA_PCM_LINEAR (3u << 3)

/* Line profiles. DAA_FXS600 is for an FXS port of 600 ohm (an ATA, a
 * PBX, v90d's own SLIC: the HT813's LINE jack cabled to its PHONE jack):
 * 600 ohm AC termination and the hybrid that matches it. Measured on the
 * unit against its own FXS: echo return loss 10.9 dB with the UK profile,
 * 33.9 dB at 600 ohm, 40.3 dB at 600 ohm with this hybrid. The country
 * profiles are for a real exchange line. */
enum { DAA_UK = 0, DAA_USA = 1, DAA_TBR21 = 2, DAA_FXS600 = 3 };

typedef struct {
    int      country;           /* DAA_UK ... */
    uint16_t slot;              /* start of our samples, in bit clocks from frame sync */
} daa_cfg;

typedef struct {
    uint8_t rev;                /* DAA_REV: line-side ID high nibble (once powered), system revision low */
    int     line_v;             /* the line's voltage, volts, signed (DAA_LVS) */
    int     loop;               /* loop current, DAA_LCS's 5 bits (off hook) */
    int     ring;               /* a ring was seen since the last call (DAA_RDTI, then cleared) */
    int     polarity;           /* a polarity reversal since the last call */
} daa_status;

enum { DAA_OK = 0, DAA_E_ABSENT = -1, DAA_E_BUS = -2 };

/* An Si3050 answers on this bus: the system side's mark (DAA_LSREV bit 6)
 * and a register that keeps what is written to it. 1 or 0. */
int  daa_present(const ps_bus *b);
/* From reset: the general set-up, the country, the PCM slot (16-bit
 * linear, enabled), then the line side powered, on hook. DAA_OK or DAA_E_*. */
int  daa_setup(const ps_bus *b, const daa_cfg *cfg);
/* off (1) or on (0) hook */
void daa_hook(const ps_bus *b, int off);
/* the line now; clears the ring and polarity marks it reports */
void daa_poll(const ps_bus *b, daa_status *st);
/* the settings daa_setup made are still there (a part that reset itself
 * has lost them) */
int  daa_intact(const ps_bus *b);

#endif
