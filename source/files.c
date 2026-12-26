// Loading the game's packages faster, with the same bytes given to the engine.
//
// 1. For each object of a package (.xxx) out of its current buffer, the engine
//    reads 128 KB again, often what it has just read: 271 MB up to the castle,
//    117 of them for Engine.xxx, which is 4.9 MB. The last pieces read stay in
//    memory here: 115 MB are left to read.
// 2. At start it lists folders, then asks the card about each file listed,
//    20 ms each in a folder of 440. The listing already gave the answer.
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <dirent.h>
#include <libc_bridge/libc_bridge.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "reimpl/io.h"
#include "textures.h"
#include "utils/logger.h"

#define SLOTS 32          // the engine keeps 22 packages open at most
#define PIECE (128 * 1024) // a power of two
#define PIECES 24         // kept in memory, for all packages: 3 MB

typedef struct {
    int used; // 0 free, 1 taken
    SceUID fd;
    int pos, size, eof;
    int pictures, lately; // its number in ahead.c, and what was read since the last pause
    uint64_t last;
#ifndef IB1_FINAL
    char name[40];
    unsigned asked, card, us;
    long long bytes;
#endif
} package;
static package slot[SLOTS];
static struct { package *of; int at, len; uint32_t turn; } piece[PIECES];
static char *pool;         // NULL: nothing kept, only what is asked
static uint32_t turn;
static SceKernelLwMutexWork lock;

static package *mine(FILE *f) {
    uintptr_t d = (uintptr_t)f - (uintptr_t)slot;
    return d < sizeof(slot) ? &slot[d / sizeof(package)] : NULL;
}

#ifndef IB1_FINAL
// ux0:data/ib1/iotrace.txt: every request of the engine goes to iotrace.bin.
static struct { uint32_t file_len, pos; } *trace;
static int n_trace, trace_done;
#define MAX_TRACE 400000
static unsigned stats_saved, stats_wrong;
static long long checked;
void files_report(void) {
    static unsigned last;
    unsigned asked = 0, card = 0, us = 0;
    for (int i = 0; i < SLOTS; i++) { asked += slot[i].asked; card += slot[i].card; us += slot[i].us; }
    if (asked == last) return;
    last = asked;
    l_info("files: %u requests, %u to the card, %u ms; %u files known from the listing, %u wrong", asked, card, us / 1000, stats_saved, stats_wrong);
    for (int i = 0; i < SLOTS; i++)
        if (slot[i].asked > 200) l_info("files: %-32s %6u requests, %5u to the card, %5u ms, %lld KB", slot[i].name, slot[i].asked, slot[i].card, slot[i].us / 1000, slot[i].bytes / 1024);
    if (trace) l_info("files: %lld KB compared with the card", checked / 1024);
    if (trace && !trace_done && n_trace) {
        SceUID f = sceIoOpen(DATA_PATH "iotrace.bin", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        if (f >= 0) { sceIoWrite(f, trace, (n_trace < MAX_TRACE ? n_trace : MAX_TRACE) * 8); sceIoClose(f); }
    }
}
#endif

static int card_read(package *p, void *to, int len, int at) {
    // A place loaded again: the engine kept the package open, and reads it after a long pause.
    if (p->pictures >= 0) {
        uint64_t now = sceKernelGetProcessTimeWide();
        if (now - p->last > 1500000) p->lately = 0;
        p->last = now;
        if (p->lately < 256 * 1024 && (p->lately += len) >= 256 * 1024) ahead_go(p->pictures);
    }
#ifndef IB1_FINAL
    unsigned t = sceKernelGetProcessTimeLow();
#endif
    int done = 0;
    while (done < len) {
        int r = sceIoPread(p->fd, (char *)to + done, len - done, at + done);
        if (r <= 0) {
            if (r < 0) l_error("read of %d bytes at %d: 0x%08x", len, at, r);
            break;
        }
        done += r;
    }
#ifndef IB1_FINAL
    p->card++;
    p->bytes += done;
    p->us += sceKernelGetProcessTimeLow() - t;
#endif
    return done;
}

// The engine's "fopen" for reading a package. NULL: let the usual one do it.
FILE *package_open(const char *name, const char *mode) {
    size_t n = name ? strlen(name) : 0;
    if (n < 4 || strcmp(name + n - 4, ".xxx") || !mode || strcmp(mode, "rb")) return NULL;
    package *p = NULL;
    for (int i = 0; i < SLOTS && !p; i++) {
        int zero = 0;
        if (__atomic_compare_exchange_n(&slot[i].used, &zero, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) p = &slot[i];
    }
    if (!p) return NULL;
    p->fd = sceIoOpen(name, SCE_O_RDONLY, 0);
    int size = p->fd >= 0 ? (int)sceIoLseek32(p->fd, 0, SCE_SEEK_END) : -1;
    if (size < 0) {
        if (p->fd >= 0) sceIoClose(p->fd);
        __atomic_store_n(&p->used, 0, __ATOMIC_RELEASE);
        return NULL;
    }
    p->size = size;
    p->pos = p->eof = 0;
#ifndef IB1_FINAL
    const char *base = strrchr(name, '/');
    strncpy(p->name, base ? base + 1 : name, sizeof(p->name) - 1);
    p->asked = p->card = p->us = 0;
    p->bytes = 0;
#endif
    l_debug("fopen(%s, %s): %p", name, mode, p);
    p->pictures = ahead_package(name);
    p->last = sceKernelGetProcessTimeWide();
    p->lately = 1 << 24;
    ahead_go(p->pictures);
    return (FILE *)p;
}

static size_t package_read(package *p, char *to, size_t want) {
    if (p->pos >= p->size || !want) { p->eof = want != 0; return 0; }
    if (want > (size_t)(p->size - p->pos)) { want = p->size - p->pos; p->eof = 1; }
    size_t left = want;
#ifndef IB1_FINAL
    p->asked++;
    if (trace) {
        int i = __atomic_fetch_add(&n_trace, 1, __ATOMIC_RELAXED);
        if (i < MAX_TRACE) { trace[i].file_len = (uint32_t)(p - slot) << 24 | (want & 0xffffff); trace[i].pos = p->pos; }
    }
#endif
    if (want >= PIECE * 2 || !pool) { // a large piece goes straight to its place
        int r = card_read(p, to, want, p->pos);
        p->pos += r;
        return r;
    }
    sceKernelLockLwMutex(&lock, 1, NULL);
    while (left) {
        int at = p->pos & ~(PIECE - 1), k = -1, old = 0;
        for (int i = 0; i < PIECES; i++) {
            if (piece[i].of == p && piece[i].at == at) k = i;
            if (piece[i].turn < piece[old].turn) old = i;
        }
        if (k < 0) {
            k = old;
            piece[k].of = NULL;
            piece[k].len = card_read(p, pool + k * PIECE, p->size - at < PIECE ? p->size - at : PIECE, at);
            piece[k].at = at;
            piece[k].of = p;
        }
        int in = p->pos - at, n = piece[k].len - in;
        if (n <= 0) { piece[k].of = NULL; break; } // the card failed
        piece[k].turn = ++turn;
        if ((size_t)n > left) n = left;
        memcpy(to, pool + k * PIECE + in, n);
        to += n;
        p->pos += n;
        left -= n;
    }
    sceKernelUnlockLwMutex(&lock, 1);
    return want - left;
}

size_t files_fread(void *to, size_t size, size_t count, FILE *f) {
    package *p = mine(f);
    if (!p) return sceLibcBridge_fread(to, size, count, f);
    if (!size) return 0;
#ifndef IB1_FINAL
    if (trace) { // each answer against the card's
        int at = p->pos;
        size_t n = package_read(p, to, size * count);
        char *again = malloc(n + 1);
        if (again && (sceIoPread(p->fd, again, n, at) != (int)n || memcmp(again, to, n))) l_error("files: %s: %u bytes at %d differ", p->name, (unsigned)n, at);
        if (again) checked += n;
        free(again);
        return n / size;
    }
#endif
    return package_read(p, to, size * count) / size;
}

int files_fseek(FILE *f, long off, int whence) {
    package *p = mine(f);
    if (!p) return sceLibcBridge_fseek(f, off, whence);
    long to = off + (whence == SEEK_SET ? 0 : whence == SEEK_CUR ? p->pos : p->size);
    if (to < 0) return -1;
    p->pos = to;
    p->eof = 0;
    return 0;
}

long files_ftell(FILE *f) {
    package *p = mine(f);
    return p ? p->pos : sceLibcBridge_ftell(f);
}

int files_feof(FILE *f) {
    package *p = mine(f);
    return p ? p->eof : sceLibcBridge_feof(f);
}

int files_fclose(FILE *f) {
    package *p = mine(f);
    if (!p) return fclose_soloader(f);
    if (!p->used) return -1;
    int r = sceIoClose(p->fd);
    sceKernelLockLwMutex(&lock, 1, NULL);
    for (int i = 0; i < PIECES; i++)
        if (piece[i].of == p) piece[i].of = NULL, piece[i].turn = 0;
    sceKernelUnlockLwMutex(&lock, 1);
    l_debug("fclose(%p): %d", f, r);
    __atomic_store_n(&p->used, 0, __ATOMIC_RELEASE);
    return r < 0 ? -1 : 0;
}

// ---- folders. Only the last entry given is kept, for the thread that listed it.
static char listed_dir[256], listed[512];
static DIR *listed_from;
static SceUID listed_by;
static struct stat listed_stat;

DIR *files_opendir(char *path) {
    DIR *d = opendir_soloader(path);
    if (d) {
        listed[0] = 0;
        listed_from = strlen(path) < sizeof(listed_dir) ? d : NULL;
        listed_by = sceKernelGetThreadId();
        if (listed_from) strcpy(listed_dir, path);
    }
    return d;
}

struct dirent64_bionic *files_readdir(DIR *d) {
    static struct dirent64_bionic out;
    struct dirent *e = readdir(d);
    if (!e) { if (d == listed_from) listed[0] = 0; return NULL; }
    memset(&out, 0, sizeof(out));
    strncpy(out.d_name, e->d_name, sizeof(out.d_name) - 1);
    int dir = SCE_S_ISDIR(e->d_stat.st_mode);
    out.d_type = dir ? DT_DIR : DT_REG;
    if (d == listed_from) {
        size_t n = strlen(listed_dir), m = strlen(e->d_name);
        listed[0] = 0;
        if (n && n + m + 2 <= sizeof(listed)) {
            memcpy(listed, listed_dir, n);
            if (listed[n - 1] != '/') listed[n++] = '/';
            strcpy(listed + n, e->d_name);
            memset(&listed_stat, 0, sizeof(listed_stat));
            listed_stat.st_mode = (dir ? S_IFDIR : S_IFREG) | (e->d_stat.st_mode & 0777);
            listed_stat.st_size = e->d_stat.st_size;
            time_t t = 0;
            sceRtcGetTime_t(&e->d_stat.st_atime, &t); listed_stat.st_atime = t;
            sceRtcGetTime_t(&e->d_stat.st_mtime, &t); listed_stat.st_mtime = t;
            sceRtcGetTime_t(&e->d_stat.st_ctime, &t); listed_stat.st_ctime = t;
        }
    }
    return &out;
}

int files_closedir(DIR *d) {
    if (d == listed_from) { listed_from = NULL; listed[0] = 0; }
    return closedir_soloader(d);
}

// 1: the answer comes from the listing under way.
int files_stat(const char *path, struct stat *out) {
    if (!listed[0] || listed_by != sceKernelGetThreadId() || strcmp(path, listed)) return 0;
    *out = listed_stat;
#ifndef IB1_FINAL
    // iotrace.txt: checks each answer against the card's.
    struct stat s;
    stats_saved++;
    if (trace && (stat(path, &s) || (s.st_mode & S_IFMT) != (out->st_mode & S_IFMT) || s.st_size != out->st_size || s.st_mtime != out->st_mtime ||
                  s.st_ctime != out->st_ctime || s.st_atime != out->st_atime) && stats_wrong++ < 5)
        l_warn("files: %s: mode %o/%o size %lld/%lld mtime %lld/%lld", path, (int)out->st_mode, (int)s.st_mode, (long long)out->st_size,
               (long long)s.st_size, (long long)out->st_mtime, (long long)s.st_mtime);
#endif
    return 1;
}

void files_init(void) {
    sceKernelCreateLwMutex(&lock, "ib1_files", 0, 0, NULL);
    pool = memalign(64, PIECES * PIECE);
#ifndef IB1_FINAL
    SceUID f = sceIoOpen(DATA_PATH "iotrace.txt", SCE_O_RDONLY, 0);
    if (f >= 0) { sceIoClose(f); trace = malloc(MAX_TRACE * 8); l_info("files: trace on"); }
#endif
}
