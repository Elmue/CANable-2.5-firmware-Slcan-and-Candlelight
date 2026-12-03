/* include after declaring: fd_mode, nbr (nominal bit/s), dbr (data bit/s) */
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
