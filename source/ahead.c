// Pictures read from the card before the scene that shows them.
//
// The engine opens the package of a place (.xxx) one to three seconds before it
// sends that place's pictures to the graphics chip. The converted ones are in
// textures.bin, and were read one size at a time while the scene was already
// moving. assets/ahead.bin (tools/textures/ahead.ps1) says which pictures each
// package needs: a thread fetches them here as soon as the package is opened.
//
// The pictures of the items (11 MB) are sent again around nearly every fight, more
// than a second of reading each time: those stay here.
//
// A place too large for the room here is left alone: both readings would only slow
// each other down (dungeon, 19 MB: 11.3 s to load instead of 10.8).
//
// Nothing depends on it: a picture that is not here in time is read as before.
#include <psp2/io/fcntl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <stdlib.h>
#include <string.h>

#include "textures.h"
#include "utils/logger.h"

__asm__(".section .rodata\n.balign 4\nahead_bin:\n.incbin \"" ASSETS "/ahead.bin\"\nahead_end:\n.previous\n");
typedef struct { uint32_t magic, packages, pictures; } head_t;
typedef struct { uint32_t name, first, count; } package_t;
extern const head_t ahead_bin;

#define ROOM (20 * 1024 * 1024) // taken before the graphics library, which has 70 MB more than it uses
#define RUN (512 * 1024)        // read in one go at most, unless one picture is larger
#define QUEUE 16
#define KEPT 0xffffffffu // as the request of a block: never dropped

typedef struct block { struct block *next; int left; unsigned request; } block; // a piece of textures.bin, freed with its last picture
enum { NONE, COMING, HERE, SENT };
static struct { uint8_t state; block *in; const uint8_t *at; } *pic; // by place in textures.tbl
static const entry *table;
static int count, n_side;
static uint16_t *by_offset; // the pictures of textures.bin, in its order
static SceUID bin = -1, wake = -1, freed = -1;
static void *space;
static block *blocks; // oldest first
static unsigned request; // of the package being read
static int keep;         // and whether its pictures stay
static int queue[QUEUE], q_in, q_out;
static SceKernelLwMutexWork lock;
static struct { unsigned used, late, missed, dropped, large, kb, ms; } stat;

static int compare(const void *a, const void *b) {
    uint32_t x = table[*(const uint16_t *)a].offset, y = table[*(const uint16_t *)b].offset;
    return x < y ? -1 : x > y;
}
static int place_of(uint32_t hash) { // upper half of the hash the table is sorted by
    int a = 0, b = count - 1;
    while (a <= b) {
        int m = (a + b) / 2;
        uint32_t h = table[m].hash >> 32;
        if (h == hash) return m;
        if (h < hash) a = m + 1; else b = m - 1;
    }
    return -1;
}
static int size_of(int i) { return table[i].size_fmt & 0xfffffff; }

// All with the lock held.
static void release(block *b) {
    for (block **p = &blocks; *p; p = &(*p)->next)
        if (*p == b) { *p = b->next; break; }
    sceClibMspaceFree(space, b);
}
static int drop_oldest(void) { // what an earlier package left
    for (block *b = blocks; b; b = b->next) {
        if (b->request == request || b->request == KEPT) continue;
        int busy = 0;
        for (int i = 0; i < count && !busy; i++) busy = pic[i].in == b && (pic[i].state == COMING || pic[i].state == SENT);
        if (busy) continue;
        for (int i = 0; i < count; i++)
            if (pic[i].in == b) { pic[i].state = NONE; pic[i].in = NULL; stat.dropped++; }
        release(b);
        return 1;
    }
    return 0;
}

// Reads the pictures first..last of by_offset, which follow each other in the file.
static int fetch(int first, int last) {
    uint32_t from = table[by_offset[first]].offset;
    int len = table[by_offset[last]].offset + size_of(by_offset[last]) - from;
    block *b;
    sceKernelLockLwMutex(&lock, 1, NULL);
    while (!(b = sceClibMspaceMalloc(space, sizeof(block) + 16 + len)) && drop_oldest());
    if (b) {
        b->left = 0;
        b->request = keep ? KEPT : request;
        b->next = NULL;
        for (int i = first; i <= last; i++) {
            int k = by_offset[i];
            pic[k].in = b;
            pic[k].at = (const uint8_t *)(b + 1) + (table[k].offset - from);
            pic[k].state = COMING;
            b->left++;
        }
        block **p = &blocks;
        while (*p) p = &(*p)->next;
        *p = b;
    }
    sceKernelUnlockLwMutex(&lock, 1);
    if (!b) return 0;
    uint64_t t = sceKernelGetProcessTimeWide();
    int ok = sceIoPread(bin, b + 1, len, from) == len;
    sceKernelLockLwMutex(&lock, 1, NULL);
    stat.ms += (unsigned)(sceKernelGetProcessTimeWide() - t) / 1000;
    stat.kb += len / 1024;
    for (int i = first; i <= last; i++) {
        int k = by_offset[i];
        pic[k].state = ok ? HERE : NONE;
        if (!ok) pic[k].in = NULL;
    }
    if (!ok) release(b);
    sceKernelUnlockLwMutex(&lock, 1);
    return 1;
}

static uint32_t name_of(const char *path) { // as in ahead.ps1
    const char *s = strrchr(path, '/');
    uint32_t h = 2166136261u;
    for (s = s ? s + 1 : path; *s && *s != '.'; s++) h = (h ^ (uint8_t)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s)) * 16777619u;
    return h;
}
static int by_place(const void *a, const void *b) { return *(const uint16_t *)a - *(const uint16_t *)b; }
static int reader(SceSize n, void *arg) {
    static uint16_t want[512], rank[1 << 16 >> 2];
    for (int i = 0; i < n_side; i++) rank[by_offset[i]] = i;
    const package_t *packages = (const package_t *)(&ahead_bin + 1);
    const uint32_t *hashes = (const uint32_t *)(packages + ahead_bin.packages);
    while (1) {
        sceKernelWaitSema(wake, 1, NULL);
        const package_t *p = &packages[queue[q_out++ % QUEUE]];
        keep = p->name == name_of("B_ItemIcons") || p->name == name_of("B_ItemIcons_SF");
        int k = 0, bytes = 0, kept = 0;
        sceKernelLockLwMutex(&lock, 1, NULL);
        request++;
        for (unsigned i = 0; i < p->count && k < 512; i++) {
            int at = place_of(hashes[p->first + i]);
            if (at < 0 || table[at].offset == 0xffffffff) continue;
            if (pic[at].state == NONE) { want[k++] = rank[at]; bytes += size_of(at); }
            else if (pic[at].in && pic[at].in->request != KEPT) pic[at].in->request = request; // still here: not to be dropped now
        }
        for (int i = 0; i < count; i++)
            if (pic[i].in && pic[i].in->request == KEPT) kept += size_of(i);
        sceKernelUnlockLwMutex(&lock, 1);
        if (!keep && bytes > ROOM - kept - 512 * 1024) { stat.large++; continue; }
        qsort(want, k, sizeof(*want), by_place);
        for (int i = 0, j; i < k; i = j + 1) {
            int len = size_of(by_offset[want[i]]);
            for (j = i; j + 1 < k && want[j + 1] == want[j] + 1; j++) {
                int more = size_of(by_offset[want[j + 1]]);
                if (len + more > RUN) break;
                len += more;
            }
            // Full of this very package: room comes as its pictures are used.
            for (int turn = 0; !fetch(want[i], want[j]); turn++) {
                SceUInt wait = 250000;
                if (turn == 12 || q_in != q_out) { i = k; break; }
                sceKernelWaitSema(freed, 1, &wait);
            }
            if (i == k) break;
        }
    }
    return 0;
}

// The number of a package with pictures in textures.bin, or -1.
int ahead_package(const char *path) {
    uint32_t h = name_of(path);
    const package_t *p = (const package_t *)(&ahead_bin + 1);
    for (unsigned i = 0; i < ahead_bin.packages; i++)
        if (p[i].name == h) return i;
    return -1;
}
// The engine starts loading it.
void ahead_go(int package) {
    if (wake < 0 || package < 0) return;
    sceKernelLockLwMutex(&lock, 1, NULL);
    int room = q_in - q_out < QUEUE;
    if (room) queue[q_in++ % QUEUE] = package;
    sceKernelUnlockLwMutex(&lock, 1);
    if (room) sceKernelSignalSema(wake, 1);
}

// The picture at this place of the table, or NULL: not here. To be given back with ahead_done.
const void *ahead_take(int i) {
    if (wake < 0) return NULL;
    const void *r = NULL;
    sceKernelLockLwMutex(&lock, 1, NULL);
    if (pic[i].state == COMING) stat.late++;
    while (pic[i].state == COMING) { // being read: sooner here than by asking the card again
        sceKernelUnlockLwMutex(&lock, 1);
        sceKernelDelayThread(500);
        sceKernelLockLwMutex(&lock, 1, NULL);
    }
    if (pic[i].state == HERE) { r = pic[i].at; pic[i].state = SENT; stat.used++; } else stat.missed++;
    sceKernelUnlockLwMutex(&lock, 1);
    return r;
}
void ahead_done(int i) {
    sceKernelLockLwMutex(&lock, 1, NULL);
    block *b = pic[i].in;
    if (b && b->request == KEPT) pic[i].state = HERE;
    else {
        pic[i].state = NONE;
        pic[i].in = NULL;
        if (b && !--b->left) release(b);
    }
    sceKernelUnlockLwMutex(&lock, 1);
    sceKernelSignalSema(freed, 1);
}

void ahead_report(void) {
    l_info("ahead: %u pictures ready in time, %u waited for, %u read as before, %u dropped unused, %u places too large; %u KB in %u ms", stat.used, stat.late, stat.missed, stat.dropped, stat.large, stat.kb, stat.ms);
}

void ahead_open(const entry *t, int n, SceUID file) {
    if (ahead_bin.magic != 0x31444841 || file < 0 || n < 1 || n > 16384) return;
#ifndef IB1_FINAL
    SceUID off = sceIoOpen(DATA_PATH "noahead.txt", SCE_O_RDONLY, 0);
    if (off >= 0) { sceIoClose(off); l_info("ahead: off, for comparison"); return; }
#endif
    table = t;
    count = n;
    bin = file;
    SceUID m = sceKernelAllocMemBlock("ib1_ahead", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, ROOM, NULL);
    void *base = NULL;
    if (m < 0 || sceKernelGetMemBlockBase(m, &base) < 0) { l_warn("ahead: no memory"); return; }
    space = sceClibMspaceCreate(base, ROOM);
    pic = calloc(n, sizeof(*pic));
    by_offset = malloc(n * sizeof(*by_offset));
    if (!space || !pic || !by_offset) { l_warn("ahead: no memory"); return; }
    for (int i = 0; i < n; i++)
        if (t[i].offset != 0xffffffff) by_offset[n_side++] = i;
    qsort(by_offset, n_side, sizeof(*by_offset), compare);
    sceKernelCreateLwMutex(&lock, "ib1_ahead", 0, 0, NULL);
    freed = sceKernelCreateSema("ib1_ahead_free", 0, 0, 1, NULL);
    SceUID w = sceKernelCreateSema("ib1_ahead_go", 0, 0, QUEUE, NULL);
    SceUID th = sceKernelCreateThread("ib1_ahead", reader, 0xa0, 32 * 1024, 0, 0, NULL); // after the engine's own
    if (w < 0 || freed < 0 || th < 0) { l_warn("ahead: no thread"); return; }
    wake = w;
    sceKernelStartThread(th, 0, NULL);
}
