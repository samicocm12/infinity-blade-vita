// MEASURING ONLY, off unless ux0:data/ib1/lag.txt starts with "t".
// Real delay between a finger and the picture: while exploring, an added finger
// drags the view, and the time runs until the pixels sent to the screen change.
// Each setting gets N drags in turn. Nothing of the game is changed or read,
// apart from the engine's own GPU wait switch.
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>
#include <so_util/so_util.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"
#include "utils/logger.h"

extern so_module so_mod;
extern int ib1_lag;
int ib1_lag_test;

enum { DRAGS = 16, POINTS = 160, ROUNDS = 2 };
static const struct { const char *name; int gpu_wait, lag; } sets[] = {
    { "before (GPU wait)", 1, 0 }, { "fast", 0, 0 }, { "fast, one frame ahead", 0, 1 }, { "fast, none ahead", 0, 2 } };
static int set, drags, round_n;
static int *gpu_wait;
static volatile uint64_t moved_at; // the finger's jump, 0 once seen on the screen
static volatile int frames_since, seen;
static float ms_[DRAGS];
static int fr_[DRAGS];

static uint64_t now_us(void) { return sceKernelGetProcessTimeWide(); }
static int cmp(const void *a, const void *b) { float d = *(const float *)a - *(const float *)b; return d < 0 ? -1 : d > 0; }

static void choose(void) {
    if (!gpu_wait) gpu_wait = (int *)so_symbol(&so_mod, "GAndroidLowLatency");
    if (gpu_wait) *gpu_wait = sets[set].gpu_wait;
    ib1_lag = sets[set].lag;
}

// Display thread: how many of the sampled pixels changed since the last picture?
void lag_test_frame(const uint32_t *fb) {
    static uint32_t old[POINTS];
    int changed = 0;
    for (int i = 0; i < POINTS; i++) {
        int x = 60 + (i % 16) * 56, y = 120 + (i / 16) * 38;
        uint32_t p = fb[y * 960 + x], q = old[i];
        old[i] = p;
        int d = abs((int)(p & 255) - (int)(q & 255)) + abs((int)(p >> 8 & 255) - (int)(q >> 8 & 255)) + abs((int)(p >> 16 & 255) - (int)(q >> 16 & 255));
        if (d > 12) changed++;
    }
    static int rest[10], at, trace[12], traced;
    uint64_t t = moved_at;
    if (!t) { rest[at = (at + 1) % 10] = changed; return; }
    int calm = 0; // most changes in the last ten pictures at rest: clouds, grass
    for (int i = 0; i < 10; i++) if (rest[i] > calm) calm = rest[i];
    if (frames_since < 12) trace[frames_since] = changed;
    if (++frames_since == 12 && traced < 6) {
        traced++;
        l_info("lagtest: calm %d, then %d %d %d %d %d %d %d %d %d %d %d %d of %d points changed", calm, trace[0], trace[1], trace[2], trace[3],
               trace[4], trace[5], trace[6], trace[7], trace[8], trace[9], trace[10], trace[11], POINTS);
    }
    if (seen || changed < calm + 10) return;
    seen = 1;
    if (drags < DRAGS) { ms_[drags] = (now_us() - t) / 1000.f; fr_[drags++] = frames_since; }
}

// Touch poll thread: press, slide aside, hold, lift, rest.
void lag_test_finger(SceTouchData *d) {
    static uint64_t start;
    static int jumped, side;
    if (ib1_context != CTX_EXPLORE || round_n >= ROUNDS) return;
    uint64_t t = now_us();
    if (!start) { start = t + 3000000 + rand() % 16000; choose(); return; }
    if (t < start) return;
    int at = (int)((t - start) / 1000);
    if (at > 500) {
        start = t + 700000 + rand() % 16000; // not in step with the frames
        jumped = 0; side = !side; moved_at = 0;
        if (drags < DRAGS) return;
        int f = 0;
        float sum = 0;
        for (int i = 0; i < DRAGS; i++) f += fr_[i], sum += ms_[i];
        qsort(ms_, DRAGS, sizeof(float), cmp);
        l_info("lagtest: %s: finger to picture mean %.1f ms, median %.1f, from %.1f to %.1f, %.1f pictures", sets[set].name, sum / DRAGS,
               (ms_[DRAGS / 2 - 1] + ms_[DRAGS / 2]) / 2, ms_[0], ms_[DRAGS - 1], (float)f / DRAGS);
        drags = 0;
        if (++set == (int)(sizeof(sets) / sizeof(*sets))) { set = 0; if (++round_n == ROUNDS) l_info("lagtest: done"); }
        choose();
        return;
    }
    if (d->reportNum >= 5) return;
    float x = side ? 620 : 340;
    if (at >= 40) { // a steady slide: the game ignores a sudden jump
        float far = (at < 340 ? at - 40 : 300) * 0.9f + 20;
        x += side ? -far : far;
        if (!jumped) { jumped = 1; frames_since = seen = 0; moved_at = t; }
    }
    SceTouchReport *p = &d->report[d->reportNum++];
    memset(p, 0, sizeof(*p));
    p->id = side ? 126 : 127;
    p->force = 128;
    p->x = (int)(x * 2);
    p->y = 300 * 2;
}
