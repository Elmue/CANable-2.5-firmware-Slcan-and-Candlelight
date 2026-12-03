/* CAN FD busload test with the ElmueSoft USB protocol of the CANable 2.5 firmware.
 * Talks to two adapters on one bus directly through usbfs (gs_usb is detached while it runs).
 * usage (root): elmue_load [SECONDS] */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <linux/usbdevice_fs.h>

/* protocol definitions of the firmware */
#define __packed     __attribute__((packed))
#define __aligned(x) __attribute__((aligned(x)))
#include "../Firmware/Candlelight/candlelight_def.h"

static int fd_mode = 1;
static double nbr, dbr;
#include "frametime.h"

#define FBK_OK       2          /* FBK_Success in settings.h */
#define EP_IN        0x81
#define EP_OUT       0x02
#define N_IN         16
#define N_OUT        4
#define IN_SIZE      4096
#define OUT_SIZE     2048
#define WINDOW       56         /* the firmware queues max 64 Tx frames and has no flow control */
#define WARMUP       0.5
#define TX_HDR       ((int)sizeof(kTxFrameElmue))
#define RX_HDR       7          /* kRxFrameElmue without timestamp */

struct node {
    int fd, idx;
    char serial[64];
    bool claimed;
    struct usbdevfs_urb in[N_IN], out[N_OUT];
    uint8_t in_buf[N_IN][IN_SIZE], out_buf[N_OUT][OUT_SIZE];
    bool in_busy[N_IN], out_busy[N_OUT];
    /* per case */
    bool sends, pending[256];
    uint8_t marker;
    int outstanding;
    uint32_t seq_tx, next_rx;
    uint64_t sent, echoed, rx, lost, ooo, bad, errframes, urb_err, win_frames, in_urbs;
    double win_bus, first_win, last_win;
    uint32_t err_id;
    uint8_t err_data[8];
    int strings;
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

/* ---------------------------------------------------------------- USB */

static bool sys_read(const char *dev, const char *attr, char *buf, size_t n)
{
    char path[600];
    snprintf(path, sizeof path, "/sys/bus/usb/devices/%s/%s", dev, attr);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    bool ok = fgets(buf, n, f) != NULL;
    fclose(f);
    if (ok) buf[strcspn(buf, "\n")] = 0;
    return ok;
}

static int cmp_name(const void *a, const void *b) { return strcmp(a, b); }

static void open_adapters(void)
{
    char names[8][256];
    int n = 0;
    DIR *d = opendir("/sys/bus/usb/devices");
    struct dirent *e;
    while (d && (e = readdir(d)) && n < 8) {
        char v[16], p[16];
        if (strchr(e->d_name, ':')) continue;
        if (sys_read(e->d_name, "idVendor", v, sizeof v) && sys_read(e->d_name, "idProduct", p, sizeof p) &&
            !strcmp(v, "1d50") && !strcmp(p, "606f"))
            snprintf(names[n++], sizeof names[0], "%s", e->d_name);
    }
    if (d) closedir(d);
    if (n != 2) { fprintf(stderr, "need exactly 2 adapters, found %d\n", n); exit(1); }
    qsort(names, n, sizeof names[0], cmp_name);
    for (int i = 0; i < 2; i++) {
        char bus[16], dev[16], path[64];
        if (!sys_read(names[i], "busnum", bus, sizeof bus) || !sys_read(names[i], "devnum", dev, sizeof dev))
            exit(1);
        sys_read(names[i], "serial", nd[i].serial, sizeof nd[i].serial);
        snprintf(path, sizeof path, "/dev/bus/usb/%03d/%03d", atoi(bus), atoi(dev));
        nd[i].idx = i;
        nd[i].fd = open(path, O_RDWR);
        if (nd[i].fd < 0) { perror(path); exit(1); }
        printf("adapter %c: %s serial=%s\n", 'a' + i, names[i], nd[i].serial);
    }
}

static bool claim(struct node *n)
{
    struct usbdevfs_disconnect_claim dc = { .interface = 0 };
    if (ioctl(n->fd, USBDEVFS_DISCONNECT_CLAIM, &dc)) { perror("claim"); return false; }
    n->claimed = true;
    return true;
}

static void release(struct node *n)
{
    if (!n->claimed) return;
    int ifno = 0;
    ioctl(n->fd, USBDEVFS_RELEASEINTERFACE, &ifno);
    struct usbdevfs_ioctl c = { .ifno = 0, .ioctl_code = USBDEVFS_CONNECT };
    if (ioctl(n->fd, USBDEVFS_IOCTL, &c) < 0) perror("reattach gs_usb (replug the adapter)");
    n->claimed = false;
}

static int control(struct node *n, int dir_in, int request, void *data, int size)
{
    struct usbdevfs_ctrltransfer c = {
        .bRequestType = dir_in ? 0xC1 : 0x41, .bRequest = request,
        .wValue = 0, .wIndex = 0, .wLength = size, .timeout = 500, .data = data };
    return ioctl(n->fd, USBDEVFS_CONTROL, &c);
}

/* OUT request + check of the firmware's error code */
static bool command(struct node *n, int request, void *data, int size, const char *what)
{
    uint8_t err = 0;
    if (control(n, 0, request, data, size) < 0 || control(n, 1, ELM_ReqGetLastError, &err, 1) != 1) {
        fprintf(stderr, "  %c %s: USB error %s\n", 'a' + n->idx, what, strerror(errno));
        return false;
    }
    if (err != FBK_OK) {
        fprintf(stderr, "  %c %s: firmware error %u\n", 'a' + n->idx, what, err);
        return false;
    }
    return true;
}

static bool set_mode(struct node *n, uint32_t mode, uint32_t flags, const char *what)
{
    kDeviceMode m = { .mode = mode, .flags = flags };
    return command(n, GS_ReqSetDeviceMode, &m, sizeof m, what);
}

static bool submit(struct node *n, struct usbdevfs_urb *u, int ep, void *buf, int size, bool *busy)
{
    memset(u, 0, sizeof *u);
    u->type = USBDEVFS_URB_TYPE_BULK;
    u->endpoint = ep;
    u->buffer = buf;
    u->buffer_length = size;
    u->usercontext = busy;
    if (ep == EP_OUT && size % 64 == 0) u->flags = USBDEVFS_URB_ZERO_PACKET;
    if (ioctl(n->fd, USBDEVFS_SUBMITURB, u)) { n->urb_err++; return false; }
    *busy = true;
    return true;
}

/* ------------------------------------------------------------ protocol */

static void fill(uint8_t *d, uint32_t seq)
{
    for (int i = 0; i < len; i++)
        d[i] = i < 4 ? seq >> (8 * i) : (uint8_t)(seq * 7 + i * 37);
}

static void rx_frame(struct node *n, const uint8_t *m, int size)
{
    uint32_t id;
    memcpy(&id, m + 3, 4);
    if (!armed || id != (uint32_t)(0x100 + !n->idx)) return;
    const uint8_t *data = m + RX_HDR;
    int dlen = size - RX_HDR;
    uint32_t mask = len >= 4 ? 0xffffffffu : (1u << (8 * len)) - 1, seq = 0;
    for (int i = 0; i < dlen && i < 4 && i < len; i++) seq |= (uint32_t)data[i] << (8 * i);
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
    if (t - t0 >= WARMUP && t - t0 < run_sec) {   /* only while sending */
        if (!n->win_frames) n->first_win = t;
        else n->win_bus += frame_time(id, data, dlen);
        n->last_win = t;
        n->win_frames++;
    }
}

static void message(struct node *n, const uint8_t *m, int size)
{
    switch (m[1]) {
    case MSG_RxFrame:
        if (size >= RX_HDR) rx_frame(n, m, size);
        break;
    case MSG_TxEcho:
        if (size >= 3 && n->pending[m[2]]) {
            n->pending[m[2]] = false;
            n->outstanding--;
            n->echoed++;
        }
        break;
    case MSG_Error:
        if (armed && size >= 14) {
            uint32_t id;
            memcpy(&id, m + 2, 4);
            n->errframes++;
            n->err_id |= id;
            for (int i = 0; i < 8; i++)
                if (i >= 6) { if (m[6 + i] > n->err_data[i]) n->err_data[i] = m[6 + i]; }
                else n->err_data[i] |= m[6 + i];
        }
        break;
    case MSG_String:
        if (n->strings++ < 2) printf("  %c says: %.*s\n", 'a' + n->idx, size - 2, (const char *)m + 2);
        break;
    }
}

/* one USB IN transfer: either a single message or a blob of messages */
static void in_data(struct node *n, const uint8_t *b, int total)
{
    if (total < 2) return;
    n->in_urbs++;
    bool blob = b[1] == MSG_RxBlob;
    int count = blob ? b[0] : 1, off = blob ? 2 : 0;
    for (int i = 0; i < count && off + 2 <= total; i++) {
        int size = b[off];
        if (size < 2 || off + size > total) { n->bad++; break; }
        message(n, b + off, size);
        off += size;
    }
}

static void reap(struct node *n)
{
    struct usbdevfs_urb *u;
    while (ioctl(n->fd, USBDEVFS_REAPURBNDELAY, &u) == 0) {
        *(bool *)u->usercontext = false;
        if (u->endpoint == EP_IN) {
            if (u->status == 0) {
                in_data(n, u->buffer, u->actual_length);
                int i = u - n->in;
                submit(n, &n->in[i], EP_IN, n->in_buf[i], IN_SIZE, &n->in_busy[i]);
            } else if (u->status != -ENOENT && u->status != -ECONNRESET) {
                n->urb_err++;
            }
        } else if (u->status != 0 && u->status != -ENOENT && u->status != -ECONNRESET) {
            n->urb_err++;
        }
    }
}

/* put as many frames as the window allows into one blob */
static void transmit(struct node *n)
{
    int msize = TX_HDR + len, max = (OUT_SIZE - 3) / msize;
    for (int k = 0; k < N_OUT; k++) {
        int room = WINDOW - n->outstanding;
        if (n->out_busy[k] || room <= 0) continue;
        if (room < 8 && n->outstanding >= 16) return;   /* wait for a bigger blob */
        int count = room < max ? room : max;
        uint8_t *b = n->out_buf[k];
        b[0] = count;
        b[1] = MSG_TxBlob;
        int off = 2;
        for (int i = 0; i < count; i++) {
            kTxFrameElmue *f = (kTxFrameElmue *)(b + off);
            n->marker = n->marker == 255 ? 1 : n->marker + 1;
            f->header.size = msize;
            f->header.msg_type = MSG_TxFrame;
            f->flags = FRM_FDF | FRM_BRS;
            f->can_id = 0x100 + n->idx;
            f->marker = n->marker;
            fill(b + off + TX_HDR, n->seq_tx++);
            n->pending[n->marker] = true;
            off += msize;
        }
        if (!submit(n, &n->out[k], EP_OUT, b, off, &n->out_busy[k])) return;
        n->outstanding += count;
        n->sent += count;
    }
}

static void pump(int timeout_ms)
{
    struct pollfd p[2] = { { nd[0].fd, POLLOUT, 0 }, { nd[1].fd, POLLOUT, 0 } };
    poll(p, 2, timeout_ms);
    for (int i = 0; i < 2; i++) {
        if (p[i].revents & (POLLERR | POLLHUP)) quit = 1;
        reap(&nd[i]);
    }
}

static bool start(struct node *n, const kBitTiming *nom, const kBitTiming *dat)
{
    kBitTiming a = *nom, b = *dat;
    return set_mode(n, GS_ModeReset, ELM_DevFlagProtocolElmue, "reset") &&
           command(n, GS_ReqSetBitTiming, &a, sizeof a, "nominal bitrate") &&
           command(n, GS_ReqSetBitTimingFD, &b, sizeof b, "data bitrate") &&
           set_mode(n, GS_ModeStart, ELM_DevFlagProtocolElmue | ELM_DevFlagSendUsbBlobs | GS_DevFlagCAN_FD, "start");
}

static void stop(struct node *n)
{
    set_mode(n, GS_ModeReset, ELM_DevFlagProtocolElmue, "close");
    kDeviceMode m = { .mode = GS_ModeReset, .flags = 0 };   /* back to the legacy protocol */
    control(n, 0, GS_ReqSetDeviceMode, &m, sizeof m);
}

static void cancel_urbs(struct node *n)
{
    for (int i = 0; i < N_IN; i++) if (n->in_busy[i]) ioctl(n->fd, USBDEVFS_DISCARDURB, &n->in[i]);
    for (int i = 0; i < N_OUT; i++) if (n->out_busy[i]) ioctl(n->fd, USBDEVFS_DISCARDURB, &n->out[i]);
    for (int tries = 0; tries < 100; tries++) {
        struct usbdevfs_urb *u;
        while (ioctl(n->fd, USBDEVFS_REAPURBNDELAY, &u) == 0) *(bool *)u->usercontext = false;
        bool busy = false;
        for (int i = 0; i < N_IN; i++) busy |= n->in_busy[i];
        for (int i = 0; i < N_OUT; i++) busy |= n->out_busy[i];
        if (!busy) return;
        usleep(1000);
    }
}

static void run_case(const kBitTiming *nom, const kBitTiming *dat, const char *dir, int length)
{
    len = length;
    armed = false;
    for (int i = 0; i < 2; i++) {
        struct node *n = &nd[i];
        memset(&n->sends, 0, sizeof *n - offsetof(struct node, sends));
        n->sends = !strcmp(dir, "both") || !strcmp(dir, i ? "ba" : "ab");
    }
    bool ok = start(&nd[0], nom, dat) && start(&nd[1], nom, dat);
    for (int i = 0; ok && i < 2; i++)
        for (int k = 0; k < N_IN; k++)
            ok &= submit(&nd[i], &nd[i].in[k], EP_IN, nd[i].in_buf[k], IN_SIZE, &nd[i].in_busy[k]);
    if (ok) {
        for (double end = now() + 0.2; now() < end;) pump(10);     /* flush stale data */
        armed = true;
        t0 = now();
        while (!quit && now() - t0 < run_sec) {
            for (int i = 0; i < 2; i++) if (nd[i].sends) transmit(&nd[i]);
            pump(1);
        }
        /* drain until nothing arrives anymore */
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
            printf("  %c->%c sent=%llu tx_done=%llu rx=%llu missing=%lld seq_gap=%llu ooo=%llu bad=%llu unconfirmed=%d frames/in_urb=%.1f\n",
                   'a' + i, 'a' + !i, (unsigned long long)s->sent, (unsigned long long)s->echoed,
                   (unsigned long long)r->rx, (long long)(s->sent - r->rx), (unsigned long long)r->lost,
                   (unsigned long long)r->ooo, (unsigned long long)r->bad, s->outstanding,
                   r->in_urbs ? (double)r->rx / r->in_urbs : 0);
        }
        for (int i = 0; i < 2; i++) {
            struct node *n = &nd[i];
            if (n->errframes) {
                printf("  ERR %c frames=%llu id=0x%x data=", 'a' + i, (unsigned long long)n->errframes, n->err_id);
                for (int k = 0; k < 8; k++) printf("%02x ", n->err_data[k]);
                printf("\n");
            }
            if (n->urb_err) printf("  USB errors %c: %llu\n", 'a' + i, (unsigned long long)n->urb_err);
        }
    } else {
        printf("  FAILED to start %s len=%d\n", dir, len);
    }
    armed = false;
    for (int i = 0; i < 2; i++) { cancel_urbs(&nd[i]); stop(&nd[i]); }
    fflush(stdout);
}

int main(int argc, char **argv)
{
    run_sec = argc > 1 ? atoi(argv[1]) : 5;
    /* {prop, seg1, seg2, sjw, brp}, CAN clock 160 MHz, sample point 75% */
    static const kBitTiming n500 = { 0, 119, 40, 40, 2 }, n1000 = { 0, 119, 40, 40, 1 };
    static const kBitTiming d2000 = { 0, 29, 10, 10, 2 }, d5000 = { 0, 23, 8, 8, 1 };
    static const char *dirs[] = { "ab", "ba", "both" };
    static const int lens[] = { 1, 8, 64 };

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    open_adapters();
    if (claim(&nd[0]) && claim(&nd[1])) {
        for (int rate = 0; rate < 2 && !quit; rate++) {
            nbr = rate ? 500000 : 1000000;
            dbr = rate ? 2000000 : 5000000;
            printf("=== ElmueSoft protocol, nominal=%.0f data=%.0f\n", nbr, dbr);
            for (int l = 0; l < 3 && !quit; l++)
                for (int d = 0; d < 3 && !quit; d++)
                    run_case(rate ? &n500 : &n1000, rate ? &d2000 : &d5000, dirs[d], lens[l]);
        }
    }
    release(&nd[0]);
    release(&nd[1]);
    return 0;
}
