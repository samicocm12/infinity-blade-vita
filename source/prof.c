// MEASURING ONLY, off unless ux0:data/ib1/prof_fn.txt exists when the game starts.
// Times the engine functions named in that file (mangled names, one per line) on
// the render thread: calls, time inside, time of its own. A table goes to the log
// every 300 frames. Each entry and exit costs about 1 us, counted in the callers.
// (Reading another thread's registers is refused by the console: 0x80020008.)
#include <kubridge.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <so_util/so_util.h>
#include <stdlib.h>
#include <string.h>

#include "utils/logger.h"

extern so_module so_mod;

#define MAXF 900
static struct { const char *name; uintptr_t tramp; uint32_t calls, active; uint64_t in, own; } fn[MAXF];
static int n_fn;
static struct { uint32_t i, lr, t, child; } st[64];
static int depth;
static volatile int on;
static uint32_t render_tls;

static inline uint32_t tls(void) { uint32_t r; __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(r)); return r; }

void ib1_prof_exit(void);
void ib1_prof_entry(void);
// Every traced function starts here: the caller's return address is put aside
// and replaced, then the function runs with its registers and stack unchanged.
__asm__(".arm\n.align 2\n.global ib1_prof_entry\n.type ib1_prof_entry, %function\nib1_prof_entry:\n"
        "  push {r0-r3, ip, lr}\n  mov r0, ip\n  mov r1, lr\n  bl ib1_prof_enter\n"
        "  str r1, [sp, #16]\n  str r0, [sp, #20]\n  pop {r0-r3, ip, lr}\n  bx ip\n"
        ".global ib1_prof_exit\n.type ib1_prof_exit, %function\nib1_prof_exit:\n"
        "  push {r0-r3}\n  bl ib1_prof_leave\n  mov ip, r0\n  pop {r0-r3}\n  bx ip\n.thumb\n");

__attribute__((used)) uint64_t ib1_prof_enter(uint32_t i, uint32_t lr) {
    if (on && depth < 64 && tls() == render_tls) {
        st[depth].i = i; st[depth].lr = lr; st[depth].child = 0;
        fn[i].active++;
        st[depth++].t = sceKernelGetProcessTimeLow();
        lr = (uint32_t)&ib1_prof_exit;
    }
    return (uint64_t)fn[i].tramp << 32 | lr;
}
__attribute__((used)) uint32_t ib1_prof_leave(void) {
    uint32_t t = sceKernelGetProcessTimeLow();
    depth--;
    uint32_t i = st[depth].i, d = t - st[depth].t;
    fn[i].calls++;
    fn[i].own += d - st[depth].child;
    if (!--fn[i].active) fn[i].in += d;
    if (depth) st[depth - 1].child += d;
    return st[depth].lr;
}

// Length of a Thumb instruction that may run from another address, 0 otherwise.
static int movable(const uint16_t *p) {
    uint16_t a = p[0], b = p[1];
    if ((a & 0xf800) >= 0xe800) {
        if (a == 0xe92d) return 4;                                   // push.w
        if ((a & 0xffbf) == 0xed2d) return 4;                        // vpush
        if (a == 0xf84d && (b & 0x0fff) == 0x0d04) return 4;         // str.w reg, [sp, #-4]!
        if (a == 0xf5ad || a == 0xf1ad || a == 0xf2ad) return 4;     // sub.w sp
        if ((a & 0xfff0) == 0xf8d0 && (a & 15) != 15 && (b >> 12) != 15) return 4; // ldr.w reg, [reg, #n]
        return 0;
    }
    if ((a & 0xfe00) == 0xb400) return 2;                            // push
    if ((a & 0xff00) == 0xb000) return 2;                            // add/sub sp
    if ((a & 0xf800) == 0xa800) return 2;                            // add reg, sp, #n
    if ((a & 0xff00) == 0x4600 && (a & 0x87) != 0x87 && (a & 0x78) != 0x78) return 2; // mov
    if ((a & 0xe000) == 0x2000) return 2;                            // movs, cmp, adds, subs #n
    if ((a & 0xe000) == 0x6000 || (a & 0xf000) == 0x8000 || (a & 0xf000) == 0x9000) return 2; // load, store
    return 0;
}

static int hook(const char *name) {
    uintptr_t f = so_symbol(&so_mod, name);
    if (!(f & 1)) return -1;
    f &= ~1;
    const uint16_t *p = (const uint16_t *)f;
    int need = f & 2 ? 10 : 8, len = 0;
    while (len < need) { int k = movable(p + len / 2); if (!k) return -2; len += k; }
    uint32_t *at = (uint32_t *)((so_mod.patch_head + 3) & ~3);
    if ((uintptr_t)at + 48 > so_mod.patch_base + so_mod.patch_size) return -3;
    // stub (ARM): ip = number, jump to the common entry; then the moved start.
    uint32_t code[12] = { 0xe59fc000, 0xe59ff000, (uint32_t)n_fn, (uint32_t)&ib1_prof_entry };
    uint8_t *c = (uint8_t *)&code[4];
    memcpy(c, p, len);
    int k = len;
    if (k & 2) { *(uint16_t *)(c + k) = 0xbf00; k += 2; }
    *(uint32_t *)(c + k) = 0xf000f8df;                               // ldr pc, [pc]
    *(uint32_t *)(c + k + 4) = (uint32_t)(f + len) | 1;
    kuKernelCpuUnrestrictedMemcpy(at, code, sizeof(code));
    kuKernelFlushCaches(at, sizeof(code));
    so_mod.patch_head = (uintptr_t)at + sizeof(code);
    uint16_t jump[5];
    int j = 0;
    if (f & 2) jump[j++] = 0xbf00;
    jump[j] = 0xf8df; jump[j + 1] = 0xf000;
    uint32_t to = (uint32_t)at;
    memcpy(&jump[j + 2], &to, 4);
    fn[n_fn].name = strdup(name);
    fn[n_fn].tramp = (uintptr_t)(at + 4) | 1;
    n_fn++;
    kuKernelCpuUnrestrictedMemcpy((void *)f, jump, need);
    kuKernelFlushCaches((void *)f, need);
    return 0;
}

// "IMPORTS" in prof_fn.txt: times what the loader gives to the engine as well.
// Left out: what never returns normally, and the swap, where the table is made.
void prof_imports(so_default_dynlib *table, unsigned count) {
    static const char *out[] = { "setjmp", "longjmp", "sigsetjmp", "siglongjmp", "_setjmp", "_longjmp", "exit", "_exit", "abort", "pthread_exit",
                                 "eglSwapBuffers", "__stack_chk_fail", "__assert2", "raise" };
    char b[8] = {0};
    SceUID f = sceIoOpen(DATA_PATH "prof_fn.txt", SCE_O_RDONLY, 0);
    if (f < 0) return;
    sceIoRead(f, b, 7);
    sceIoClose(f);
    if (memcmp(b, "IMPORTS", 7)) return;
    // only what the engine really imports
    for (int s = 0; s < so_mod.num_reldyn + so_mod.num_relplt; s++) {
        Elf32_Rel *r = s < so_mod.num_reldyn ? &so_mod.reldyn[s] : &so_mod.relplt[s - so_mod.num_reldyn];
        Elf32_Sym *y = &so_mod.dynsym[ELF32_R_SYM(r->r_info)];
        if (y->st_shndx != SHN_UNDEF || ELF32_R_TYPE(r->r_info) != R_ARM_JUMP_SLOT) continue;
        const char *name = so_mod.dynstr + y->st_name;
        int skip = 0;
        for (unsigned i = 0; i < sizeof(out) / sizeof(*out); i++) skip |= !strcmp(name, out[i]);
        if (skip) continue;
        for (unsigned j = 0; j < count; j++) {
            if (strcmp(table[j].symbol, name)) continue;
            uint32_t *at = (uint32_t *)((so_mod.patch_head + 3) & ~3);
            if (n_fn >= MAXF || (uintptr_t)at + 16 > so_mod.patch_base + so_mod.patch_size) break;
            uint32_t code[4] = { 0xe59fc000, 0xe59ff000, (uint32_t)n_fn, (uint32_t)&ib1_prof_entry };
            kuKernelCpuUnrestrictedMemcpy(at, code, sizeof(code));
            kuKernelFlushCaches(at, sizeof(code));
            so_mod.patch_head = (uintptr_t)at + sizeof(code);
            fn[n_fn].name = table[j].symbol;
            fn[n_fn].tramp = table[j].func;
            n_fn++;
            table[j].func = (uintptr_t)at;
            break;
        }
    }
    l_info("prof: %d imports timed", n_fn);
}

// Before the engine starts, nothing of it is running yet.
void prof_init(void) {
    SceUID f = sceIoOpen(DATA_PATH "prof_fn.txt", SCE_O_RDONLY, 0);
    if (f < 0) return;
    char *b = calloc(1, 64 * 1024);
    if (b) sceIoRead(f, b, 64 * 1024 - 1);
    sceIoClose(f);
    int bad = 0;
    for (char *l = b ? strtok(b, "\r\n") : NULL; l && n_fn < MAXF; l = strtok(NULL, "\r\n")) {
        if (!strcmp(l, "IMPORTS")) continue;
        int r = hook(l);
        if (r) { bad++; l_info("prof: not timed (%d) %s", r, l); }
    }
    free(b);
    l_info("prof: MEASURING, %d functions timed, %d refused", n_fn, bad);
}

// On the render thread, before each swap.
void prof_swap(void) {
    static uint32_t frames, t0;
    static SceKernelThreadInfo a, b;
    if (!n_fn) return;
    if (!render_tls) render_tls = tls();
    if (++frames % 300) return;
    uint32_t t = sceKernelGetProcessTimeLow();
    b.size = sizeof(b);
    sceKernelGetThreadInfo(sceKernelGetThreadId(), &b);
    if (on) {
        on = 0;
        float ms = (t - t0) / 1000.f / 300;
        l_info("prof: == %.2f ms per frame, thread running %.2f ms, preempted %.1f, core changes %.1f", ms, (b.runClocks - a.runClocks) / 1000.f / 300,
               (b.threadPreemptCount - a.threadPreemptCount) / 300.f, (b.changeCpuCount - a.changeCpuCount) / 300.f);
        for (int k = 0; k < n_fn; k++)
            if (fn[k].calls >= 30) l_info("prof: = %.1f %.3f %.3f %s", fn[k].calls / 300.f, fn[k].in / 1000.f / 300, fn[k].own / 1000.f / 300, fn[k].name);
    }
    for (int k = 0; k < n_fn; k++) fn[k].calls = 0, fn[k].in = fn[k].own = 0; // calls still open keep their count of "active"
    sceKernelGetThreadInfo(sceKernelGetThreadId(), &a);
    if (!a.size) { a.size = sizeof(a); sceKernelGetThreadInfo(sceKernelGetThreadId(), &a); }
    t0 = sceKernelGetProcessTimeLow();
    on = 1;
}
