// The hero's clothes: the game assembles two 1024x1024 ASTC pictures (colours and
// relief) from pieces of the sword, shield, armour and helmet each time one changes,
// and the console cannot read that format.
//
// Made here in memory taken once at start: with 5 MB asked each time, a full memory
// left the picture empty, and the hero white with stray pixels. The picture is cut
// into 16 strips shared between three cores.
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "astc.h"
#include "textures.h"
#include "utils/logger.h"

#define SIDE 1024
#define ROWS 64   // of a strip: its levels 0 to 4 stand alone
#define STRIPS (SIDE / ROWS)
#define LEVELS 9  // 1024 to 4
#define WORKERS 3 // with the thread that asks
#define BLOCKS 87381 // all levels

static uint8_t *color, *alpha, *both, *px[WORKERS]; // 8 bytes a block, 8 bytes a block, level 0 of the two together, a strip each
static uint8_t tail[32 * 32 * 4];                   // level 5
static const uint8_t *src;
static int next, bad, see_through;
static SceUID go = -1, done = -1;
unsigned ib1_assembled; // bot.c clears the clothes no longer worn

static int first_block(int level) { int n = 0; while (level--) n += (SIDE / 4 >> level) * (SIDE / 4 >> level); return n; }

static void pack(const uint8_t *from, int side, int rows, int at) {
    uint8_t b[16];
    for (int y = 0; y < rows; y += 4)
        for (int x = 0; x < side; x += 4, at++) {
            dxt_block(from + 4 * (y * side + x), side, 1, b);
            memcpy(alpha + 8 * at, b, 8);
            memcpy(color + 8 * at, b + 8, 8);
        }
}
static void halve(const uint8_t *from, uint8_t *to, int side, int rows) {
    for (int y = 0; y < rows / 2; y++)
        for (int x = 0; x < side / 2; x++)
            for (int c = 0; c < 4; c++) {
                const uint8_t *s = from + 4 * (2 * y * side + 2 * x) + c;
                to[4 * (y * (side / 2) + x) + c] = (s[0] + s[4] + s[4 * side] + s[4 * side + 4] + 2) / 4;
            }
}
static void strips(uint8_t *full) {
    uint8_t p[8 * 8 * 4];
    int n;
    while ((n = __atomic_fetch_add(&next, 1, __ATOMIC_RELAXED)) < STRIPS) {
        int wrong = 0, seen = 0;
        for (int by = 0; by < ROWS / 8; by++)
            for (int bx = 0; bx < SIDE / 8; bx++) {
                if (!astc_block(src + 16 * ((n * ROWS / 8 + by) * (SIDE / 8) + bx), 8, 8, p)) { wrong++; memset(p, 0x50, sizeof(p)); }
                for (int y = 0; y < 8; y++) memcpy(full + 4 * ((by * 8 + y) * SIDE + bx * 8), p + 32 * y, 32);
                for (int i = 3; i < 256; i += 4) seen |= p[i] < 250;
            }
        for (int l = 0; l < 5; l++) {
            pack(full, SIDE >> l, ROWS >> l, first_block(l) + n * (ROWS / 4 >> l) * (SIDE / 4 >> l));
            halve(full, l < 4 ? full : tail + n * 2 * 32 * 4, SIDE >> l, ROWS >> l);
        }
        __atomic_fetch_add(&bad, wrong, __ATOMIC_RELAXED);
        if (seen) __atomic_store_n(&see_through, 1, __ATOMIC_RELAXED);
    }
}
static int worker(SceSize n, void *arg) {
    uint8_t *mine = *(uint8_t **)arg;
    while (1) {
        sceKernelWaitSema(go, 1, NULL);
        strips(mine);
        sceKernelSignalSema(done, 1);
    }
    return 0;
}

void gear_init(void) {
    uint8_t p[8 * 8 * 4], none[16] = {0};
    astc_block(none, 8, 8, p); // its tables, before several threads read them
    uint8_t *m = memalign(64, BLOCKS * 16 + 64 + SIDE * SIDE + WORKERS * SIDE * ROWS * 4);
    if (!m) { l_error("gear: no memory"); return; }
    both = m; m += SIDE * SIDE;
    for (int i = 0; i < WORKERS; i++, m += SIDE * ROWS * 4) px[i] = m;
    alpha = m + BLOCKS * 8;
    go = sceKernelCreateSema("ib1_gear_go", 0, 0, WORKERS, NULL);
    done = sceKernelCreateSema("ib1_gear_done", 0, 0, WORKERS, NULL);
    for (int i = 1; i < WORKERS; i++) {
        SceUID t = sceKernelCreateThread("ib1_gear", worker, 0x9f, 32 * 1024, 0, 0, NULL); // as the engine's own threads
        if (t < 0 || sceKernelStartThread(t, sizeof(px[i]), &px[i]) < 0) { l_error("gear: no thread"); return; }
    }
    color = m; // ready
}

// 0: not a picture for here.
int gear_picture(GLenum target, int bw, int bh, int w, int h, int size, const uint8_t *data, int *wrong) {
    if (!color || w != SIDE || h != SIDE || bw != 8 || bh != 8 || size < SIDE / 8 * (SIDE / 8) * 16) return 0;
    src = data; next = bad = see_through = 0;
    sceKernelSignalSema(go, WORKERS - 1);
    strips(px[0]);
    sceKernelWaitSema(done, WORKERS - 1, NULL);
    for (int l = 5; l < LEVELS; l++) { pack(tail, SIDE >> l, SIDE >> l, first_block(l)); halve(tail, tail, SIDE >> l, SIDE >> l); }
    for (int l = 0; l < LEVELS; l++) {
        int at = first_block(l), n = (SIDE / 4 >> l) * (SIDE / 4 >> l);
        if (see_through)
            for (int i = 0; i < n; i++) { memcpy(both + 16 * i, alpha + 8 * (at + i), 8); memcpy(both + 16 * i + 8, color + 8 * (at + i), 8); }
        glCompressedTexImage2D(target, l, see_through ? 0x83F3 : 0x83F0, SIDE >> l, SIDE >> l, 0, n * (see_through ? 16 : 8), see_through ? both : color + 8 * at);
    }
    *wrong = bad;
#ifdef TEST_HERO
    extern int ib1_wear; // bot.c, "hero wear": keeps the quarter-size level of each picture
    if (ib1_wear) {
        static int nth;
        char name[80];
        snprintf(name, sizeof(name), DATA_PATH "wear/%03d-%02d.dxt", ++nth, ib1_wear);
        sceIoMkdir(DATA_PATH "wear", 0777);
        SceUID f = sceIoOpen(name, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        if (f >= 0) { sceIoWrite(f, color + 8 * first_block(2), 64 * 64 * 8); sceIoClose(f); }
    }
#endif
    __atomic_fetch_add(&ib1_assembled, 1, __ATOMIC_RELEASE);
    return 1;
}
