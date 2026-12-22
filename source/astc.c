// ASTC (LDR, 2D) block decoder, ported from tools/textures/codec.cs, which was
// checked against the iOS pictures. DIAGNOSTIC ONLY: it lets the first images
// appear before the game's textures are converted to PVRTC.
#include "astc.h"

#include <string.h>

static const short L[21] = {2,3,4,5,6,8,10,12,16,20,24,32,40,48,64,80,96,128,160,192,256};
static const char T[21] = {0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0};
static const char Q[21] = {0,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0,1,0,0};
static const char B[21] = {1,0,2,0,1,3,1,2,4,2,3,5,3,4,6,4,5,7,5,6,8};
static unsigned char cu[21][256], wu[12][32];
static int ready;

static int ise_bits(int n, int q) { return n * B[q] + (T[q] ? (8 * n + 4) / 5 : 0) + (Q[q] ? (7 * n + 2) / 3 : 0); }

static int get(const uint8_t *d, int pos, int n) {
    int i = pos >> 3;
    uint32_t v = i < 16 ? d[i] : 0;
    if (i < 15) v |= d[i + 1] << 8;
    if (i < 14) v |= d[i + 2] << 16;
    return (v >> (pos & 7)) & ((1 << n) - 1); // n <= 11
}

typedef struct { const uint8_t *d; int p, end; } bits;
static int rd(bits *s, int k) {
    int left = s->end - s->p, n = left < k ? left : k, v = n > 0 ? get(s->d, s->p, n) : 0;
    s->p += k;
    return v;
}

static void ise(const uint8_t *d, int pos, int end, int n, int q, int *res) {
    bits s = { d, pos, end };
    int b = B[q], i = 0;
    if (T[q]) {
        while (i < n) {
            int m[5], t[5], k, c;
            m[0] = rd(&s, b); k = rd(&s, 2);
            m[1] = rd(&s, b); k |= rd(&s, 2) << 2;
            m[2] = rd(&s, b); k |= rd(&s, 1) << 4;
            m[3] = rd(&s, b); k |= rd(&s, 2) << 5;
            m[4] = rd(&s, b); k |= rd(&s, 1) << 7;
            if (((k >> 2) & 7) == 7) { c = (((k >> 5) & 7) << 2) | (k & 3); t[4] = t[3] = 2; }
            else {
                c = k & 31;
                if (((k >> 5) & 3) == 3) { t[4] = 2; t[3] = (k >> 7) & 1; }
                else { t[4] = (k >> 7) & 1; t[3] = (k >> 5) & 3; }
            }
            if ((c & 3) == 3) { t[2] = 2; t[1] = (c >> 4) & 1; t[0] = (((c >> 3) & 1) << 1) | (((c >> 2) & 1) & ~((c >> 3) & 1)); }
            else if (((c >> 2) & 3) == 3) { t[2] = 2; t[1] = 2; t[0] = c & 3; }
            else { t[2] = (c >> 4) & 1; t[1] = (c >> 2) & 3; t[0] = (((c >> 1) & 1) << 1) | ((c & 1) & ~((c >> 1) & 1)); }
            for (int j = 0; j < 5 && i < n; j++) res[i++] = (t[j] << b) | m[j];
        }
    } else if (Q[q]) {
        while (i < n) {
            int m[3], t[3], k, c;
            m[0] = rd(&s, b); k = rd(&s, 3);
            m[1] = rd(&s, b); k |= rd(&s, 2) << 3;
            m[2] = rd(&s, b); k |= rd(&s, 2) << 5;
            if (((k >> 1) & 3) == 3 && ((k >> 5) & 3) == 0) {
                int z = k & 1;
                t[2] = (z << 2) | ((((k >> 4) & 1) & ~z) << 1) | (((k >> 3) & 1) & ~z);
                t[1] = t[0] = 4;
            } else {
                if (((k >> 1) & 3) == 3) { t[2] = 4; c = (((k >> 3) & 3) << 3) | ((~(k >> 5) & 3) << 1) | (k & 1); }
                else { t[2] = (k >> 5) & 3; c = k & 31; }
                if ((c & 7) == 5) { t[1] = 4; t[0] = (c >> 3) & 3; }
                else { t[1] = (c >> 3) & 3; t[0] = c & 7; }
            }
            for (int j = 0; j < 3 && i < n; j++) res[i++] = (t[j] << b) | m[j];
        }
    } else
        while (i < n) res[i++] = rd(&s, b);
}

static int pat(const char *s, int m) {
    int v = 0;
    for (; *s; s++) { v <<= 1; if (*s != '0') v |= (m >> (*s - 'a')) & 1; }
    return v;
}

static int widen(int v, int b, int left) {
    int x = 0;
    while (left > 0) {
        if (left >= b) { x = (x << b) | v; left -= b; }
        else { x = (x << left) | (v >> (b - left)); left = 0; }
    }
    return x;
}

static void init(void) {
    static const char *cp[21] = { [4]="000000000",[7]="b000b0bb0",[10]="cb000cbcb",[13]="dcb000dcb",[16]="edcb000ed",[19]="fedcb000f",
        [6]="000000000",[9]="b0000bb00",[12]="cb0000cbc",[15]="dcb0000dc",[18]="edcb0000e" };
    static const short cc[21] = { [4]=204,[7]=93,[10]=44,[13]=22,[16]=11,[19]=5,[6]=113,[9]=54,[12]=26,[15]=13,[18]=6 };
    static const char *wp[12] = { [4]="0000000",[7]="b000b0b",[10]="cb000cb",[6]="0000000",[9]="b0000b0" };
    static const short wc[12] = { [4]=50,[7]=23,[10]=11,[6]=28,[9]=13 };
    static const int w3[3] = {0,32,63}, w5[5] = {0,16,32,47,63};
    for (int q = 4; q < 21; q++)
        for (int v = 0; v < L[q]; v++) {
            int b = B[q];
            if (!cp[q]) { cu[q][v] = widen(v, b, 8); continue; }
            int m = v & ((1 << b) - 1), A = (m & 1) ? 511 : 0, t = ((v >> b) * cc[q] + pat(cp[q], m)) ^ A;
            cu[q][v] = (A & 0x80) | (t >> 2);
        }
    for (int q = 0; q < 12; q++)
        for (int v = 0; v < L[q]; v++) {
            int b = B[q], x;
            if (q == 1) x = w3[v];
            else if (q == 3) x = w5[v];
            else if (!wp[q]) x = widen(v, b, 6);
            else {
                int m = v & ((1 << b) - 1), A = (m & 1) ? 127 : 0, t = ((v >> b) * wc[q] + pat(wp[q], m)) ^ A;
                x = (A & 0x20) | (t >> 2);
            }
            wu[q][v] = x > 32 ? x + 1 : x;
        }
    ready = 1;
}

static int part(int seed, int x, int y, int pc, int small) {
    if (pc == 1) return 0;
    if (small) { x <<= 1; y <<= 1; }
    seed += (pc - 1) * 1024;
    uint32_t p = seed;
    p ^= p >> 15; p -= p << 17; p += p << 7; p += p << 4; p ^= p >> 5; p += p << 16; p ^= p >> 7; p ^= p >> 3; p ^= p << 6; p ^= p >> 17;
    int s[8], a1, a2;
    for (int i = 0; i < 8; i++) { s[i] = (p >> (4 * i)) & 15; s[i] *= s[i]; }
    if (seed & 1) { a1 = (seed & 2) ? 4 : 5; a2 = pc == 3 ? 6 : 5; }
    else { a1 = pc == 3 ? 6 : 5; a2 = (seed & 2) ? 4 : 5; }
    for (int i = 0; i < 8; i++) s[i] >>= (i & 1) ? a2 : a1;
    int a = (s[0] * x + s[1] * y + (p >> 14)) & 63, b = (s[2] * x + s[3] * y + (p >> 10)) & 63;
    int c = (s[4] * x + s[5] * y + (p >> 6)) & 63, d = (s[6] * x + s[7] * y + (p >> 2)) & 63;
    if (pc < 4) d = 0;
    if (pc < 3) c = 0;
    return a >= b && a >= c && a >= d ? 0 : b >= c && b >= d ? 1 : c >= d ? 2 : 3;
}

static int cl(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static void bts(int *a, int *b) { *b >>= 1; *b |= *a & 0x80; *a >>= 1; *a &= 0x3F; if (*a & 0x20) *a -= 0x40; }
static void set(int *e, int r, int g, int b, int a) { e[0] = cl(r); e[1] = cl(g); e[2] = cl(b); e[3] = cl(a); }

static int ends(int m, const int *c, int *e) {
    int v[8] = {0};
    memcpy(v, c, ((m >> 2) + 1) * 2 * sizeof(int));
    switch (m) {
    case 0: set(e, v[0], v[0], v[0], 255); set(e + 4, v[1], v[1], v[1], 255); return 1;
    case 1: { int l = (v[0] >> 2) | (v[1] & 0xC0), h = l + (v[1] & 0x3F); set(e, l, l, l, 255); set(e + 4, h, h, h, 255); return 1; }
    case 4: set(e, v[0], v[0], v[0], v[2]); set(e + 4, v[1], v[1], v[1], v[3]); return 1;
    case 5:
        bts(&v[1], &v[0]); bts(&v[3], &v[2]);
        set(e, v[0], v[0], v[0], v[2]); set(e + 4, v[0] + v[1], v[0] + v[1], v[0] + v[1], v[2] + v[3]); return 1;
    case 6: case 10:
        set(e, v[0] * v[3] >> 8, v[1] * v[3] >> 8, v[2] * v[3] >> 8, m == 6 ? 255 : v[4]);
        set(e + 4, v[0], v[1], v[2], m == 6 ? 255 : v[5]); return 1;
    case 8: case 12: {
        int a0 = m == 8 ? 255 : v[6], a1 = m == 8 ? 255 : v[7];
        if (v[1] + v[3] + v[5] >= v[0] + v[2] + v[4]) { set(e, v[0], v[2], v[4], a0); set(e + 4, v[1], v[3], v[5], a1); }
        else { set(e, (v[1] + v[5]) >> 1, (v[3] + v[5]) >> 1, v[5], a1); set(e + 4, (v[0] + v[4]) >> 1, (v[2] + v[4]) >> 1, v[4], a0); }
        return 1; }
    case 9: case 13: {
        int a0 = 255, a1 = 255;
        bts(&v[1], &v[0]); bts(&v[3], &v[2]); bts(&v[5], &v[4]);
        if (m == 13) { bts(&v[7], &v[6]); a0 = v[6]; a1 = v[6] + v[7]; }
        int r = v[0] + v[1], g = v[2] + v[3], b = v[4] + v[5];
        if (v[1] + v[3] + v[5] >= 0) { set(e, v[0], v[2], v[4], a0); set(e + 4, r, g, b, a1); }
        else { set(e, (r + b) >> 1, (g + b) >> 1, b, a1); set(e + 4, (v[0] + v[4]) >> 1, (v[2] + v[4]) >> 1, v[4], a0); }
        return 1; }
    }
    return 0;
}

int astc_block(const uint8_t *d, int bw, int bh, uint8_t *px) {
    if (!ready) init();
    int mode = get(d, 0, 11);
    if ((mode & 0x1FF) == 0x1FC) {
        if (mode & 0x200) return 0;
        for (int i = 0; i < bw * bh; i++)
            for (int k = 0; k < 4; k++) px[4 * i + k] = d[9 + 2 * k];
        return 1;
    }
    int R = (mode >> 4) & 1, H = (mode >> 9) & 1, D = (mode >> 10) & 1, A = (mode >> 5) & 3, X, Y;
    if (mode & 3) {
        R |= (mode & 3) << 1;
        int b = (mode >> 7) & 3;
        switch ((mode >> 2) & 3) {
        case 0: X = b + 4; Y = A + 2; break;
        case 1: X = b + 8; Y = A + 2; break;
        case 2: X = A + 2; Y = b + 8; break;
        default: b &= 1; if (mode & 0x100) { X = b + 2; Y = A + 2; } else { X = A + 2; Y = b + 6; } break;
        }
    } else {
        R |= ((mode >> 2) & 3) << 1;
        if (!((mode >> 2) & 3)) return 0;
        int b = (mode >> 9) & 3;
        switch ((mode >> 7) & 3) {
        case 0: X = 12; Y = A + 2; break;
        case 1: X = A + 2; Y = 12; break;
        case 2: X = A + 6; Y = b + 6; D = 0; H = 0; break;
        default: if (A == 0) { X = 6; Y = 10; } else if (A == 1) { X = 10; Y = 6; } else return 0; break;
        }
    }
    int wn = X * Y * (D + 1), wq = R - 2 + 6 * H;
    if (wq < 0 || wn > 64 || X > bw || Y > bh) return 0;
    int wb = ise_bits(wn, wq);
    if (wb < 24 || wb > 96) return 0;
    uint8_t rev[16];
    for (int i = 0; i < 16; i++) {
        unsigned b = d[15 - i];
        b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
        b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
        rev[i] = (b & 0xAA) >> 1 | (b & 0x55) << 1;
    }
    int w[80] = {0}; // zeroed: the grid's right and bottom edges are read with weight 0
    ise(rev, 0, wb, wn, wq, w);
    for (int i = 0; i < wn; i++) w[i] = wu[wq][w[i]];

    int pc = get(d, 11, 2) + 1;
    if (pc == 4 && D) return 0;
    int below = 128 - wb, start, seed = 0, cem[4];
    if (pc == 1) { cem[0] = get(d, 13, 4); start = 17; }
    else {
        seed = get(d, 13, 10);
        int c = get(d, 23, 6);
        start = 29;
        if (!(c & 3)) for (int i = 0; i < pc; i++) cem[i] = c >> 2;
        else {
            int ex = 3 * pc - 4, bc = (c & 3) - 1;
            below -= ex;
            c |= get(d, below, ex) << 6;
            for (int i = 0; i < pc; i++) cem[i] = ((bc + ((c >> (2 + i)) & 1)) << 2) | ((c >> (2 + pc + 2 * i)) & 3);
        }
    }
    int ccs = -1, cn = 0, cq = -1;
    if (D) { below -= 2; ccs = get(d, below, 2); }
    for (int i = 0; i < pc; i++) cn += ((cem[i] >> 2) + 1) * 2;
    if (cn > 18) return 0;
    for (int q = 20; q >= 4; q--) if (ise_bits(cn, q) <= below - start) { cq = q; break; }
    if (cq < 0) return 0;
    int cv[24], e[4][8], at = 0;
    ise(d, start, start + ise_bits(cn, cq), cn, cq, cv);
    for (int i = 0; i < cn; i++) cv[i] = cu[cq][cv[i]];
    for (int i = 0; i < pc; i++) {
        if (!ends(cem[i], cv + at, e[i])) return 0;
        at += ((cem[i] >> 2) + 1) * 2;
    }
    int Ds = (1024 + bw / 2) / (bw - 1), Dt = (1024 + bh / 2) / (bh - 1), st = D + 1;
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            int gs = (Ds * x * (X - 1) + 32) >> 6, gt = (Dt * y * (Y - 1) + 32) >> 6;
            int fs = gs & 15, ft = gt & 15, w11 = (fs * ft + 8) >> 4, w10 = ft - w11, w01 = fs - w11, w00 = 16 - fs - ft + w11;
            int v0 = (gs >> 4) + (gt >> 4) * X, wt[2] = {0, 0};
            for (int pl = 0; pl < st; pl++) {
                int s = 8 + w[v0 * st + pl] * w00;
                if (w01) s += w[(v0 + 1) * st + pl] * w01;
                if (w10) s += w[(v0 + X) * st + pl] * w10;
                if (w11) s += w[(v0 + X + 1) * st + pl] * w11;
                wt[pl] = s >> 4;
            }
            const int *ep = e[part(seed, x, y, pc, bw * bh < 31)];
            uint8_t *o = px + 4 * (y * bw + x);
            for (int k = 0; k < 4; k++) {
                int ww = k == ccs ? wt[1] : wt[0];
                o[k] = (((ep[k] * 257) * (64 - ww) + (ep[4 + k] * 257) * ww + 32) >> 6) >> 8;
            }
        }
    return 1;
}
