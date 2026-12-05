# Supported boards

v90d is a Grandstream HT80x firmware, and also runs on the Obihai OBi200
(below). This lists the boards it is known or expected to run on, and what
"supported" means for each.

v90d will not start on a board it does not recognise, **by design**. The
loader reads the board's part number from the stock `factory` partition and
runs v90d only if that number is in its built-in list; on any other board it
hands control straight back to the stock firmware. So an unlisted board is
never left running v90d and cannot be bricked by trying one: it simply boots
stock as before.

## Boards

| Board | Hardware | Part number | SoC | FXS ports | SLIC | Status |
|---|---|---|---|---|---|---|
| HT802 | V2.5A | `9610003725A` | DSPG DVF9918 | 2 | 2 × Si3217x | **Tested** |
| HT802 | V1.6A | `9610003716A` | DVF99 (same device tree) | 2 | 1 × Si3226x (Si32260, dual-channel) | **Confirmed by its owner** (issue #4) |
| HT802 | V1.5A | `9610003715A` | DVF99 (expected) | 2 | 1 × Si3226x (expected, as the V1.6A: one SLIC by the jacks, two DC-DC coils) | **Confirmed by its owner** (issue #48, v0.14.5-rc1: a V.90 call to data mode) |
| HT802 | V2.1A | `9610003721A` | DVF9918 (expected) | 2 | 2 × Si3217x (expected) | **Confirmed by its owner** (issue #26, v0.11.1-rc1) |
| HT802 | other V2.x | not yet known | DVF9918 (expected) | 2 | 2 × Si3217x (expected) | **Expected, untested** |
| HT801 | V1.0A | `9610003610A` | DSPG DVF9918 | 1 | 1 × Si3217x (factory data) | **Confirmed by its owner** (a V.90 call) |
| HT801 | V1.0A | `9611003610A` (a flash dump) | DVF99 (same device tree) | 1 | 1 × Si3217x (factory data) | **Accepted by the loader, untested** |
| HT801 | V1.1C | `9610003611C` | DVF99 (same device tree) | 1 | 1 × Si3217x (factory data) | **Accepted by the loader, untested** |
| HT801 | V1.1A | `9610003611A` | DSPG DVF9918 (measured) | 1 | 1 × Si3217x (measured) | **Runs v90d from flash** (loader, network with IPv6, web, one FXS port; no dial-up call through it yet) |
| HT801 | V2.x | not yet known | DVF9918 (expected) | 1 | 1 × Si3217x (expected) | **Expected, untested** |
| HT801 | V3.0A | `9610003630A` | DVF99 (chip marked DVF99185) | 1 | 1 × Si3226x (Si32260, dual-channel; port 1 its channel 0) | **Accepted by the loader, untested** (issue #75; flash chip and Ethernet PHY not yet known) |
| HT813 | not yet known | `9610006311A` | DVF99 (measured) | 1 (and 1 FXO) | 1 × Si3217x rev C (measured) | **Runs v90d from flash, bring-up** (loader, network on the WAN and LAN ports, web, the FXS port answers a modem; the FXO is a dial-out modem over TCP, Phone > Modem (FXO); see below; issue #47, PRs #57–#60 by marrold) |
| HT802V2 | V2.0A | `9610009420A` | Rockchip RK3308H | 2 | Si32283 ProSLIC | **Rockchip; under investigation** |
| Obihai OBi200 | 1.4 | (none) | Marvell FFxAV (88E7251 family), ARM926 | 1 | 1 × Si3226x (channel 0 wired) | **Tested** |
| Obihai OBi202 | not yet seen | (none) | the same platform (expected) | 2 | 1 × Si3226x, both channels (expected) | **Not yet: needs work** |

The two Obihai boxes are not Grandstream boards, and the loader above plays
no part in them. See "The Obihai OBi200" below.

## What the status words mean

- **Tested** — v90d has been installed on a real unit of this board and a
  dial-up call made through it. For the HT802 this is the reference unit,
  from stock firmware 1.0.65; its facts are in `HARDWARE.md`. For the OBi200,
  one unit on the community firmware; its facts are in `fw/obi/README.md`.
- **Confirmed by its owner** — v90d has been installed on a real unit of
  this board by someone outside the project, who reported the network and
  phone ports working (battery, dial tone); for the HT801 V1.0A, a V.90
  dial-up call (PROGRESS.md). The unit is not here to measure. The loader
  still treats the board as untried (`LD_BOARDS_TRIED`): a start is
  confirmed only once the network has been heard.
- **Expected, untested** — Grandstream ships one firmware for the HT801 and
  HT802 (the stock image branches on the model for the number of ports
  only), and the stock board tables give these boards the same DSPG DVF9918
  SoC and the same Si3217x SLIC family as the tested unit. So the code is
  expected to work: the modem, PPP, web interface, loader and flash tooling
  are all SoC-level and unchanged, and a single FXS port is already a
  first-class mode in the daemon, the settings and the web pages. But no
  such unit has been tried, and **the loader does not yet carry its part
  number, so it will not start there** until a board is added (below).

- **Accepted by the loader, untested**: the part number is in the loader's
  list, so v90d starts on this board, and the line driver brings up one port
  when no second SLIC answers. Nobody has run it there. See the HT801 section
  below for what is known and what can go wrong.

- **Not yet: needs work** — the board is expected to be close enough that
  most of v90d runs unchanged, but a known part is missing (for the OBi202:
  its second port and its LAN set-up). Do not install v90d on it yet.

- **Rockchip; under investigation**: this board is a Rockchip RK3308 platform
  (not the DVF9918) running signed firmware. The stock upgrader refuses v90d
  because the image is not signed, so the normal install path is closed.
  Whether v90d can still be booted another way (over the RK3308 MaskROM, or by
  writing kernel and rootfs under the signed U-Boot) is an open question
  (below), not yet decided either way.

## The HT813 (bring-up)

The HT813 has one FXS port, one FXO (LINE) port and two Ethernet ports (WAN
and LAN). Its stock firmware 1.0.19.6 is the HT80x platform: the same
container format and key, U-Boot, partition map and kernel. Its files carry
model key 0xFD23, hardware bits 0x007F, mask 0, generation 0 and no cpu text,
and `make -C fw release` builds `v90d-ht813fw.bin` that way. The HT813 work
(issue #47, marrold's PRs #57 to #60) has been in main since PR #62
(2026-12-02), on libv90modem 0.8.0. From v0.16.0 every release carries
`v90d-ht813fw.bin` (`release.yml`), so the update check finds it too. Each
release is bench-tested on our HT802 (this work changed v90line.c and the
HT802 device tree); we have no HT813, so the HT813 file is tested by its
owner.

Seen on one unit (label 961-00063-11A004, factory text `9610006311A`), from
the stock upload of `v90d-ht813fw.bin` renamed to `ht813fw.bin`:

- The stock upgrader takes the file and the loader starts v90d; the start is
  confirmed by the network.
- Ethernet: the SoC's one MAC goes to a Realtek RTL8304MB switch (RMII,
  100 Mbit/s full duplex; the switch named in the stock kernel), which
  drives both jacks. The stock firmware programs it and splits the two
  into `eth0` (LAN, the left jack next to the DC input, its own subnet)
  and `eth1` (WAN, where it takes its address by DHCP). Under the HT80x
  device tree v90d took its link from the PHY at MDIO address 0, the
  switch's LAN port, and was reachable on LAN only. The HT813 has its own
  device tree (`dvf99-ht813.dts`): the link to the switch is fixed, as in
  Grandstream's GPL tree, and the switch is left as it starts. v90d then
  has its network (address by DHCP, web page) on WAN and on LAN alike: one
  interface, `eth0`; nothing separates the two jacks as stock does.
- 32 MB RAM, Winbond W25Q128FV.
- The SLIC: id 0xB2 (Si3217x rev C) on the first chip select, up with a
  59.0 V battery; nothing answers on the second.
- A relay (`RL1_CTRL`, AGPIO18 in Grandstream's GPL tree
  `ht813_9610006310a.dts`) joins the phone jack to the LINE jack while it
  rests; the stock driver drives it high at start. Undriven, the phone jack
  had no line voltage although the SLIC was up. Our device tree names the
  pin and fw/rcS switches it on, on an HT813 only (v90line's `relay`
  attribute); with it on, the phone jack carries the SLIC and a modem on it
  gets an answer.
- The FXO (LINE jack) is a separate Si3050 with its line-side part (line-side
  ID 3), on the line's second chip select with its own reset on EGPIO18, as
  in the GPL tree; the same control octets as the ProSLIC. fw/rcS gives it
  port 2's place as `/dev/v90fxo` on an HT813 (fw/drv/daa.c, 16-bit linear
  PCM in slot 1). With LINE cabled to the box's own PHONE jack it goes off
  hook, and digits dialled through it reach v90d's answering side.
- The FXO's line profile is 600 ohm with the stock firmware's matching
  hybrid (`DAA_FXS600`, fw/drv/daa.h), for a LINE jack cabled to an FXS
  port: against the box's own FXS the UK complex impedance left an echo
  only 10.9 dB down; 600 ohm gave 33.9 dB, with the hybrid 40.3 dB. The
  country profiles (UK, USA, TBR21) are there for a real exchange line but
  not selectable yet.
- The FXO is a dial-out modem (srv/dialout.c, srv/dialsvc.c): a host on the
  network connects to a TCP port, raw or telnet with the Com Port Control
  Option (RFC 2217, srv/rfc2217.c: DTR, DCD and RI as well), and gets a
  Hayes AT command set. Both services are off until the owner gives them a
  port on the web page Phone > Modem (FXO) (`[dialout]` in the settings
  file); on an HT813 the phone port's page is then Modem (FXS). The modem
  itself is set by AT commands. ATD dials,
  libv90modem's calling modem connects (V.90, V.34, V.32bis, V.22bis,
  V.22, V.21), V.42 and compression as negotiated, then data. How to use
  it: README.md, "The dial-out modem (HT813)".
- Against v90d's answerer on an HT801 over the analogue line (the HT813's
  LINE jack cabled to the HT801's phone jack, no SIP in between): V.34 at
  28800 both ways, 37.3 dB SNR; V.90 at 37333 to 41333 bit/s down and
  26400 to 28800 up, 44 to 49 dB SNR (PROGRESS.md). Three things it took:
  - the calling modem's echo canceller placed where the FXO's echo is: it
    comes back 294..295 samples late, 264 of them the driver's own path
    (v90line's `echo_delay`, which the dial-out reads); at 0 the receiver
    stopped near 30 dB (needs libv90modem 0.7.8 or later; main has 0.8.0);
  - the line interface's DC offset taken out of what it hears
    (`dialout_dcblock`, a one-pole blocker at 0.6 Hz): the Si3050 adds a
    steady offset after its own high-pass filter, about -20 units at its
    200 Hz setting, and the V.90 receiver's equaliser turns it into a
    constant slicer error (83 % of its error power; V.90 had stopped at
    30666 down). In the daemon, not the library: in back-to-back calls the
    digital modem's own signal carries DC;
  - the Si3050's 200 Hz FIR high-pass (its default). The 5 Hz setting
    fails V.90 every time (the channel's low-frequency tail is longer
    than the receiver's 16 ms span), and its IIR filter is no better.
- The default stays `AT+MS=V34`: when V.90 cannot fit a PCM constellation
  the calling modem clears down instead of falling back to V.34, so on an
  unknown line V.34 is the one that connects. `AT+MS=V90` offers it.
- Not done yet: busy and ringback detection (the result codes BUSY and
  NO ANSWER are never given; a busy line ends in NO CARRIER after S7),
  dial tone is told by its power alone, the line profile is fixed at
  600 ohm, and only the HT801's FXS has been dialled, not a real
  exchange line.

## The Obihai OBi200

A different maker and platform, done a different way. The HT80x get a whole
system of ours (kernel, loader, flash sets). On the OBi200 v90d replaces only
the maker's application, in the box's `/obi` flash part (2.25 MB, of which
v90d uses about 95 %), and brings **its own Linux 6.6 kernel** there: the
maker's kernel (2.6.30, Marvell's board support, never published as source)
boots first and `/obi/obi` starts ours from RAM. U-Boot, the maker's kernel in
the flash, the community firmware's root file system and the recovery mode
stay as they are. How to build, install, update and go back is in
`fw/obi/README.md`; the facts about the box are at its end.

What that means for an owner:

- **It installs wherever the community firmware does** (arrynrob13 at the
  time of writing, from obifirmware.com): `v90d-obi200.fw` is that firmware
  with v90d in it, so the box must take files the maker did not sign, by the
  community's route (directly on stock before build 5853, after its
  `bypass-uboot-mod` on later ones). Tested from the community firmware;
  the stock routes not yet with v90d.
- **Each release carries `v90d-obi200.fw`**, built by the release CI from
  the community firmware file (it is that file with our `/obi`). The builder
  is there too, for anyone who wants to make it themselves.
- **If our kernel does not come up**, the box restarts and stays on the
  maker's kernel (v90d runs there too) until the power is cut.
- **The way back is always open.** Uploading the community firmware file on
  v90d's Firmware page restores the maker's application (only `/obi`
  differs), and v90d never writes the boot loader or the box's recovery
  mode, which takes any firmware file.

What was tried, on one OBi200 (hardware 1.4, from the community firmware
8680EX-arrynrob13): it starts our kernel from flash by itself, also after a
power cut; the network comes up by DHCP; a U.S. Robotics 56K calls in at
V.92 54 666 / 33 333 bit/s and gets PPP and the internet through the box's
NAT; updates and the way back through the Firmware page, under either
kernel; the power and phone lights.

How the box differs from the HT80x, inside: the drivers for its Marvell
FFxAV chip (Ethernet and its switch, SPI flash, watchdog, lights, the SLIC
and the audio DMA) were reconstructed from the maker's kernel and modules
(`fw/kernel/*-NOTES.md`); the telephony driver keeps the maker's module's
interface, so the same small line program (`fw/obi/obiline.c`) serves the
daemon under either kernel. Under the maker's kernel, which has no TUN
driver and no nftables, the daemon uses the kernel's PPP over a
pseudo-terminal and `iptables` instead (both fall back by themselves).

**The OBi202** (two phone ports and a second Ethernet port for a router mode)
is expected to be the same platform with both channels of the Si3226x wired.
v90d does not run there yet: the line program drives channel 0 only, and the
launcher sets the LAN up the OBi200's way, while the maker's application
builds a bridge and VLANs on the OBi202. Other Obihai models (OBi1xx, OBi3xx,
OBi5xx, OBi2000) have not been looked at.

## The HT802V2 (Rockchip RK3308, signed firmware)

The **HT802V2** is a newer product than the HT802 this firmware was built on,
not a hardware revision of it, and it is a completely different platform. From
a board photo (silkscreen `HT802_V2_MB_V1.0A`, 2025-06-12) the parts are:

- **SoC: Rockchip RK3308H** (quad Cortex-A35, ARMv8). Not the DSPG DVF9918.
- **SLIC: Si32283-FM** (Silicon Labs / Skyworks Si3228x ProSLIC, dual-channel
  FXS). The same ProSLIC family v90d already targets (`refs/si3226x-facts.md`):
  raw PCM to the host, no closed voice DSP.
- **Flash: XT26Q01CWSIG** (XTX), a 1 Gbit (128 MB) SPI NAND.
- **Ethernet PHY: RTL8201F** (Realtek 10/100).
- A **`DEBUG` header at `J404`**, almost certainly the UART console.

It runs a signed firmware generation (issue #1): stock 1.0.15.x, dropbear SSH
into a restricted "HT802V2 Command Shell" with no shell escape, lighttpd, and
a `status` that reports `Certificate Type: ECDSA+SHA384` and `SecureStatus: 3`.

### The stock upgrader will not install v90d on it

The v90d install path depends on the stock upgrader accepting an unsigned,
repacked image: on the generation this project targets the flasher checks only
the container magic, a 16-bit checksum and version/generation/hardware
compatibility, with no public-key signature (`HARDWARE.md`, "Firmware image
format"). The stock `ht80xv2fw.bin` (1.0.15.x) was downloaded and read with
`mkgsfw.py`. It keeps the same base format (magic `0x23C97AF9`, same
32-character header key, model key still `0xFD21`) with three changes from
1.0.65:

- a 256-octet high-entropy block (a signature / certificate) in front of the
  container magic, which now sits at file offset `0x100`;
- a slimmed directory that carries only the magic and the four partition
  names, with no sizes or versions;
- the file header beyond offset `0x20` and the whole payload are now encrypted
  under a key the old body-key derivation does not produce (in 1.0.65 the
  header past `0x20`, including the CPU field, was plaintext). Only the first
  32 octets of each 512-octet partition header still decrypt with the stock
  key, which is enough to read the version, size and image id.

The four partitions (genuine 1.0.15.x, versions matching a running unit):

| partition | version | payload | flash capacity |
|---|---|---|---|
| `ht80xv2boot` | 1.0.15.2 | 676 KB | 1 MB |
| `ht80xv2core` (kernel) | 1.0.15.2 | 2.9 MB | 5 MB |
| `ht80xv2base` (rootfs) | 1.0.15.3 | 9.1 MB | 15 MB |
| `ht80xv2prog` (app) | 1.0.15.3 | 5.2 MB | 26 MB |

Because one universal file installs on every unit, the payload key is not
device-unique: it is a new fixed key inside the upgrader or a new derivation,
and the binary that holds it is inside the encrypted rootfs. So the firmware
file yields the layout but not the boot images: U-Boot, the kernel and the
rootfs cannot be extracted from it, and the SoC cannot be confirmed from it
(the RK3308 identification is from the board, not the file). `mkgsfw.py` also
cannot forge the 256-octet signature, so a repacked image is refused.
Uploading through the stock page is a dead end.

### Whether v90d can run at all, in Rockchip terms (assume OTP burned)

The RK3308 enforces secure boot only if a hash of the signing key is burned
into on-chip OTP, and on this SoC that burn is done by the signed firmware
itself: Rockchip's secure-boot note says the loader writes the key hash to OTP
during startup and enables secure boot. So any unit that has ever booted
Grandstream's signed firmware has almost certainly already burned its OTP, and
`SecureStatus: 3` is consistent with that. We therefore **assume OTP is
burned** on any field unit. The unburned state, in which MaskROM would accept
our own loader, would exist only on a factory-fresh board that had never
booted, which is not a realistic unit to obtain.

Two consequences of assuming OTP burned:

- **MaskROM is not a route for us.** With OTP burned, the BootROM verifies the
  loader even in USB download mode, so `rkdeveloptool` will not run our own
  DDR-init or U-Boot, and MaskROM cannot be used to dump the NAND either: it is
  signature-gated. (The "RK3308 DDR security issue" Grandstream patched in
  firmware 1.0.9.3 is not a bypass. It most likely refers to enabling DDR data
  scrambling, a hardening feature, not a hole. No public CVE or exploit maps
  to it.)
- **The one live route is kernel and rootfs replacement under the genuine
  signed U-Boot.** The BootROM forces a genuine U-Boot, but that U-Boot may or
  may not verify the kernel it boots. If it does not, we write only the core
  (kernel) and rootfs partitions, leave the signed U-Boot in place, and it
  boots v90d, exactly as v90d already installs on the DVF9918. Safety rule:
  never rewrite the loader, so the genuine signed U-Boot always comes up and
  can re-flash.

Unlike the DVF9918, the RK3308 is a fully documented, open SoC: mainline
U-Boot and Linux, and a public TRM. A v90d port would be a real ARMv8 port
(new kernel config and device tree, a Si32283 driver, RK3308 audio / TDM
routing, a new boot story), but every piece is supported upstream, and the
modem, V.42, V.90, V.92, PPP and web stack is SoC-agnostic C that moves across
unchanged.

### What a UART log from J404 decides

The log answers two questions, and the pair gives four outcomes:

- **Q1: can autoboot be interrupted to a U-Boot console?** (a "hit a key"
  prompt, versus `bootdelay=0` blowing straight through, as on the OBi302).
- **Q2: does the signed U-Boot verify the kernel?** (a verify step and a
  refusal, versus loading and jumping).

1. **Console yes, no kernel verify (the win).** RAM-boot v90d first, writing
   nothing: load kernel and rootfs over the console (ymodem, or TFTP if U-Boot
   brings up the network) and `bootm`. If it runs, write only kernel and
   rootfs to NAND from U-Boot and leave the signed U-Boot. Recovery is the
   signed U-Boot re-flashing stock.
2. **Console yes, kernel verified.** The signed U-Boot refuses our kernel.
   Narrow: look for an unverified boot path (some builds verify the flash boot
   partition but `bootm` a RAM or TFTP image without checking, or have a
   recovery mode that skips verify). If the verify is airtight, closed short of
   a signing key or a U-Boot bug.
3. **No console, no kernel verify.** Use an external SPI-NAND programmer on the
   `XT26Q01`: dump it, disassemble the stock U-Boot to confirm it does not
   verify the kernel, then write kernel and rootfs back with the programmer.
   Riskier (no RAM-boot dry run) but recoverable by reprogramming stock.
4. **No console and kernel verified.** Closed, short of fault injection on the
   BootROM.

Either way the log also hands us the port's boot parameters: the U-Boot
version, DDR and load addresses, kernel command line, console baud, and the
NAND/mtd partition map. A NAND dump (for the real images and the stock device
tree) now means an external programmer on the `XT26Q01`, not MaskROM, since
MaskROM is signature-gated once OTP is burned.

### What the first UART log shows

A power-on capture from `J404` (115200 8N1) gives the Rockchip boot chain up to
U-Boot: the DDR init blob (64 MB DDR2), ARM Trusted Firmware (`BL31 v1.3`, built
Oct 2021, no OP-TEE), then the hand-off to U-Boot at `0x600000`. Two facts fall
out of it:

- **The normal world is 32-bit.** The log says `Next images boot on AArch32
  mode` and `SPSR = 0x1d3` (AArch32, SVC, ARM state, little-endian), and
  `0x600000` is the usual RK3308 32-bit U-Boot base. So U-Boot and the kernel
  are built ARMv7, not ARM64. v90d's userspace is already 32-bit ARM, so a port
  keeps the same ABI for the daemon, modem, PPP and web stack: it is a new
  kernel, device tree and SLIC driver, not a word-size change.
- **U-Boot is silent.** Every stage up to BL31 prints on the pad, then U-Boot
  (now running at `0x600000`) prints nothing: no banner, no autoboot prompt. The
  Rockchip stages share one debug UART, so this is almost certainly a suppressed
  production console (`silent=1` / `CONFIG_SILENT_CONSOLE`), not a different
  port. A silenced console usually still reads the line, so it may still be
  interruptible.

So Q1 and Q2 are still open, and the **RX line is the next thing to confirm**: a
working RX lets us try to break into the console as BL31 hands off, and, if the
console is silent end to end, lets us read whether the kernel prints a command
line and mtd map later. The ATF vintage (v1.3, Oct 2021) pins this to the RK3308
Linux SDK whose U-Boot is 2017.09, which verifies the kernel only when a signed
FIT image was shipped with `FIT_SIGNATURE` turned on; a plain kernel boot is not
verified. That leans toward Q2 being favourable, but it is unproven.

A later test settled both questions, and closed the on-device route. RX works,
the console does not break in (tried repeatedly), and nothing prints for five
minutes after `SPSR = 0x1d3`. So the signed U-Boot is silent end to end and
gives no console and no kernel output: RAM-boot and writing kernel and rootfs
under the signed U-Boot are both out, short of an external SPI-NAND programmer.

### The practical path: v90d off the box, over a SIP ATA

Because the modem is SoC-agnostic DSP on 8 kHz samples, it does not have to run
on the box at all. The HT802V2 stays on stock firmware as a plain SIP ATA; a PBX
(Asterisk) bridges the call to the v90d modem over its AudioSocket interface, and
v90d answers on Linux. The caller's hardware modem dials the ATA as before. This
runs today, on any ATA or PBX, and sidesteps the signed firmware entirely.

The target is **V.34**, not V.90: V.90 and V.92 need the answering side to place
exact PCM codewords on a clean digital path, which a transcoding SIP leg does not
give; V.34 (up to 33600 both ways) is analogue and survives. It needs G.711 end
to end (no lossy codec such as G.729 or Opus), echo cancellation and any
fax/modem DSP off, and a fixed or absent jitter buffer (an adaptive one forces
retrains). AudioSocket carries 8 kHz 16-bit linear, which libv90modem already
accepts (`rx_linear`), so no G.711 round-trip is needed on our side. First tried
by willsowerbutts against the HT802V2 on stock firmware, and it works.

## The HT801, from two flash dumps

Two complete flash dumps of HT801 units are public
([crvallance/Grandstream-hax](https://github.com/crvallance/Grandstream-hax)).
Read as facts, compared with the tested HT802:

- Part numbers `9611003610A` and `9610003611C` (hardware V1.0A and V1.1C).
  In these numbers `36` is the HT801, `37` the HT802, and the last three
  characters the hardware version.
- The two HT801 device trees are identical to each other, and differ from
  the HT802's only in the second SLIC: one chip select (the HT802's port 1),
  one reset line, one interrupt line.
- The flash layout is the HT802's, partition for partition.
- The factory data gives the same SLIC family, converter type and
  protection setting as the HT802, with one SLIC device instead of two.

What v90d does with that: the loader accepts both part numbers, and the line
driver asks the second chip select whether a SLIC is there before it makes
the second port. On an HT801 the daemon then runs with one line and the web
pages show one port. On the tested HT802 this was checked: both ports found,
a call made through port 2.

A real HT801 V1.1A (`9610003611A`, stock 1.0.65.3) has now run v90d from
flash (2026-11-24). `v90d-ht801fw.bin` was installed through the stock
upgrade page; the loader then started our system from set A, the daemon,
the web interface and the single FXS port came up (the line driver found one
port, as expected), the board was recognised (`9610003611A known`), and the
start was confirmed (the loader's try counter cleared after a minute), with
the stock firmware left good in set B. No dial-up call has been placed
through it yet. Its flash is a Winbond W25Q128FV (JEDEC `0xEF4018`), the
Ethernet PHY a Micrel KSZ8081 (`0x00221561`) on the generic PHY path; both
are driven by the existing code. An earlier report that our QSPI driver
could not bring this flash up was wrong: it came from a stale kernel image
built before the Winbond id was added to the chip table (commit dd84708).
Rebuilt from this branch, the driver identifies the chip and reads the flash
on the first try.

The HT801's stock upgrade page requires its own file (`v90d-ht801fw.bin`):
the upgrader checks the part names, model key at offset 0x1A (`0xFD20`;
the HT802's is `0xFD21`), and hardware bits (`ffff` vs. `7fff`). The
system in it is the same kernel, named `v90d ht801 VERSION` instead of
`v90d ht802 VERSION`; once v90d runs, its Firmware page writes only an image
named for the box's own model. One unit reports `9610003610A` for a V1.0A, one
digit from the dump's `9611003610A`; both are accepted.

What was not known before the first units ran it (points 1 and 2 are now
settled for the V1.0A and V1.1A, see below):

1. **Ethernet.** The firmware does not name the PHY: the device tree says
   only RMII at 100 Mb (the same words in all three), the factory data has
   no record that differs for it, and the stock kernel asks the chip for
   its identity when it runs. V1.x boards are reported to carry a KSZ8081,
   the tested V2.5A unit a YT8512H. That should not matter to v90d: the
   box's own boot loader, which v90d leaves in place, resets the PHY and
   sets its clock on every start, and our kernel then talks to it with the
   generic driver at MDIO address 0, which is where the vendor's published
   source puts the KSZ8081. It is not proven until seen on a unit, so on
   these boards a start is confirmed only once the network port has
   received something: a box whose Ethernet does not work goes back to the
   stock firmware by itself after three starts. (So does one that is
   started three times in a row with no cable in.)
2. **SLIC revision.** The driver starts revision C of the Si3217x and of the
   dual-channel Si3226x only. Another revision is refused cleanly (no battery
   voltage, a line in the log), and the port stays dead.
3. **V2.x HT801 units** have a part number that is not in the list yet.

Since then two HT801s have run v90d, both installed from their stock
upgrade page:

- **V1.0A (`9610003610A`)**, by its owner: the network came up and a V.90
  call connected (PROGRESS.md).
- **V1.1A (`9610003611A`)**, here: it runs v90d from flash on its KSZ8081
  and Winbond flash, with the web interface, its one FXS port and IPv6 (it
  took an address and a NAT64 prefix from a router advertisement and
  brought up the callers' translator). No dial-up call has been made
  through it yet.

That settles points 1 and 2 for both units: the Ethernet works on the
generic driver, and the SLIC is a revision the driver starts. The V1.1C
and the dump's `9611003610A` are still untried.

Installing from the stock web page, with the network cable plugged in, is
how both units were done, and is the way to install on an HT801. For an
untried revision, a first start from RAM (`fw/tools/ramboot.sh`, which
writes nothing) with a serial console attached is the cautious way.

The HT801 images carry their own device tree (`dvf99-ht801.dts`): the
HT802's with `v90d,ports = <1>` on the line, so the line driver makes one
port and never asks the second chip select, and the web pages name the box
an HT801. On a board with one dual-channel SLIC that matters: the driver
would otherwise make port 2 of its second channel, as on the HT802 V1.x.

**V3.0A (`9610003630A`, issue #75)**: stock 1.0.65.3, the SoC marked
DVF99185 and one Si32260, the dual-channel Si3226x the HT802 V1.x carry.
Port 1 is taken to be its channel 0 (as on the OBi200, whose Si3226x has
channel 1 unwired); it is started alone, the single-channel way the OBi200
runs. The loader accepts the part number; nobody has run v90d on one yet,
and its flash chip and Ethernet PHY are not yet known. A flash chip the
loader does not know hands the box back to stock (as on issue #4 at first).

## Flash chips and Ethernet PHYs

HT80x boards ship with different parts for the 16 MiB QSPI flash and the
Ethernet PHY. The loader and kernel now handle the ones the stock firmware
does (its chip table and PHY set, studied from the vendor GPL kernel; our own
clean code, `refs/qspi-chips.md`):

- **Flash (16 MiB, the only size the A/B layout fits):** EON EN25QX128A
  (the reference unit, tested), Winbond W25Q128FV (`ef4018`/`ef6018`),
  GigaDevice GD25Q128 (`c84018`), Micron N25Q128 (`20ba18`). The loader reads
  the JEDEC id and drives each one's quad mode; a flash chip it does not know
  is handled like an unknown board (hands back to stock, no brick).
- **Ethernet PHY:** the stock kernel uses the generic PHY path, so every IEEE
  PHY works without a chip-specific driver, and we build none: the Micrel
  driver stopped the V1.x boards (KSZ8081) from booting (0.7.2, issue #4),
  and Linux's Motorcomm driver does not cover the HT802 V2.5A's YT8512H,
  which the generic driver has always run (`fw/kernel/ht802_defconfig`).

The **SLIC** is the exception: the vendor's line bring-up and its RAM patch are
in closed userspace, not in the GPL, so v90d's SLIC support is written from the
Silicon Labs documentation and confirmed on a unit, per part and revision. It
drives the Si3217x **rev C** (patch-free, the reference unit) and the
dual-channel Si3226x **rev C** (patch-free; the issue #4 HT802 V1.6A, both
channels started together, `slic_dual_init` in `fw/drv/slic.c`). Another
revision is a separate bring-up: it needs that revision's data and a unit to measure battery
and ring voltage on, and it fails safe until then (the port stays dead, logged).

## Adding a board

The code that is specific to a board is small and in three places, so
bringing up a compatible board is mostly reading values off a unit, not
writing new code:

1. **Part number** — read it from the unit (the label, or flash offset
   `0x4020` in the `factory` partition) and add it to `LD_BOARDS` in
   `fw/loader/boot.h`.
2. **SLIC wiring** — the reset, chip-select and interrupt GPIOs and the pin
   mux, in `fw/kernel/arch/arm/boot/dts/dspg/dvf99-ht802.dts` (and the
   `v90line` driver). On the HT801 only one SLIC is populated; its pins are
   likely the HT802's port-1 SLIC, to be confirmed from the board's own
   device tree. The driver finds out by itself whether the second SLIC is
   there.
3. **Flash layout** — the set A/B core and base offsets in
   `fw/loader/boot.h`. The HT801 and HT802 use the same 16 MiB flash and the
   same stock firmware, so these are almost certainly identical; confirm
   with `/proc/mtd` on the unit.

Then, before ever writing flash, RAM-boot the image on the unit with
`fw/tools/ramboot.sh` (it writes nothing) and confirm the FXS port(s), the
SLIC DC-DC ringing supply (`fw/tools/slicpoke`) and the flash map. Only once
the no-serial recovery path is proven on the board does it move from
"expected" to "tested". See `HARDWARE.md` for the HT802 facts and the
starting points for the HT801 and other HT802 revisions.

## The one electrical risk

The Si3217x needs the right DC-DC converter configuration loaded at init
(the stock board table carries a DC-DC type per model). If a board's ringing
supply differs from the tested HT802's, those init values need matching
before ringing is trusted. This is the same risk that was cleared on the
HT802 and is checkable on the bench without writing flash.
