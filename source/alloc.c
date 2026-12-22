// Memory for the engine. Its allocator (FMallocAnsi) calls malloc and free for
// every small array: some 600 times per frame on the render thread alone, about
// 1 us each with the C library. Blocks up to 1 KB come from lists of ready
// blocks instead; everything else still goes to the C library.
//
// A block's owner is known from its address, so blocks made by the C library itself (strdup...) are freed as before.
#include <errno.h>
#include <malloc.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <string.h>

#include "utils/logger.h"

static int lists = 1; // 1 = small blocks from the lists below

#define STEP 16
#define CLASSES 64                      // 16, 32... 1024 bytes
#define CHUNK (32 * 1024)               // each chunk holds blocks of one class
#define ARENA (32 * 1024 * 1024)
#define N_CHUNKS (ARENA / CHUNK)

typedef struct block { struct block *next; } block;
static struct { int lock; block *free; uint8_t *fresh, *end; uint32_t pad[4]; } cls[CLASSES]; // one cache line each
static uint8_t *arena;
static uint8_t chunk_class[N_CHUNKS];
static int chunks_used;                 // atomic
static unsigned fallbacks;

static inline void lock(int *l) {
    int n = 0;
    while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)) {
        do {
            if (++n > 200) sceKernelDelayThread(10); // its holder was interrupted: let it finish
        } while (__atomic_load_n(l, __ATOMIC_RELAXED));
    }
}
static inline void unlock(int *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }
static inline int ours(const void *p) { return arena && (uintptr_t)p - (uintptr_t)arena < ARENA; }

static void *small(size_t size) {
    int c = size ? (size - 1) / STEP : 0;
    block *b;
    lock(&cls[c].lock);
    b = cls[c].free;
    if (b) cls[c].free = b->next;
    else {
        size_t z = (c + 1) * STEP;
        if (cls[c].fresh == NULL || cls[c].fresh + z > cls[c].end) {
            int k = __atomic_load_n(&chunks_used, __ATOMIC_RELAXED) < N_CHUNKS ? __atomic_fetch_add(&chunks_used, 1, __ATOMIC_RELAXED) : N_CHUNKS;
            if (k >= N_CHUNKS) { unlock(&cls[c].lock); return NULL; }
            chunk_class[k] = c;
            cls[c].fresh = arena + k * CHUNK;
            cls[c].end = cls[c].fresh + CHUNK;
        }
        b = (block *)cls[c].fresh;
        cls[c].fresh += z;
    }
    unlock(&cls[c].lock);
    return b;
}
static inline int class_of(const void *p) { return chunk_class[((uintptr_t)p - (uintptr_t)arena) / CHUNK]; }

void *ib1_malloc(size_t size) {
    if (size <= CLASSES * STEP && lists && arena) {
        void *p = small(size);
        if (p) return p;
        fallbacks++;
    }
    return malloc(size);
}
void ib1_free(void *p) {
    if (!ours(p)) { free(p); return; }
    int c = class_of(p);
    block *b = p;
    lock(&cls[c].lock);
    b->next = cls[c].free;
    cls[c].free = b;
    unlock(&cls[c].lock);
}
void *ib1_calloc(size_t n, size_t size) {
    size_t z;
    if (__builtin_mul_overflow(n, size, &z)) { errno = ENOMEM; return NULL; }
    if (z > CLASSES * STEP) return calloc(n, size);
    void *p = ib1_malloc(z);
    if (p) memset(p, 0, z);
    return p;
}
void *ib1_realloc(void *p, size_t size) {
    if (!p) return ib1_malloc(size);
    if (!ours(p)) return realloc(p, size);
    if (!size) { ib1_free(p); return NULL; }
    size_t had = (class_of(p) + 1) * STEP;
    if (size <= had && size * 2 > had) return p;
    void *q = ib1_malloc(size);
    if (!q) return NULL;
    memcpy(q, p, size < had ? size : had);
    ib1_free(p);
    return q;
}

// Before the engine starts: takes the arena, tests it and times both ways.
void alloc_init(void) {
    arena = memalign(CHUNK, ARENA);
    if (!arena) { l_warn("alloc: no room for the small blocks"); return; }
    static void *p[512];
    unsigned us[2], bad = 0;
    int keep = lists;
    for (int way = 0; way < 2; way++) {
        lists = way;
        unsigned t = sceKernelGetProcessTimeLow();
        for (int k = 0; k < 8; k++) {
            for (int i = 0; i < 512; i++) p[i] = ib1_malloc(24 + (i * 37) % 600);
            for (int i = 0; i < 512; i++) ib1_free(p[(i * 5) & 511]);
        }
        us[way] = sceKernelGetProcessTimeLow() - t;
        for (int i = 0; i < 512; i++) { size_t z = 1 + (i * 37) % 1100; p[i] = ib1_malloc(z); if (!p[i] || ((uintptr_t)p[i] & 7)) bad++; else memset(p[i], i, z); }
        for (int i = 0; i < 512; i += 2) p[i] = ib1_realloc(p[i], 2 + (i * 37) % 1100);
        for (int i = 0; i < 512; i++) { size_t z = 1 + (i * 37) % 1100; for (size_t j = 0; j < z; j++) if (((uint8_t *)p[i])[j] != (uint8_t)i) { bad++; break; } }
        for (int i = 0; i < 512; i++) ib1_free(p[i]);
    }
    lists = keep;
    l_info("alloc: malloc + free %.2f us, with the lists %.2f us, %u errors, small blocks %s", us[0] / 4096.f, us[1] / 4096.f, bad, lists ? "on" : "off");
    if (bad) { lists = 0; arena = NULL; }
}
void alloc_report(void) {
    if (arena) l_info("alloc: %d KB of %d KB in small blocks, %u asked elsewhere", chunks_used * (CHUNK / 1024), ARENA / 1024, fallbacks);
}
