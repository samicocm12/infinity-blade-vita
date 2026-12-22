// Replaces the base logger: same entry point, but every line also goes to
// ux0:data/ib1/log.txt. A thread writes them every 50 ms: a write costs about
// 10 ms, too much for the game's own threads. Errors are written at once, so
// that what comes before a crash is on the card.
#include "utils/logger.h"

#include <psp2/io/fcntl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifdef IB1_FINAL
// The version to play keeps no log. Only what stops the game for good is written, in error.txt.
void log_open(void) {}
void _log_print(int t, const char *fmt, ...) {
    if (t != LT_FATAL) return;
    char line[600];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line) - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(line) - 2) n = sizeof(line) - 2;
    line[n++] = '\n';
    SceUID f = sceIoOpen(DATA_PATH "error.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (f >= 0) { sceIoWrite(f, line, n); sceIoClose(f); }
}
#else
static SceKernelLwMutexWork lock, io;
static SceUID fd = -1;
static char pend[256 * 1024], out[256 * 1024];
static int used, lost;

static void flush(void) {
    sceKernelLockLwMutex(&io, 1, NULL);
    sceKernelLockLwMutex(&lock, 1, NULL);
    int n = used;
    memcpy(out, pend, n);
    if (lost) n += snprintf(out + n, 64, "(%d lines lost: log too fast)\n", lost);
    used = lost = 0;
    sceKernelUnlockLwMutex(&lock, 1);
    if (n && fd >= 0) sceIoWrite(fd, out, n);
    sceKernelUnlockLwMutex(&io, 1);
}

static int writer(SceSize n, void *p) {
    (void)n; (void)p;
    while (1) {
        sceKernelDelayThread(50 * 1000);
        flush();
    }
}

void log_open(void) {
    sceKernelCreateLwMutex(&lock, "ib1_log", 2, 0, NULL); // 2: recursive
    sceKernelCreateLwMutex(&io, "ib1_log_io", 2, 0, NULL);
    fd = sceIoOpen(DATA_PATH "log.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    SceUID t = sceKernelCreateThread("ib1_log", writer, 96, 16 * 1024, 0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);
}

void _log_print(int t, const char *fmt, ...) {
    static char line[2300];
    const char *tag = t == LT_DEBUG ? "D" : t == LT_INFO ? "I" : t == LT_WARN ? "W" :
                      t == LT_ERROR ? "E" : t == LT_FATAL ? "F" : t == LT_SUCCESS ? "+" : ".";
    sceKernelLockLwMutex(&lock, 1, NULL);
    unsigned ms = (unsigned)(sceKernelGetProcessTimeWide() / 1000);
    int n = snprintf(line, 64, "%6u.%03u %08x %s ", ms / 1000, ms % 1000, sceKernelGetThreadId(), tag);
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(line + n, sizeof(line) - n - 2, fmt, ap); // newlib: supports %f, unlike sceClib
    va_end(ap);
    if (m > (int)sizeof(line) - n - 3) m = sizeof(line) - n - 3;
    if (m < 0) m = 0;
    // Successful stat and readdir calls come by the hundred.
    if (t == LT_DEBUG && (!strncmp(line + n, "readdir(", 8) || (!strncmp(line + n, "stat(", 5) && m > 3 && (!strcmp(line + n + m - 3, ": 0") || strstr(line + n, "/Localization/"))))) {
        sceKernelUnlockLwMutex(&lock, 1);
        return;
    }
    n += m;
    if (line[n - 1] != '\n') line[n++] = '\n';
    int now = t == LT_FATAL || t == LT_ERROR || strstr(line, "Assertion") || strstr(line, "Critical");
    if (used + n < (int)sizeof(pend) - 128) {
        memcpy(pend + used, line, n);
        used += n;
    } else lost++;
    sceKernelUnlockLwMutex(&lock, 1);
    if (now) flush();
}
#endif
