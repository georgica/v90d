# v90d: a dial-up server in a Grandstream HT802

v90d is replacement firmware for the Grandstream HT802 analogue telephone
adapter. It turns the box into a small dial-up internet provider: plug an
old computer's modem into one of the two phone ports, dial the number, and
the modem connects (up to V.90 / V.92 speeds) and gets a PPP session that is
routed out of the box's Ethernet port. No phone line, no SIP, no PC in
between.

It also gives bulletin boards their telephone numbers back: dial
**227 835 3422** from a terminal program and the box joins the call to
Telehack on the internet, the way boards were called before there was a
web. More than a thousand boards have a number, and **1 800 BBS DIAL** is
the operator.

It installs from the stock firmware's own upgrade page with one file, and
the stock firmware stays in the box, one click away.

## What it does

- Answers a modem on either phone port: V.92, V.90, V.34, V.32bis, V.22bis,
  V.22, V.21, Bell 212A and Bell 103, with V.42 error correction and V.42bis / V.44
  compression.
- Can also offer the two pre-V.90 56k schemes to a modem that speaks one:
  x2 (U.S. Robotics, 1997) and K56flex (1996, experimental). Both are
  answering only, off by default, and share one call at a time; see "Modems".
- PPP server with users and passwords, MPPC compression and optional
  Van Jacobson TCP/IP header compression (RFC 1144: Windows' "Use IP
  header compression", classic Mac OS, BinModem), which makes typing in a
  remote session much quicker at modem speeds;
  MPPE encryption for any caller that asks for it, with no setting (MS-CHAPv2
  is offered first; 128-bit keys, or 40/56-bit for Windows 9x/ME without
  the 128-bit upgrade), NAT to the
  network on the Ethernet port, DNS handed to the
  caller. Logins can go to a RADIUS server first, with the box's own user
  list behind it (below).
- Telephony the way an exchange does it: dial tone, tone or pulse dialling,
  ringing tone, busy, a number per port (North American or European tones).
- A service per port:
  - **Internet**: the plain connection.
  - **Archive**: web names are steered to Protoweb, so period browsers get
    period sites.
  - **Dreamcast**: what a Dreamcast's built-in modem needs: no compression,
    the DNS servers of the Dreamcast Live community, the packet fixes, the
    games' dead server addresses turned to today's, the games' ports let
    in. Optional switches (per port, off unless you turn them on): the
    console as a host of its own on the network (DHCP), port mapping on the
    router by UPnP, reporting to "Dreamcast Now", and a VPN for the IWANGO
    games (below).
  - **Saturn**: two consoles that telephone each other (NetLink), each
    dialling into its own box, joined over the network. Dial `0` to wait,
    `#a*b*c*d#` to call the player at that address. An optional matchmaking
    mode (off by default) pairs players who dial the same game through a
    match server and works through home routers. Speaks the DreamPi
    tunnel's protocol, so the other side can be a DreamPi.
  - **WebTV**: a WebTV or MSN TV box reaches WebTV Redialed, whatever
    number it dials (below).

  The two console services are written from the DreamPi project's
  published behaviour and tested against simulations; neither has been
  tried with a real console yet. The IWANGO games (Sega Tetris, Aero
  Dancing, Golf Shiyouyo 2, Daytona USA) reach their servers through an
  OpenVPN tunnel: turn the switch on and paste your own `.ovpn` profile on
  the Consoles page. v90d ships no profile or keys of its own; bring one
  from whoever runs that network. Not done: DreamPi's closed helper programs.
- A telephone number for every bulletin board and **1 800 BBS DIAL**
  (1 800 227 3425), on every port, whatever its service: see below.
- Numbers that connect straight to a service, raw or over telnet: your own
  and Netstalgia's (a game server, a text service): see below.
- A web interface, **V.9x-OS**, for all of it, laid out as a router's set-up
  pages: six tabs (Status, Phone Lines, Modem, Users, Services,
  Administration), and down the left the box's lamps, its lines at a glance
  and the pages of the tab. It has a Consoles page (the Dreamcast switches
  and the Saturn matchmaking switch) when a port uses one of those services,
  follows the box (both phone ports on an HT802, a single port on a one-port
  box), comes light or dark (the browser's choice, or the switch in its
  header), and fits a phone as well as a wide screen. See below.
- A **System Log** page under Status, and the same as a plain-text file at
  **`/log`** (behind the same login, Download log on the page): the
  box's recent log and the kernel's, to read or save and attach to a bug
  report, so a board that misbehaves need not be opened for a serial console.
  Nothing leaves the box on its own; the owner chooses to share the file.
  With the log level at debug, each call's PPP exchange is in it too: every
  LCP, login, IPCP and CCP packet each way, with the time (logins show
  their header only, never a password). A Windows caller that hangs up
  with error 742 shows in the log as "the caller asked for encryption ...
  and none was agreed" (it could not log in with MS-CHAPv2).
- A negotiation log for each call the modem ran for, linked from the Calls
  page: what we offered, whether the caller used V.8 and what its menu
  offered, how far the start-up got, each fallback tried for a modem without
  V.8, the modulation chosen and why it ended. For finding out why a modem
  does not connect. It opens on the page, to read or copy. Also as JSON; see
  [cfg/README.md](cfg/README.md).
- An optional update check (off by default, under System on the Settings
  page): once a day the box asks GitHub whether a newer release exists and,
  if so, offers it on the Firmware page with one-click install. It contacts
  no one until you turn it on, and installs nothing without a click. See
  [FLASHING.md](FLASHING.md).

## The web interface

Open the box's address in a browser. These are the real pages of an HT802
on the bench, during a V.92 call that logged in through RADIUS.

![The Status page during a call: Line 2 connected at 54666 / 40000 bit/s, the lamps, the recent calls](docs/img/webui-status.png)

| | |
|---|---|
| ![The same page in the dark look](docs/img/webui-status-dark.png) | ![On a phone: the tabs scroll, the lines at a glance on one strip](docs/img/webui-phone.png) |
| ![The login](docs/img/webui-login.png) | ![Users > RADIUS](docs/img/webui-radius.png) |

Every page carries the light and dark switch in its header (Auto follows the
browser). No page needs a script; none fetches anything from elsewhere.

## 1 800 BBS DIAL

Bulletin boards are still running, hundreds of them, reached over telnet
today instead of a telephone line. The box puts the telephone line back,
and gives every board a number:

- **227 and seven digits** is a board. 227 is BBS on the keys of a
  telephone, the seven digits are the board's name on the same keys, with
  zeros behind a short name: `telehack` is **227 835 3422**, `agency` is
  227 243 6290. Dial it and you are on the board.
- **1 800 227 3425** (1 800 BBS DIAL) is the operator. After "ANSI
  colour? Y/n" you get the BBS directory, the same list as the terminal
  menu's (below), with a `BBS:` line to type at. Type a board's name
  (`telehack`, `20forbeers`, ...) or its number and press Enter, and you
  are put through. In colour the list narrows to what you type as you type
  it; without colour it follows when you press Enter, which also opens a
  board's page when what you typed is only part of a name. The arrow keys
  (or Ctrl-E, Ctrl-X, `<` and `>`) move through the list, Esc clears the
  line, and Esc on an empty line hangs up.

Either with or without a 1 in front, on any phone port of the box, whatever
its service, from anything that can dial: HyperTerminal, Telix, Procomm, a
Commodore or Amiga terminal. The modem connects, with error correction if
the modem has it, and without PPP: the computer needs no TCP/IP at all. The
telnet negotiation stays inside the box; the terminal sees the board, ANSI
and all. When the board logs you off, a board's own number drops the line,
as it always was; through 1 800 BBS DIAL you are back in the directory.

The **BBS** page of the web interface (under **Services**) lists the boards with their numbers,
a hundred to a page, with a search by name or number.
The boards are those of the [Telnet BBS Guide](https://www.telnetbbsguide.com),
more than a thousand of them: a box that uses the numbers fetches the list
once a day and stays current without a firmware release. It comes from
[Netstalgia](https://netstalgia.online), which serves the guide's list
ready for v90d and signs it: a box takes only a list Netstalgia signed.
They go by the login names 2600.network uses for the same boards
(`20forbeers` for "20 For Beers BBS"). Where two names begin alike, the
second board takes the next free number, so look a number up on the page or
with `?` before you put it in a phone book. The list as it was at the release
([lists/bbs.txt](lists/bbs.txt)) is in the image and serves until the
first fetch or when the box has no way out. Only boards of the list can be called. The port's own
number is still the dial-up connection (a ten-digit one also with a 1 in
front, the way Windows dials it).

The idea is that of [2600.network](https://2600.network), which does this
for callers on the real telephone network; here it is one box and your own
telephone line to it.

## 1 776 869 3200: PROTOWEB

**776 869 3200** (PROTOWEB on the keypad, with or without the 1) is the old
web on any port whose service is the plain internet: the port's own dial-up
connection with its login, but every web, FTP and name lookup of that call
goes to the archive gateway (Protoweb's web as it was), as on a port set to
Archive. The port's own number stays the internet as it is. Netstalgia
answers the same number the same way.

## WebTV

Set a port's service to **WebTV** (Line page, or `service = webtv`) and plug
a **WebTV or MSN TV box** into it. Every call on that port is the box's,
whatever number it dials; its own numbers, **800 932 8800**
(1-800-WEBTV-00), **800 613 8199** and **484 820 1337** (with or without
the 1), answer at once, any other after a 3 second pause. On the two 800
numbers the call is offered V.34 at most (800 613 8199 is the toll-free
number a box with no TellyScript dials, and such a box hangs up above
33.6K); 484 820 1337, the 56K number, gets the port's own modulations. On V.34 the box is sent
no faster than its own line probe projected (its modem sometimes asks for
more and then fails error control); the log shows both rates after the
call. A box whose call-waiting detection is on can hang up after a short
stop of the data that it takes for call waiting; every stop is in the log
(`data stopped ...`), and turning that detection off in the box's dialing
settings is the fix. On every call, WebTV or not, the MSS of each TCP
connection's opening packets is lowered to fit the smaller of the two
sides' packet sizes (MRU), so a caller that takes packets under 1500 octets
still gets whole pages and images (up to 0.14.5 the full-size packets of a
download were dropped and it stalled); the log line `packet size: ...`
after the call shows both sizes, the connections held and any packet still
too big. The box answers no PPP echo request, so a WebTV port
sends it none (up to 0.14.1 a busy box was cut off after about 2 minutes,
"the caller stopped answering echo requests"). A WebTV Plus whose log shows a rate renegotiation
begun by the caller about every 22 s is running its modem's automatic
fall-forward (the factory default); `AT%E1` in its TellyScript turns that
off. The call is a dial-up
connection, but the box logs in with its own built-in name and password,
so any is taken, with no encryption and no terminal menu. For that call
the box's old service addresses (10.0.0.1, 10.0.0.2, 10.0.128.1 and
10.0.1.129) go to the **WebTV server** and its fixed name server to the
port's. A Dreamcast port sends 10.0.1.129, the address of WebTV for
Dreamcast (the Japanese WebTV client for the console), to the same server.

The WebTV server is chosen on the Services page (`[services]
webtv_server`): **WebTV Redialed** (the default; community.webtv.zone,
looked up every 10 minutes, 31.97.100.150 until a lookup has worked),
**HackTV Public Minisrv** (71.244.121.234), **ZefieTV** (216.126.232.171),
or the address of a server of your own, on your network if you like.
Netstalgia answers the same numbers the same way.

## 1 303 494 4774: the time

**303 494 4774** (with or without the 1), the number of NIST's Automated
Computer Time Service, gives the time on any port in ACTS's own format, so
the time-setting programs of the day and the NTP ACTS driver, which come set
to that number, work unchanged against the box. The box answers it while
its clock is set (NTP), at up to 9600 bit/s and on (V.32bis and below, as
ACTS) with no error control or compression: the banner, then a line a
second (each two seconds at 300 bit/s) with the Modified Julian Date, the
date and time in UTC, the US daylight time code and the on-time marker,
sent 45 ms ahead of its second. A program that echoes the marker has the
advance measured for its line, and the marker turns from `*` to `#` once
three measurements agree; `?` gives a short help. The call ends after 55
seconds. The number is fixed. Netstalgia answers the same number the same
way. The marker is within about 5 ms of its time: the box works in 10 ms
blocks.

## Numbers to services

A number can also connect a caller straight to one service on the internet,
with no PPP and no prompt. **Raw** passes what the modems send both ways as
it is, for a game or program with its own protocol: the AOL client of
Neverwinter Nights dials **1 696 738 4825** (NWN-REV-IVAL) and reaches the revived server.
**Telnet** says `Calling` and the name, then joins a board or text service.
The call ends when the service hangs up.

Put up to 16 numbers of your own under **Services**, on the **Numbers** page (number, host,
port, raw or telnet, a name); a host on your own network is fine. The box
also answers the numbers in [Netstalgia](https://netstalgia.online)'s
signed list of services, which it fetches once a day (switch it off on the
same tab and it never asks). Your numbers come first. The list as it was
at the release ([lists/services.txt](lists/services.txt)) is in the image.

## The callers' names

A dial-up caller's name server is the box itself (`[network] dns_relay`, on
by default): the box asks the DNS servers of the Network settings, or with
both empty the ones your network gave it, and passes the answers on. It
answers a question for IPv6 addresses (AAAA) itself, with none: the dial-up
link carries IPv4 only, and a caller with an IPv6 stack (Windows XP with
IPv6 installed, on a network that is mostly IPv6) would otherwise be handed
addresses it cannot reach. With it off the callers are given the two
servers to ask themselves, as before. A Dreamcast port keeps its own name
servers, and a call in archive mode keeps the archive's.

## IPv6

The box takes an IPv6 address on its LAN port when your network's router
offers one (Network page, IPv6, on by default), and with it the router's
IPv6 name servers. Its own connections to boards and services then go over
IPv6 or IPv4, whichever the name has and works. The dial-up callers stay on
IPv4 (their name server answers them no IPv6 addresses, above); on a
network with IPv6 alone their names still resolve, through the router's
name servers.

On a network that has no IPv4 at all, the box still carries the callers'
IPv4 out over IPv6: it translates each caller's packets to IPv6 (through
your network's NAT64) and back, so an old machine with no IPv6 of its own
reaches the IPv4 internet. A site that has only an IPv6 address is reached
too, through a stand-in IPv4 address the box's name server hands out for
it. None of this is set up or seen by the caller, and where the network
has IPv4 the callers' IPv4 goes out as IPv4 as before.

## The terminal menu

With **Terminal menu** on (Services, Numbers page), a caller who dials a
port's Internet number with a terminal program (HyperTerminal, Telix,
minicom) gets Netstalgia's main menu instead of silence: the planet and
the wordmark in ANSI art, "ANSI colour? Y/n" (n: plain ASCII), then a
menu with a highlight bar. **1 Start PPP** hands the same call over to PPP,
**2 Who's online** shows what the box's lines are doing, **3 BBS
directory** lists every board of 1-800-BBS-DIAL, 15 a page, with a search
over names, places, software and descriptions and a page for each board
(location, software, nodes, the login for new users, the guide's
description), and **C** there connects to the board on the same call;
logging off the board comes back to the directory. **G** says goodbye.
Dial-Up Networking callers never see it: their first PPP frame takes them
straight to PPP, also when the program sends something else first (a chat
script's CR after CONNECT); a frame does not while the caller is on a board. The board details come from the Telnet BBS Guide, by way
of a second signed list from Netstalgia; until the box has it, the
directory shows names and numbers. Off by default: a PPP program that waits
for the box to speak first needs it off. The menu is shared with
Netstalgia's own dial-in (`term/`).

## RADIUS

The PPP logins can be checked by a RADIUS server (RFC 2865) as well as by
the box's own user list. It is **off until you turn it on**, on the RADIUS
page beside Users (or `[radius]` in the config file): the server's address,
its port (1812), the shared secret, how long to wait for an answer (3 s)
and how many times to ask (2).

The order: each login goes to the server first. When it accepts, the
caller is in. When it rejects the login, or does not answer within the
wait times the tries, the user list on the Users page decides, so a user
listed there can always log in, server or no server. With RADIUS on, the
list may be empty. The line never waits for the server: other calls and
the pages go on while it thinks.

All four logins work through it: PAP (User-Password), CHAP-MD5
(CHAP-Password and CHAP-Challenge), MS-CHAP v1 and MS-CHAPv2 (Microsoft's
attributes of RFC 2548). For MS-CHAPv2 the server's MS-CHAP2-Success is
what the caller gets back, and MPPE is keyed from its MS-MPPE-Send-Key and
-Recv-Key (v1: MS-CHAP-MPPE-Keys), so encryption works as with the list.
Every request carries a Message-Authenticator (first), and every answer must
carry a right one too, checked before anything else in it, then its Response
Authenticator; one that does not check out is dropped as if it never came
(so a server that never sends one counts as not answering). This is the
defence against BlastRADIUS (CVE-2024-3596), a forged answer that would let
a caller in. For an old server that cannot send it, "Require
Message-Authenticator" on the RADIUS page (`require_message_authenticator`)
can be turned off; keep it on otherwise. The box
names itself `v90d` (NAS-Identifier) and sends its LAN address, the port
(NAS-Port 1 or 2, Async), Service-Type Framed-User, Framed-Protocol PPP and
the number dialled (Called-Station-Id). A WebTV box's built-in login is
never sent.

The daemon's log has a line for each login that went to the server, such as
`login "alice" (PAP): RADIUS rejected, local list accepted`, and each call's
log says the same ("Login:").

With FreeRADIUS 3, for a box at 192.168.1.2:

    # clients.conf
    client v90d {
        ipv4addr = 192.168.1.2
        secret = the-shared-secret
        require_message_authenticator = yes
    }

    # mods-config/files/authorize (the "users" file)
    alice   Cleartext-Password := "wonderland"

A cleartext (or NT-Password) entry serves all four logins; `mschap` and
`chap` are in the default site's authorize and authenticate sections, and
`mschap` sends the MPPE keys (`use_mppe = yes`, its default). FreeRADIUS
3.2.5 and later put a Message-Authenticator in every answer; an older one
may not, and its answers then count as none until it is upgraded or the
switch above is turned off. `radiusd -X`
shows each request. Before dialling, `radtest alice wonderland 127.0.0.1 0
testing123` on the server itself (localhost is a client there by default)
checks the users file.

## The dial-out modem (HT813)

The HT813 has a LINE (FXO) jack as well as its phone jack. There, v90d is
also a modem for a computer on your network to dial out with, reached over
TCP on the box's address (the box is on its WAN and LAN jacks alike). It is
**off until you turn it on**: under Phone Lines > Modem (FXO) in the web pages,
give one or both of its services a TCP port (0 is off). The examples below
use 2218 and 2217. The modem itself is set by AT commands, as below.

- **raw TCP** (2218 here): the octets as they are, both ways, as a COM-over-TCP
  bridge sends them (`nc`, `socat`, a terminal program's TCP connection).
  Closing the connection hangs up.

      socat pty,link=/tmp/modem,raw,echo=0 tcp:192.168.1.2:2218   # a serial port for pppd

- **telnet with the Com Port Control Option, RFC 2217** (2217 here): `telnet
  192.168.1.2 2217` to type AT commands, or pyserial's
  `rfc2217://192.168.1.2:2217` URL or a virtual COM port driver that
  speaks RFC 2217, which see the control lines too: DTR off hangs up
  (`&D2`, the default), DCD is on during a call, RI while the line rings.

One computer at a time on either port (another is told the modem is in
use). Both are only on the box's Ethernet: a dial-up caller of the box
cannot reach them.

The commands:

| command | |
|---|---|
| `ATD<number>` | dial: waits for dial tone (`NO DIALTONE`), DTMF; `,` pauses S8 seconds, `W` waits for dial tone again |
| `ATA` | answer a ringing line (`RING` is shown; `ATS0=n` answers after n rings) |
| `ATH` | hang up |
| `+++` | back to commands during a call, with S12 of silence either side; `ATO` goes back to it |
| `AT+MS=V90` | the modulations offered: `V90`, `V34` (the default), `V32B`, `V22B`, `V22`, `V21`, each with those below it; `AT+MS?` shows it |
| `ATE`, `ATV`, `ATQ`, `ATZ`, `AT&F`, `AT&D`, `ATI`, `A/` | as on any Hayes modem |
| `ATSn=v`, `ATSn?` | S0 rings to answer, S7 seconds to connect (50), S8 the comma (2), S12 the guard time |
| `ATI6` | the call, this one or the last, as a US Robotics modem's link diagnostics: characters, octets and V.42 blocks each way, blocks resent, retrains, the modulation, protocol and compression, both rates (`Speed 49333/31200`, from / to the far end), SNR, how long, and why it ended |
| `AT\V1`, `AT\V0` | the `CONNECT` line: `\V1` (the default) the single-line form, `CONNECT 49333/ARQ/V90/LAPM/V42BIS`; `\V0` the rate alone, `CONNECT 49333` |

V.42 and V.42bis are used when the far end has them. `CONNECT` gives the
rate from the far end, then (with `\V1`) `/ARQ` when V.42 is up, the
modulation (`V90`, `V34`, `V32`, `V22BIS`, ...), and `/LAPM` with
`/V42BIS` or `/V44` when compression is on; a call without error
control reads `CONNECT 19200/V34`. Results so far are in [BOARDS.md](BOARDS.md) (the HT813): V.90
at about 40 000 bit/s down when dialling v90d on another box.

## What it is made of

Linux, busybox and a C library are used as they are. Everything else in the
image is written here from the ITU-T recommendations and the RFCs: the board
support and drivers for the HT802's chips, the telephony, the modem itself
(the signal processing of every modulation above, in fixed-point C99), the
link layers, the PPP server, the telnet side of the bulletin board calls,
the web interface, the loader and the build.
The one other outside part is OpenVPN (with mbed TLS), built unchanged from
source for the optional IWANGO tunnel. There is no Grandstream code or
binary in the image and no closed blob.

The modem is [libv90modem](https://github.com/v9x-labs/libv90modem)
(GPL-2.0-only), a library in a repository of its own that v90d builds
against. `fw/setup.sh` fetches a pinned release of it (0.7.5, checked by
SHA-256, like the other dependencies) and unpacks it next to this tree
(`fw/setup-libv90m.sh` does that part alone); to
build against a working copy instead, say where it is with `LIBV90M=`
(`libv90m.mk`).

`DESIGN.md` says how it is built and why, `HARDWARE.md` what was learned
about the box, `PROGRESS.md` what was measured and when, with the test
output.

## Status

Tried on one unit: HT802 hardware V2.5A, part number 9610003725A, coming
from stock firmware 1.0.65. The loader refuses to start on a board whose
part number it does not know and hands the box back to the stock firmware,
so an untried revision should end up where it started; that path has been
tested on models only. Three HT801 part numbers are accepted from what their
flash contents say (one phone port, found by the line driver); V1.0A
(`9610003610A`) has been confirmed by its owner. Other HT802 revisions are
not listed. See [BOARDS.md](BOARDS.md).

The **HT802V2** is a different, newer product that runs signed firmware
(stock 1.0.15.x, `SecureStatus: 3`). Its stock upgrader refuses v90d, because
the install relies on the upgrader taking an unsigned image, so the normal
install path is closed. Whether v90d can still be booted another way (its
kernel and userspace written past the upgrader, under the genuine signed
U-Boot) is an open question, not yet decided. See [BOARDS.md](BOARDS.md).

v90d also runs on the **Obihai OBi200** (one phone port), with its own Linux
6.6 kernel on top of the community firmware: a V.92 call at 54 666 bit/s with
PPP and the internet through it has been made on a unit. Its v90d file (`v90d-obi200.fw` in each
release) is installed on the OBi's update page; see
[fw/obi/README.md](fw/obi/README.md).

Tested with three modems:

| modem | what connects |
|---|---|
| Conexant CX93001 (USB) | every modulation in the list; V.90 about 50666 down / 28800 up; V.92 about 50666 / 25333 (`AT+PIG=0`) |
| U.S. Robotics 5686 (external, V.92) | V.90 54666 / 26400; V.92 54666 / 40000 (it asks for PCM upstream by itself) |
| U.S. Robotics 56K of 1998 (x2 with the V.90 upgrade) | V.90 54666 to 56000 / 28800; x2 56000 / 28800 when x2 is offered |

From Linux pppd and from Dial-Up Networking in Windows 98 SE and Windows XP
with MPPC compression: V.90 in both, V.92 in Windows 98 SE with the 5686.
Two calls at once, one on each port, have been made at V.90 and at V.92.

V.92 is offered by default (`v92 = off` to stop it) and used when the
caller's modem asks for PCM upstream; a caller that does not ask gets V.90,
and so does a V.92 call whose start-up does not succeed (with the Conexant
about one call in seven). An upgraded box keeps the setting it had.
With V.92 on, a caller's modem that asks for V.92 Quick Connect (it has
called this box before and remembers the line) gets the short start-up,
which skips most of V.8 and the line probing; one that does not finish it
within 2 s gets the ordinary start-up. After each call where it was asked
for, the log says what came of it (`V.92 Quick Connect: asked ...`). It has
not been tried with a real V.92 modem yet.

The two 56k schemes from before V.90, x2 (U.S. Robotics, 1997) and K56flex
(1996), can be offered to a modem that speaks one. Both are answering only,
need V.34 in the modulation list, are mu-law only, and are off by default;
turn either on per port on the Modem page (`x2 = on`, `k56 = on`). They are
heavy in data mode, so the box serves only one such call at a time across
both ports, whichever scheme it is.

x2 is tested: the U.S. Robotics 56K of 1998 above connected at x2 56000 /
28800 with a PPP session that held for 3:50 (the caller hung up), clean,
once libv90modem 0.5.0's error-control fixes were in. A caller that does not
take x2 up is left with V.90 or V.34 as before.

K56flex is experimental and has not been tried on a real K56flex modem yet
(a Zoom 2948 is on the way); it has only been proven against Motorola's SM56
soft modem run under emulation, which connects at 32000 to 52000 down and
28800 up. Leave it off unless you are testing it. The box offers K56flex
versions 1 and 2 and takes version 2; a modem that chooses version 1 (an
early Rockwell one, such as a WebTV Plus) is declined and goes on as V.90
or V.34. After each such call the log shows what the caller chose
(`K56flex: we offered versions 1 and 2; the caller chose version 1,
declined ...`). Neither scheme was ever
published; see libv90modem/DESIGN.md, 4.2b.

The bulletin board calls were made with the Conexant: a board's own
number from Linux (227 835 3422 reached Telehack), and 1 800 BBS DIAL from
HyperTerminal in Windows XP at V.90 with error correction. The box fetched
the Telnet BBS Guide's list by itself, 1073 boards that day.

Not tested yet: other modems, the HT801 V1.1C, a real Dreamcast or Saturn,
Windows 95 and Windows Me, and a file transfer (Zmodem) on a bulletin
board call.

## Installing

Download `v90d-ht802fw.bin` (or `v90d-ht801fw.bin` for an HT801) from the releases page and see
[FLASHING.md](FLASHING.md). In short: log in to the stock web page, wait two
minutes after the box has started, upload the file on the firmware upload
page, wait three minutes. The box comes back on the same address with the
v90d pages (user `admin`, password `admin`; change it). An existing v90d is
upgraded the same way from its own Firmware page, and the settings are kept.

## Building

A Linux PC with the usual build tools (gcc, make, python3, curl, bc, flex,
bison) is enough.

```
sh fw/setup.sh          # fetches libv90modem, the cross toolchain, Linux, busybox, OpenVPN and mbed TLS (checked by SHA-256) and builds them
make -C fw release      # fw/build/release/v90d-ht802fw.bin and v90d-ht801fw.bin
```

Tests (no box needed):

```
sh fw/setup-libv90m.sh  # enough for make check alone: fetches only libv90modem
make check              # everything on the PC (libv90modem's suite first)
make check-arm          # the same code built for the box, under qemu-arm (needs qemu-user-static)
make -C fw test-release # the firmware file, the flash tools and the loader against models of the box
```

## Layout

| directory | what |
|---|---|
| `ppp/` | the PPP server |
| `tel/` | tones, dialling, the call's life |
| `dce/` | modem, link layer and PPP tied into one call |
| `srv/` | the daemon: calls, network, NAT, the per-port services, the bulletin board and service calls, the RADIUS client |
| `term/` | the terminal menu: screen, art, the BBS directory and the Telnet BBS Guide's details (shared with Netstalgia) |
| `lists/` | Netstalgia's signed lists in the image: the bulletin boards, the numbers to services |
| `cfg/` | settings, status and the web interface |
| `arch/` | the Archive service's helpers |
| `fw/` | the firmware: kernel board support and drivers, loader, flash tools, image and release build |
| `test/`, `rig/` | the test harness, real-modem test rigs for a PC |
| `live/` | the bench scripts used for the measurements in `PROGRESS.md` |
| `refs/` | notes on the hardware, as facts |

## Licence

GPL-2.0-only, see [LICENSE](LICENSE). Contributions are welcome, see
[CONTRIBUTING.md](CONTRIBUTING.md).

This project is not affiliated with Grandstream. Flashing third-party
firmware is at your own risk.
