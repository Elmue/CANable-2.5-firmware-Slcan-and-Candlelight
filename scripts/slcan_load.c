/* CAN FD busload test with the ASCII Slcan protocol, sent directly to the virtual serial ports
 * of two adapters on one bus (Slcan firmware, no kernel slcan driver).
 * Flow control: Tx echo markers ("MM"), at most WINDOW frames are unconfirmed.
 * usage (root or group dialout): slcan_load [SECONDS] */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static int fd_mode = 1;
static double nbr, dbr;
#include "frametime.h"

#define WINDOW   56            /* the firmware queues max 64 Tx frames and drops more */
#define WARMUP   0.5
#define OUT_MAX  (WINDOW * 140)

struct node {
    int fd, idx;
    char tty[300], serial[64], usb[PATH_MAX];
    /* per case */
    bool sends, pending[256];
    uint8_t marker;
    int outstanding, line_len, out_len, out_off;
    uint32_t seq_tx, next_rx;
    uint64_t sent, echoed, rx, lost, ooo, bad, fb_ok, fb_err, errframes, unknown, in_bytes, out_bytes, win_frames;
    double win_bus, first_win, last_win;
    uint8_t err[4], last_fb_err;
    char line[300], out[OUT_MAX];
};

static struct node nd[2];
static int len, run_sec;
static double t0;
static bool armed;
static volatile sig_atomic_t quit;

static void on_signal(int s) { (void)s; quit = 1; }

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool hex(const char *s, int digits, uint32_t *v)
{
    *v = 0;
    for (int i = 0; i < digits; i++) {
        int h = hexval(s[i]);
        if (h < 0) return false;
        *v = *v << 4 | h;
    }
    return true;
}

static int dlc_to_len(int dlc)
{
    static const int t[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64 };
    return t[dlc & 15];
}

static int len_to_dlc(int n)
{
    for (int d = 0; d < 16; d++) if (dlc_to_len(d) >= n) return d;
    return 15;
}

/* ------------------------------------------------------------ serial */

static bool sys_read(const char *path, char *buf, size_t n)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    bool ok = fgets(buf, n, f) != NULL;
    fclose(f);
    if (ok) buf[strcspn(buf, "\n")] = 0;
    return ok;
}

static int cmp_usb(const void *a, const void *b)
{
    return strcmp(((const struct node *)a)->usb, ((const struct node *)b)->usb);
}

static void open_adapters(void)
{
    int n = 0;
    DIR *d = opendir("/sys/class/tty");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (strncmp(e->d_name, "ttyACM", 6)) continue;
        char dev[PATH_MAX], path[PATH_MAX + 64], v[16], p[16], real[PATH_MAX];
        snprintf(path, sizeof path, "/sys/class/tty/%s/device", e->d_name);
        if (!realpath(path, dev)) continue;
        /* device = .../3-1/3-1:1.1 --> usb device is the parent */
        char *slash = strrchr(dev, '/');
        if (!slash) continue;
        *slash = 0;
        snprintf(path, sizeof path, "%s/idVendor", dev);
        if (!sys_read(path, v, sizeof v)) continue;
        snprintf(path, sizeof path, "%s/idProduct", dev);
        if (!sys_read(path, p, sizeof p) || strcmp(v, "16d0") || strcmp(p, "117e")) continue;
        if (n == 2) { fprintf(stderr, "more than 2 Slcan adapters found\n"); exit(1); }
        snprintf(path, sizeof path, "%s/serial", dev);
        sys_read(path, nd[n].serial, sizeof nd[n].serial);
        snprintf(real, sizeof real, "%s", strrchr(dev, '/') + 1);
        snprintf(nd[n].usb, sizeof nd[n].usb, "%s", real);
        snprintf(nd[n].tty, sizeof nd[n].tty, "/dev/%s", e->d_name);
        n++;
    }
    if (d) closedir(d);
    if (n != 2) { fprintf(stderr, "need exactly 2 Slcan adapters (16d0:117e), found %d\n", n); exit(1); }
    qsort(nd, 2, sizeof nd[0], cmp_usb);
    for (int i = 0; i < 2; i++) {
        struct node *x = &nd[i];
        x->idx = i;
        x->fd = open(x->tty, O_RDWR | O_NOCTTY | O_NONBLOCK);
        if (x->fd < 0) { perror(x->tty); exit(1); }
        if (ioctl(x->fd, TIOCEXCL)) perror("TIOCEXCL");
        struct termios t;
        tcgetattr(x->fd, &t);
        cfmakeraw(&t);
        cfsetspeed(&t, B115200);
        tcsetattr(x->fd, TCSANOW, &t);
        int dtr = TIOCM_DTR | TIOCM_RTS;
        ioctl(x->fd, TIOCMBIS, &dtr);
        printf("adapter %c: %s %s serial=%s\n", 'a' + i, x->usb, x->tty, x->serial);
    }
}

static bool write_all(struct node *n, const char *s, int size)
{
    double end = now() + 1;
    while (size > 0 && now() < end) {
        ssize_t w = write(n->fd, s, size);
        if (w > 0) { s += w; size -= w; }
        else if (w < 0 && errno != EAGAIN) return false;
        else usleep(200);
    }
    return size == 0;
}

/* ------------------------------------------------------------ protocol */

static void fill(uint8_t *d, uint32_t seq)
{
    for (int i = 0; i < len; i++)
        d[i] = i < 4 ? seq >> (8 * i) : (uint8_t)(seq * 7 + i * 37);
}

static void rx_frame(struct node *n, const char *l, int size)
{
    uint32_t id, dlc;
    if (size < 5 || !hex(l + 1, 3, &id) || !hex(l + 4, 1, &dlc)) { n->bad++; return; }
    if (!armed || id != (uint32_t)(0x100 + !n->idx)) return;
    int dlen = dlc_to_len(dlc);
    uint8_t data[64];
    if (size != 5 + 2 * dlen) { n->bad++; return; }
    for (int i = 0; i < dlen; i++) {
        uint32_t b;
        if (!hex(l + 5 + 2 * i, 2, &b)) { n->bad++; return; }
        data[i] = b;
    }
    uint32_t mask = len >= 4 ? 0xffffffffu : (1u << (8 * len)) - 1, seq = 0;
    for (int i = 0; i < 4 && i < len && i < dlen; i++) seq |= (uint32_t)data[i] << (8 * i);
    uint32_t gap = (seq - n->next_rx) & mask;
    if (gap > mask / 2) n->ooo++;
    else { n->lost += gap; n->next_rx = (seq + 1) & mask; }
    if (dlen != len) n->bad++;
    else if (len >= 4) {
        uint8_t exp[64];
        fill(exp, seq);
        if (memcmp(exp, data, len)) n->bad++;
    }
    n->rx++;
    double t = now();
    if (t - t0 >= WARMUP && t - t0 < run_sec) {
        if (!n->win_frames) n->first_win = t;
        else n->win_bus += frame_time(id, data, dlen);
        n->last_win = t;
        n->win_frames++;
    }
}

static void line(struct node *n, const char *l, int size)
{
    uint32_t v;
    if (size == 0) return;
    switch (l[0]) {
    case 'b': case 'd': case 't':
        rx_frame(n, l, size);
        break;
    case 'M':
        if (size == 3 && hex(l + 1, 2, &v) && n->pending[v]) {
            n->pending[v] = false;
            n->outstanding--;
            n->echoed++;
        } else n->unknown++;
        break;
    case '#':
        if (size == 1) n->fb_ok++;
        else { n->fb_err++; n->last_fb_err = l[1]; }
        break;
    case 'E':
        if (size == 9 && armed) {
            n->errframes++;
            for (int i = 0; i < 4; i++)
                if (hex(l + 1 + 2 * i, 2, &v)) {
                    if (i < 2) n->err[i] |= v;
                    else if (v > n->err[i]) n->err[i] = v;
                }
        }
        break;
    default:
        if (n->unknown++ < 3) printf("  %c says: %.*s\n", 'a' + n->idx, size, l);
    }
}

static void read_input(struct node *n)
{
    char buf[8192];
    ssize_t r;
    while ((r = read(n->fd, buf, sizeof buf)) > 0) {
        n->in_bytes += r;
        for (ssize_t i = 0; i < r; i++) {
            if (buf[i] == '\r') {
                line(n, n->line, n->line_len);
                n->line_len = 0;
            } else if (n->line_len < (int)sizeof n->line - 1) {
                n->line[n->line_len++] = buf[i];
            } else {
                n->bad++;
                n->line_len = 0;
            }
        }
    }
    if (r == 0 || (r < 0 && errno != EAGAIN)) quit = 1;
}

static void transmit(struct node *n)
{
    if (n->out_off == n->out_len) {
        int room = WINDOW - n->outstanding;
        if (room <= 0 || (room < 8 && n->outstanding >= 16)) return;
        static const char hx[] = "0123456789ABCDEF";
        int dlc = len_to_dlc(len), pos = 0;
        for (int i = 0; i < room; i++) {
            uint8_t d[64];
            fill(d, n->seq_tx++);
            n->marker = n->marker == 255 ? 1 : n->marker + 1;
            n->pending[n->marker] = true;
            pos += sprintf(n->out + pos, "b%03X%X", 0x100 + n->idx, dlc);
            for (int k = 0; k < len; k++) {
                n->out[pos++] = hx[d[k] >> 4];
                n->out[pos++] = hx[d[k] & 15];
            }
            pos += sprintf(n->out + pos, "%02X\r", n->marker);
        }
        n->out_off = 0;
        n->out_len = pos;
        n->outstanding += room;
        n->sent += room;
    }
    ssize_t w = write(n->fd, n->out + n->out_off, n->out_len - n->out_off);
    if (w > 0) { n->out_off += w; n->out_bytes += w; }
    else if (w < 0 && errno != EAGAIN) quit = 1;
}

static void pump(int timeout_ms)
{
    struct pollfd p[2];
    for (int i = 0; i < 2; i++) {
        p[i].fd = nd[i].fd;
        p[i].events = POLLIN | (nd[i].out_off < nd[i].out_len ? POLLOUT : 0); /* no busy loop while the window is full */
    }
    poll(p, 2, timeout_ms);
    for (int i = 0; i < 2; i++) {
        if (p[i].revents & (POLLERR | POLLHUP)) quit = 1;
        if (p[i].revents & POLLIN) read_input(&nd[i]);
    }
}

/* send one command and wait for "#" */
static bool command(struct node *n, const char *cmd)
{
    uint64_t ok = n->fb_ok, err = n->fb_err;
    char s[64];
    int l = snprintf(s, sizeof s, "%s\r", cmd);
    if (!write_all(n, s, l)) return false;
    for (double end = now() + 1; now() < end && !quit;) {
        pump(10);
        if (n->fb_ok > ok) return true;
        if (n->fb_err > err) {
            fprintf(stderr, "  %c \"%s\": firmware error '#%c'\n", 'a' + n->idx, cmd, n->last_fb_err);
            return false;
        }
    }
    fprintf(stderr, "  %c \"%s\": no response\n", 'a' + n->idx, cmd);
    return false;
}

static void flush_input(void)
{
    for (double end = now() + 0.2; now() < end;) pump(10);
    for (int i = 0; i < 2; i++) nd[i].line_len = 0;
}

static bool start(struct node *n, const char *nom, const char *dat)
{
    write_all(n, "C\r", 2);   /* close and reset flags, never answers */
    usleep(20000);
    flush_input();
    return command(n, "MFEM") && command(n, nom) && command(n, dat) && command(n, "O");
}

static void run_case(const char *nom, const char *dat, const char *dir, int length)
{
    len = length;
    armed = false;
    for (int i = 0; i < 2; i++) {
        struct node *n = &nd[i];
        memset(&n->sends, 0, offsetof(struct node, out) - offsetof(struct node, sends));
        n->sends = !strcmp(dir, "both") || !strcmp(dir, i ? "ba" : "ab");
    }
    if (start(&nd[0], nom, dat) && start(&nd[1], nom, dat)) {
        uint64_t fb_before[2] = { nd[0].fb_ok, nd[1].fb_ok };
        armed = true;
        t0 = now();
        while (!quit && now() - t0 < run_sec) {
            for (int i = 0; i < 2; i++) if (nd[i].sends) transmit(&nd[i]);
            pump(1);
        }
        /* stop a partially written frame cleanly, then drain */
        for (int i = 0; i < 2; i++) {
            struct node *n = &nd[i];
            if (n->out_off < n->out_len) write_all(n, n->out + n->out_off, n->out_len - n->out_off);
        }
        uint64_t prev = ~0ull;
        double quiet = now(), end = now() + 10;
        while (!quit && now() < end && now() - quiet < 1.0) {
            pump(10);
            uint64_t cur = nd[0].rx + nd[1].rx + nd[0].echoed + nd[1].echoed;
            if (cur != prev) { prev = cur; quiet = now(); }
        }
        double load = 0, fps = 0;
        for (int i = 0; i < 2; i++) {
            struct node *r = &nd[i];
            double span = r->last_win - r->first_win;
            if (r->win_frames > 1 && span > 0) {
                load += r->win_bus / span;
                fps += (r->win_frames - 1) / span;
            }
        }
        printf("RESULT %-4s len=%-2d fps=%.0f load=%.1f%% payload=%.1fkB/s\n",
               dir, len, fps, load * 100, fps * len / 1000);
        for (int i = 0; i < 2; i++) {
            struct node *s = &nd[i], *r = &nd[!i];
            if (!s->sends) continue;
            double t = now() - t0;
            printf("  %c->%c sent=%llu tx_done=%llu rx=%llu missing=%lld seq_gap=%llu ooo=%llu bad=%llu"
                   " unconfirmed=%d cmd_ok=%llu cmd_err=%llu usb_out=%.0fkB/s usb_in=%.0fkB/s\n",
                   'a' + i, 'a' + !i, (unsigned long long)s->sent, (unsigned long long)s->echoed,
                   (unsigned long long)r->rx, (long long)(s->sent - r->rx), (unsigned long long)r->lost,
                   (unsigned long long)r->ooo, (unsigned long long)r->bad, s->outstanding,
                   (unsigned long long)(s->fb_ok - fb_before[i]), (unsigned long long)s->fb_err,
                   s->out_bytes / t / 1000, r->in_bytes / t / 1000);
        }
        for (int i = 0; i < 2; i++) {
            struct node *n = &nd[i];
            if (n->errframes)
                printf("  ERR %c reports=%llu status=%02X app_flags=%02X max_tec=%u max_rec=%u\n", 'a' + i,
                       (unsigned long long)n->errframes, n->err[0], n->err[1], n->err[2], n->err[3]);
            if (n->unknown) printf("  %c unknown lines: %llu\n", 'a' + i, (unsigned long long)n->unknown);
        }
    } else {
        printf("  FAILED to start %s len=%d\n", dir, len);
    }
    armed = false;
    for (int i = 0; i < 2; i++) write_all(&nd[i], "C\r", 2);
    flush_input();
    fflush(stdout);
}

int main(int argc, char **argv)
{
    run_sec = argc > 1 ? atoi(argv[1]) : 5;
    /* BRP,Seg1,Seg2,Sjw with 160 MHz CAN clock, sample point 75 % (same as elmue_load) */
    static const char *dirs[] = { "ab", "ba", "both" };
    static const int lens[] = { 1, 8, 64 };

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    open_adapters();
    for (int rate = 0; rate < 2 && !quit; rate++) {
        nbr = rate ? 500000 : 1000000;
        dbr = rate ? 2000000 : 5000000;
        printf("=== Slcan ASCII protocol, nominal=%.0f data=%.0f\n", nbr, dbr);
        for (int l = 0; l < 3 && !quit; l++)
            for (int d = 0; d < 3 && !quit; d++)
                run_case(rate ? "s2,119,40,40" : "s1,119,40,40", rate ? "y2,29,10,10" : "y1,23,8,8",
                         dirs[d], lens[l]);
    }
    for (int i = 0; i < 2; i++) write_all(&nd[i], "C\r", 2);
    return 0;
}
