// SPDX-License-Identifier: GPL-2.0
/*
 * v90d telephone lines of the Grandstream HT802: the two FXS ports as
 * character devices, /dev/v90line (port 1) and /dev/v90line2 (port 2), for
 * the dial-up daemon (srv/line.h, "dev:"). Each of them:
 *
 *   read   the hook state (0 on hook, 1 off hook) and the next 80 samples
 *          from the line; blocks until they are there. Companded receive:
 *          81 octets, the samples are G.711 codewords. Linear receive: 161
 *          octets, the samples are 16-bit values, little endian. The reader
 *          gives room for 161 and tells the format by the length it gets.
 *   write  80 codewords: the answer to the block just read (in both
 *          formats: V.90 and V.92 need exact G.711 levels on the line)
 *   write  1 octet: 'u' or 'a', the law of the codewords from now on;
 *          'l' or 'c', linear or companded receive from now on
 *
 * The SoC's TDM block is master of the PCM highway (4 slots of 16 bits at
 * 8 kHz); each port has its own SLIC, a Si3217x, port 1 on slot 0 and port 2
 * on slot 1. The part's PCM format is one setting for both directions:
 *   companded (as started): a codeword is the top octet of a FIFO word in
 *     both directions and nothing is converted here;
 *   linear: a received sample is the 16 bits of the slot, and every codeword
 *     to send goes out as the exact linear value of that codeword in the
 *     port's law (pump_lin16), so the levels on the line are the G.711
 *     levels, while what we receive is not companded: the echo of our own
 *     transmitter no longer drags the receive quantiser's steps up.
 * A change of law or format restarts the port's pump (do it on hook). The
 * statistics carry a level meter of the received samples as linear values
 * in either format, and the attributes slic / slic2 give the bench access
 * to the part's registers and RAM through the port's own thread
 * (HARDWARE.md, "Linear PCM and the gain knobs"). An interrupt every
 * 8 frames moves codewords between the FIFOs and each port's pump
 * (fw/drv/pump.c); one thread per port brings its SLIC up without any vendor
 * patch (fw/drv/slic.c) and watches the hook. The ports share the SPI block
 * (one chip select each) and nothing else: a port whose SLIC does not start
 * leaves the other alone.
 *
 * Facts about the hardware: HARDWARE.md, "Register-level facts for our own
 * drivers", and refs/. Written for this project; no vendor code.
 */
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kstrtox.h>
#include <linux/kthread.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_data/dvf99-cmu.h>
#include <linux/platform_device.h>
#include <linux/poll.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#include "pump.h"
#include "slic.h"
#include "daa.h"

/* TDM block */
#define T_ENABLE	0x00
#define T_CONFIG1	0x04
#define T_CONFIG2	0x08
#define T_FSYNC		0x10
#define T_FSYNC_DUR	0x14
#define T_FIFO_WM	0x18
#define T_INT_EN	0x20
#define T_INT_CLR	0x28
#define T_INT_STATUS	0x2c
#define T_TX		0x38
#define T_RX		0x3c
#define T_FDA		0x1800
#define T_INT_RX_WM	BIT(2)
#define T_ST_TX_UNDER	BIT(1)
#define T_ST_RX_OVER	BIT(3)

#define SLOTS		4	/* FIFO words per frame */
#define CHUNK		8	/* frames per interrupt: 1 ms */
#define PREFILL		24	/* frames queued to send at start: we may be 2 ms late */
#define LATENCY		240	/* codewords from a block read to its answer on the wire:
				 * the daemon may be 20 ms late with one (10 ms was not
				 * enough on the unit: one late block in a first call) */

/* SPI block (16-bit registers) */
#define S_GLOBAL	0x00
#define S_CON		0x04
#define S_FRM		0x08
#define S_IER		0x0c
#define S_STAT		0x10
#define S_DAT		0x14
#define S_ST_BUSY	0x40
#define S_CON_MODE3_8	0x0f81
#define S_CON_SHIFT_OFF	0x2000

/*
 * The 8 kHz clock. PLL3 multiplies the 25 MHz crystal; the TDM divider
 * makes the bit clock (512 kHz for 4 slots of 16 bits) from it.
 *   ours:  25 MHz / 2 * 29 = 362.5 MHz, / 708 = 511 994.35 Hz: 8 kHz - 11 ppm
 *   stock: 25 MHz / 2 * 73 / 2 = 456.25 MHz, / 891: 8 kHz + 127 ppm
 * (no setting inside the PLL's stated limits is exact). PLL field layout:
 * [4:0] pre-divider - 1, [11:5] multiplier - 1, [13:12] post-divider shift,
 * bit 14 VCO above 600 MHz, bits 15 and 16 power down, bit 18 locked.
 */
#define PLL3_OURS	0x0381
#define TDMDIV_OURS	708
#define PLL3_STOCK	0x5901
#define TDMDIV_STOCK	891
#define PLL3_SETTING	0x7fff
#define PLL3_DOWN	0x18000
#define PLL3_LOCKED	BIT(18)
#define CLKSW_AUD_PLL3	BIT(2)
#define CLKSW_TDM1_MASK	(3u << 19)
#define CLKSW_TDM1_AUD	(1u << 19)

#define PORTS		2

struct v90line;

struct v90port {
	struct v90line *l;
	int idx;			/* 0 = port 1: the logical port (PCM slot, device name) */
	int cs_idx;			/* which chip select / reset line this port drives; = idx,
					   except a dual part's second channel shares the first's (0) */
	struct v90port *owner;		/* the second channel of a dual part: the port whose
					   thread resets and brings up the whole part; NULL
					   for a port with a part of its own */
	struct miscdevice misc;
	struct task_struct *thr;
	ps_bus bus;
	int spi_phase;			/* 0 control, 1 address, 2 data octet */
	u8 spi_ctl;

	/* under the line's lock */
	pump_t pump;
	int hook;
	int fresh;			/* pump restarted, no block read since */
	wait_queue_head_t wq;

	unsigned long busy;		/* bit 0: the device is open */
	int law, want_law;		/* 0 mu-law, 1 A-law */
	int lin, want_lin;		/* 1: the codec runs 16-bit linear */
	pump_meter meter;		/* received level, linear values */
	int up;				/* the SLIC is initialised */
	int chan;			/* a dual part's second channel: CH_* as the owner left it */

	/* bench access to the part, carried out by the port's thread */
	struct mutex dbg_lock;
	struct completion dbg_done;
	int dbg_op;			/* 0 none, 'r' 'w' RAM, 'R' 'W' register */
	unsigned int dbg_addr;
	u32 dbg_val;
	int dbg_res;
	char dbg_text[40];

	/* the HT813's FXO in this port's place (fxo_store): an Si3050, daa.h */
	int fxo;
	int fxo_want;			/* the hook the reader asks for: 1 off */
	u8 fxo_bits;			/* the status octet of a read (FXO_*) */
	daa_status fxo_st;		/* the line, as last polled */
	unsigned long fxo_ring_until;	/* jiffies: ringing is reported until then */

	/* for the stats attribute */
	unsigned long inits, stale;
	long vbat_mv;
	int last_err, last_stage;
};

struct v90line {
	struct device *dev;
	void __iomem *tdm, *spi;
	struct gpio_desc *cs[PORTS], *rst[PORTS];
	struct gpio_desc *relay;	/* the HT813's phone relay, once asked for (relay_store) */
	struct gpio_desc *fxo_rst;	/* bring-up: the HT813 FXO part's reset, once asked for */
	struct mutex relay_lock;	/* both of those */
	char spi_text[64];		/* bring-up: what the last raw transaction received */
	spinlock_t lock;		/* the pumps and what goes with them */
	int ports;			/* FXS ports the board has (v90d,ports; PORTS when the tree does not say) */
	int dual;			/* 1: one dual-channel part serves both ports on chip select 0 */
	struct mutex spi_lock[PORTS];	/* per chip select: one register access at a time */
	int redo;			/* dual: the second channel asks the owner to bring
					   the whole part up again */
	struct v90port port[PORTS];
	s16 lin16[2][256];		/* codeword to linear, per law */

	/* for the stats attributes */
	unsigned long frames, tdm_under, tdm_over, spi_errors;
	unsigned int tdm_div;
};

/* the second channel of a dual part, as its owner left it */
enum { CH_DOWN = 0, CH_UP = 1, CH_FAILED = -1 };

static inline u8 idle_of(int alaw) { return alaw ? 0xd5 : 0xff; }
static inline u8 pcmmode_of(int alaw, int lin)
{
	return lin ? SLIC_PCM_LINEAR : alaw ? SLIC_PCM_ALAW : SLIC_PCM_ULAW;
}

/* ---- SPI: one octet in one chip-select frame, polled ---- */

static int spi_wait_clear(struct v90line *l, unsigned int reg, u16 mask)
{
	int i;

	for (i = 0; i < 2000; i++) {
		if (!(readw(l->spi + reg) & mask))
			return 0;
		udelay(1);
	}
	return -1;
}

/*
 * Both ports' threads come through here. An access to a SLIC register is
 * three octets, each in a chip-select frame of its own with interrupts off.
 * On a dual part both ports' threads talk to one chip on one select, and an
 * octet of one landing between the octets of the other's access would be
 * taken as part of it: so the select's lock is held from an access's first
 * octet to its third. (ps_rd and ps_wr always send all three, so the phase is
 * back at 0 after every access.) With a part per select it is never contended.
 */
/* One octet in a chip-select frame of its own on select cs: sent, or (rd)
 * received while the line is held. The caller holds the select's lock. */
static u8 spi_octet(struct v90line *l, int cs, u8 out, int rd)
{
	unsigned long flags;
	u8 in = 0xff;
	int bad = 0;

	/* An interrupt between the steps of an octet spoils it: 40 us with
	 * interrupts off, against a TDM margin of 2 ms. */
	local_irq_save(flags);
	writew(0x04, l->spi + S_GLOBAL);		/* FIFO pointers */
	bad |= spi_wait_clear(l, S_GLOBAL, 0xffff);
	writew(S_CON_MODE3_8, l->spi + S_CON);
	writew(0, l->spi + S_IER);
	gpiod_set_raw_value(l->cs[cs], 0);
	udelay(1);
	if (!rd) {
		writew(0, l->spi + S_FRM);
		writew(out, l->spi + S_DAT);
		udelay(10);				/* an octet at 1 MHz is 8 us */
		bad |= spi_wait_clear(l, S_STAT, S_ST_BUSY);
	} else {
		(void)readw(l->spi + S_DAT);		/* the dummy read starts the clock */
		writew(S_CON_MODE3_8 | S_CON_SHIFT_OFF, l->spi + S_CON);
		udelay(10);
		bad |= spi_wait_clear(l, S_STAT, S_ST_BUSY);
		in = (u8)readw(l->spi + S_DAT);
	}
	udelay(1);
	gpiod_set_raw_value(l->cs[cs], 1);
	udelay(2);
	local_irq_restore(flags);
	if (bad)
		l->spi_errors++;
	return in;
}

static uint8_t line_xfer(void *ctx, uint8_t out)
{
	struct v90port *p = ctx;
	struct v90line *l = p->l;
	u8 in;
	int rd, last;

	/* the third octet of an access with the read bit is the one to receive */
	rd = p->spi_phase == 2 && (p->spi_ctl & 0x40);
	last = p->spi_phase == 2;
	if (p->spi_phase == 0) {
		mutex_lock(&l->spi_lock[p->cs_idx]);
		p->spi_ctl = out;
	}
	p->spi_phase = p->spi_phase == 2 ? 0 : p->spi_phase + 1;
	in = spi_octet(l, p->cs_idx, out, rd);
	if (last)
		mutex_unlock(&l->spi_lock[p->cs_idx]);
	return in;
}

static void line_msleep(void *ctx, unsigned int ms)
{
	msleep(ms);
}

/* ---- clock and TDM ---- */

static int pll3_set(u32 setting)
{
	int i;

	dvf99_cmu_update(DVF99_CMU_PLL3, PLL3_DOWN, PLL3_DOWN);
	dvf99_cmu_update(DVF99_CMU_PLL3, PLL3_SETTING, setting);
	udelay(1);
	dvf99_cmu_update(DVF99_CMU_PLL3, PLL3_DOWN, 0);
	for (i = 0; i < 50; i++) {
		if (dvf99_cmu_read(DVF99_CMU_PLL3) & PLL3_LOCKED)
			return 0;
		usleep_range(1000, 2000);
	}
	return -EIO;
}

/* TDM clock gated when called; the SLICs in reset */
static int line_clock(struct v90line *l)
{
	u32 pll = dvf99_cmu_read(DVF99_CMU_PLL3);

	l->tdm_div = TDMDIV_OURS;
	if ((pll & (PLL3_SETTING | PLL3_DOWN)) != PLL3_OURS || !(pll & PLL3_LOCKED)) {
		if (pll3_set(PLL3_OURS)) {
			dev_warn(l->dev, "PLL3 does not lock at 362.5 MHz, using the stock 456.25 MHz (+127 ppm)\n");
			l->tdm_div = TDMDIV_STOCK;
			if (pll3_set(PLL3_STOCK)) {
				dev_err(l->dev, "PLL3 does not lock: no PCM clock\n");
				return -EIO;
			}
		}
	}
	dvf99_cmu_update(DVF99_CMU_CLKSW, CLKSW_AUD_PLL3 | CLKSW_TDM1_MASK, CLKSW_AUD_PLL3 | CLKSW_TDM1_AUD);
	dvf99_cmu_update(DVF99_CMU_CLKDIV4, 0xfff, l->tdm_div - 1);
	return 0;
}

static void tdm_start(struct v90line *l)
{
	int i;

	writel(0, l->tdm + T_ENABLE);
	dvf99_cmu_gate(DVF99_GATE_TDM1, false);		/* configured with its clock off */
	udelay(20);
	dvf99_cmu_reset(DVF99_GATE_TDM1, true);
	udelay(2);
	dvf99_cmu_reset(DVF99_GATE_TDM1, false);
	for (i = 0; i < SLOTS; i++)
		writel((i << 8) | 0xc0 | 16, l->tdm + T_FDA + 4 * i);
	writel(0x1a03, l->tdm + T_CONFIG1);
	writel(0x0301, l->tdm + T_CONFIG2);
	writel(0, l->tdm + T_FSYNC);
	writel(0, l->tdm + T_FSYNC_DUR);
	writel(((CHUNK - 1) << 8) | (CHUNK - 1), l->tdm + T_FIFO_WM);
	writel(0, l->tdm + T_INT_EN);
	dvf99_cmu_gate(DVF99_GATE_TDM1, true);
	for (i = 0; i < 32 * SLOTS; i++)
		(void)readl(l->tdm + T_RX);
	for (i = 0; i < PREFILL * SLOTS; i++) {
		struct v90port *p = &l->port[i % SLOTS < PORTS ? i % SLOTS : 0];

		writel(i % SLOTS < PORTS ? pump_tx_word(p->lin ? l->lin16[p->law] : NULL, idle_of(p->law)) : 0,
		       l->tdm + T_TX);
	}
	writel(0xfffff, l->tdm + T_INT_CLR);
	writel(1, l->tdm + T_ENABLE);
	writel(T_INT_RX_WM, l->tdm + T_INT_EN);
}

/*
 * The receive FIFO holds CHUNK frames or more (the interrupt is level
 * type): take CHUNK, give CHUNK. Sent and received frames stay paired, so
 * the two FIFO levels always add up to PREFILL.
 *
 * That only holds while we are in time. When interrupts stay off for
 * milliseconds (a line of kernel log on the serial console does it), the
 * transmit FIFO runs empty or the receive FIFO runs over, the two levels no
 * longer add up to PREFILL, and from then on part of every chunk we send is
 * lost: tones still go out, but chopped at 1 kHz, and no modem trains on
 * them (seen on the unit: three log lines, and the next call fails; the
 * state lasts until the highway is started again). So an underrun or an
 * overrun is not just counted: the highway is started afresh, empty and
 * with its prefill, which costs the line a few milliseconds of silence.
 */
static irqreturn_t line_irq(int irq, void *data)
{
	struct v90line *l = data;
	u32 raw[PORTS][CHUNK];
	s16 rx[CHUNK];
	u8 tx[PORTS][CHUNK];
	const s16 *tab[PORTS];
	u32 st = readl(l->tdm + T_INT_STATUS);
	int i, j, ready[PORTS];

	if (st & (T_ST_TX_UNDER | T_ST_RX_OVER)) {
		if (st & T_ST_TX_UNDER)
			l->tdm_under++;
		if (st & T_ST_RX_OVER)
			l->tdm_over++;
		tdm_start(l);
		return IRQ_HANDLED;
	}
	for (i = 0; i < CHUNK; i++) {
		for (j = 0; j < PORTS; j++)
			raw[j][i] = readl(l->tdm + T_RX);
		for (; j < SLOTS; j++)
			(void)readl(l->tdm + T_RX);
	}
	spin_lock(&l->lock);
	for (j = 0; j < PORTS; j++) {
		struct v90port *p = &l->port[j];

		/* format and law change only under this lock */
		tab[j] = p->lin ? l->lin16[p->law] : NULL;
		for (i = 0; i < CHUNK; i++) {
			rx[i] = pump_rx_sample(p->lin, raw[j][i]);
			pump_meter_add(&p->meter, p->lin ? rx[i] : l->lin16[p->law][rx[i] & 0xff]);
		}
		pump_tick(&p->pump, rx, tx[j], CHUNK);
		ready[j] = pump_ready(&p->pump);
	}
	spin_unlock(&l->lock);
	for (i = 0; i < CHUNK; i++) {
		for (j = 0; j < PORTS; j++)
			writel(pump_tx_word(tab[j], tx[j][i]), l->tdm + T_TX);
		for (; j < SLOTS; j++)
			writel(0, l->tdm + T_TX);
	}
	l->frames += CHUNK;
	for (j = 0; j < PORTS; j++)
		if (ready[j])
			wake_up_interruptible(&l->port[j].wq);
	return IRQ_HANDLED;
}

/* ---- the SLIC ---- */

static void pump_restart(struct v90port *p, int hook)
{
	unsigned long flags;

	spin_lock_irqsave(&p->l->lock, flags);
	p->hook = hook;
	pump_start(&p->pump, idle_of(p->law), LATENCY);
	p->fresh = 1;
	spin_unlock_irqrestore(&p->l->lock, flags);
}

/* law and format of the port from now on, with a fresh pump */
static void port_format(struct v90port *p, int law, int lin)
{
	unsigned long flags;

	spin_lock_irqsave(&p->l->lock, flags);
	p->law = law;
	p->lin = lin;
	pump_start(&p->pump, idle_of(law), LATENCY);
	p->fresh = 1;
	spin_unlock_irqrestore(&p->l->lock, flags);
}

/* a request from the slic / slic2 attribute, in the port's thread */
static void slic_debug(struct v90port *p)
{
	u32 v = p->dbg_val;
	int r = 0;

	if (p->fxo && (p->dbg_op == 'r' || p->dbg_op == 'w')) {
		snprintf(p->dbg_text, sizeof(p->dbg_text), "the FXO has no RAM\n");
		p->dbg_res = -EINVAL;
		p->dbg_op = 0;
		complete(&p->dbg_done);
		return;
	}
	switch (p->dbg_op) {
	case 'w':
		r = ps_ram_wr(&p->bus, p->dbg_addr, v & PS_RAM_MASK);
		fallthrough;
	case 'r':
		if (!r)
			r = ps_ram_rd(&p->bus, p->dbg_addr, &v);
		snprintf(p->dbg_text, sizeof(p->dbg_text), "ram %4u = %08x\n", p->dbg_addr, v);
		break;
	case 'W':
		ps_wr(&p->bus, (u8)p->dbg_addr, (u8)v);
		fallthrough;
	default:
		snprintf(p->dbg_text, sizeof(p->dbg_text), "reg %3u = %02x\n", p->dbg_addr,
			 ps_rd(&p->bus, (u8)p->dbg_addr));
		break;
	}
	p->dbg_res = r ? -EIO : 0;
	p->dbg_op = 0;
	complete(&p->dbg_done);
}

/* record a channel's bring-up result: stats and a log line */
static int chan_report(struct v90port *p, int r, const slic_info *info)
{
	p->inits++;
	p->last_err = r;
	p->last_stage = info->stage;
	p->vbat_mv = info->vbat_mv;
	if (r)
		dev_err(p->l->dev, "port %d: SLIC start failed: %d at stage %d (id %02x, battery %ld mV)\n",
			p->idx + 1, r, info->stage, info->id, info->vbat_mv);
	else
		dev_info(p->l->dev, "port %d: SLIC id %02x up, battery %ld mV, %s, %s receive\n", p->idx + 1,
			 info->id, info->vbat_mv, p->law ? "A-law" : "mu-law", p->lin ? "linear" : "companded");
	return r;
}

/* a part of its own: straight through to in service */
static int chan_up(struct v90port *p)
{
	slic_cfg cfg = { pcmmode_of(p->law, p->lin), (uint16_t)(16 * p->idx), 0 };
	slic_info info = { 0 };

	return chan_report(p, slic_init(&p->bus, &cfg, &info), &info);
}

/* Both channels of a dual part, in the order the part needs (slic_dual_init,
 * host-tested in fw/drv/test/test_slic.c). Returns channel 0's result;
 * channel 1's is left in p2->chan for its thread. */
static int dual_up(struct v90port *p, struct v90port *p2)
{
	slic_cfg c0 = { pcmmode_of(p->law, p->lin), 0, 1 };
	slic_cfg c1 = { pcmmode_of(p2->law, p2->lin), 16, 1 };
	slic_info i0 = { 0 }, i1 = { 0 };
	int r[2];

	slic_dual_init(&p->bus, &p2->bus, &c0, &c1, &i0, &i1, r);
	chan_report(p, r[0], &i0);
	chan_report(p2, r[1], &i1);
	WRITE_ONCE(p2->chan, r[1] ? CH_FAILED : CH_UP);
	return r[0];
}

static void part_reset(struct v90line *l, int cs)
{
	gpiod_set_raw_value(l->rst[cs], 0);
	msleep(10);
	gpiod_set_raw_value(l->rst[cs], 1);
	msleep(250);
}

/* Bring this port's part up from reset. Only a port with a part of its own
 * comes here; on a dual board that is port 1, which brings up both channels. */
static int slic_up(struct v90port *p)
{
	struct v90line *l = p->l;
	int r, i;

	if (l->dual) {
		struct v90port *p2 = &l->port[1];

		/* the second channel's thread lets go of the part before it is reset */
		WRITE_ONCE(p2->chan, CH_DOWN);
		WRITE_ONCE(l->redo, 0);
		for (i = 0; i < 50 && READ_ONCE(p2->up); i++)
			msleep(20);
		part_reset(l, p->cs_idx);
		r = dual_up(p, p2);
		/* Channel 0 failed: its converter is off already. Hold the part in
		 * reset only if channel 1 is not in service either; else port 2
		 * carries on until the next try. */
		if (r && READ_ONCE(p2->chan) != CH_UP)
			gpiod_set_raw_value(l->rst[p->cs_idx], 0);
		return r;
	}

	part_reset(l, p->cs_idx);
	r = chan_up(p);
	if (r)
		gpiod_set_raw_value(l->rst[p->cs_idx], 0);	/* converter off, retry later */
	return r;
}

/* On a dual board, whether port 2 has a call that a reset of the part (which
 * port 1's thread makes) would cut. */
static bool other_in_call(struct v90port *p)
{
	struct v90port *p2 = &p->l->port[1];

	return p->l->dual && READ_ONCE(p2->chan) == CH_UP && READ_ONCE(p2->hook);
}

/* Is there a part on this port's chip select? The one-port board (HT801)
 * is this board without its second SLIC. Three tries, so that one spoiled
 * access does not take a port away; the part is left in reset. */
static bool port_there(struct v90port *p)
{
	int i, r = 0;

	for (i = 0; i < 3 && !r; i++) {
		part_reset(p->l, p->cs_idx);
		r = slic_present(&p->bus);
	}
	gpiod_set_raw_value(p->l->rst[p->cs_idx], 0);
	return r;
}

static int line_thread(void *data)
{
	struct v90port *p = data;
	int seen = 0, run = 0, tick = 0, fails = 0;

	while (!kthread_should_stop()) {
		int h, want, want_lin;

		/* The second channel of a dual part does not reset or start the
		 * part: its owner (port 1's thread) brings both channels up
		 * together, in the order the part needs. This thread runs its own
		 * line once the owner has put the channel in service. If the
		 * channel failed to start, it asks the owner, slowly, to start the
		 * part again, as a port with a part of its own retries its own:
		 * starting channel 1 again on its own would be the very order that
		 * trips the other converter. */
		if (p->owner) {
			int st = READ_ONCE(p->chan);

			if (st != CH_UP) {
				p->up = 0;
				if (st == CH_FAILED) {
					fails++;
					WRITE_ONCE(p->chan, CH_DOWN);
					msleep_interruptible(fails < 5 ? 5000 : 60000);
					if (READ_ONCE(p->chan) == CH_DOWN && READ_ONCE(p->owner->up))
						WRITE_ONCE(p->l->redo, 1);
				} else {
					msleep_interruptible(200);
				}
				continue;
			}
			if (!p->up) {
				fails = 0;
				p->up = 1;
				seen = run = 0;
				pump_restart(p, 0);
			}
		} else if (!p->up) {
			/* never reset the part under the other port's call */
			if (other_in_call(p)) {
				msleep_interruptible(1000);
				continue;
			}
			if (slic_up(p)) {
				/* a shorted or missing line: try again, slowly */
				fails++;
				msleep_interruptible(fails < 5 ? 5000 : 60000);
				continue;
			}
			fails = 0;
			p->up = 1;
			seen = run = 0;
			pump_restart(p, 0);
		} else if (p->l->dual && READ_ONCE(p->l->redo) && !p->hook && !other_in_call(p)) {
			/* port 2 asks for the part to be started again: when our own
			 * line is idle */
			dev_info(p->l->dev, "starting the dual-channel SLIC again for port 2\n");
			p->up = 0;
			pump_restart(p, 0);
			continue;
		}
		want = READ_ONCE(p->want_law);
		want_lin = READ_ONCE(p->want_lin);
		if (want != p->law || want_lin != p->lin) {
			/* the part first, then our side of it: for the few
			 * frames in between the samples mean nothing */
			ps_wr(&p->bus, PS_PCMMODE, 0x10 | pcmmode_of(want, want_lin));
			port_format(p, want, want_lin);
			dev_info(p->l->dev, "port %d: %s, %s receive\n", p->idx + 1, want ? "A-law" : "mu-law",
				 want_lin ? "linear" : "companded");
		}
		if (p->dbg_op)
			slic_debug(p);
		/* the hook, believed when it reads the same three times running */
		h = slic_offhook(&p->bus);
		if (h == seen) {
			if (run < 3 && ++run == 3 && h != p->hook)
				pump_restart(p, h);
		} else {
			seen = h;
			run = 1;
		}
		if (++tick >= 100) {
			tick = 0;
			p->vbat_mv = slic_vbat_mv(&p->bus);
			/* the part resets itself on a fault it cannot ride out */
			if (ps_rd(&p->bus, PS_PCMMODE) != (0x10 | pcmmode_of(p->law, p->lin))) {
				dev_warn(p->l->dev, "port %d: SLIC lost its settings, starting it again\n", p->idx + 1);
				p->up = 0;
				pump_restart(p, 0);
				if (p->owner) {
					/* only the owner may start the part: ask it */
					WRITE_ONCE(p->chan, CH_DOWN);
					WRITE_ONCE(p->l->redo, 1);
				}
			}
		}
		schedule_timeout_idle(msecs_to_jiffies(10));	/* idle: not in the load average */
	}
	return 0;
}

/* ---- the HT813's FXO (daa.h) ----
 *
 * Port 2's place on the HT813: its Si3050 on chip select 1, with a reset
 * line of its own (fxo-reset). A read's first octet is FXO_* bits instead
 * of the hook; 'H' and 'h' written go off and on hook. The samples are
 * 16-bit linear both ways (the codewords written are sent as their linear
 * values, as on a linear FXS port). */
#define FXO_OFFHOOK	0x01	/* we are off hook */
#define FXO_RINGING	0x02	/* the line rings (held for a second after the last ring seen) */
#define FXO_LINE	0x04	/* the line is there: voltage on hook, loop current off hook */
#define FXO_REVERSAL	0x08	/* the line's polarity reversed (held a second) */

static void fxo_reset_pulse(struct v90line *l)
{
	gpiod_set_raw_value(l->fxo_rst, 0);
	msleep(10);
	gpiod_set_raw_value(l->fxo_rst, 1);
	msleep(250);
}

static int fxo_thread(void *data)
{
	struct v90port *p = data;
	struct v90line *l = p->l;
	daa_cfg cfg = { DAA_FXS600, 16 };	/* its LINE jack goes to an FXS port (daa.h) */
	unsigned long rev_until = jiffies, hook_at = jiffies;
	int fails = 0, hook = 0, tick = 0;

	/* jiffies starts five minutes short of its wrap: a mark left at 0
	 * would count as "until then" for those five minutes */
	p->fxo_ring_until = jiffies;

	while (!kthread_should_stop()) {
		int want;
		u8 bits;

		if (!p->up) {
			int r;

			fxo_reset_pulse(l);
			r = daa_setup(&p->bus, &cfg);
			p->inits++;
			p->last_err = r;
			if (r) {
				dev_err(l->dev, "FXO: Si3050 start failed: %d\n", r);
				gpiod_set_raw_value(l->fxo_rst, 0);
				fails++;
				msleep_interruptible(fails < 5 ? 5000 : 60000);
				continue;
			}
			fails = 0;
			hook = 0;
			WRITE_ONCE(p->fxo_want, 0);
			p->up = 1;
			port_format(p, p->law, 1);
			msleep(100);	/* the line side's first readings */
			daa_poll(&p->bus, &p->fxo_st);
			dev_info(l->dev, "FXO: Si3050 up (revisions %02x), 600 ohm line, %d V on the line\n",
				 p->fxo_st.rev, p->fxo_st.line_v);
		}
		want = READ_ONCE(p->fxo_want);
		if (want != hook) {
			daa_hook(&p->bus, want);
			hook = want;
			hook_at = jiffies;
			pump_restart(p, hook);
			dev_info(l->dev, "FXO: %s hook\n", hook ? "off" : "on");
		}
		if (p->dbg_op)
			slic_debug(p);
		if (++tick % 5 == 0) {		/* every 50 ms */
			daa_poll(&p->bus, &p->fxo_st);
			/* no ring in the second after a hook change, nor with
			 * a reversal: the far end's battery moving as a call
			 * ends is not a ring (the part validates rings too) */
			if (p->fxo_st.ring && !p->fxo_st.polarity &&
			    time_after(jiffies, hook_at + HZ))
				p->fxo_ring_until = jiffies + HZ;
			if (p->fxo_st.polarity)
				rev_until = jiffies + HZ;
			bits = (hook ? FXO_OFFHOOK : 0)
			     | (!hook && time_before(jiffies, p->fxo_ring_until) ? FXO_RINGING : 0)
			     | ((hook ? p->fxo_st.loop > 0 : abs(p->fxo_st.line_v) >= 3) ? FXO_LINE : 0)
			     | (time_before(jiffies, rev_until) ? FXO_REVERSAL : 0);
			WRITE_ONCE(p->fxo_bits, bits);
		}
		if (tick >= 100) {		/* every second */
			tick = 0;
			if (!daa_intact(&p->bus)) {
				dev_warn(l->dev, "FXO: the Si3050 lost its settings, starting it again\n");
				p->up = 0;
				WRITE_ONCE(p->fxo_bits, 0);
				pump_restart(p, 0);
			}
		}
		schedule_timeout_idle(msecs_to_jiffies(10));
	}
	return 0;
}

/* ---- the character device ---- */

static struct v90port *line_of(struct file *f)
{
	return container_of(f->private_data, struct v90port, misc);
}

static int line_open(struct inode *inode, struct file *f)
{
	struct v90port *p = line_of(f);

	if (test_and_set_bit(0, &p->busy))
		return -EBUSY;
	return stream_open(inode, f);
}

static int line_release(struct inode *inode, struct file *f)
{
	clear_bit(0, &line_of(f)->busy);
	return 0;
}

static ssize_t line_read(struct file *f, char __user *buf, size_t n, loff_t *off)
{
	struct v90port *p = line_of(f);
	u8 blk[PUMP_READ_LINEAR];
	s16 smp[PUMP_BLOCK];
	unsigned long flags;
	unsigned int len = 0;
	int got;

	if (n < PUMP_READ_COMPANDED)
		return -EINVAL;
	for (;;) {
		spin_lock_irqsave(&p->l->lock, flags);
		/* a reader with room for the companded block only gets no
		 * linear one (and loses none: it stays queued) */
		if (p->lin && n < PUMP_READ_LINEAR) {
			spin_unlock_irqrestore(&p->l->lock, flags);
			return -EINVAL;
		}
		got = pump_read(&p->pump, smp);
		if (got) {
			len = pump_block_out(p->hook, p->lin, smp, blk);
			if (p->fxo)
				blk[0] = READ_ONCE(p->fxo_bits);
			p->fresh = 0;
		}
		spin_unlock_irqrestore(&p->l->lock, flags);
		if (got)
			break;
		if (f->f_flags & O_NONBLOCK)
			return -EAGAIN;
		if (wait_event_interruptible(p->wq, pump_ready(&p->pump)))
			return -ERESTARTSYS;
	}
	if (copy_to_user(buf, blk, len))
		return -EFAULT;
	return len;
}

static ssize_t line_write(struct file *f, const char __user *buf, size_t n, loff_t *off)
{
	struct v90port *p = line_of(f);
	u8 blk[PUMP_BLOCK];
	unsigned long flags;

	if (n != 1 && n != PUMP_BLOCK)
		return -EINVAL;
	if (copy_from_user(blk, buf, n))
		return -EFAULT;
	if (n == 1) {
		if (blk[0] == 'u' || blk[0] == 'a')
			WRITE_ONCE(p->want_law, blk[0] == 'a');
		else if ((blk[0] == 'l' || blk[0] == 'c') && !p->fxo)
			WRITE_ONCE(p->want_lin, blk[0] == 'l');
		else if ((blk[0] == 'H' || blk[0] == 'h') && p->fxo)
			WRITE_ONCE(p->fxo_want, blk[0] == 'H');
		else
			return -EINVAL;
		return 1;
	}
	spin_lock_irqsave(&p->l->lock, flags);
	/* an answer to a block read before the pump was restarted has no
	 * place in the new timing */
	if (p->fresh || pump_write(&p->pump, blk))
		p->stale++;
	spin_unlock_irqrestore(&p->l->lock, flags);
	return n;
}

static __poll_t line_poll(struct file *f, poll_table *pt)
{
	struct v90port *p = line_of(f);

	poll_wait(f, &p->wq, pt);
	return EPOLLOUT | EPOLLWRNORM | (pump_ready(&p->pump) ? EPOLLIN | EPOLLRDNORM : 0);
}

static const struct file_operations line_fops = {
	.owner = THIS_MODULE,
	.open = line_open,
	.release = line_release,
	.read = line_read,
	.write = line_write,
	.poll = line_poll,
	.llseek = no_llseek,
};

static ssize_t port_stats(struct device *dev, char *buf, int idx)
{
	struct v90line *l = dev_get_drvdata(dev);
	struct v90port *p = &l->port[idx];

	return sysfs_emit(buf,
		"frames %lu\nbit_clock_divider %u\nslic_up %d\nslic_inits %lu\nslic_last_error %d\n"
		"slic_last_stage %d\nbattery_mv %ld\nhook %d\nlaw %s\ntdm_underruns %lu\ntdm_overruns %lu\n"
		"pump_underruns %lu\npump_overruns %lu\nstale_writes %lu\nspi_errors %lu\n"
		"rx_format %s\nrx_dc %ld\nrx_peak %u\nrx_mean_square %lu\n",
		l->frames, l->tdm_div, p->up, p->inits, p->last_err, p->last_stage, p->vbat_mv,
		p->hook, p->law ? "alaw" : "ulaw", l->tdm_under, l->tdm_over,
		p->pump.underruns, p->pump.overruns, p->stale, l->spi_errors,
		p->lin ? "linear" : "companded", p->meter.dc, p->meter.last_peak, p->meter.ms);
}

/*
 * Bench access to a port's SLIC: write "r ADDR" or "w ADDR HEX" for a RAM
 * word, "R N" or "W N HEX" for a register (decimal ADDR and N); the write
 * returns when the port's thread has done it, and a read of the attribute
 * gives the result ("ram  544 = 0a5db3a8"). fw/tools/slicpoke uses it
 * (kram, kwram, kreg) while this driver owns the SPI bus.
 */
static ssize_t slic_store_port(struct device *dev, const char *buf, size_t n, int idx)
{
	struct v90line *l = dev_get_drvdata(dev);
	struct v90port *p = &l->port[idx];
	unsigned int addr, val = 0;
	char op;
	int got, r;

	got = sscanf(buf, " %c %u %x", &op, &addr, &val);
	if (got < 2 || (op != 'r' && op != 'w' && op != 'R' && op != 'W'))
		return -EINVAL;
	if ((op == 'w' || op == 'W') && got < 3)
		return -EINVAL;
	if ((op == 'r' || op == 'w') ? addr > PS_RAM_MAX : addr > 127)
		return -EINVAL;
	if (mutex_lock_interruptible(&p->dbg_lock))
		return -ERESTARTSYS;
	reinit_completion(&p->dbg_done);
	p->dbg_addr = addr;
	p->dbg_val = val;
	p->dbg_text[0] = 0;
	WRITE_ONCE(p->dbg_op, op);
	if (!p->up || !wait_for_completion_timeout(&p->dbg_done, msecs_to_jiffies(2000))) {
		WRITE_ONCE(p->dbg_op, 0);
		r = -ETIMEDOUT;
	} else {
		r = p->dbg_res;
	}
	mutex_unlock(&p->dbg_lock);
	return r ? r : n;
}

static ssize_t slic_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct v90line *l = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%s", l->port[0].dbg_text);
}

static ssize_t slic_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t n)
{
	return slic_store_port(dev, buf, n, 0);
}
static DEVICE_ATTR_ADMIN_RW(slic);

static ssize_t slic2_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct v90line *l = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%s", l->port[1].dbg_text);
}

static ssize_t slic2_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t n)
{
	return slic_store_port(dev, buf, n, 1);
}
static DEVICE_ATTR_ADMIN_RW(slic2);

/* port 1 and port 2; the counters of the highway and of the SPI bus are
 * the same in both */
static ssize_t stats_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	return port_stats(dev, buf, 0);
}
static DEVICE_ATTR_RO(stats);

static ssize_t stats2_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	return port_stats(dev, buf, 1);
}
static DEVICE_ATTR_RO(stats2);

/* Samples from a codeword written to a port until the line's sample of the
 * moment it went out is read back: the pump's latency and the TDM FIFOs
 * (their two levels add up to PREFILL). The same for every port, fixed by
 * design; no echo can come back sooner. The codec's own delay and the
 * line's come on top (some 30 samples on the HT813's Si3050). For a
 * modem's echo canceller: srv/dialsvc.c reads it through
 * /sys/class/misc/v90fxo/device. */
static ssize_t echo_delay_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%d\n", LATENCY + PREFILL);
}
static DEVICE_ATTR_RO(echo_delay);

/* The HT813's relay between the phone jack and the LINE jack (its stock
 * device tree's relay-gpio, RL1_CTRL). At rest, with its pin not driven, it
 * joins the two jacks, so the phone jack does not reach the SLIC; the stock
 * driver drives the pin high at start and keeps it there. The pin is the
 * device tree's "relay" line; it is claimed only when 1 or 0 is first
 * written here, since claiming it takes its pad from whatever else it does
 * on another board. fw/rcS writes 1 on an HT813 only. Reads: "-" (not
 * claimed), "0" or "1". */
static ssize_t relay_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct v90line *l = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%s\n", !l->relay ? "-" : gpiod_get_raw_value(l->relay) ? "1" : "0");
}

static ssize_t relay_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t n)
{
	struct v90line *l = dev_get_drvdata(dev);
	bool on;
	int r = kstrtobool(buf, &on);

	if (r)
		return r;
	mutex_lock(&l->relay_lock);
	if (!l->relay) {
		struct gpio_desc *g = devm_gpiod_get_optional(dev, "relay", on ? GPIOD_OUT_HIGH : GPIOD_OUT_LOW);

		if (IS_ERR_OR_NULL(g)) {
			mutex_unlock(&l->relay_lock);
			return g ? PTR_ERR(g) : -ENODEV;
		}
		l->relay = g;
	} else {
		gpiod_set_raw_value(l->relay, on);
	}
	mutex_unlock(&l->relay_lock);
	dev_info(dev, "phone relay %s\n", on ? "on: the phone jack is on the SLIC" : "off");
	return n;
}
static DEVICE_ATTR_ADMIN_RW(relay);

/* Bring-up (the HT813's FXO): a raw SPI transaction. Write "CS O O ..."
 * where CS is the chip select (0 or 1) and each O an octet in hex to send,
 * or "r" for one to receive; every octet in a chip-select frame of its own,
 * as the parts on this bus want. Reading gives the received octets. The
 * select's lock is held throughout, so a port's own accesses are not cut. */
static ssize_t spi_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct v90line *l = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%s\n", l->spi_text);
}

static ssize_t spi_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t n)
{
	struct v90line *l = dev_get_drvdata(dev);
	char tok[8], *t = l->spi_text;
	const char *q = buf;
	unsigned int cs, v;
	int used, k = 0;

	if (sscanf(q, " %u%n", &cs, &used) != 1 || cs >= PORTS)
		return -EINVAL;
	q += used;
	mutex_lock(&l->spi_lock[cs]);
	t[0] = 0;
	while (k < 16 && sscanf(q, " %7s%n", tok, &used) == 1) {
		q += used;
		if (tok[0] == 'r' && !tok[1]) {
			u8 in = spi_octet(l, cs, 0, 1);

			t += scnprintf(t, l->spi_text + sizeof l->spi_text - t, "%s%02x", t == l->spi_text ? "" : " ", in);
		} else if (kstrtouint(tok, 16, &v) == 0 && v < 256) {
			spi_octet(l, cs, v, 0);
		} else {
			break;
		}
		k++;
	}
	mutex_unlock(&l->spi_lock[cs]);
	return n;
}
static DEVICE_ATTR_ADMIN_RW(spi);

/* Bring-up: the HT813 FXO part's reset line (the device tree's "fxo-reset",
 * EGPIO18 in Grandstream's ht813_9610006310a.dts; low holds it in reset).
 * Claimed only when first written, as the relay. */
static ssize_t fxo_reset_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct v90line *l = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%s\n", !l->fxo_rst ? "-" : gpiod_get_raw_value(l->fxo_rst) ? "1" : "0");
}

static ssize_t fxo_reset_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t n)
{
	struct v90line *l = dev_get_drvdata(dev);
	bool on;
	int r = kstrtobool(buf, &on);

	if (r)
		return r;
	mutex_lock(&l->relay_lock);
	if (!l->fxo_rst) {
		struct gpio_desc *g = devm_gpiod_get_optional(dev, "fxo-reset", on ? GPIOD_OUT_HIGH : GPIOD_OUT_LOW);

		if (IS_ERR_OR_NULL(g)) {
			mutex_unlock(&l->relay_lock);
			return g ? PTR_ERR(g) : -ENODEV;
		}
		l->fxo_rst = g;
	} else {
		gpiod_set_raw_value(l->fxo_rst, on);
	}
	mutex_unlock(&l->relay_lock);
	return n;
}
static DEVICE_ATTR_ADMIN_RW(fxo_reset);

/* The HT813's FXO: write 1 to look for its Si3050 on chip select 1 (out
 * of reset on fxo-reset) and, if it answers, give it port 2's place as
 * /dev/v90fxo. Only where port 2 has no SLIC; fw/rcS does it on an HT813
 * only. Reading gives the line as last polled. */
static ssize_t fxo_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct v90line *l = dev_get_drvdata(dev);
	struct v90port *p = &l->port[1];

	if (!p->fxo)
		return sysfs_emit(buf, "none\n");
	return sysfs_emit(buf, "up %d\ninits %lu\nlast_error %d\nrevisions %02x\nline_v %d\nloop %d\n"
			  "bits %02x\nhook_wanted %d\nrx_peak %u\nrx_mean_square %lu\n",
			  p->up, p->inits, p->last_err, p->fxo_st.rev, p->fxo_st.line_v, p->fxo_st.loop,
			  READ_ONCE(p->fxo_bits), READ_ONCE(p->fxo_want), p->meter.last_peak, p->meter.ms);
}

static ssize_t fxo_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t n)
{
	struct v90line *l = dev_get_drvdata(dev);
	struct v90port *p = &l->port[1];
	bool on;
	int r = kstrtobool(buf, &on), found;

	if (r)
		return r;
	if (!on)
		return -EINVAL;
	mutex_lock(&l->relay_lock);
	if (p->fxo || p->thr) {
		mutex_unlock(&l->relay_lock);
		return p->fxo ? (ssize_t)n : -EBUSY;	/* already, or port 2 is an FXS */
	}
	if (!l->fxo_rst) {
		struct gpio_desc *g = devm_gpiod_get_optional(dev, "fxo-reset", GPIOD_OUT_LOW);

		if (IS_ERR_OR_NULL(g)) {
			mutex_unlock(&l->relay_lock);
			return g ? PTR_ERR(g) : -ENODEV;
		}
		l->fxo_rst = g;
	}
	fxo_reset_pulse(l);
	found = daa_present(&p->bus);
	if (!found) {
		gpiod_set_raw_value(l->fxo_rst, 0);
		mutex_unlock(&l->relay_lock);
		dev_info(dev, "FXO: no Si3050 answers on chip select 1\n");
		return -ENODEV;
	}
	p->fxo = 1;
	p->lin = p->want_lin = 1;
	p->misc.minor = MISC_DYNAMIC_MINOR;
	p->misc.name = "v90fxo";
	p->misc.fops = &line_fops;
	p->misc.parent = dev;
	r = misc_register(&p->misc);
	if (!r) {
		p->thr = kthread_run(fxo_thread, p, "v90fxo");
		if (IS_ERR(p->thr)) {
			r = PTR_ERR(p->thr);
			p->thr = NULL;
			misc_deregister(&p->misc);
		}
	}
	if (r) {
		p->fxo = 0;
		gpiod_set_raw_value(l->fxo_rst, 0);
	}
	mutex_unlock(&l->relay_lock);
	if (!r)
		dev_info(dev, "FXO: Si3050 found on chip select 1: /dev/v90fxo\n");
	return r ? r : (ssize_t)n;
}
static DEVICE_ATTR_ADMIN_RW(fxo);

static struct attribute *line_attrs[] = {
	&dev_attr_stats.attr, &dev_attr_stats2.attr, &dev_attr_slic.attr, &dev_attr_slic2.attr,
	&dev_attr_relay.attr, &dev_attr_spi.attr, &dev_attr_fxo_reset.attr, &dev_attr_fxo.attr,
	&dev_attr_echo_delay.attr, NULL
};
ATTRIBUTE_GROUPS(line);

static int line_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct v90line *l;
	int i, irq, r;
	u32 nports;

	l = devm_kzalloc(dev, sizeof(*l), GFP_KERNEL);
	if (!l)
		return -ENOMEM;
	l->dev = dev;
	spin_lock_init(&l->lock);
	mutex_init(&l->relay_lock);
	platform_set_drvdata(pdev, l);
	pump_lin16_table(0, l->lin16[0]);
	pump_lin16_table(1, l->lin16[1]);

	l->tdm = devm_platform_ioremap_resource_byname(pdev, "tdm");
	if (IS_ERR(l->tdm))
		return PTR_ERR(l->tdm);
	l->spi = devm_platform_ioremap_resource_byname(pdev, "spi");
	if (IS_ERR(l->spi))
		return PTR_ERR(l->spi);
	for (i = 0; i < PORTS; i++) {
		/* chip selects idle high; both parts held in reset (low) */
		l->cs[i] = devm_gpiod_get_index(dev, "cs", i, GPIOD_OUT_HIGH);
		if (IS_ERR(l->cs[i]))
			return dev_err_probe(dev, PTR_ERR(l->cs[i]), "chip select %d\n", i);
		l->rst[i] = devm_gpiod_get_index(dev, "reset", i, GPIOD_OUT_LOW);
		if (IS_ERR(l->rst[i]))
			return dev_err_probe(dev, PTR_ERR(l->rst[i]), "reset line %d\n", i);
	}
	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	/* A one-port board (the HT801) says so: on it a dual-channel part
	 * serves port 1 alone, its second channel not wired (HT801 V3.0A,
	 * issue #75), and the second chip select is not asked. */
	if (device_property_read_u32(dev, "v90d,ports", &nports) || nports < 1 || nports > PORTS)
		nports = PORTS;
	l->ports = nports;

	for (i = 0; i < PORTS; i++) {
		struct v90port *p = &l->port[i];

		p->l = l;
		p->idx = i;
		p->cs_idx = i;			/* its own chip select, unless the probe below shares one */
		init_waitqueue_head(&p->wq);
		mutex_init(&p->dbg_lock);
		mutex_init(&l->spi_lock[i]);
		init_completion(&p->dbg_done);
		p->bus.xfer = line_xfer;
		p->bus.msleep = line_msleep;
		p->bus.ctx = p;
		pump_start(&p->pump, idle_of(0), LATENCY);
	}

	dvf99_cmu_gate(DVF99_GATE_SPI2, true);
	dvf99_cmu_reset(DVF99_GATE_SPI2, false);
	writel(0, l->tdm + T_ENABLE);
	writel(0, l->tdm + T_INT_EN);
	dvf99_cmu_gate(DVF99_GATE_TDM1, false);
	r = line_clock(l);
	if (r)
		return r;
	r = devm_request_irq(dev, irq, line_irq, 0, "v90line", l);
	if (r)
		return r;
	tdm_start(l);

	/* Which board this is. The V1.x HT802 carries one dual-channel Si3226x:
	 * port 1 is its channel 0 and port 2 its channel 1, both on chip select 0.
	 * The other boards carry a single-channel part per port on its own chip
	 * select. Bring the first part out of reset and read which it is; if it is
	 * the dual part, point port 2 at its second channel on the same select. */
	if (l->ports > 1) {
		struct v90port *p0 = &l->port[0];
		int k, f = -1;

		/* the same family read twice, up to three tries: one spoiled read
		 * must not turn a dual board into a one-port one */
		for (k = 0; k < 3 && f < 0; k++) {
			part_reset(l, 0);
			f = slic_family(&p0->bus);
			if (slic_family(&p0->bus) != f)
				f = -1;
		}
		if (f == SLIC_FAM_3226X) {
			l->dual = 1;
			l->port[1].cs_idx = 0;
			l->port[1].owner = p0;
			l->port[1].bus.cid = 1;
			dev_info(dev, "dual-channel SLIC on chip select 0: port 2 is its second channel\n");
		}
		gpiod_set_raw_value(l->rst[0], 0);	/* back to reset; the port thread starts it */
	}

	for (i = 0; i < PORTS; i++) {
		struct v90port *p = &l->port[i];

		if (i >= l->ports) {
			dev_info(dev, "port %d: none on this board\n", i + 1);
			continue;
		}
		if (i && !l->dual && !port_there(p)) {
			dev_info(dev, "port %d: no SLIC answers, this is a one-port board\n", i + 1);
			continue;
		}
		p->misc.minor = MISC_DYNAMIC_MINOR;
		p->misc.name = i ? "v90line2" : "v90line";
		p->misc.fops = &line_fops;
		p->misc.parent = dev;
		r = misc_register(&p->misc);
		if (r)
			goto undo;
		p->thr = kthread_run(line_thread, p, "%s", p->misc.name);
		if (IS_ERR(p->thr)) {
			r = PTR_ERR(p->thr);
			p->thr = NULL;
			misc_deregister(&p->misc);
			goto undo;
		}
	}
	dev_info(dev, "PCM highway running, bit clock = PLL3 / %u\n", l->tdm_div);
	return 0;
undo:
	while (i-- > 0) {
		if (!l->port[i].thr)
			continue;
		kthread_stop(l->port[i].thr);
		l->port[i].thr = NULL;
		misc_deregister(&l->port[i].misc);
		gpiod_set_raw_value(l->rst[i], 0);
	}
	writel(0, l->tdm + T_INT_EN);
	return r;
}

/* on the way down: no battery voltage left on the line */
static void line_shutdown(struct platform_device *pdev)
{
	struct v90line *l = platform_get_drvdata(pdev);

	int i;

	if (!l)
		return;
	for (i = 0; i < PORTS; i++)
		if (l->port[i].thr)
			kthread_stop(l->port[i].thr);
	writel(0, l->tdm + T_INT_EN);
	for (i = 0; i < PORTS; i++)
		gpiod_set_raw_value(l->rst[i], 0);
	if (l->port[1].fxo)
		daa_hook(&l->port[1].bus, 0);
	if (l->fxo_rst)
		gpiod_set_raw_value(l->fxo_rst, 0);
	if (l->relay)
		gpiod_set_raw_value(l->relay, 0);	/* the jacks joined, as with the power off */
}

static const struct of_device_id line_of_match[] = {
	{ .compatible = "v90d,ht802-line" },
	{ }
};

static struct platform_driver line_driver = {
	.probe = line_probe,
	.shutdown = line_shutdown,
	.driver = {
		.name = "v90line",
		.of_match_table = line_of_match,
		.dev_groups = line_groups,
		/* there is no remove(): an unbind through sysfs, with the
		 * ports open and their threads running, took the kernel down */
		.suppress_bind_attrs = true,
	},
};
builtin_platform_driver(line_driver);

MODULE_DESCRIPTION("v90d telephone lines of the HT802");
MODULE_LICENSE("GPL");
