/* The HT813's Si3050 FXO (daa.h). Written for this project; no vendor code. */
#include "daa.h"

/* per country: DC termination (DAA_DCTERM: DCV<<6 | MINI<<4 | ILIM<<1 | DCR),
 * AC termination (DAA_ACTERM's ACIM, low nibble), and whether the on-hook
 * speed / spark settings of the TBR21 group apply. Values as the data
 * sheet's country table gives them and as the stock firmware writes them. */
static const struct { uint8_t dcterm, acim, ohs; } COUNTRY[] = {
    [DAA_UK]    = { 0xC2, 5, 1 },   /* the UK's complex impedance, current limit on */
    [DAA_USA]   = { 0xC0, 0, 0 },   /* 600 ohm */
    [DAA_TBR21] = { 0xC2, 2, 1 },   /* CTR21's 270 + 750 // 150 nF, current limit on */
};

int daa_present(const ps_bus *b)
{
    uint8_t was;
    int ok;

    if ((ps_rd(b, DAA_LSREV) & 0x40) == 0) return 0;
    was = ps_rd(b, DAA_RXS_LO);
    ps_wr(b, DAA_RXS_LO, 0x5A); ok = ps_rd(b, DAA_RXS_LO) == 0x5A;
    ps_wr(b, DAA_RXS_LO, 0xA5); ok = ok && ps_rd(b, DAA_RXS_LO) == 0xA5;
    ps_wr(b, DAA_RXS_LO, was);
    return ok;
}

int daa_setup(const ps_bus *b, const daa_cfg *cfg)
{
    unsigned c = (unsigned)cfg->country < sizeof COUNTRY / sizeof *COUNTRY ? (unsigned)cfg->country : DAA_UK;

    if (!daa_present(b)) return DAA_E_ABSENT;
    /* general: interrupts off, ring detect and receive on, 8 kHz */
    ps_wr(b, DAA_CTL1, 0x00);
    ps_wr(b, DAA_CTL2, 0x03);
    ps_wr(b, DAA_IRQEN, 0x00);
    ps_wr(b, DAA_SRC, 0x00);
    ps_wr(b, DAA_INTL1, 0x00);
    ps_wr(b, DAA_DAACTL5, 0x22 | (COUNTRY[c].ohs ? 0x09 : 0x01));
    ps_wr(b, DAA_THRESH, 0x01);
    ps_wr(b, DAA_SPARK, 0x00);
    /* the line termination */
    ps_wr(b, DAA_DCTERM, COUNTRY[c].dcterm);
    ps_wr(b, DAA_ACTERM, (uint8_t)(0x10 | COUNTRY[c].acim));
    /* PCM: the start counts with PCM off, then 16-bit linear, enabled */
    ps_wr(b, DAA_PCM, 0x00);
    ps_wr(b, DAA_TXS_LO, (uint8_t)cfg->slot); ps_wr(b, DAA_TXS_HI, (uint8_t)((cfg->slot >> 8) & 0x03));
    ps_wr(b, DAA_RXS_LO, (uint8_t)cfg->slot); ps_wr(b, DAA_RXS_HI, (uint8_t)((cfg->slot >> 8) & 0x03));
    ps_wr(b, DAA_PCM, DAA_PCME | DAA_PCM_LINEAR);
    if (ps_rd(b, DAA_PCM) != (DAA_PCME | DAA_PCM_LINEAR) || ps_rd(b, DAA_DCTERM) != COUNTRY[c].dcterm)
        return DAA_E_BUS;
    /* on hook, the line side powered */
    ps_wr(b, DAA_DAACTL1, (uint8_t)(ps_rd(b, DAA_DAACTL1) & ~(DAA_OH | DAA_ONHM)));
    ps_wr(b, DAA_DAACTL2, (uint8_t)(ps_rd(b, DAA_DAACTL2) & ~DAA_PDL));
    ps_wr(b, DAA_IRQ, 0x00);
    return DAA_OK;
}

void daa_hook(const ps_bus *b, int off)
{
    uint8_t v = (uint8_t)(ps_rd(b, DAA_DAACTL1) & ~(DAA_OH | DAA_ONHM));
    ps_wr(b, DAA_DAACTL1, (uint8_t)(off ? v | DAA_OH : v));
}

void daa_poll(const ps_bus *b, daa_status *st)
{
    uint8_t irq = ps_rd(b, DAA_IRQ);

    st->rev = ps_rd(b, DAA_REV);
    st->line_v = (int8_t)ps_rd(b, DAA_LVS);
    st->loop = ps_rd(b, DAA_LCS) & 0x1F;
    st->ring = (irq & DAA_RDTI) != 0;
    st->polarity = (irq & DAA_POLI) != 0;
    if (irq) ps_wr(b, DAA_IRQ, 0x00);
}

int daa_intact(const ps_bus *b)
{
    return ps_rd(b, DAA_PCM) == (DAA_PCME | DAA_PCM_LINEAR);
}
