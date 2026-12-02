/* fxotool: bench tool for the HT813's FXO (/dev/v90fxo, v90line.c), for the
 * bring-up only (it goes into the bench image, not a release).
 *
 *   fxotool status            the status octet and the received level, once
 *   fxotool off | on          off or on hook (stays so after the tool exits)
 *   fxotool levels SECONDS    the status and received level every 100 ms
 *   fxotool dial DIGITS       DTMF out (0-9 * # A-D, ',' a 2 s pause), off hook first
 *   fxotool rec SECONDS FILE  what the line gives, raw 16-bit little-endian at 8 kHz
 *   fxotool play FILE         raw 16-bit little-endian at 8 kHz out to the line
 *   fxotool tone HZ SECONDS   a sine out, levels in (an echo and level check)
 *
 * The device gives one block per 10 ms: a status octet (1 off hook, 2
 * ringing, 4 line, 8 polarity reversed) and 80 samples, 16-bit linear; it
 * takes 80 G.711 mu-law codewords back for each block. Written for this
 * project. */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEV "/dev/v90fxo"
#define N 80

static int fd;
static uint8_t st;

static uint8_t ulaw(int x)
{
    int sign = x < 0 ? 0x80 : 0, e, m;
    if (x < 0) x = -x;
    x = (x >> 2) + 33;
    if (x > 8191) x = 8191;
    for (e = 7; e > 0 && !(x & (1 << (e + 5))); e--) ;
    m = (x >> (e + 1)) & 0x0F;
    return (uint8_t)~(sign | (e << 4) | m);
}

/* one block in; returns its mean square, the samples in s */
static double get(int16_t s[N])
{
    uint8_t b[1 + 2 * N];
    double ms = 0;
    int i;
    ssize_t r = read(fd, b, sizeof b);
    if (r != (ssize_t)sizeof b) { fprintf(stderr, "fxotool: read %zd: %s\n", r, strerror(errno)); exit(1); }
    st = b[0];
    for (i = 0; i < N; i++) { s[i] = (int16_t)(b[1 + 2 * i] | b[2 + 2 * i] << 8); ms += (double)s[i] * s[i]; }
    return ms / N;
}

static void put(const int16_t s[N])
{
    uint8_t c[N];
    int i;
    for (i = 0; i < N; i++) c[i] = ulaw(s[i]);
    if (write(fd, c, N) != N) { fprintf(stderr, "fxotool: write: %s\n", strerror(errno)); exit(1); }
}

static void cmd(char c)
{
    if (write(fd, &c, 1) != 1) { fprintf(stderr, "fxotool: '%c': %s\n", c, strerror(errno)); exit(1); }
}

static double dbm0(double ms) { return ms > 0 ? 10 * log10(ms / (32768.0 * 32768.0 / 2)) + 3.14 : -99; }

static void bits(void)
{
    printf("%s%s%s%s", st & 1 ? "offhook " : "onhook ", st & 2 ? "RINGING " : "", st & 4 ? "line " : "noline ",
           st & 8 ? "reversal " : "");
}

/* blocks of a two-tone (f2 0: one tone) at about -10 dBm0 each, or silence */
static void send_tone(double f1, double f2, int blocks, double *ph1, double *ph2)
{
    int16_t in[N], out[N];
    int b, i;
    for (b = 0; b < blocks; b++) {
        get(in);
        for (i = 0; i < N; i++) {
            double v = 0;
            if (f1 > 0) { v += sin(*ph1); *ph1 += 2 * M_PI * f1 / 8000; }
            if (f2 > 0) { v += sin(*ph2); *ph2 += 2 * M_PI * f2 / 8000; }
            out[i] = (int16_t)(v * 5200);
        }
        put(out);
    }
}

static void dial(const char *d)
{
    static const char keys[] = "123A456B789C*0#D";
    static const double row[4] = { 697, 770, 852, 941 }, col[4] = { 1209, 1336, 1477, 1633 };
    double p1 = 0, p2 = 0;
    for (; *d; d++) {
        const char *k = strchr(keys, *d >= 'a' && *d <= 'd' ? *d - 32 : *d);
        if (*d == ',') { send_tone(0, 0, 200, &p1, &p2); continue; }
        if (!k || !*d) { fprintf(stderr, "fxotool: no key '%c'\n", *d); continue; }
        send_tone(row[(k - keys) / 4], col[(k - keys) % 4], 10, &p1, &p2);   /* 100 ms on */
        send_tone(0, 0, 10, &p1, &p2);                                      /* 100 ms off */
    }
}

int main(int argc, char **argv)
{
    int16_t s[N], z[N] = { 0 };
    const char *c = argc > 1 ? argv[1] : "status";

    fd = open(DEV, O_RDWR);
    if (fd < 0) { fprintf(stderr, "fxotool: %s: %s\n", DEV, strerror(errno)); return 1; }
    cmd('u');
    if (!strcmp(c, "status")) {
        double ms = get(s); put(z);
        bits(); printf("%.1f dBm0\n", dbm0(ms));
    } else if (!strcmp(c, "off") || !strcmp(c, "on")) {
        cmd(c[1] == 'f' ? 'H' : 'h');
    } else if (!strcmp(c, "levels") && argc > 2) {
        int n = (int)(atof(argv[2]) * 10), k, b;
        for (k = 0; k < n; k++) {
            double ms = 0;
            for (b = 0; b < 10; b++) { ms += get(s); put(z); }
            printf("%5.1f s  ", k / 10.0); bits(); printf("%6.1f dBm0\n", dbm0(ms / 10));
            fflush(stdout);
        }
    } else if (!strcmp(c, "dial") && argc > 2) {
        cmd('H');
        { double p1 = 0, p2 = 0; send_tone(0, 0, 50, &p1, &p2); }      /* settle off hook */
        dial(argv[2]);
    } else if (!strcmp(c, "rec") && argc > 3) {
        int n = (int)(atof(argv[2]) * 100), k;
        FILE *f = fopen(argv[3], "wb");
        if (!f) { perror(argv[3]); return 1; }
        for (k = 0; k < n; k++) { get(s); put(z); fwrite(s, 2, N, f); }
        fclose(f);
    } else if (!strcmp(c, "play") && argc > 2) {
        FILE *f = fopen(argv[2], "rb");
        int16_t o[N];
        if (!f) { perror(argv[2]); return 1; }
        while (fread(o, 2, N, f) == N) { get(s); put(o); }
        fclose(f);
    } else if (!strcmp(c, "tone") && argc > 3) {
        int n = (int)(atof(argv[3]) * 10), k;
        double p1 = 0, p2 = 0, f = atof(argv[2]);
        for (k = 0; k < n; k++) {
            double ms = 0; int b, i; int16_t o[N];
            for (b = 0; b < 10; b++) {
                ms += get(s);
                for (i = 0; i < N; i++) { o[i] = (int16_t)(sin(p1) * 5200); p1 += 2 * M_PI * f / 8000; }
                put(o);
            }
            printf("%5.1f s  ", k / 10.0); bits(); printf("in %6.1f dBm0\n", dbm0(ms / 10));
            fflush(stdout);
        }
        (void)p2;
    } else {
        fprintf(stderr, "usage: fxotool status | off | on | levels S | dial DIGITS | rec S FILE | play FILE | tone HZ S\n");
        return 2;
    }
    return 0;
}
