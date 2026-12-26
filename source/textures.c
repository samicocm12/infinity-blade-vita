// Uploads the textures converted on the PC by tools/textures/convert.cs.
// The engine still asks for ASTC. textures.tbl says, by content hash, whether
// the bytes it hands over are already converted in place, or where the
// converted picture is in textures.bin.
#include "textures.h"

#include <psp2/kernel/threadmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <stdlib.h>
#include <string.h>

#include "astc.h"
#include "utils/logger.h"

static entry *table;
static int count;
static SceUID bin = -1;
static struct { unsigned inplace, side, fallback, side_kb, ms, cut; } stat;

void textures_open(void) {
    uint32_t head[2];
    SceUID f = sceIoOpen(DATA_PATH "files/UnrealEngine3/textures.tbl", SCE_O_RDONLY, 0);
    if (f < 0) { l_warn("no textures.tbl: every texture will be decoded here"); return; }
    if (sceIoRead(f, head, 8) == 8 && head[0] == 0x58455442 && (table = malloc(head[1] * sizeof(entry)))) {
        int size = head[1] * sizeof(entry);
        if (sceIoRead(f, table, size) == size) count = head[1];
    }
    sceIoClose(f);
    bin = sceIoOpen(DATA_PATH "files/UnrealEngine3/textures.bin", SCE_O_RDONLY, 0);
    l_info("textures: %d converted pictures listed, textures.bin %s", count, bin >= 0 ? "open" : "MISSING");
    ahead_open(table, count, bin);
}

// Same function as Conv.Hash() in convert.cs.
static uint64_t tex_hash(const uint8_t *b, unsigned n) {
    uint64_t h = 14695981039346656037ULL ^ n;
    for (unsigned i = 0; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, b + i, 8);
        h = (h ^ v) * 1099511628211ULL;
        h ^= h >> 29;
    }
    return h;
}

static const entry *find(uint64_t h) {
    int a = 0, b = count - 1;
    while (a <= b) {
        int m = (a + b) / 2;
        if (table[m].hash == h) return &table[m];
        if (table[m].hash < h) a = m + 1; else b = m - 1;
    }
    return NULL;
}

// ---- fallback, for the pictures the game assembles itself (the hero's
// equipment) and the few not converted: decoded here, then packed to DXT1 or
// DXT5 with their smaller levels.
static uint16_t to565(const int *c) { return (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3; }

// One 4x4 block: end colours along the main axis of the block, then the
// nearest of the four colours for each pixel.
void dxt_block(const uint8_t *px, int w, int alpha, uint8_t *out) {
    uint8_t p[16][4];
    int mean[3] = {0}, lo[3] = {255, 255, 255}, hi[3] = {0}, amin = 255, amax = 0;
    for (int i = 0; i < 16; i++) {
        memcpy(p[i], px + 4 * ((i >> 2) * w + (i & 3)), 4);
        for (int n = 0; n < 3; n++) {
            mean[n] += p[i][n];
            if (p[i][n] < lo[n]) lo[n] = p[i][n];
            if (p[i][n] > hi[n]) hi[n] = p[i][n];
        }
        if (p[i][3] < amin) amin = p[i][3];
        if (p[i][3] > amax) amax = p[i][3];
    }
    if (alpha) {
        // amax > amin selects the 8-value mode; equal ends: every index 0
        uint64_t bits = 0;
        static const uint8_t code[8] = { 1, 7, 6, 5, 4, 3, 2, 0 };
        out[0] = amax; out[1] = amin;
        for (int i = 0; amax > amin && i < 16; i++)
            bits |= (uint64_t)code[((p[i][3] - amin) * 7 + (amax - amin) / 2) / (amax - amin)] << (3 * i);
        for (int i = 0; i < 6; i++) out[2 + i] = bits >> (8 * i);
        out += 8;
    }
    // Direction: green (or the widest channel) against the others.
    int ref = 1;
    for (int n = 0; n < 3; n++) if (hi[n] - lo[n] > hi[ref] - lo[ref]) ref = n;
    for (int n = 0; n < 3; n++) {
        int cov = 0;
        if (n == ref) continue;
        for (int i = 0; i < 16; i++) cov += (16 * p[i][n] - mean[n]) / 16 * ((16 * p[i][ref] - mean[ref]) / 16);
        if (cov < 0) { int x = lo[n]; lo[n] = hi[n]; hi[n] = x; }
    }
    for (int n = 0; n < 3; n++) { int in = (hi[n] - lo[n]) / 16; hi[n] -= in; lo[n] += in; }
    uint16_t a = to565(hi), b = to565(lo);
    uint32_t idx = 0;
    if (a < b) { uint16_t x = a; a = b; b = x; }
    if (a != b) {
        int c0[3] = { (a >> 11) * 255 / 31, (a >> 5 & 63) * 255 / 63, (a & 31) * 255 / 31 };
        int c1[3] = { (b >> 11) * 255 / 31, (b >> 5 & 63) * 255 / 63, (b & 31) * 255 / 31 };
        int d[3] = { c0[0] - c1[0], c0[1] - c1[1], c0[2] - c1[2] };
        int len = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        static const uint8_t code[4] = { 1, 3, 2, 0 };
        for (int i = 0; i < 16; i++) {
            int q = (p[i][0] - c1[0]) * d[0] + (p[i][1] - c1[1]) * d[1] + (p[i][2] - c1[2]) * d[2];
            int k = q <= 0 ? 0 : (3 * q + len / 2) / len;
            idx |= (uint32_t)code[k > 3 ? 3 : k] << (2 * i);
        }
    }
    memcpy(out, &a, 2); memcpy(out + 2, &b, 2); memcpy(out + 4, &idx, 4);
}

static void decode(GLenum target, int bw, int bh, int w, int h, int size, const uint8_t *data) {
    uint64_t t0 = sceKernelGetProcessTimeWide();
    int wrong;
    if (gear_picture(target, bw, bh, w, h, size, data, &wrong)) {
        l_info("texture %dx%d assembled by the game, packed here in %u ms, %d bad blocks", w, h, (unsigned)(sceKernelGetProcessTimeWide() - t0) / 1000, wrong);
        return;
    }
    int nx = (w + bw - 1) / bw, ny = (h + bh - 1) / bh, alpha = 0, bad = 0;
    uint8_t px[12 * 12 * 4], *full = malloc(w * h * 4), *out = malloc(w * h + 64);
    if (size < nx * ny * 16 || !full || !out) { l_error("ASTC %dx%d: short data or no memory", w, h); free(full); free(out); return; }
    for (int by = 0; by < ny; by++)
        for (int bx = 0; bx < nx; bx++) {
            if (!astc_block(data + 16 * (by * nx + bx), bw, bh, px)) { bad++; memset(px, 0xff, sizeof(px)); }
            for (int y = 0; y < bh && by * bh + y < h; y++)
                for (int x = 0; x < bw && bx * bw + x < w; x++) {
                    const uint8_t *s = px + 4 * (y * bw + x);
                    memcpy(full + 4 * ((by * bh + y) * w + bx * bw + x), s, 4);
                    alpha |= s[3] < 250;
                }
        }
    int W = w, H = h, levels = 0;
    if (w < 16 || h < 16 || (w & (w - 1)) || (h & (h - 1))) glTexImage2D(target, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, full);
    else while (W >= 4 && H >= 4) {
        int step = alpha ? 16 : 8, n = 0;
        for (int y = 0; y < H; y += 4)
            for (int x = 0; x < W; x += 4, n += step) dxt_block(full + 4 * (y * W + x), W, alpha, out + n);
        glCompressedTexImage2D(target, levels++, alpha ? 0x83F3 : 0x83F0, W, H, 0, n, out);
        // Next level, averaged in place.
        for (int y = 0; y < H / 2; y++)
            for (int x = 0; x < W / 2; x++)
                for (int c = 0; c < 4; c++) {
                    const uint8_t *s = full + 4 * (2 * y * W + 2 * x) + c;
                    int v = (s[0] + s[4] + s[4 * W] + s[4 * W + 4] + 2) / 4;
                    full[4 * (y * (W / 2) + x) + c] = v;
                }
        W /= 2; H /= 2;
    }
    free(full);
    free(out);
    if (w >= 16) l_info("texture %dx%d (ASTC %dx%d) assembled by the game, packed here in %u ms, %d levels, %d bad blocks", w, h, bw, bh,
                        (unsigned)(sceKernelGetProcessTimeWide() - t0) / 1000, levels, bad);
}
#ifdef TEX_PROBE
// Diagnostic: is a picture damaged while it is sent, or later in memory?
// Compares the first level as stored by the GPU library with what the same
// picture gave the first time, then checks it again now and then.
typedef struct { GLuint id; uint64_t src, now; void *at; int n; short w, h, bad; char f; } seen;
static seen live[2048];
static struct { uint64_t src, stored; } first[4096];
static int n_live, open_i = -1;
static uint64_t sample(const void *p, int n) {
    uint64_t h = 1469598103934665603ULL, v;
    for (int i = 0; i + 8 <= n; i += 120) { memcpy(&v, (const char *)p + i, 8); h = (h ^ v) * 1099511628211ULL; h ^= h >> 29; }
    return h;
}
static void *data_of(GLuint id) {
    GLint old = 0;
    if (!glIsTexture(id)) return NULL;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
    glBindTexture(GL_TEXTURE_2D, id);
    void *p = vglGetTexDataPointer(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, old);
    return p;
}
static void probe_close(void) {
    if (open_i < 0) return;
    seen *s = &live[open_i];
    open_i = -1;
    s->at = data_of(s->id);
    if (!s->at) return;
    s->now = sample(s->at, s->n);
    unsigned k = (unsigned)(s->src ^ s->src >> 32) & 4095;
    while (first[k].src && first[k].src != s->src) k = (k + 1) & 4095;
    if (!first[k].src) { first[k].src = s->src; first[k].stored = s->now; }
    else if (first[k].stored != s->now)
        l_warn("probe: %dx%d f%d id %u src %08x DIFFERS from its first upload, at %p", s->w, s->h, s->f, s->id, (unsigned)s->src, s->at);
}
static void probe_open(GLenum target, int level, int w, int h, int f, int n, uint64_t src) {
    GLint id = 0;
    if (target != GL_TEXTURE_2D) return;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &id);
    if (open_i >= 0 && live[open_i].id == (GLuint)id && level) return;
    probe_close();
    if (level) return;
    int i = 0;
    while (i < n_live && live[i].id != (GLuint)id) i++;
    if (i == 2048) return;
    if (i == n_live) n_live++;
    live[i] = (seen){ .id = id, .src = src, .n = n, .w = w, .h = h, .f = f };
    open_i = i;
}
EGLBoolean ib1_eglSwapBuffers(EGLDisplay d, EGLSurface s) {
    static int turn, tick;
    probe_close();
    if (n_live && ++tick % 3 == 0) {
        seen *e = &live[turn = (turn + 1) % n_live];
        void *p = e->at && !e->bad ? data_of(e->id) : NULL;
        if (p == e->at && p && sample(p, e->n) != e->now) {
            e->bad = 1;
            l_warn("probe: %dx%d f%d id %u src %08x CHANGED IN MEMORY, at %p", e->w, e->h, e->f, e->id, (unsigned)e->src, p);
        } else if (p && p != e->at) l_warn("probe: id %u %dx%d src %08x moved %p -> %p", e->id, e->w, e->h, (unsigned)e->src, e->at, p), e->at = p;
    }
    return eglSwapBuffers(d, s);
}
#else
#define probe_open(...)
#endif

// Format of each texture's level 0 (index in gl[] below), plus CLOSED. The tiny last
// levels of a picture can be the same bytes as another picture's, converted to another
// format: sent as they are, vitaGL cuts the whole texture's memory to that format.
#define KNOWN 8192
#define CLOSED 0x80
static uint8_t chain[KNOWN];

#ifndef IB1_FINAL
// What a scene's new pictures cost: one line for each run of uploads.
static struct { uint64_t from, last; unsigned hash, read, gl, n, kb, side; } burst;
static unsigned lap(uint64_t *t) { uint64_t now = sceKernelGetProcessTimeWide(); unsigned d = now - *t; *t = now; return d; }
static void burst_end(void) {
    if (burst.n > 3) l_info("uploads: %u levels in %u ms from %u.%03u s: %u KB, %u from the card; hash %u ms, card %u ms, graphics library %u ms", burst.n, (unsigned)(burst.last - burst.from) / 1000,
                            (unsigned)(burst.from / 1000000), (unsigned)(burst.from / 1000 % 1000), burst.kb, burst.side, burst.hash / 1000, burst.read / 1000, burst.gl / 1000);
    memset(&burst, 0, sizeof(burst));
}
static void burst_check(void) { if (burst.n && sceKernelGetProcessTimeWide() - burst.last > 400000) burst_end(); }
#define LAP(what) burst.what += lap(&mark)
#else
#define LAP(what)
#endif
void ib1_glCompressedTexImage2D(GLenum target, GLint level, GLenum fmt, GLsizei w, GLsizei h, GLint border,
                                GLsizei size, const void *data) {
    static const uint8_t dims[14][2] = { {4,4},{5,4},{5,5},{6,5},{6,6},{8,5},{8,6},{8,8},{10,5},{10,6},{10,8},{10,10},{12,10},{12,12} };
    // PVRTC 2 bpp, PVRTC 4 bpp with alpha, DXT1, DXT5
    static const GLenum gl[5] = { 0, 0x8C01, 0x8C02, 0x83F0, 0x83F3 };
    int k = fmt >= 0x93D0 ? fmt - 0x93D0 : fmt - 0x93B0;
    if (k < 0 || k > 13) {
        glCompressedTexImage2D(target, level, fmt, w, h, border, size, data);
        return;
    }
    if (!data) return;
    uint64_t t0 = sceKernelGetProcessTimeWide();
#ifndef IB1_FINAL
    uint64_t mark = t0;
    burst_check();
    if (!burst.n) burst.from = t0;
    burst.n++;
#endif
    uint64_t src = tex_hash(data, size);
    LAP(hash);
    const entry *e = find(src);
    int f = e ? e->size_fmt >> 28 : 0, n = e ? e->size_fmt & 0xfffffff : 0;
    GLint t = 0;
    glGetIntegerv(target == GL_TEXTURE_2D ? GL_TEXTURE_BINDING_2D : GL_TEXTURE_BINDING_CUBE_MAP, &t);
    if (t > 0 && t < KNOWN) {
        if (level == 0) chain[t] = f >= 1 && f <= 4 ? f : CLOSED;
        else if (chain[t] != f) {
            if (f >= 1 && f <= 4) stat.cut++;
            chain[t] |= CLOSED; // no hole in the chain
            return;
        }
    }
    if (f >= 1 && f <= 4) probe_open(target, level, w, h, f, n, src);
    if (f < 1 || f > 4) {
        // The smallest mips have no converted form: the chain just stops earlier.
        if (level == 0) { stat.fallback++; decode(target, dims[k][0], dims[k][1], w, h, size, data); }
    } else if (e->offset == 0xffffffff) {
        glCompressedTexImage2D(target, level, gl[f], w, h, 0, n, data);
        LAP(gl);
        stat.inplace++;
    } else {
        const void *here = ahead_take(e - table);
        void *buf = here ? NULL : malloc(n);
        int got = here ? n : buf ? sceIoPread(bin, buf, n, e->offset) : -1;
        LAP(read);
#ifndef IB1_FINAL
        static int check = -1; // aheadcheck.txt: each picture read ahead against the card's
        static unsigned same, wrong;
        if (check < 0) { SceUID c = sceIoOpen(DATA_PATH "aheadcheck.txt", SCE_O_RDONLY, 0); check = c >= 0; if (check) sceIoClose(c); }
        if (check && here) {
            void *again = malloc(n);
            if (again && sceIoPread(bin, again, n, e->offset) == n && !memcmp(again, here, n)) same++; else wrong++;
            free(again);
            if ((same + wrong) % 100 == 0 || wrong) l_info("ahead: %u pictures like the card's, %u different", same, wrong);
            mark = sceKernelGetProcessTimeWide();
        }
#endif
        if (got == n) glCompressedTexImage2D(target, level, gl[f], w, h, 0, n, here ? here : buf);
        else l_error("textures.bin: cannot read %d bytes at %u", n, (unsigned)e->offset);
        LAP(gl);
        if (here) ahead_done(e - table);
        free(buf);
#ifndef IB1_FINAL
        burst.side++;
#endif
        stat.side++;
        stat.side_kb += n / 1024;
    }
    stat.ms += (unsigned)(sceKernelGetProcessTimeWide() - t0) / 1000;
#ifndef IB1_FINAL
    burst.kb += n / 1024;
    burst.last = sceKernelGetProcessTimeWide();
#endif
}

// The GPU library has no anisotropic filtering: skip the request, which only
// produced an error per texture.
void ib1_glTexParameteri(GLenum target, GLenum name, GLint v) { if (name != 0x84FE) glTexParameteri(target, name, v); }

void textures_report(void) {
#ifndef IB1_FINAL
    burst_check();
#endif
    ahead_report();
    l_info("textures: %u levels in place, %u from textures.bin (%u KB), %u decoded, %u foreign levels refused, %u ms; free vram %u KB, ram %u KB",
           stat.inplace, stat.side, stat.side_kb, stat.fallback, stat.cut, stat.ms,
           (unsigned)vglMemFree(VGL_MEM_VRAM) / 1024, (unsigned)vglMemFree(VGL_MEM_RAM) / 1024);
}
