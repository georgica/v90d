#include <stdio.h>
#include <string.h>
#include "test.h"
#include "../daa.h"
#include "chipsim.h"

/* An Si3050 as the unit showed it out of reset: reg 2 = 0x03, reg 6 = 0x10
 * (line side down), reg 11 = 0x05, reg 13 = 0x40. */
static chipsim C; static ps_bus B;
static void fresh(void)
{
    chipsim_init(&C); chipsim_bus(&C, &B); C.plain = 1; C.reg[0] = 0;
    C.reg[2] = 0x03; C.reg[6] = 0x10; C.reg[11] = 0x05; C.reg[13] = 0x40;
}

static void test_present(void)
{
    fresh(); CHECK_EQ_I(daa_present(&B), 1);
    CHECK_EQ_I(C.reg[36], 0);                   /* the probe leaves what it tried with as it was */
    fresh(); C.reg[13] = 0x00; CHECK_EQ_I(daa_present(&B), 0);     /* no system side's mark */
    fresh(); C.reg[13] = 0x13; CHECK_EQ_I(daa_present(&B), 0);     /* a ProSLIC's reg 13 (PCMTXHI) */
}

static void test_setup_uk(void)
{
    daa_cfg cfg = { DAA_UK, 16 };
    fresh();
    CHECK_EQ_I(daa_setup(&B, &cfg), DAA_OK);
    CHECK_EQ_I(C.reg[DAA_DCTERM], 0xC2);
    CHECK_EQ_I(C.reg[DAA_ACTERM], 0x15);
    CHECK_EQ_I(C.reg[DAA_DAACTL5], 0x2B);
    CHECK(C.reg[DAA_RNGVAL] & DAA_RNGV);                      /* rings validated: a reversal is not one */
    CHECK_EQ_I(C.reg[DAA_PCM], 0x38);           /* 16-bit linear, enabled */
    CHECK_EQ_I(C.reg[DAA_TXS_LO], 16); CHECK_EQ_I(C.reg[DAA_RXS_LO], 16);
    CHECK_EQ_I(C.reg[DAA_TXS_HI], 0); CHECK_EQ_I(C.reg[DAA_RXS_HI], 0);
    CHECK_EQ_I(C.reg[DAA_DAACTL2] & DAA_PDL, 0);    /* line side up */
    CHECK_EQ_I(C.reg[DAA_DAACTL1] & DAA_OH, 0);     /* on hook */
    CHECK_EQ_I(daa_intact(&B), 1);
    C.reg[DAA_PCM] = 0; CHECK_EQ_I(daa_intact(&B), 0);
}

static void test_setup_usa_and_absent(void)
{
    daa_cfg cfg = { DAA_USA, 0x123 };
    fresh();
    CHECK_EQ_I(daa_setup(&B, &cfg), DAA_OK);
    CHECK_EQ_I(C.reg[DAA_DCTERM], 0xC0); CHECK_EQ_I(C.reg[DAA_ACTERM], 0x10); CHECK_EQ_I(C.reg[DAA_DAACTL5], 0x23);
    CHECK_EQ_I(C.reg[DAA_TXS_LO], 0x23); CHECK_EQ_I(C.reg[DAA_TXS_HI], 0x01);
    fresh(); C.reg[13] = 0;
    CHECK_EQ_I(daa_setup(&B, &cfg), DAA_E_ABSENT);
    CHECK_EQ_I(C.reg[DAA_PCM], 0);              /* nothing written to what is not there */
}

static void test_setup_fxs600(void)
{
    static const uint8_t hyb[8] = { 0x00, 0xFE, 0x00, 0x01, 0xFF, 0x01, 0x00, 0x00 };
    daa_cfg cfg = { DAA_FXS600, 16 };
    int i;
    fresh();
    for (i = 0; i < 8; i++) C.reg[45 + i] = 0x55;
    CHECK_EQ_I(daa_setup(&B, &cfg), DAA_OK);
    CHECK_EQ_I(C.reg[DAA_ACTERM], 0x10);        /* 600 ohm */
    CHECK_EQ_I(C.reg[DAA_DCTERM], 0xC2);
    for (i = 0; i < 8; i++) CHECK_EQ_I(C.reg[45 + i], hyb[i]);
    cfg.country = DAA_UK; fresh();
    for (i = 0; i < 8; i++) C.reg[45 + i] = 0x55;
    daa_setup(&B, &cfg);
    for (i = 0; i < 8; i++) CHECK_EQ_I(C.reg[45 + i], 0);      /* no hybrid of another profile left over */
}

static void test_hook_and_poll(void)
{
    daa_cfg cfg = { DAA_UK, 16 };
    daa_status st;
    fresh(); daa_setup(&B, &cfg);
    C.reg[DAA_DAACTL1] |= DAA_ONHM | 0x04;
    daa_hook(&B, 1);
    CHECK_EQ_I(C.reg[DAA_DAACTL1], DAA_OH | 0x04);  /* other bits kept, monitor off */
    daa_hook(&B, 0);
    CHECK_EQ_I(C.reg[DAA_DAACTL1], 0x04);
    C.reg[DAA_LVS] = 0xD0; C.reg[DAA_LCS] = 0xE7; C.reg[DAA_IRQ] = DAA_RDTI | DAA_POLI; C.reg[11] = 0x35;
    daa_poll(&B, &st);
    CHECK_EQ_I(st.line_v, -48); CHECK_EQ_I(st.loop, 7); CHECK_EQ_I(st.ring, 1); CHECK_EQ_I(st.polarity, 1);
    CHECK_EQ_I(st.rev, 0x35);
    CHECK_EQ_I(C.reg[DAA_IRQ], 0);              /* the marks are cleared */
    daa_poll(&B, &st);
    CHECK_EQ_I(st.ring, 0);
}

int main(void)
{
    test_present();
    test_setup_uk();
    test_setup_usa_and_absent();
    test_setup_fxs600();
    test_hook_and_poll();
    T_REPORT("daa");
}
