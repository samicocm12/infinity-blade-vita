// Functions the engine imports that the base lacks or gets wrong. They are
// placed ahead of the base's own table, and the first match wins.

// Reuse the base table without editing it.
#define resolve_imports base_resolve_imports
#define dlsym_soloader base_dlsym_soloader
#include "dynlib.c" // of the so-loader base
#undef resolve_imports
#undef dlsym_soloader

#include <errno.h>
#include <kubridge.h>
#include <psp2/apputil.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/rng.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/system_param.h>
#include <vitaGL.h>
#include "audio.h"
#include "textures.h"
#include "controls.h"

extern so_module so_mod;

#define CALLER (unsigned)((uintptr_t)__builtin_return_address(0) - so_mod.load_addr)

// ---- process end, assertions, logs
static void ib1_abort(void) { l_fatal("abort() from engine+0x%x", CALLER); sceKernelExitProcess(1); }
static void ib1_exit(int c) { if (c) l_fatal("exit(%d) from engine+0x%x", c, CALLER); sceKernelExitProcess(c); }
static void ib1_stack_chk_fail(void) { l_fatal("stack check failed in engine+0x%x", CALLER); sceKernelExitProcess(1); }
static void ib1_assert2(const char *f, int l, const char *fn, const char *msg) {
    l_fatal("assert %s:%d %s: %s", f, l, fn, msg);
    sceKernelExitProcess(1);
}
static void ib1_abort_message(const char *m) { l_fatal("abort message: %s", m ? m : "(null)"); }

#ifdef IB1_FINAL // the engine's own log goes nowhere, and is not even put together
static int ib1_log_write(int prio, const char *tag, const char *text) { return 1; }
static int ib1_log_print(int prio, const char *tag, const char *fmt, ...) { return 1; }
static void ib1_syslog(int prio, const char *fmt, ...) {}
#else
void bot_hear(const char *text);
static int ib1_log_write(int prio, const char *tag, const char *text) {
    bot_hear(text);
    _log_print(prio >= 6 ? LT_ERROR : prio == 5 ? LT_WARN : LT_INFO, "[%s] %s", tag, text);
    return 1;
}
static int ib1_log_print(int prio, const char *tag, const char *fmt, ...) {
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    return ib1_log_write(prio, tag, text);
}
static void ib1_syslog(int prio, const char *fmt, ...) {
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    l_info("[syslog] %s", text);
}
#endif

// ---- fortified libc
static size_t ib1_strlen_chk(const char *s, size_t n) { return strlen(s); }
static void *ib1_memcpy_chk(void *d, const void *s, size_t n, size_t dn) { return memcpy(d, s, n); }
static char *ib1_strcpy_chk(char *d, const char *s, size_t dn) { return strcpy(d, s); }
static char *ib1_strcat_chk(char *d, const char *s, size_t dn) { return strcat(d, s); }
static int ib1_vsnprintf_chk(char *d, size_t n, int flags, size_t dn, const char *fmt, va_list ap) {
    return vsnprintf(d, n, fmt, ap);
}

static int ib1_posix_memalign(void **out, size_t align, size_t size) {
    void *p = memalign(align, size);
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}

static long ib1_sysconf(int name) { // bionic numbering
    switch (name) {
        case 0x27: case 0x28: return 4096;          // page size
        case 0x60: case 0x61: return 3;             // processors usable by an app
        case 0x62: return 512 * 1024 * 1024 / 4096; // physical pages
    }
    l_warn("sysconf(0x%x): unknown", name);
    return -1;
}

// The SDK has no fnmatch. Handles '*' and '?', with bionic's FNM_CASEFOLD.
static int ib1_fnmatch(const char *p, const char *s, int flags) {
    for (; *p; p++, s++) {
        if (*p == '*') {
            while (*p == '*') p++;
            for (;; s++) {
                if (!ib1_fnmatch(p, s, flags)) return 0;
                if (!*s) return 1;
            }
        }
        if (*p == '[' || *p == '\\') l_warn("fnmatch: '%c' is not supported", *p);
        if (!*s) return 1;
        int same = (flags & 0x10) ? tolower((unsigned char)*p) == tolower((unsigned char)*s) : *p == *s;
        if (*p != '?' && !same) return 1;
    }
    return *s != 0;
}

static int ib1_gettid(void) { return sceKernelGetThreadId(); }

// ---- files. Streams come from SceLibc; stdin/stdout/stderr go to the log.
static FILE *stdin_fake = &__sF_fake[0], *stdout_fake = &__sF_fake[1];
#define IS_STD(f) ((char *)(f) >= (char *)__sF_fake && (char *)(f) < (char *)(__sF_fake + 3))

static int ib1_vfprintf(FILE *f, const char *fmt, va_list ap) {
    char text[1024];
    if (!IS_STD(f)) return sceLibcBridge_vfprintf(f, fmt, ap);
    int n = vsnprintf(text, sizeof(text), fmt, ap);
    l_info("[stdio] %s", text);
    return n;
}
static int ib1_fprintf(FILE *f, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ib1_vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}
static int ib1_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = ib1_vfprintf(stdout_fake, fmt, ap);
    va_end(ap);
    return n;
}
static int ib1_fputs(const char *s, FILE *f) {
    if (!IS_STD(f)) return sceLibcBridge_fputs(s, f);
    l_info("[stdio] %s", s);
    return 1;
}
static int ib1_fputc(int c, FILE *f) { return IS_STD(f) ? c : sceLibcBridge_fputc(c, f); }
static int ib1_fflush(FILE *f) { return (!f || IS_STD(f)) ? 0 : sceLibcBridge_fflush(f); }
static size_t ib1_fwrite(const void *p, size_t s, size_t n, FILE *f) {
    if (!IS_STD(f)) return sceLibcBridge_fwrite(p, s, n, f);
    l_info("[stdio] %.*s", (int)(s * n), (const char *)p);
    return n;
}
// Packages and folders: files.c
FILE *package_open(const char *, const char *);
size_t files_fread(void *, size_t, size_t, FILE *);
int files_fseek(FILE *, long, int), files_feof(FILE *), files_fclose(FILE *), files_closedir(DIR *);
long files_ftell(FILE *);
DIR *files_opendir(char *);
struct dirent64_bionic *files_readdir(DIR *);
int files_stat(const char *, struct stat *);
static int ib1_fseeko64(FILE *f, long long off, int whence) {
    if (off > 0x7fffffffLL || off < -0x7fffffffLL) {
        l_error("fseeko64: offset out of range");
        return -1;
    }
    return files_fseek(f, (long)off, whence);
}

// 32-bit ARM bionic `struct stat`; the base's packed copy misplaces st_size.
typedef struct {
    unsigned long long st_dev;
    unsigned char pad0[4];
    unsigned long __st_ino;
    unsigned int st_mode, st_nlink, st_uid, st_gid;
    unsigned long long st_rdev;
    unsigned char pad3[4];
    long long st_size;
    unsigned long st_blksize;
    unsigned long long st_blocks;
    int atime_, atime_ns, mtime_, mtime_ns, ctime_, ctime_ns;
    unsigned long long st_ino;
} bionic_stat;
_Static_assert(sizeof(bionic_stat) == 104, "bionic stat size");
_Static_assert(__builtin_offsetof(bionic_stat, st_size) == 48, "bionic st_size offset");
_Static_assert(__builtin_offsetof(bionic_stat, mtime_) == 80, "bionic st_mtime offset");

static int ib1_stat(const char *path, bionic_stat *out) {
    struct stat s;
    int r = files_stat(path, &s) ? 0 : stat(path, &s);
    l_debug("stat(%s): %d", path, r);
    if (r) return r;
    memset(out, 0, sizeof(*out));
    out->st_mode = s.st_mode;
    out->st_nlink = 1;
    out->st_size = s.st_size;
    out->st_blksize = 4096;
    out->st_blocks = (s.st_size + 511) / 512;
    out->atime_ = s.st_atime;
    out->mtime_ = s.st_mtime;
    out->ctime_ = s.st_ctime;
    return 0;
}

// ---- C++ unwinder inside the engine asks for its own exception table
static uintptr_t ib1_find_exidx(uintptr_t pc, int *count) {
    if (pc >= so_mod.text_base && pc < so_mod.text_base + so_mod.text_size) {
        *count = so_mod.exidx_size / 8;
        return so_mod.exidx_base;
    }
    *count = 0;
    return 0;
}

// ---- Android
static int64_t ib1_event_time(const void *ev) { return (int64_t)sceKernelGetProcessTimeWide() * 1000; }
// The game takes any motion for a finger: sticks and rear pad must not reach it.
static int32_t ib1_event_type(const AInputEvent *ev) {
    return AInputEvent_getSource(ev) == AINPUT_SOURCE_TOUCHSCREEN ? AInputEvent_getType(ev) : 0;
}
// The game follows the device's language, as on a phone: the console's own.
// "Language.txt" next to the game's folders overrides it (INT, FRA...), as on Android.
char ib1_lang[3] = "en";
static void ib1_language(const void *config, char *out) {
    static const char codes[][3] = { "ja", "en", "fr", "es", "de", "it", "nl", "pt", "ru", "ko", "zh", "zh",
                                     "fi", "sv", "da", "no", "pl", "pt", "en", "tr" };
    int lang = -1;
    SceAppUtilInitParam init;
    SceAppUtilBootParam boot;
    memset(&init, 0, sizeof(init));
    memset(&boot, 0, sizeof(boot));
    int i = sceAppUtilInit(&init, &boot);
    int r = sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang);
    const char *c = r >= 0 && lang >= 0 && lang < (int)(sizeof(codes) / sizeof(*codes)) ? codes[lang] : "en";
    l_info("language: console %d -> %s (init 0x%x, get 0x%x)", lang, c, i, r);
    memcpy(ib1_lang, c, 2);
    out[0] = c[0]; // two letters, no end mark: the caller has room for just that
    out[1] = c[1];
}
// The engine reads its unique identifiers from /dev/urandom, absent here; it then
// fell back on the clock, after two failed openings each time.
static void ib1_create_guid(uint8_t *out) {
    static uint32_t count;
    if (sceKernelGetRandomNumber(out, 16) >= 0) return;
    uint64_t t[2] = { sceKernelGetSystemTimeWide(), (uint64_t)__atomic_add_fetch(&count, 1, __ATOMIC_RELAXED) << 32 | sceKernelGetThreadId() };
    memcpy(out, t, 16);
}
void ib1_hooks(void) {
    uintptr_t f = so_symbol(&so_mod, "_Z13appCreateGuidv");
    // Only on the exact function studied: Thumb, 4-byte aligned, "push {r4-r7, lr}".
    if (!(f & 1) || (f & 2) || *(uint16_t *)(f & ~1) != 0xb5f0) { l_warn("appCreateGuid: not as expected, left alone"); return; }
    uint32_t jump[2] = { 0xf000f8df, (uintptr_t)&ib1_create_guid }; // ldr pc, [pc]
    kuKernelCpuUnrestrictedMemcpy((void *)(f & ~1), jump, sizeof(jump));
}
static int ib1_no_fd(void) { return -1; }
void *ib1_malloc(size_t), *ib1_calloc(size_t, size_t), *ib1_realloc(void *, size_t);
void ib1_free(void *);
// Two files the game can do without. IBLog.txt repeats our own log, and each
// write to the card froze a frame for 6 to 10 ms. ES2Tune.txt does not exist
// and is looked for every two seconds.
int ib1_as_before; // ux0:data/ib1/before.txt: without the speed settings, to compare
static FILE *ib1_fopen(const char *name, const char *mode) {
    if (ib1_as_before) return fopen_soloader(name, mode);
    if (name && (strstr(name, "IBLog.txt") || strstr(name, "ES2Tune.txt"))) return NULL;
    // Usage statistics meant for Epic, written 14 to 18 times in a row after a
    // fight: the game stood still for 0.2 s. Reading the old file still works.
    if (name && mode && mode[0] == 'w' && strstr(name, "PhoneHome.txt")) return NULL;
    FILE *f = package_open(name, mode);
    return f ? f : fopen_soloader(name, mode);
}
static void *ib1_dlopen(const char *name, int flags) { l_warn("dlopen(%s): refused", name ? name : "(null)"); return NULL; }
static void *ib1_dlsym(void *h, const char *symbol);

// ---- graphics
// Frames finished by the processor can wait for the GPU and for the screen, up
// to two of them: smooth, but a blow is seen later. How far ahead it may get:
//   0 no limit, 1 one frame, 2 none (as glFinish did), 3 none while the frame's
//   16.7 ms last, else one, 4 none, by the engine's own wait (as before).
// ux0:data/ib1/lag.txt: a digit, or "c" to try each in turn.
int ib1_lag = 0;
static int lag_cycle;
static SceUID shown_sema;
static volatile unsigned n_shown;
static unsigned n_swap, n_resync;
static uint64_t swap_at[8];
static volatile unsigned lag_sum, lag_max, lag_n; // from the swap to the screen, us
#ifndef IB1_FINAL
extern int ib1_lag_test;
void lag_test_frame(const uint32_t *fb);
#endif
static void frame_shown(void *fb) { // on the display thread, once the GPU is done
    keymenu_frame(fb);
#ifndef IB1_FINAL
    if (ib1_lag_test) lag_test_frame(fb);
#endif
    unsigned us = (unsigned)(sceKernelGetProcessTimeWide() - swap_at[n_shown & 7]);
    lag_sum += us; lag_n++;
    if (us > lag_max) lag_max = us;
    n_shown++;
    sceKernelSignalSema(shown_sema, 1);
}
static void lag_init(void) {
#ifndef IB1_FINAL
    char b[8] = {0};
    SceUID f = sceIoOpen(DATA_PATH "lag.txt", SCE_O_RDONLY, 0);
    if (f >= 0) { sceIoRead(f, b, sizeof(b) - 1); sceIoClose(f); }
    if (b[0] == 'c') lag_cycle = 1;
    else if (b[0] == 't') ib1_lag_test = 1;
    else if (b[0] >= '0' && b[0] <= '4') ib1_lag = b[0] - '0';
#endif
    shown_sema = sceKernelCreateSema("ib1_shown", 0, 0, 1000000, NULL);
    vglSetDisplayCallback(frame_shown);
    l_info("lag: mode %d%s", ib1_lag, lag_cycle ? ", trying each" : "");
}
static void lag_until(unsigned count, uint64_t end) {
    while ((int)(count - n_shown) > 0) {
        int64_t left = end - sceKernelGetProcessTimeWide();
        if (left <= 0) return;
        SceUInt us = (SceUInt)left;
        sceKernelWaitSema(shown_sema, 1, &us);
    }
}
static void lag_wait(void) {
#ifndef IB1_FINAL // mode 0 waits for nothing
    static uint64_t start, report;
    static unsigned waited, frames;
    uint64_t t = sceKernelGetProcessTimeWide();
    if (ib1_lag && ib1_lag != 4) {
        if (ib1_lag == 3) lag_until(n_swap, start + 15500);
        lag_until(ib1_lag == 2 ? n_swap : n_swap - 1, t + 100000);
    }
    start = sceKernelGetProcessTimeWide();
    waited += start - t; frames++;
    if (start - report > 5000000) {
        unsigned n = lag_n ? lag_n : 1;
        if (report) l_info("lag: mode %d, %u frames in %u ms, swap to screen %.1f ms, worst %.1f, waited %.1f, recounts %u", ib1_lag, frames,
                           (unsigned)(start - report) / 1000, lag_sum / 1000.f / n, lag_max / 1000.f, waited / 1000.f / frames, n_resync);
        lag_sum = lag_max = lag_n = waited = frames = 0;
        report = start;
        if (lag_cycle) {
            static int *gpu_wait;
            if (!gpu_wait) gpu_wait = (int *)so_symbol(&so_mod, "GAndroidLowLatency");
            ib1_lag = (ib1_lag + 1) % 5;
            if (gpu_wait) *gpu_wait = ib1_lag == 4;
        }
    }
#endif
}
#ifndef TEX_PROBE
int ib1_render_thread; // for the thread placement test in bot.c
void glShaderSource_soloader(GLuint shader, GLsizei count, const GLchar **string, const GLint *length);
// The flat particles (lightning, sparks, smoke, flashes) read their corner from a table with an index known only while drawing:
// on the PC bench nothing of them showed (22/12; not known whether the console did the same). Same corners, worked out:
// 0 (0,0), 1 (0,1), 2 (1,1), 3 (1,0).
static void ib1_glShaderSource(GLuint shader, GLsizei count, const GLchar **string, const GLint *length) {
    static const char from[] = "CornerUVs[SizerIndicesInt.y]", to[] = "CornerOf(Rotation_Sizer.y)  ";
    static const char fn[] = "vec2 CornerOf(float i) { return vec2(step(1.5, i), step(0.5, i) - step(2.5, i)); }\n";
    _Static_assert(sizeof(from) == sizeof(to), "same length");
    size_t all = sizeof(fn);
    for (int i = 0; i < count; i++) all += length ? (size_t)length[i] : strlen(string[i]);
    char *s = malloc(all), *w = s;
    if (!s) { glShaderSource_soloader(shader, count, string, length); return; }
    for (int i = 0; i < count; i++) {
        size_t l = length ? (size_t)length[i] : strlen(string[i]);
        memcpy(w, string[i], l);
        w += l;
    }
    *w = 0;
    char *body = strstr(s, "void main()");
    if (body && strstr(s, from)) {
        for (char *p = s; (p = strstr(p, from)); p += sizeof(to) - 1) memcpy(p, to, sizeof(to) - 1);
        memmove(body + sizeof(fn) - 1, body, strlen(body) + 1);
        memcpy(body, fn, sizeof(fn) - 1);
        l_info("flat particles: corners rewritten in shader %u", shader);
    }
    const GLchar *one = s;
    glShaderSource_soloader(shader, 1, &one, NULL);
    free(s);
}
void glstat_init(so_default_dynlib *table, unsigned count);
void glstat_swap(int before);
void prof_swap(void);
void prof_imports(so_default_dynlib *table, unsigned count);
static EGLBoolean ib1_eglSwapBuffers(EGLDisplay d, EGLSurface s) {
    ib1_render_thread = sceKernelGetThreadId();
#ifndef IB1_FINAL
    glstat_swap(1);
    prof_swap();
#endif
    // The splash screen puts pictures in the queue without passing here, and early
    // swaps are ignored: count again from an empty queue.
    if (n_swap == 30 || (int)(n_swap - n_shown) < 0 || (int)(n_swap - n_shown) > 4) {
        sceGxmDisplayQueueFinish();
        n_shown = n_swap;
        n_resync++;
    }
    swap_at[n_swap++ & 7] = sceKernelGetProcessTimeWide(); // before: the screen may be quick
    EGLBoolean r = eglSwapBuffers(d, s);
    lag_wait();
#ifndef IB1_FINAL
    glstat_swap(0);
#endif
    return r;
}
#endif
static EGLBoolean ib1_eglInitialize(EGLDisplay d, EGLint *major, EGLint *minor) {
    static int done;
    if (!done) {
        done = 1;
        SceKernelFreeMemorySizeInfo i = { .size = sizeof(i) };
        sceKernelGetFreeMemorySize(&i);
        l_info("before vitaGL: user %d KB, cdram %d KB, phycont %d KB free",
               i.size_user / 1024, i.size_cdram / 1024, i.size_phycont / 1024);
        // Leave 24 MB of main memory for thread stacks and system modules.
        GLboolean r = vglInitExtended(0, 960, 544, 24 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE);
        lag_init();
        l_info("vglInitExtended: %d, free: vram %u KB, ram %u KB", r,
               (unsigned)vglMemFree(VGL_MEM_VRAM) / 1024, (unsigned)vglMemFree(VGL_MEM_RAM) / 1024);
    }
    if (major) *major = 1;
    if (minor) *minor = 4;
    return EGL_TRUE;
}
static GLboolean ib1_glIsShader(GLuint s) { return s != 0; }
static void ib1_glBlendColor(float r, float g, float b, float a) { l_warn("glBlendColor: not provided"); }

// ---- sound: filled in from audio.c

static so_default_dynlib ib1_dynlib[] = {
    { "abort", (uintptr_t)&ib1_abort },
    { "exit", (uintptr_t)&ib1_exit },
    { "_exit", (uintptr_t)&ib1_exit },
    { "__stack_chk_fail", (uintptr_t)&ib1_stack_chk_fail },
    { "__assert2", (uintptr_t)&ib1_assert2 },
    { "android_set_abort_message", (uintptr_t)&ib1_abort_message },
    { "__android_log_write", (uintptr_t)&ib1_log_write },
    { "__android_log_print", (uintptr_t)&ib1_log_print },
    { "openlog", (uintptr_t)&ret0 },
    { "syslog", (uintptr_t)&ib1_syslog },
    { "closelog", (uintptr_t)&ret0 },
    { "__register_atfork", (uintptr_t)&ret0 },
    { "__strlen_chk", (uintptr_t)&ib1_strlen_chk },
    { "__memcpy_chk", (uintptr_t)&ib1_memcpy_chk },
    { "__strcpy_chk", (uintptr_t)&ib1_strcpy_chk },
    { "__strcat_chk", (uintptr_t)&ib1_strcat_chk },
    { "__vsnprintf_chk", (uintptr_t)&ib1_vsnprintf_chk },
    { "posix_memalign", (uintptr_t)&ib1_posix_memalign },
    { "sysconf", (uintptr_t)&ib1_sysconf },
    { "gettid", (uintptr_t)&ib1_gettid },
    { "fnmatch", (uintptr_t)&ib1_fnmatch },
    { "stdin", (uintptr_t)&stdin_fake },
    { "stdout", (uintptr_t)&stdout_fake },
    { "printf", (uintptr_t)&ib1_printf },
    { "fprintf", (uintptr_t)&ib1_fprintf },
    { "vfprintf", (uintptr_t)&ib1_vfprintf },
    { "fputs", (uintptr_t)&ib1_fputs },
    { "fputc", (uintptr_t)&ib1_fputc },
    { "fflush", (uintptr_t)&ib1_fflush },
    { "fwrite", (uintptr_t)&ib1_fwrite },
    { "fseeko64", (uintptr_t)&ib1_fseeko64 },
    { "stat", (uintptr_t)&ib1_stat },
    { "fread", (uintptr_t)&files_fread }, { "fseek", (uintptr_t)&files_fseek },
    { "ftell", (uintptr_t)&files_ftell }, { "feof", (uintptr_t)&files_feof },
    { "fclose", (uintptr_t)&files_fclose }, { "opendir", (uintptr_t)&files_opendir },
    { "readdir", (uintptr_t)&files_readdir }, { "closedir", (uintptr_t)&files_closedir },
    { "dl_unwind_find_exidx", (uintptr_t)&ib1_find_exidx },
    { "dlopen", (uintptr_t)&ib1_dlopen },
    { "dlsym", (uintptr_t)&ib1_dlsym },

    { "AConfiguration_getDensity", (uintptr_t)&AConfiguration_getDensity },
    { "ALooper_pollOnce", (uintptr_t)&ALooper_pollOnce },
    { "AMotionEvent_getPointerId", (uintptr_t)&AMotionEvent_getPointerId },
    { "AMotionEvent_getEventTime", (uintptr_t)&ib1_event_time },
    { "fopen", (uintptr_t)&ib1_fopen },
    { "malloc", (uintptr_t)&ib1_malloc }, { "free", (uintptr_t)&ib1_free },
    { "calloc", (uintptr_t)&ib1_calloc }, { "realloc", (uintptr_t)&ib1_realloc },
    { "AConfiguration_getLanguage", (uintptr_t)&ib1_language },
    { "AInputEvent_getType", (uintptr_t)&ib1_event_type },
    { "AAsset_openFileDescriptor64", (uintptr_t)&ib1_no_fd },

    { "eglInitialize", (uintptr_t)&ib1_eglInitialize },
    { "eglSwapInterval", (uintptr_t)&eglSwapInterval },
    { "eglSwapBuffers", (uintptr_t)&ib1_eglSwapBuffers },
    { "glIsShader", (uintptr_t)&ib1_glIsShader },
    { "glShaderSource", (uintptr_t)&ib1_glShaderSource },
    { "glCompressedTexImage2D", (uintptr_t)&ib1_glCompressedTexImage2D },
    { "glTexParameteri", (uintptr_t)&ib1_glTexParameteri },
    { "glBlendColor", (uintptr_t)&ib1_glBlendColor },

    { "alcOpenDevice", (uintptr_t)&ret0 },
    { "alcGetString", (uintptr_t)&ret0 },
    { "alGetString", (uintptr_t)&ret0 },
    { "alcCloseDevice", (uintptr_t)&ret0 }, { "alcCreateContext", (uintptr_t)&ret0 },
    { "alcDestroyContext", (uintptr_t)&ret0 }, { "alcGetProcAddress", (uintptr_t)&ret0 },
    { "alcIsExtensionPresent", (uintptr_t)&ret0 }, { "alcMakeContextCurrent", (uintptr_t)&ret0 },
    { "alcProcessContext", (uintptr_t)&ret0 }, { "alBufferData", (uintptr_t)&ret0 },
    { "alDeleteBuffers", (uintptr_t)&ret0 }, { "alDeleteSources", (uintptr_t)&ret0 },
    { "alDistanceModel", (uintptr_t)&ret0 }, { "alGenBuffers", (uintptr_t)&ret0 },
    { "alGenSources", (uintptr_t)&ret0 }, { "alGetEnumValue", (uintptr_t)&ret0 },
    { "alGetError", (uintptr_t)&ret0 }, { "alGetProcAddress", (uintptr_t)&ret0 },
    { "alGetSourcei", (uintptr_t)&ret0 }, { "alIsExtensionPresent", (uintptr_t)&ret0 },
    { "alListenerfv", (uintptr_t)&ret0 }, { "alSourcef", (uintptr_t)&ret0 },
    { "alSourcefv", (uintptr_t)&ret0 }, { "alSourcei", (uintptr_t)&ret0 },
    { "alSourcePause", (uintptr_t)&ret0 }, { "alSourcePlay", (uintptr_t)&ret0 },
    { "alSourceQueueBuffers", (uintptr_t)&ret0 }, { "alSourceStop", (uintptr_t)&ret0 },
    { "alSourceUnqueueBuffers", (uintptr_t)&ret0 },
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static uintptr_t find_import(const char *name) {
    for (size_t i = 0; i < COUNT(ib1_dynlib); i++)
        if (!strcmp(name, ib1_dynlib[i].symbol)) return ib1_dynlib[i].func;
    for (size_t i = 0; i < COUNT(default_dynlib); i++)
        if (!strcmp(name, default_dynlib[i].symbol)) return default_dynlib[i].func;
    return 0;
}

static void *ib1_dlsym(void *h, const char *symbol) {
    void *p = (void *)find_import(symbol);
    l_info("dlsym(%s): %p", symbol, p);
    return p;
}

// Returns the number of engine imports nobody provides.
int ib1_resolve(so_module *mod) {
    for (const so_default_dynlib *a = audio_dynlib; a->symbol; a++)
        for (unsigned i = 0; i < sizeof(ib1_dynlib) / sizeof(*ib1_dynlib); i++)
            if (!strcmp(ib1_dynlib[i].symbol, a->symbol)) ib1_dynlib[i].func = a->func;
    int missing = 0;
    for (uint32_t i = 1; i < mod->num_dynsym; i++) {
        const Elf32_Sym *s = &mod->dynsym[i];
        const char *name = mod->dynstr + s->st_name;
        if (s->st_shndx == SHN_UNDEF && *name && !find_import(name) && !vglGetProcAddress(name)) {
            l_error("missing import: %s", name);
            missing++;
        }
    }
    static so_default_dynlib all[COUNT(ib1_dynlib) + COUNT(default_dynlib)];
    memcpy(all, ib1_dynlib, sizeof(ib1_dynlib));
    memcpy(all + COUNT(ib1_dynlib), default_dynlib, sizeof(default_dynlib));
#ifndef IB1_FINAL
    glstat_init(all, COUNT(all));
    prof_imports(all, COUNT(all));
    void sprite_init(so_default_dynlib *, unsigned); sprite_init(all, COUNT(all));
#endif
    so_resolve(mod, all, sizeof(all), 1);
    return missing;
}
