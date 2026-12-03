/* CAN/CAN FD saturation test between two SocketCAN interfaces on one bus.
 * usage: busload IF_A IF_B ab|ba|both LEN fd(0|1) NOMINAL DATA SECONDS */
#define _GNU_SOURCE
#include <errno.h>
#include <net/if.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <linux/can.h>
#include <linux/can/error.h>
#include <linux/can/raw.h>

#define WARMUP 0.5

static int fd_mode, len, run_sec;
static double nbr, dbr, t0;
static volatile int stop_rx;

struct node {
    int sock, idx, sends;
    const char *name;
    /* tx */
    uint64_t queued, confirmed, enobufs, tx_err;
    /* rx (frames from the peer) */
    uint64_t rx, lost, ooo, bad, errframes, win_frames;
    double win_bus_time, first_win, last_win;
    uint32_t next_seq, sock_drop;
    uint32_t err_class;
    uint8_t err_ctrl, err_prot, tec, rec;
};

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

/* time one frame occupies the bus, including stuff bits and 3 bit IFS */
static double frame_time(uint32_t id, const uint8_t *d, int n)
{
    uint8_t b[700];
    int nb = 0, brs_end = 0;
#define PUT(v, w) for (int k = (w) - 1; k >= 0; k--) b[nb++] = ((v) >> k) & 1
    PUT(0, 1);
    PUT(id, 11);
    if (!fd_mode) {
        PUT(0, 3);
        PUT(n, 4);
    } else {
        PUT(0, 2);          /* RRS, IDE */
        PUT(2, 2);          /* FDF=1, res=0 */
        PUT(1, 1);          /* BRS */
        brs_end = nb;
        PUT(0, 1);          /* ESI */
        int dlc = n <= 8 ? n : n == 12 ? 9 : n == 16 ? 10 : n == 20 ? 11 :
                  n == 24 ? 12 : n == 32 ? 13 : n == 48 ? 14 : 15;
        PUT(dlc, 4);
    }
    for (int i = 0; i < n; i++) PUT(d[i], 8);
    if (!fd_mode) {
        unsigned crc = 0;
        for (int i = 0; i < nb; i++) {
            unsigned inv = b[i] ^ ((crc >> 14) & 1);
            crc = (crc << 1) & 0x7fff;
            if (inv) crc ^= 0x4599;
        }
        PUT(crc, 15);
    }
    int run = 0, last = -1, stuff_nom = 0, stuff_data = 0;
    for (int i = 0; i < nb; i++) {
        if (b[i] == last) run++; else { last = b[i]; run = 1; }
        if (run == 5) {
            if (fd_mode && i >= brs_end) stuff_data++; else stuff_nom++;
            last = !last;
            run = 1;
        }
    }
    if (!fd_mode)
        return (nb + stuff_nom + 13) / nbr;
    int nom = brs_end + stuff_nom + 12;
    int crcfield = n <= 16 ? 4 + 17 + 6 : 4 + 21 + 7;
    int data = nb - brs_end + stuff_data + crcfield + 1;
    return nom / nbr + data / dbr;
}

static void fill(uint8_t *d, uint32_t seq)
{
    for (int i = 0; i < len; i++)
        d[i] = i < 4 ? seq >> (8 * i) : (uint8_t)(seq * 7 + i * 37);
}

static void *sender(void *arg)
{
    struct node *n = arg;
    struct canfd_frame f;
    uint32_t seq = 0;
    memset(&f, 0, sizeof f);
    f.can_id = 0x100 + n->idx;
    f.len = len;
    f.flags = fd_mode ? CANFD_BRS : 0;
    size_t sz = fd_mode ? CANFD_MTU : CAN_MTU;
    while (now() - t0 < run_sec) {
        fill(f.data, seq);
        if (write(n->sock, &f, sz) == (ssize_t)sz) {
            n->queued++;
            seq++;
        } else if (errno == ENOBUFS || errno == EAGAIN) {
            n->enobufs++;
            usleep(50);
        } else {
            if (!n->tx_err++) perror("write");
            usleep(1000);
        }
    }
    return NULL;
}

static void *receiver(void *arg)
{
    struct node *n = arg;
    while (!stop_rx) {
        struct canfd_frame f;
        char ctrl[128];
        struct iovec io = { &f, sizeof f };
        struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1,
                            .msg_control = ctrl, .msg_controllen = sizeof ctrl };
        if (recvmsg(n->sock, &m, 0) <= 0)
            continue;
        double t = now();
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SO_RXQ_OVFL)
                memcpy(&n->sock_drop, CMSG_DATA(c), 4);
        if (f.can_id & CAN_ERR_FLAG) {
            n->errframes++;
            n->err_class |= f.can_id & CAN_ERR_MASK;
            n->err_ctrl |= f.data[1];
            n->err_prot |= f.data[2];
            if (f.data[6] > n->tec) n->tec = f.data[6];
            if (f.data[7] > n->rec) n->rec = f.data[7];
            continue;
        }
        if (m.msg_flags & MSG_CONFIRM) {    /* own frame left on the bus */
            n->confirmed++;
            continue;
        }
        if (f.can_id != (canid_t)(0x100 + !n->idx))
            continue;
        uint32_t mask = len >= 4 ? 0xffffffffu : (1u << (8 * len)) - 1;
        uint32_t seq = 0;
        for (int i = 0; i < len && i < 4; i++)
            seq |= (uint32_t)f.data[i] << (8 * i);
        uint32_t gap = (seq - n->next_seq) & mask;
        if (gap > mask / 2)
            n->ooo++;                       /* late or duplicate */
        else {
            n->lost += gap;
            n->next_seq = (seq + 1) & mask;
        }
        uint8_t exp[64];
        if (len >= 4) {
            fill(exp, seq);
            if (f.len != len || memcmp(exp, f.data, len)) n->bad++;
        } else if (f.len != len) {
            n->bad++;
        }
        n->rx++;
        if (t - t0 >= WARMUP && t - t0 < run_sec) {
            if (!n->win_frames) n->first_win = t;
            else n->win_bus_time += frame_time(f.can_id, f.data, f.len);
            n->last_win = t;
            n->win_frames++;
        }
    }
    return NULL;
}

static int open_can(const char *name)
{
    int s = socket(PF_CAN, SOCK_RAW, CAN_RAW), on = 1, rcv = 32 << 20;
    if (s < 0) { perror("socket"); exit(1); }
    struct ifreq ifr = {0};
    snprintf(ifr.ifr_name, IFNAMSIZ, "%s", name);
    if (ioctl(s, SIOCGIFINDEX, &ifr)) { perror(name); exit(1); }
    can_err_mask_t em = CAN_ERR_MASK;
    struct timeval tv = { 0, 100000 };
    setsockopt(s, SOL_CAN_RAW, CAN_RAW_ERR_FILTER, &em, sizeof em);
    setsockopt(s, SOL_CAN_RAW, CAN_RAW_RECV_OWN_MSGS, &on, sizeof on);
    if (fd_mode && setsockopt(s, SOL_CAN_RAW, CAN_RAW_FD_FRAMES, &on, sizeof on)) {
        perror("CAN FD"); exit(1);
    }
    if (setsockopt(s, SOL_SOCKET, SO_RCVBUFFORCE, &rcv, sizeof rcv))
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, &rcv, sizeof rcv);
    setsockopt(s, SOL_SOCKET, SO_RXQ_OVFL, &on, sizeof on);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    /* never block forever in write() if the TX queue of an adapter is stuck */
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    struct sockaddr_can a = { .can_family = AF_CAN, .can_ifindex = ifr.ifr_ifindex };
    if (bind(s, (struct sockaddr *)&a, sizeof a)) { perror("bind"); exit(1); }
    return s;
}

int main(int argc, char **argv)
{
    if (argc != 9) {
        fprintf(stderr, "usage: %s IF_A IF_B ab|ba|both LEN fd NOMINAL DATA SEC\n", argv[0]);
        return 2;
    }
    const char *dir = argv[3];
    len = atoi(argv[4]);
    fd_mode = atoi(argv[5]);
    nbr = atof(argv[6]);
    dbr = atof(argv[7]);
    run_sec = atoi(argv[8]);

    struct node nd[2] = {0};
    for (int i = 0; i < 2; i++) {
        nd[i].idx = i;
        nd[i].name = argv[1 + i];
        nd[i].sock = open_can(nd[i].name);
    }
    nd[0].sends = strcmp(dir, "ba") != 0;
    nd[1].sends = strcmp(dir, "ab") != 0;

    pthread_t rx[2], tx[2];
    t0 = now();
    for (int i = 0; i < 2; i++) pthread_create(&rx[i], NULL, receiver, &nd[i]);
    for (int i = 0; i < 2; i++)
        if (nd[i].sends) pthread_create(&tx[i], NULL, sender, &nd[i]);
    for (int i = 0; i < 2; i++)
        if (nd[i].sends) pthread_join(tx[i], NULL);

    /* drain: wait until counters stop moving for 0.5 s (max 10 s) */
    uint64_t prev = ~0ull;
    for (int i = 0; i < 20; i++) {
        usleep(500000);
        uint64_t cur = nd[0].rx + nd[1].rx + nd[0].confirmed + nd[1].confirmed;
        if (cur == prev) break;
        prev = cur;
    }

    /* probe: on an idle bus every adapter must still be able to transmit */
    uint64_t tx_done[2] = { nd[0].confirmed, nd[1].confirmed };
    int probe_ok[2] = { 0, 0 };
    for (int i = 0; i < 2; i++) {
        if (!nd[i].sends) continue;
        struct canfd_frame f = { .can_id = 0x7f0, .len = 1,
                                 .flags = fd_mode ? CANFD_BRS : 0 };
        uint64_t before = nd[i].confirmed;
        ssize_t w = send(nd[i].sock, &f, fd_mode ? CANFD_MTU : CAN_MTU, MSG_DONTWAIT);
        usleep(500000);
        probe_ok[i] = w > 0 && nd[i].confirmed > before;
    }
    stop_rx = 1;
    for (int i = 0; i < 2; i++) pthread_join(rx[i], NULL);

    double load = 0, fps = 0;
    for (int i = 0; i < 2; i++) {
        struct node *r = &nd[i];
        double span = r->last_win - r->first_win;
        if (r->win_frames > 1 && span > 0) {
            load += r->win_bus_time / span;
            fps += (r->win_frames - 1) / span;
        }
    }
    printf("RESULT %-4s len=%-2d fps=%.0f load=%.1f%% payload=%.1fkB/s\n",
           dir, len, fps, load * 100, fps * len / 1000);
    for (int i = 0; i < 2; i++) {
        struct node *s = &nd[i], *r = &nd[!i];
        if (!s->sends) continue;
        printf("  %s->%s queued=%llu tx_done=%llu rx=%llu missing=%lld seq_gap=%llu ooo=%llu bad=%llu sock_drop=%u write_err=%llu\n",
               s->name, r->name, (unsigned long long)s->queued, (unsigned long long)tx_done[i],
               (unsigned long long)r->rx, (long long)(s->queued - r->rx),
               (unsigned long long)r->lost, (unsigned long long)r->ooo,
               (unsigned long long)r->bad, r->sock_drop, (unsigned long long)s->tx_err);
        if (!probe_ok[i])
            printf("  TX STUCK: %s can no longer transmit on an idle bus\n", s->name);
    }
    for (int i = 0; i < 2; i++)
        if (nd[i].errframes)
            printf("  ERR %s frames=%llu class=0x%x ctrl=0x%02x prot=0x%02x max_tec=%u max_rec=%u\n",
                   nd[i].name, (unsigned long long)nd[i].errframes, nd[i].err_class,
                   nd[i].err_ctrl, nd[i].err_prot, nd[i].tec, nd[i].rec);
    return 0;
}
