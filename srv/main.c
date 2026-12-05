/* v90d - the dial-up server daemon (Linux).
 *
 *   v90d [-c FILE] -l LINE [-l LINE2] [-d N] [-i LAN-IF] [-t TUN] [-L LED-PREFIX] [-v]
 *   v90d [-c FILE] -p          print the LAN settings for the boot script
 *
 *   -c FILE    configuration file            [/etc/v90d.conf]
 *   -l LINE    telephone line, see line.h    (required unless -p). Given
 *              twice: the box's two ports; the second one runs on the
 *              [modem2] / [line2] settings and hands out ppp_peer2
 *   -d N       the line's echo bulk delay in samples, if the driver knows it
 *              (see line.h)                  [measured in every V.90 call]
 *   -i LAN-IF  LAN interface: the status and settings pages are served on
 *              its address only              [eth0]
 *   -t TUN     name of the PPP-side network device [ppp0]; the second
 *              port's is the same name with the next digit (ppp1)
 *   -v         log at debug level whatever the file says
 *
 * For the bench (none of these is a setting of the box; DESIGN.md "Linear
 * receive"):
 *   -R FORMATS receive format of the line's codec, one letter per port in
 *              the order of the -l options: l = 16-bit linear, c = companded
 *              (G.711, as the driver starts). "l" or "lc" or "ll" ... Only a
 *              dev: line can be linear; what we send is G.711 levels either
 *              way. Without -R a dev: line is asked for linear (measured
 *              on the unit: 2400 to 5300 bit/s more upstream) and stays
 *              companded if its driver cannot; other lines are left alone.
 *   -P CODE    the most downstream power a V.90 / V.92 caller may ask for,
 *              as INFO0d announces it: -0.5 dBm0 less 0.5 dB per step,
 *              1..31                         [23: -12 dBm0]
 *   -w FILE    record port 1's line while it is off hook, one call: per
 *              10 ms block the 80 codewords heard and the 80 sent. With
 *              linear receive the file begins with the 8 octets "V90DLIN1"
 *              and a block is 80 little-endian 16-bit samples heard and
 *              the 80 codewords sent (live/replay reads both kinds)
 *   -W FILE    the same for port 2
 *
 * One loop, clocked by the lines: every 10 ms each line delivers a block of
 * 80 samples, which goes through that port's server core (srv.h) and is
 * answered at once; between blocks IP packets move between the TUN devices
 * and the calls, and the HTTP server gets its turn. Nothing is allocated
 * after start-up and nothing blocks but the wait for the next block. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/klog.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "srv.h"
#include "httpd.h"
#include "settings.h"
#include "line.h"
#include "tun.h"
#include "nat.h"
#include "dclist.h"
#include "dcnow.h"
#include "upnp.h"
#include "daemon.h"
#include "satlink.h"
#include "bbslink.h"
#include "termsvc.h"
#include "dialsvc.h"
#include "actsvc.h"
#include "dnsrelay.h"
#include "ra6.h"
#include "clat.h"
#include "bbsdial.h"
#include "update.h"
#include "netsvc.h"
#include "vpn.h"
#include "radsvc.h"
#include "settings.h"

#define PORTS CFG_PORTS
srv_t           S[PORTS];
int             n_ports;
int             heavy_inflight; /* shared heavy-call arbiter: calls now offering x2 or K56flex (one at a time) */
static httpd_t  H;
static cfg_t    live;               /* what the settings page shows and edits */
static const char *cfg_path = "/etc/v90d.conf";
#define RESTART_NOTE "/tmp/v90d.restart"
const char *lan_if = "eth0";
char            tun_name[PORTS][16] = { "ppp0", "ppp1" };
int             tun_fd[PORTS] = { -1, -1 };
static cfg_t    unsaved; static int have_unsaved;   /* saved from the form during a call */
static int      log_level = CFG_LOG_INFO, force_debug;
static volatile sig_atomic_t stop;


/* The Firmware page (cfg/firmware.h). Both things it can do write the flash,
 * and one of them first takes a megabyte from a browser: neither is done
 * here. A request that may go ahead is handed, connection and all, to the
 * flash tool of the image (fw/tools/v90nv, nvhttp.c) as a child of ours.
 * What the page shows comes from two small files in memory: what the boot
 * script noted about how the box was started, and what that child noted
 * about its last write. */
static const char *fw_tool = "/usr/sbin/v90nv";
static const char *fw_update_cmd = "sh /etc/fwupdate.sh";    /* run as CMD VERSION to install an update */
static pid_t    fw_pid;

/* The recent daemon log, kept in memory so the owner can read it on the /log
 * page without a serial console. The newest LOG_RING octets at most, oldest
 * first; whole lines are dropped from the front to make room. */
#define LOG_RING 8192
static char   log_ring[LOG_RING];
static size_t log_ring_len;
static void log_ring_add(const char *s, size_t len)
{
    if (len > LOG_RING) { s += len - LOG_RING; len = LOG_RING; }     /* a line longer than the ring: keep its tail */
    if (log_ring_len + len > LOG_RING) {
        size_t need = log_ring_len + len - LOG_RING, drop = need;
        char *nl = memchr(log_ring + need, '\n', log_ring_len - need);
        if (nl) drop = (size_t)(nl + 1 - log_ring);                  /* drop whole lines, not a fragment */
        memmove(log_ring, log_ring + drop, log_ring_len - drop);
        log_ring_len -= drop;
    }
    memcpy(log_ring + log_ring_len, s, len);
    log_ring_len += len;
}

void logf_(int level, const char *fmt, ...)
{
    static const char *const tag[] = { "error", "warn", "info", "debug" };
    char line[512]; int p, q; va_list ap;
    if (level > log_level) return;
    p = snprintf(line, sizeof line, "v90d %s: ", tag[level]);
    if (p < 0) p = 0;
    if (p > (int)sizeof line - 2) p = (int)sizeof line - 2;
    va_start(ap, fmt);
    q = vsnprintf(line + p, sizeof line - (size_t)p, fmt, ap);
    va_end(ap);
    if (q > 0) p += q;
    if (p > (int)sizeof line - 2) p = (int)sizeof line - 2;          /* truncated: still leave room for \n and NUL */
    line[p++] = '\n';
    line[p] = 0;
    fputs(line, stderr);
    log_ring_add(line, (size_t)p);
}

/* GET /log (httpd_on_diag): the daemon's recent log and the kernel's, as plain
 * text, for the owner to read or save and attach to a bug report. No config
 * secrets are here (that is /config, redacted); any addresses in the log are
 * the owner's own network. */
static int diag_fill(void *ctx, char *buf, size_t cap)
{
    int n, k;
    (void)ctx;
    if (cap == 0) return 0;
    n = snprintf(buf, cap, "v90d %s (built %s)\n\n=== daemon log ===\n", V90D_VERSION, __DATE__);
    if (n < 0) n = 0;
    if ((size_t)n > cap - 1) n = (int)cap - 1;
    if (log_ring_len && (size_t)n + log_ring_len < cap) {
        memcpy(buf + n, log_ring, log_ring_len);
        n += (int)log_ring_len;
    }
    if ((size_t)n < cap - 1) {
        int m = snprintf(buf + n, cap - (size_t)n, "\n=== kernel log ===\n");
        if (m > 0) n += m;
        if ((size_t)n > cap - 1) n = (int)cap - 1;
    }
    if ((size_t)n < cap - 1) {
        k = klogctl(3 /* SYSLOG_ACTION_READ_ALL: the kernel's buffer, left in place */, buf + n, (int)(cap - 1 - (size_t)n));
        if (k > 0) n += k;
    }
    buf[n] = 0;
    return n;
}

const char *ip_str(uint32_t ip, char buf[16])
{
    snprintf(buf, 16, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16) & 255, (unsigned)(ip >> 8) & 255, (unsigned)ip & 255);
    return buf;
}

static void on_term(int sig) { (void)sig; stop = 1; }

/* an IP packet from the caller: into the kernel */
static void ip_to_kernel(void *ctx, const uint8_t *pkt, size_t len)
{
    int i = (int)(((srv_t *)ctx) - S);
    if (clat_from_caller(i, pkt, len)) return;      /* over IPv6 (#7) */
    if (tun_fd[i] >= 0 && tun_write(tun_fd[i], pkt, len) < 0) S[i].status.rx_errors++;
}

/* the terminal menu ([services] menu) is for the PPP services' numbers */
/* the callers' name server ([network] dns_relay): on the PPP address */
static void relay_want(const cfg_t *c)
{
    const uint32_t peers[2] = { c->ppp_peer, c->port2.ppp_peer };
    dnsrelay_set(c->dns_relay, &c->ppp_local, 1, peers, 2, c->dns);
    ra6_want(lan_if, c->ipv6);
    clat_want(c->ipv6, lan_if);
    dnsrelay_set_standin(clat_standin);
}

/* what the network's IPv6 router says, in the log when it changes */
static void ra6_log(void)
{
    static ra6_info last;
    const ra6_info *r = ra6_now();
    char d[RA6_DNS_MAX * 48 + 1] = "", p[64] = "none";
    int i;
    if (r->n_dns == last.n_dns && r->pref64_len == last.pref64_len
        && memcmp(r->dns, last.dns, sizeof last.dns) == 0 && memcmp(r->pref64, last.pref64, sizeof last.pref64) == 0) return;
    last = *r;
    for (i = 0; i < r->n_dns; i++) {
        char a[INET6_ADDRSTRLEN];
        inet_ntop(AF_INET6, r->dns[i], a, sizeof a);
        snprintf(d + strlen(d), sizeof d - strlen(d), "%s%s", i ? ", " : "", a);
    }
    if (r->pref64_len) {
        char a[INET6_ADDRSTRLEN];
        inet_ntop(AF_INET6, r->pref64, a, sizeof a);
        snprintf(p, sizeof p, "%s/%d", a, r->pref64_len);
    }
    logf_(CFG_LOG_INFO, "ipv6: the router gives name servers %s; NAT64 prefix %s", r->n_dns ? d : "none", p);
    bbsdial_set_pref64(r->pref64, r->pref64_len);     /* its addresses are judged by their IPv4 */
}

static int menu_wanted(const cfg_t *c)
{
    int ppp1 = c->service == CFG_SERVICE_INTERNET || c->service == CFG_SERVICE_ARCHIVE;
    int ppp2 = n_ports > 1 && (c->port2.service == CFG_SERVICE_INTERNET || c->port2.service == CFG_SERVICE_ARCHIVE);
    return c->svc_menu && (ppp1 || ppp2);
}

static int all_onhook(void)
{
    int i;
    for (i = 0; i < n_ports; i++) if (S[i].tel.state != TEL_ONHOOK) return 0;
    return !dialsvc_in_use();       /* the dial-out modem's line too */
}

static int fw_text(void *ctx, int which, char *buf, size_t cap)
{
    const char *path = which == HTTPD_FW_WHERE ? getenv("V90D_WHERE") : getenv("V90NV_STATE");
    ssize_t n = 0;
    int fd;
    (void)ctx;
    if (!path) path = which == HTTPD_FW_WHERE ? "/tmp/v90d.where" : "/tmp/v90d.fwstate";
    buf[0] = '\0';
    if ((fd = open(path, O_RDONLY | O_CLOEXEC)) >= 0) {
        n = read(fd, buf, cap - 1);
        close(fd);
        if (n < 0) n = 0;
    }
    buf[n] = '\0';
    /* let the Firmware page see an available update as one more WHERE line */
    if (which == HTTPD_FW_WHERE) {
        char ver[32];
        if (update_available(ver, sizeof ver)) {
            size_t have = (size_t)n;
            if (have && buf[have - 1] != '\n' && have + 1 < cap) buf[have++] = '\n';
            n = (ssize_t)have + snprintf(buf + have, cap - have, "update_avail=%s\n", ver);
            if (n >= (ssize_t)cap) n = (ssize_t)cap - 1;
            buf[n] = '\0';
        }
    }
    return (int)n;
}

static const char *fw_take(void *ctx, int what, int fd, const char *early, size_t early_len, size_t content_length, const char *ctype)
{
    char len[24];
    int pfd[2], i;
    (void)ctx;
    /* flash writes hold the processor in bursts: not under a call */
    if (!all_onhook()) return "A call is in progress. Try again when the lines are free.";
    if (fw_pid > 0 && waitpid(fw_pid, NULL, WNOHANG) == 0) return "The flash is being written already. Wait until that is done.";
    fw_pid = 0;
    /* what we have of the body goes ahead through a pipe (it holds 64 kB,
     * the request buffer is two) */
    if (pipe(pfd) < 0) return "The box cannot start its flash tool just now.";
    if (early_len && write(pfd[1], early, early_len) != (ssize_t)early_len) { close(pfd[0]); close(pfd[1]); return "The box cannot start its flash tool just now."; }
    snprintf(len, sizeof len, "%lu", (unsigned long)content_length);
    fw_pid = fork();
    if (fw_pid == 0) {
        child_plain(-1, -1, 0);
        if (dup2(fd, 0) < 0 || dup2(fd, 1) < 0 || dup2(pfd[0], 3) < 0) _exit(127);
        for (i = 4; i < 256; i++) close(i);     /* the lines, the listener: none of its business */
        (void)setenv("V90NV_EARLY_FD", "3", 1);
        execl(fw_tool, fw_tool, what == HTTPD_FW_UPLOAD ? "serve-upgrade" : "serve-stock", len,
              what == HTTPD_FW_UPLOAD ? ctype : (char *)NULL, (char *)NULL);
        _exit(127);
    }
    close(pfd[0]); close(pfd[1]);
    if (fw_pid < 0) { fw_pid = 0; return "The box cannot start its flash tool just now."; }
    logf_(CFG_LOG_INFO, "firmware page: %s handed to %s", what == HTTPD_FW_UPLOAD ? "an upload" : "back to stock", fw_tool);
    return NULL;
}

/* POST /firmware/update: install the release the daily check found. Same
 * guards as an upload. A child fetches our own release image and hands it to
 * the flash tool; the daemon keeps serving while it runs, and the child
 * leaves the restart note when it is done. Its words go to the state file,
 * so the Firmware page's "Last upload" shows how it went. */
static const char *fw_install(void *ctx)
{
    char ver[32], cmd[160];
    int i;
    (void)ctx;
    if (!update_available(ver, sizeof ver)) return "There is no update to install.";
    if (!all_onhook()) return "A call is in progress. Try again when the lines are free.";
    if (fw_pid > 0 && waitpid(fw_pid, NULL, WNOHANG) == 0) return "The flash is being written already. Wait until that is done.";
    fw_pid = 0;
    /* ver is digits and dots only (update_available checks), so the command is safe to build */
    if (snprintf(cmd, sizeof cmd, "%s %s", fw_update_cmd, ver) >= (int)sizeof cmd) return "The box cannot start the update just now.";
    fw_pid = fork();
    if (fw_pid == 0) {
        const char *st = getenv("V90NV_STATE"); int fd;
        child_plain(-1, -1, 0);
        if (!st) st = "/tmp/v90d.fwstate";
        fd = open(st, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);   /* the script's words land where the page reads them */
        if (fd >= 0) { (void)dup2(fd, 1); (void)dup2(fd, 2); }
        for (i = 3; i < 256; i++) close(i);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    if (fw_pid < 0) { fw_pid = 0; return "The box cannot start the update just now."; }
    logf_(CFG_LOG_INFO, "firmware page: installing update %s with %s", ver, fw_update_cmd);
    return NULL;
}

/* TUN devices, forwarding and NAT as the configuration in force wants them */

/* a new configuration is in force from the next call */
static void adopt(const cfg_t *n)
{
    static cfg_t view;
    int i;
    if (!force_debug) log_level = n->log_level;
    for (i = 0; i < n_ports; i++) {
        cfg_for_port(n, i, &view);
        netsvc_set_peer_conf(i, view.ppp_peer);
        if (view.service == CFG_SERVICE_DREAMCAST && view.dc_lan && netsvc_lan_ip(i)) view.ppp_peer = netsvc_lan_ip(i);
        if (view.dc_lan != S[i].cfg.dc_lan) net_dirty = 1;
        if (view.webtv_server != S[i].cfg.webtv_server || view.webtv_addr != S[i].cfg.webtv_addr) net_dirty = 1;   /* a Dreamcast's 10.0.1.129 */
        if (view.ppp_local != S[i].cfg.ppp_local || view.ppp_peer != S[i].cfg.ppp_peer || view.nat != S[i].cfg.nat || view.service != S[i].cfg.service || view.mru != S[i].cfg.mru
            || (view.auth != CFG_AUTH_NONE) != (S[i].cfg.auth != CFG_AUTH_NONE))  /* the tun MTU follows it: MPPE possible (netsvc.c) */
            net_dirty = 1;
        srv_reconfigure(&S[i], &view);
    }
    update_config(n->update_check, V90D_VERSION);
    bbslink_svc_want(n->svc_netstalgia);
    termsvc_want(menu_wanted(n));
    relay_want(n);
    dialsvc_apply(n);
    radsvc_apply(n);
}

static int store(const cfg_t *n)
{
    char err[CFG_ERR_MAX];
    if (cfg_save(n, cfg_path, err, sizeof err) != CFG_OK) {
        logf_(CFG_LOG_ERROR, "settings not saved: %s", err);
        return -1;
    }
    logf_(CFG_LOG_INFO, "settings saved to %s; they apply from the next call", cfg_path);
    return 0;
}

/* The settings page was posted. Writing the file can stall for as long as
 * the flash takes, and a call does not survive missing its samples: while
 * the line is in use the file is written after the call. */
static int on_save(void *ctx, const cfg_t *n)
{
    (void)ctx;
    if (!all_onhook()) {
        unsaved = *n; have_unsaved = 1;
        adopt(n);
        logf_(CFG_LOG_INFO, "settings accepted; the file is written when the lines are free");
        return 0;
    }
    if (store(n) != 0) return -1;
    have_unsaved = 0;
    adopt(n);
    return 0;
}

static const char *const tel_name[] = { "answered", "busy", "wrong number", "abandoned", "line dropped", "session limit", "idle timeout", "dialed" };
static const char *const mod_name[] = { "no carrier", "V.90", "V.34", "V.32bis", "V.22bis", "V.22", "V.21", "V.92", "Bell 103", "Bell 212A", "x2", "K56flex", "V.23", "HST" };

/* each PPP control packet of a call, at debug level (set the log level to
 * debug to see a call's LCP, authentication, IPCP and CCP exchange) */
static void ppp_trace_log(void *ctx, int out, uint32_t ms, uint16_t proto, const uint8_t *pkt, size_t pn, size_t len)
{
    char who[12] = "", t[300];
    unsigned port = (unsigned)((srv_t *)ctx - S) + 1u;
    if (log_level < CFG_LOG_DEBUG) return;
    if (n_ports > 1) snprintf(who, sizeof who, "port %u: ", port % 10u);
    srv_ppp_trace_text(out, ms, proto, pkt, pn, len, t, sizeof t);
    logf_(CFG_LOG_DEBUG, "%s%s", who, t);
}

/* the call that ended came from Windows 98 (its first LCP request said so):
 * MS-CHAP v1 was offered first, which its encryption needs */
static void log_ppp_win98(const char *who, const ppp_t *ppp)
{
    ppp_status_t ps;
    ppp_get_status(ppp, &ps);
    if (ps.counters.win98)
        logf_(CFG_LOG_INFO, "%s  PPP: the caller is Windows 98 (by its first LCP request): MS-CHAP v1 offered first", who);
}

/* PPP compression (CCP) of the call that ended: one line, only if it was used */
static void log_ppp_comp(const char *who, const ppp_t *ppp)
{
    static const char *const alg[] = { "none", "Deflate", "MPPC", "?", "MPPE", "MPPE stateful" };
    ppp_status_t ps;
    const ppp_counters_t *k = &ps.counters;
    unsigned at, ar;
    ppp_get_status(ppp, &ps);
    if (!k->ccp_opens) return;
    at = k->comp_tx < 5 ? k->comp_tx : 0;
    ar = k->comp_rx < 5 ? k->comp_rx : 0;
    char key[16] = "";
    if (at == PPP_COMP_MPPE && (k->mppe_stateful & 1)) at = 5;
    if (ar == PPP_COMP_MPPE && (k->mppe_stateful & 2)) ar = 5;
    if (k->mppe_keybits) snprintf(key, sizeof key, ", %u-bit keys", (unsigned)k->mppe_keybits);
    logf_(CFG_LOG_INFO, "%s  PPP compression: to caller %s %lu -> %lu octets (%lu packets sent as they were), from caller %s %lu -> %lu;"
          " resets asked of us %lu, by us %lu (%lu packets dropped), CCP opened %lu time(s)%s",
          who, alg[at], (unsigned long)k->comp_tx_in, (unsigned long)k->comp_tx_out,
          (unsigned long)k->comp_tx_native, alg[ar],
          (unsigned long)k->comp_rx_in, (unsigned long)k->comp_rx_out,
          (unsigned long)k->comp_tx_resets, (unsigned long)k->comp_rx_errors, (unsigned long)k->comp_rx_dropped,
          (unsigned long)k->ccp_opens, key);
}

/* How PPP ended, when it was not an ordinary hang-up; with encryption
 * required and MPPE never agreed, what the caller asked for (option 18) */
static void log_ppp_end(const char *who, const dce_t *d)
{
    static const char *const why[] = {
        "", "closed here", "the caller hung up", "the line went", "LCP did not converge",
        "the caller refused every login method allowed", "wrong name or password",
        "the caller never logged in", "the caller stopped answering echo requests",
        "looped back (heard our own magic number)", "IPCP did not converge",
        "encryption is required and MPPE was not agreed",
        "encryption fell out of step after a long outage" };
    ppp_status_t ps;
    const ppp_counters_t *k = &ps.counters;
    char mppe[96] = "", note[200];
    ppp_get_status(&d->ppp, &ps);
    /* a caller that wanted encryption and did not get it, however the call
     * ended (Windows hangs up itself, error 742) */
    if (d->ppp_end != PPP_END_ENCRYPT_REQUIRED && srv_mppe_note(k, note, sizeof note))
        logf_(CFG_LOG_INFO, "%s  PPP: %s", who, note);
    /* a caller that takes packets smaller than ours (a WebTV box, say) */
    if (srv_mtu_note(&ps, note, sizeof note))
        logf_(CFG_LOG_INFO, "%s  PPP: %s", who, note);
    if (d->ppp_end == PPP_END_NONE || d->ppp_end == PPP_END_PEER_TERMINATED ||
        d->ppp_end == PPP_END_LOWER_DOWN || d->ppp_end == PPP_END_LOCAL_CLOSE ||
        (unsigned)d->ppp_end >= sizeof why / sizeof why[0]) return;
    if (d->ppp_end == PPP_END_ENCRYPT_REQUIRED) {
        int n = 0;
        if (k->mppe_seen & PPP_MPPE_SEEN_REQ)
            n += snprintf(mppe + n, sizeof mppe - (size_t)n, "; caller asked for option 18 %08lx", (unsigned long)k->mppe_peer_req);
        if (k->mppe_seen & PPP_MPPE_SEEN_NAK)
            n += snprintf(mppe + n, sizeof mppe - (size_t)n, "; Nak'd ours with %08lx", (unsigned long)k->mppe_peer_nak);
        if (!k->mppe_seen)
            snprintf(mppe, sizeof mppe, "; the caller asked for no MPPE");
    }
    if (d->ppp_end == PPP_END_AUTH_FAILED)      /* who tried, and why it failed */
        snprintf(mppe, sizeof mppe, " (%s%s%s%s)", ps.peer_name[0] ? "\"" : "", ps.peer_name,
                 ps.peer_name[0] ? "\": " : "", k->auth_why ? ppp_auth_why_name(k->auth_why) : "?");
    logf_(CFG_LOG_INFO, "%s  PPP ended: %s%s", who, why[d->ppp_end], mppe);
}

/* each stop of the data in a call, as it ends: a box that renegotiates on
 * a timer, or hangs up after a stop it took for call waiting, shows here */
static void log_stops(int port)
{
    static unsigned seen[PORTS];
    dce_stop_t k;
    char who[12] = "", since[40] = "";
    unsigned n = dce_last_stop(&S[port].dce, &k);
    const char *whose;
    if (n == seen[port]) return;
    seen[port] = n;
    if (n == 0) return;                 /* a new call */
    if (n_ports > 1) snprintf(who, sizeof who, "port %d: ", port + 1);
    if (k.since_ip_ms >= 0)
        snprintf(since, sizeof since, ", %ld.%01ld s after PPP came up",
                 (long)k.since_ip_ms / 1000, (long)k.since_ip_ms % 1000 / 100);
    /* who began it, as libv90modem tells (v90m_get_restarts) */
    whose = srv_retrain_whose(k.cause);
    logf_(CFG_LOG_INFO, "%s  data stopped %lu.%02lu s%s: %s%s, %d/%d -> %d/%d bit/s",
          who, (unsigned long)k.dur_ms / 1000, (unsigned long)k.dur_ms % 1000 / 10, since,
          k.retrain ? "a retrain" : "a rate renegotiation", whose,
          k.tx_before, k.rx_before, k.tx_after, k.rx_after);
}

static void log_last_call(int port)
{
    const st_call_t *h = status_call(&S[port].status, 0);
    char who[12] = "";
    if (!h) return;
    if (n_ports > 1) snprintf(who, sizeof who, "port %d: ", port + 1);
    logf_(CFG_LOG_INFO, "%scall to \"%s\": %s; %s %u/%u bit/s, %u s",
          who, h->dialed, (unsigned)h->tel_result < 8 ? tel_name[h->tel_result] : "?",
          (unsigned)h->modulation < sizeof mod_name / sizeof mod_name[0] ? mod_name[h->modulation] : "?",
          (unsigned)h->down_bps, (unsigned)h->up_bps, (unsigned)h->duration_s);
    if (h->neg.valid)
        logf_(CFG_LOG_INFO, "%s  negotiation: V.8 %s, reached %s, chose %s, last on %s%s, error %s (log: /calls/log?port=%d&call=%lu)",
              who, h->neg.used_v8 ? "yes" : "no", h->neg.stage, h->neg.modulation, h->neg.trying,
              h->neg.basis == ST_BASIS_TRYING ? " (fallback)" : "", h->neg.error,
              port + 1, (unsigned long)h->number);
    if (h->modulation) {
        /* the call object is left as it ended: what the link layer did */
        v90m_ec_status v;
        char comp[96];
        v90m_ec_get_status(S[port].dce.v42, &v);
        /* send/receive direction; V.44 has its values per direction */
        if (v.comp_alg == V90M_EC_COMP_V44)
            snprintf(comp, sizeof comp, "V.44 %s/%s %d/%d codewords, string %d/%d, history %d/%d",
                     v.comp_tx ? "on" : "off", v.comp_rx ? "on" : "off", v.v44_n2_tx, v.v44_n2_rx,
                     v.v44_n7_tx, v.v44_n7_rx, v.v44_n8_tx, v.v44_n8_rx);
        else
            snprintf(comp, sizeof comp, "V.42bis %s/%s %d codewords, string %d",
                     v.comp_tx ? "on" : "off", v.comp_rx ? "on" : "off", v.comp_n2, v.comp_n7);
        logf_(CFG_LOG_INFO, "%s  link: k %d/%d, N401 %d/%d, %s; I frames %lu sent (%lu again), %lu received (%lu dropped), REJ %lu sent %lu received, T401 ran out %lu times; compressor %lu -> %lu octets, expander %lu -> %lu",
              who, v.k_tx, v.k_rx, v.n401_tx, v.n401_rx, comp,
              v.tx_i, v.tx_i_retx, v.rx_i, v.rx_i_dropped, v.tx_rej, v.rx_rej, v.t401_expiries, v.comp_in, v.comp_out, v.decomp_in, v.decomp_out);
        log_ppp_win98(who, &S[port].dce.ppp);
        log_ppp_comp(who, &S[port].dce.ppp);
        {
            ppp_status_t ps; char t[200];
            ppp_get_status(&S[port].dce.ppp, &ps);
            if (srv_vj_text(&ps.counters, t, sizeof t)) logf_(CFG_LOG_INFO, "%s  %s", who, t);
        }
        log_ppp_end(who, &S[port].dce);
    }
    if (S[port].dce.modem) {
        /* an answered V.34 call: what the caller projected for our transmit
         * against what its MP asked (a box that asks above its projection
         * and fails error control is what the cap is for) */
        v90m_v34_cap k;
        v90m_get_v34_cap(S[port].dce.modem, &k);
        if (k.proj_bps || k.ask_bps)
            logf_(CFG_LOG_INFO, "%s  V.34: the caller projected %d bit/s for us, asked %d; %s",
                  who, k.proj_bps, k.ask_bps, k.capped ? "kept to the projection" : "not capped");
        /* an answered K56flex offer: which version the client chose, and
         * whether we took it (a version-1 client is declined and goes on
         * as V.34 or V.90) */
        v90m_k56 f; v90m_qc qc; v90m_data_end de; char t[240];
        /* a call that reached data mode: which of the modem's checks ended
         * it, and where (nothing when the caller or v90d hung up first) */
        v90m_get_data_end(S[port].dce.modem, &de);
        if (srv_data_end_text(&de, t, sizeof t)) logf_(CFG_LOG_INFO, "%s  %s", who, t);
        v90m_get_k56(S[port].dce.modem, &f);
        if (srv_k56_text(&f, t, sizeof t)) logf_(CFG_LOG_INFO, "%s  %s", who, t);
        /* a caller that asked for V.92 Quick Connect: what came of it */
        v90m_get_qc(S[port].dce.modem, &qc);
        if (srv_qc_text(&qc, t, sizeof t)) logf_(CFG_LOG_INFO, "%s  %s", who, t);
    }
}

/* fresh randomness for port p's next call (its PPP challenges and magic
 * numbers): /dev/urandom does not block once the system has started */
static void feed_entropy(int p)
{
    static int fd = -2; uint8_t b[32]; ssize_t r;
    if (fd == -2) fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return;
    r = read(fd, b, sizeof b);
    if (r > 0) srv_set_entropy(&S[p], b, (size_t)r);
}

/* the octets of a call without PPP: a bulletin board call, or the port's saturn service */
static void raw_from_modem(void *ctx, const uint8_t *oct, size_t n)
{
    uint32_t addr; int on;
    int kind = srv_link((srv_t *)ctx, &addr, &on);
    if (kind == SRV_LINK_BBS && bbslink_operator((int)((srv_t *)ctx - S))) termsvc_from_modem(ctx, oct, n);   /* 1 800 BBS DIAL */
    else if (kind == SRV_LINK_BBS || kind == SRV_LINK_SVC) bbslink_from_modem(ctx, oct, n);
    else if (kind == SRV_LINK_MENU) termsvc_from_modem(ctx, oct, n);
    else if (kind == SRV_LINK_ACTS) actsvc_from_modem(ctx, oct, n);
    else satlink_from_modem(ctx, oct, n);
}

static void usage(void)
{
    fprintf(stderr, "usage: v90d [-c FILE] -l LINE [-l LINE2] [-d N] [-i LAN-IF] [-t TUN] [-A GATEWAY] [-D FETCH-COMMAND] [-G REPORT-PROGRAM] [-E LEASE-COMMAND] [-v]\n       v90d [-c FILE] -p\n"
                    "bench: [-R l|c per port, e.g. lc] [-P 1..31: maximum downstream power code] [-w|-W FILE: record port 1|2]\n"
                    "dial-out: [-x FXO device, e.g. /dev/v90fxo; its TCP ports are in the settings] [-j FILE: record its next call] [-g: its polarity is reversed]\n"
                    "       [-o: the box calls a modem that goes off hook (told ATA): V.34, V.32bis, V.22bis, V.22, V.21]\n");
    exit(2);
}

/* the box's model for the web pages ("HT802"), from its device tree
 * ("Grandstream HT802 (v90d)"); none on a box whose tree does not say */
static void read_model(void)
{
    static char model[24];
    char line[96];
    const char *p;
    size_t n;
    FILE *f = fopen("/proc/device-tree/model", "r");
    if (!f) return;
    if (fgets(line, sizeof line, f)) {
        p = strstr(line, "HT8");
        if (!p) p = strstr(line, "OBi");
        n = p ? strcspn(p, " (\n") : 0;
        if (n && n < sizeof model) { memcpy(model, p, n); model[n] = 0; status_model(model); }
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    static uint8_t pending[PORTS][1600]; static ssize_t pending_n[PORTS];
    static cfg_t view;
    const char *line_spec[PORTS] = { NULL, NULL };
    char err[CFG_ERR_MAX];
    line_t line[PORTS];
    struct pollfd pfd[PORTS + 1];       /* the lines, then the dial-out modem's FXO line */
    uint8_t rx[LINE_BLOCK], tx[LINE_BLOCK];
    int16_t lin[LINE_BLOCK]; int is_lin = 0, blk_lin[PORTS] = { 0, 0 }, cap_lin = 0, max_tx_code = 0;
    const char *rx_formats = "";        /* -R */
    uint32_t seed = 0, now_ms = 0, listen_addr = 0, calls_seen[PORTS] = { 0, 0 };
    int opt, print_net = 0, line_law[PORTS] = { 0, 0 }, r, offhook = 0, i, p, blocks = 0, echo_delay = -1, listen_warned = 0, originate = 0;
    struct sigaction sa;
    const char *cap_path = NULL; int cap_fd = -1, cap_port = 0; long cap_n = 0;
    const char *fxo_path = NULL; int n_fds;      /* -x: the dial-out modem */
    /* the telephone lights: <prefix><port>/brightness, lit while the port is off hook */
    const char *led_prefix = "/sys/class/leds/ht802:phone"; int led_fd[PORTS] = { -1, -1 }, led_on[PORTS] = { -1, -1 };

    /* tests: the loop's millisecond clock may start anywhere, so that its
     * wrap at 2^32 can be crossed in a test run */
    { const char *c0 = getenv("V90D_CLOCK0"); if (c0) now_ms = (uint32_t)strtoul(c0, NULL, 0); }
    while ((opt = getopt(argc, argv, "c:l:d:i:t:vpow:W:L:A:N:R:P:D:G:E:O:V:M:S:XB:b:J:T:u:U:Y:F:f:K:z:Z:Q:x:j:g")) != -1) {
        switch (opt) {
        case 'c': cfg_path = optarg; break;
        case 'l': if (n_ports >= PORTS) usage(); line_spec[n_ports++] = optarg; break;
        case 'd': echo_delay = atoi(optarg); if (echo_delay < 0 || echo_delay > 1900) usage(); break;
        case 'i': lan_if = optarg; break;
        case 't': {
            size_t n = strlen(optarg);
            if (n == 0 || n >= sizeof tun_name[0] - 1) usage();
            strcpy(tun_name[0], optarg); strcpy(tun_name[1], optarg);
            /* the second port's device: the next digit, or a 1 appended */
            if (optarg[n - 1] >= '0' && optarg[n - 1] < '9') tun_name[1][n - 1]++;
            else { tun_name[1][n] = '1'; tun_name[1][n + 1] = '\0'; }
            break;
        }
        case 'v': force_debug = 1; log_level = CFG_LOG_DEBUG; break;
        case 'p': print_net = 1; break;
        case 'o': originate = 1; break;   /* bench: the box calls (srv_set_originate) */
        case 'L': led_prefix = optarg; break;
        case 'N': fw_tool = optarg; break;      /* the flash tool behind the Firmware page */
        case 'O': netsvc_set_vpnprog(optarg); break;  /* the OpenVPN program; "" = none */
        case 'M': satlink_set_match(optarg); break;   /* run instead of wget for a match query: CMD action game ip port */
        case 'X': satlink_set_any(1); break;          /* accept any matchmaking opponent address (testing only) */
        case 'S': {                              /* the STUN server as A.B.C.D[:port] (the test gives a stand-in) */
            unsigned q0, q1, q2, q3, pp = SATURN_STUN_PORT;
            if (sscanf(optarg, "%u.%u.%u.%u:%u", &q0, &q1, &q2, &q3, &pp) >= 4 && q0 < 256 && q1 < 256 && q2 < 256 && q3 < 256) {
                satlink_set_stun(q0 << 24 | q1 << 16 | q2 << 8 | q3, (uint16_t)pp);
            }
            break; }
        case 'B': bbslink_set_builtin(optarg); break; /* the bbs list in the image */
        case 'b': bbslink_set_fetch(optarg); break;   /* the command that prints the bbs list; "" = never fetch */
        case 'J': bbslink_set_live(optarg); break;    /* where a fetched bbs list is kept */
        case 'F': bbslink_svc_set_builtin(optarg); break; /* the list of services' numbers in the image */
        case 'f': bbslink_svc_set_fetch(optarg); break;   /* the command that prints it; "" = never fetch */
        case 'K': bbslink_svc_set_live(optarg); break;    /* where a fetched one is kept */
        case 'z': bbslink_info_set_fetch(optarg); break;  /* the command that prints the board details; "" = never fetch */
        case 'Z': bbslink_info_set_live(optarg); break;   /* where fetched ones are kept */
        case 'T': bbslink_set_prog(optarg); break;    /* run instead of nc to reach a board: PROG HOST PORT */
        case 'u': update_set_cmd(optarg); break;      /* the command that prints the latest release version; "" = never check */
        case 'U': fw_update_cmd = optarg; break;      /* run as CMD VERSION to install an update (instead of fwupdate.sh) */
        case 'Y': update_set_state(optarg); break;    /* where the available-update result is kept */
        case 'V': netsvc_set_vpnpath(optarg); break;  /* where the VPN profile is kept */
        case 'E': netsvc_set_lease(optarg); break;    /* prints the console's address on the network (instead of udhcpc) */
        case 'G': netsvc_set_dcnow(optarg); break;    /* run instead of wget for the Dreamcast Now report: PROG URL BODY */
        case 'Q': netsvc_set_webtv(optarg); break;     /* WebTV Redialed's address, no lookup; "" = its stand-in */
        case 'D': netsvc_set_dclist(optarg); break;   /* the command that fetches the console address list; "" = none */
        case 'A': netsvc_set_arch(optarg); break;     /* the archive gateway program; "" = do not start one */
        case 'R': rx_formats = optarg; if (strlen(optarg) > PORTS || strspn(optarg, "lc") != strlen(optarg)) usage(); break;
        case 'P': max_tx_code = atoi(optarg); if (max_tx_code < 1 || max_tx_code > 31) usage(); break;
        case 'w': cap_path = optarg; break;
        case 'W': cap_path = optarg; cap_port = 1; break;    /* the same for port 2 */   /* bring-up: record port 1's line while off hook */
        case 'x': fxo_path = optarg; break;          /* the FXO line of the dial-out modem (dialsvc.h) */
        case 'j': dialsvc_capture(optarg); break;    /* bring-up: record the dial-out modem's next call */
        case 'g': dialsvc_invert(1); break;          /* the FXO line's polarity is reversed */
        default: usage();
        }
    }
    r = cfg_load(&live, cfg_path, err, sizeof err);
    if (r == CFG_ERR) { fprintf(stderr, "v90d: %s\n", err); return 1; }
    if (print_net) {
        char a[16], b[16], g[16], d1[16], d2[16];
        printf("LAN_MODE=%s\nLAN_ADDRESS=%s\nLAN_NETMASK=%s\n", live.lan_dhcp ? "dhcp" : "static",
               ip_str(live.lan_addr, a), ip_str(live.lan_netmask, b));
        /* empty = none */
        printf("LAN_GATEWAY=%s\nLAN_DNS1=%s\nLAN_DNS2=%s\n", live.lan_gateway ? ip_str(live.lan_gateway, g) : "",
               live.dns[0] ? ip_str(live.dns[0], d1) : "", live.dns[1] ? ip_str(live.dns[1], d2) : "");
        printf("LAN_IPV6=%s\n", live.ipv6 ? "on" : "off");
        return 0;
    }
    if (!n_ports) usage();
    if (!force_debug) log_level = live.log_level;
    if (r == CFG_DEFAULTS) logf_(CFG_LOG_WARN, "%s not found: running on the defaults", cfg_path);
    if (live.old_encryption)
        logf_(CFG_LOG_WARN, "%s: encryption = on is no longer a setting (since 0.14): a caller that asks"
              " for encryption gets it, but one that does not is served in the clear", cfg_path);

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_term; sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    sa.sa_handler = SIG_IGN; sigaction(SIGPIPE, &sa, NULL);

    i = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (i >= 0) { if (read(i, &seed, sizeof seed) != (ssize_t)sizeof seed) seed = 0; close(i); }
    if (!seed) seed = (uint32_t)time(NULL) ^ ((uint32_t)getpid() << 16);

    for (p = 0; p < n_ports; p++) {
        if (line_open(&line[p], line_spec[p]) < 0) { logf_(CFG_LOG_ERROR, "line %s: %s", line_spec[p], strerror(errno)); return 1; }
        cfg_for_port(&live, p, &view);
        line_law[p] = view.law == CFG_LAW_ALAW;
        if (line_set_law(&line[p], line_law[p]) < 0) logf_(CFG_LOG_WARN, "line %s: cannot set the law: %s", line_spec[p], strerror(errno));
        srv_init(&S[p], &view, seed + 0x9E3779B9u * (uint32_t)p, ip_to_kernel, &S[p]);
        srv_set_raw(&S[p], raw_from_modem);
        srv_set_svc_lookup(&S[p], bbslink_svc_known);
        srv_set_protoweb(&S[p], netsvc_has_arch());
        feed_entropy(p);
        srv_set_echo_delay(&S[p], echo_delay);
        srv_set_max_tx_code(&S[p], max_tx_code);
        srv_set_originate(&S[p], originate);
        srv_set_ppp_trace(&S[p], ppp_trace_log);
        srv_set_heavy_slot(&S[p], &heavy_inflight);   /* one heavy call (x2 or K56flex) at a time across the ports */
        radsvc_attach(&S[p], p);                     /* [radius]: each login to the server first */
        if ((size_t)p < strlen(rx_formats)) {
            if (line_set_linear(&line[p], rx_formats[p] == 'l') < 0)
                logf_(CFG_LOG_WARN, "line %s: cannot set the receive format: %s", line_spec[p], strerror(errno));
        } else if (line[p].dev && line_set_linear(&line[p], 1) < 0) {
            /* a driver from before the linear format: companded it stays */
            logf_(CFG_LOG_INFO, "line %s: no linear receive (%s), staying companded", line_spec[p], strerror(errno));
        }
        pfd[p].fd = line[p].fd; pfd[p].events = POLLIN;
        logf_(CFG_LOG_INFO, "port %d ready on line %s; number \"%s\"", p + 1, line_spec[p], view.line_number[0] ? view.line_number : "any");
    }
    n_fds = n_ports;
    if (fxo_path) {
        /* the dial-out modem: the calling side's modulations at the
         * configuration's level; the FXO line is mu-law into linear */
        dce_cfg_t dc;
        dce_cfg_default(&dc);
        dc.modulations = V90M_MOD_V92 | V90M_MOD_V90 | V90M_MOD_V34 | V90M_MOD_V32BIS | V90M_MOD_V22 | V90M_MOD_V21;   /* AT+MS chooses within these */
        dc.tx_level = srv_level_rms(live.tx_level);
        dc.rx_linear = 1;
        if (dialsvc_open(fxo_path, &dc) == 0) {
            pfd[n_fds].fd = dialsvc_fd(); pfd[n_fds].events = POLLIN; n_fds++;
            dialsvc_apply(&live);
            settings_set_fxo(1);        /* its page, Modem (FXO) */
        }
    }
    netsvc_apply();
    httpd_init(&H, &live, &S[0].status);
    if (n_ports > 1) httpd_status2(&H, &S[1].status);
    if (dialsvc_fd() >= 0) httpd_status_fxo(&H, dialsvc_status());
    read_model();
    httpd_on_save(&H, on_save, NULL);
    httpd_on_vpn(&H, netsvc_on_vpn, NULL);
    httpd_on_bbs(&H, bbslink_rows, NULL);
    httpd_on_diag(&H, diag_fill, NULL);
    { char r[48]; settings_set_vpn(netsvc_vpn_remote(r, sizeof r) ? r : NULL); }
    {
        static const httpd_fw_t fw = { V90D_VERSION " (built " __DATE__ ")", fw_text, fw_take, fw_install, NULL };
        httpd_on_firmware(&H, &fw);
    }
    update_config(live.update_check, V90D_VERSION);
    bbslink_svc_want(live.svc_netstalgia);
    termsvc_want(menu_wanted(&live));
    relay_want(&live);
    settings_set_svc_rows(bbslink_svc_rows);
    radsvc_set_nas(if_address(lan_if));
    radsvc_apply(&live);

    /* The line gives us 10 ms blocks and wants each answered in time; a late
     * one costs the caller's modem its training. So: ahead of everything
     * else on the box, and never waiting for a page. */
    {
        struct sched_param sp;
        memset(&sp, 0, sizeof sp); sp.sched_priority = 50;
        if (sched_setscheduler(0, SCHED_FIFO, &sp) < 0) logf_(CFG_LOG_WARN, "no real-time priority: %s", strerror(errno));
        if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0) logf_(CFG_LOG_WARN, "cannot lock the memory: %s", strerror(errno));
    }

    for (p = 0; p < n_ports; p++) {
        char path[300];
        snprintf(path, sizeof path, "%s%d/brightness", led_prefix, p + 1);
        led_fd[p] = open(path, O_WRONLY | O_CLOEXEC);       /* no such light: nothing is shown */
    }

    while (!stop) {
        /* the next block of either line; the first line's blocks count the time */
        r = poll(pfd, (nfds_t)n_fds, 1000);
        if (r < 0) { if (errno == EINTR) continue; logf_(CFG_LOG_ERROR, "poll: %s", strerror(errno)); break; }
        if (r == 0) continue;
        if (n_fds > n_ports && (pfd[n_ports].revents & (POLLIN | POLLHUP | POLLERR))) {
            dialsvc_block();
            if (dialsvc_fd() < 0) n_fds = n_ports;      /* the line is gone */
        }
        for (p = 0; p < n_ports && !stop; p++) {
            if (!(pfd[p].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            r = line_read2(&line[p], rx, lin, &is_lin, &offhook);
            if (r == 0) { logf_(CFG_LOG_INFO, "line closed"); stop = 1; break; }
            if (r < 0) { logf_(CFG_LOG_ERROR, "line: %s", strerror(errno)); stop = 1; break; }
            if (led_fd[p] >= 0 && (offhook != 0) != led_on[p]) {
                led_on[p] = offhook != 0;
                if (pwrite(led_fd[p], led_on[p] ? "1\n" : "0\n", 2, 0) < 0) { close(led_fd[p]); led_fd[p] = -1; }
            }
            if (is_lin != blk_lin[p]) {
                blk_lin[p] = is_lin;
                srv_set_rx_linear(&S[p], is_lin);      /* from the next call on */
                logf_(CFG_LOG_INFO, "port %d: the line now gives %s samples", p + 1, is_lin ? "16-bit linear" : "companded (G.711)");
            }
            if (is_lin) for (i = 0; i < LINE_BLOCK; i++) tx[i] = srv_tick_lin(&S[p], offhook, lin[i]);
            else for (i = 0; i < LINE_BLOCK; i++) tx[i] = srv_tick(&S[p], offhook, rx[i]);
            log_stops(p);
            if (p == cap_port && cap_path) {
                /* 80 codewords heard, then the 80 sent in answer, per block; 8 MB at most */
                if (offhook && cap_fd < 0 && cap_n == 0) {
                    cap_fd = open(cap_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
                    cap_lin = is_lin;                   /* a recording is of one kind */
                    if (cap_fd >= 0 && cap_lin && write(cap_fd, "V90DLIN1", 8) < 0) cap_n = 50000;
                }
                if (cap_fd >= 0 && offhook && cap_n < 50000 && is_lin != cap_lin) cap_n = 50000;
                if (cap_fd >= 0 && offhook && cap_n < 50000) {
                    uint8_t heard[2 * LINE_BLOCK]; size_t hn = LINE_BLOCK;
                    if (!is_lin) memcpy(heard, rx, LINE_BLOCK);
                    else for (hn = 0; hn < 2 * LINE_BLOCK; hn += 2) { heard[hn] = (uint8_t)((uint16_t)lin[hn / 2] & 255); heard[hn + 1] = (uint8_t)((uint16_t)lin[hn / 2] >> 8); }
                    if (write(cap_fd, heard, hn) < 0 || write(cap_fd, tx, LINE_BLOCK) < 0) cap_n = 50000;
                    cap_n++;
                }
                if (!offhook && cap_fd >= 0) { close(cap_fd); cap_fd = -1; }
                if (!offhook && cap_n && access(cap_path, F_OK) != 0) cap_n = 0;   /* file taken away: record the next call */
            }
            if (line_write(&line[p], tx) < 0) { logf_(CFG_LOG_ERROR, "line: %s", strerror(errno)); stop = 1; break; }
            /* packets for the caller; one that does not fit yet is kept */
            if (tun_fd[p] >= 0) {
                for (i = 0; i < 16; i++) {
                    if (pending_n[p] <= 0) pending_n[p] = tun_read(tun_fd[p], pending[p], sizeof pending[p]);
                    if (pending_n[p] <= 0) break;
                    r = srv_send_ip(&S[p], pending[p], (size_t)pending_n[p]);
                    if (r == PPP_ERR_FULL) break;
                    pending_n[p] = 0;               /* sent, or nobody to send it to */
                }
            }
            if (S[p].status.calls_total != calls_seen[p]) { calls_seen[p] = S[p].status.calls_total; log_last_call(p); feed_entropy(p); }
            /* the law of the settings in force (the port's own, taken on hook):
             * no copy of the whole configuration every block */
            if (S[p].tel.state == TEL_ONHOOK && line_law[p] != (S[p].cfg.law == CFG_LAW_ALAW)) {
                line_law[p] = S[p].cfg.law == CFG_LAW_ALAW;
                (void)line_set_law(&line[p], line_law[p]);
            }
            if (p != 0) continue;

            /* once per block of the first line: everything that is not a line */
            now_ms += 10;
            if (all_onhook()) {
                if (have_unsaved) { have_unsaved = 0; (void)store(&unsaved); }
                if (net_dirty) netsvc_apply();
            }
            satlink_poll(now_ms);
            bbslink_poll(now_ms);
            termsvc_poll(now_ms);
            dialsvc_poll(now_ms);
            actsvc_poll();
            dnsrelay_poll(now_ms);
            radsvc_poll(now_ms);
            ra6_poll(now_ms);
            ra6_log();
            clat_poll(now_ms);
            update_poll(now_ms);
            netsvc_poll(now_ms);
            if (fw_pid > 0 && blocks == 50 && waitpid(fw_pid, NULL, WNOHANG) == fw_pid) fw_pid = 0;   /* once a second (blocks counts to 100 and starts again) */
            /* the Restart button, once its answer has gone out */
            if (H.restart_asked && httpd_active(&H) == 0) {
                int fd;
                H.restart_asked = 0;
                logf_(CFG_LOG_INFO, "restart asked on the settings page");
                /* The daemon does not restart the machine it runs on: it leaves a
                 * note, and the image's boot script (fw/rcS) keeps what must be
                 * kept and restarts. */
                fd = open(RESTART_NOTE, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
                if (fd >= 0) close(fd);
                else logf_(CFG_LOG_WARN, "cannot write %s: %s", RESTART_NOTE, strerror(errno));
            }
            /* once a second: wall clock, and the LAN address may have changed (DHCP) */
            if (++blocks >= 100) {
                time_t t = time(NULL);
                blocks = 0;
                for (i = 0; i < n_ports; i++)
                    if (t > 1600000000 && S[i].tel.state == TEL_ONHOOK) srv_set_clock(&S[i], (uint32_t)t);
                radsvc_set_nas(if_address(lan_if));      /* NAS-IP-Address: DHCP may change it */
                if (live.status_listen == CFG_LISTEN_LAN) {
                    uint32_t a = if_address(lan_if);
                    if (a != listen_addr || H.listen_fd < 0) {
                        char b[16];
                        httpd_close(&H); listen_addr = a;
                        /* on every address of the LAN interface where the system lets us
                         * tie the socket to it, so also on the image's rescue address, and
                         * so even while the interface has no address of its own (DHCP has
                         * not answered, or cannot): the rescue address is the way in then.
                         * Where the socket cannot be tied, on the interface's address. */
                        if (httpd_listen(&H, 0, (uint16_t)live.status_port, lan_if) == 0 ||
                            (a && httpd_listen(&H, a, (uint16_t)live.status_port, lan_if) == 0)) {
                            listen_warned = 0;
                            if (a) logf_(CFG_LOG_INFO, "status and settings on http://%s:%d/", ip_str(a, b), live.status_port);
                            else logf_(CFG_LOG_INFO, "status and settings on %s (no address yet; the rescue address answers)", lan_if);
                        } else if (a && !listen_warned) {
                            listen_warned = 1;
                            logf_(CFG_LOG_WARN, "cannot listen on %s:%d: %s", ip_str(a, b), live.status_port, strerror(errno));
                        }
                    }
                } else if (H.listen_fd >= 0) {
                    httpd_close(&H); listen_addr = 0;
                }
            }
            httpd_poll(&H, now_ms);
        }
    }

    httpd_close(&H);
    dialsvc_stop();
    radsvc_stop();
    netsvc_stop();
    bbslink_stop();
    update_stop();
    for (p = 0; p < n_ports; p++) line_close(&line[p]);
    logf_(CFG_LOG_INFO, "stopped");
    return 0;
}
