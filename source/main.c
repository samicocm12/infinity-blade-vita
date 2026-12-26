// Infinity Blade (Android 1.0.12, ARMv7) loader: first bring-up build.
#include <falso_jni/FalsoJNI.h>
#include <falso_ndk/FalsoNDK.h>
#include <malloc.h>
#include "audio.h"
#include "textures.h"
#include <stdio.h>
#include <stdlib.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <so_util/so_util.h>
#include <string.h>

#include "utils/glutil.h"
#include "utils/logger.h"
#include "utils/utils.h"

int _newlib_heap_size_user = 192 * 1024 * 1024;
int sceLibcHeapSize = 4 * 1024 * 1024;

so_module so_mod;

void log_open(void);
int ib1_resolve(so_module *mod);
void so_patch(void);
void ib1_hooks(void);
void prof_init(void);
void alloc_init(void);
void keycache_init(void);
void files_init(void), files_report(void);
void alloc_report(void);
void bot_init(void);

static void stop(const char *why) {
    l_fatal("STOP: %s", why);
    sceKernelExitProcess(1);
}

static void memory(const char *when) {
#ifndef IB1_FINAL
    SceKernelFreeMemorySizeInfo i = { .size = sizeof(i) };
    sceKernelGetFreeMemorySize(&i);
    struct mallinfo m = mallinfo();
    l_info("memory %s: heap used %u KB of %u KB; system free: user %d KB, cdram %d KB, phycont %d KB", when,
           m.uordblks / 1024, _newlib_heap_size_user / 1024, i.size_user / 1024, i.size_cdram / 1024,
           i.size_phycont / 1024);
#endif
}

static void make_parents(char *path) {
    for (char *p = strchr(path, '/'); p; p = strchr(p + 1, '/')) {
        *p = 0;
        sceIoMkdir(path, 0777);
        *p = '/';
    }
}

// Unpacks a data pack (made by pack-start.ps1 or pack-all.ps1) once, then removes it.
static void unpack(const char *pak) {
    static char buf[256 * 1024];
    char path[512];
    uint32_t count = 0, size, magic = 0, done = 0;
    uint16_t len;
    SceUID in = sceIoOpen(pak, SCE_O_RDONLY, 0);
    if (in < 0) return;
    sceIoRead(in, &magic, 4);
    sceIoRead(in, &count, 4);
    int ok = magic == 0x4b504249; // "IBPK"
    l_info("%s: unpacking %u files", pak, (unsigned)count);
    for (uint32_t i = 0; ok && i < count; i++) {
        const int base = sizeof(DATA_PATH "files/UnrealEngine3/") - 1;
        strcpy(path, DATA_PATH "files/UnrealEngine3/");
        ok = sceIoRead(in, &len, 2) == 2 && base + len < (int)sizeof(path) && sceIoRead(in, path + base, len) == len;
        if (!ok) break;
        path[base + len] = 0;
        ok = !strstr(path, "..") && sceIoRead(in, &size, 4) == 4;
        if (!ok) break;
        make_parents(path);
        SceUID out = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        ok = out >= 0;
        while (ok && size) {
            int n = size < sizeof(buf) ? size : sizeof(buf);
            ok = sceIoRead(in, buf, n) == n && sceIoWrite(out, buf, n) == n;
            size -= n;
            sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        }
        if (out >= 0) sceIoClose(out);
        if (ok) done++;
        else l_error("unpack failed at %s", path);
    }
    sceIoClose(in);
    l_info("unpacked %u of %u files", (unsigned)done, (unsigned)count);
    if (ok && done == count) sceIoRemove(pak);
}

int main(void) {
    sceIoMkdir("ux0:data/ib1", 0777);
    sceIoMkdir("ux0:data/ib1/files", 0777);
    log_open();
    l_info("ib1 loader, built " __DATE__ " " __TIME__);
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    l_info("clocks: cpu %d, bus %d, gpu %d, xbar %d MHz", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(),
           scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
    memory("at start");

#ifndef IB1_FINAL
    // "hold" in bot.txt: does nothing but keep the console awake while the PC
    // copies files (its lock screen makes the transfers fail).
    char hold[5] = {0};
    SceUID hf = sceIoOpen(DATA_PATH "bot.txt", SCE_O_RDONLY, 0);
    if (hf >= 0) { sceIoRead(hf, hold, 4); sceIoClose(hf); }
    if (!strcmp(hold, "hold")) {
        l_info("HOLD: keeping the console awake");
        while (1) { sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT); sceKernelDelayThread(5 * 1000 * 1000); }
    }
#endif

    unpack(DATA_PATH "start.pak");
    for (int i = 1; i < 30; i++) {
        char pak[64];
        snprintf(pak, sizeof(pak), DATA_PATH "data%02d.pak", i);
        unpack(pak);
    }
    textures_open();

    if (!module_loaded("kubridge")) stop("kubridge is not loaded");
    int r = so_file_load(&so_mod, SO_PATH, 0x98000000);
    if (r < 0) {
        l_fatal("so_file_load: 0x%08x", r);
        stop("cannot load " SO_PATH);
    }
    l_info("stage 1 loaded: text %p + %u KB, %d data segments, %u constructors", (void *)so_mod.text_base,
           (unsigned)so_mod.text_size / 1024, so_mod.n_data, (unsigned)so_mod.num_init_array);
    so_relocate(&so_mod);
    l_info("stage 2 relocated");
    r = ib1_resolve(&so_mod);
    l_info("stage 3 imports resolved, %d missing", r);
    if (r) stop("missing imports");
    so_patch();
    ib1_hooks();
#ifndef IB1_FINAL
    prof_init();
#endif
    alloc_init();
    keycache_init();
    files_init();
    gear_init();
    bot_init();
    so_flush_caches(&so_mod);
    gl_preload();
    jni_init();
    l_info("stage 4 patched, JNI ready");

    for (uint32_t i = 0; i < so_mod.num_init_array; i++) {
        void (*f)(void) = so_mod.init_array[i];
        if (!f || f == (void (*)(void))-1) continue;
        l_debug("constructor %u/%u engine+0x%x", (unsigned)i + 1, (unsigned)so_mod.num_init_array,
                (unsigned)((uintptr_t)f - so_mod.load_addr));
        f();
    }
    l_info("stage 5 constructors done");
    memory("after constructors");

    // assetManager stays NULL: the engine then reads plain files from
    // <externalDataPath>/UnrealEngine3, which it tries first anyway.
    ANativeActivity *a = calloc(1, sizeof(*a));
    a->callbacks = calloc(1, sizeof(*a->callbacks));
    a->env = &jni;
    a->vm = &jvm;
    a->clazz = (void *)0x42424242;
    a->internalDataPath = DATA_PATH "files";
    a->externalDataPath = DATA_PATH "files";
    a->sdkVersion = 19;

    void (*onCreate)(ANativeActivity *, void *, size_t) = (void *)so_symbol(&so_mod, "ANativeActivity_onCreate");
    if (!onCreate) stop("no ANativeActivity_onCreate");
    // Without EGL fences the engine calls glFinish after every frame: 8 to 10 ms
    // lost. The GPU library's display queue already limits the frames in flight.
    int *low_latency = (int *)so_symbol(&so_mod, "GAndroidLowLatency");
    extern int ib1_as_before;
#ifndef IB1_FINAL
    SceUID before = sceIoOpen(DATA_PATH "before.txt", SCE_O_RDONLY, 0);
    if (before >= 0) { sceIoClose(before); ib1_as_before = 1; }
#endif
    if (low_latency) *low_latency = ib1_as_before;
    l_info("speed settings: %s", ib1_as_before ? "OFF, as before" : "on");
    onCreate(a, NULL, 0);
    l_info("stage 6 activity created");
    a->callbacks->onStart(a);
    a->callbacks->onResume(a);
    a->callbacks->onInputQueueCreated(a, AInputQueue_create());
    l_info("stage 7 started, giving the window");
    a->callbacks->onNativeWindowCreated(a, ANativeWindow_create());
    a->callbacks->onWindowFocusChanged(a, 1);
    l_info("stage 8 window given, focus set");

    while (1) {
        sceKernelDelayThread(5 * 1000 * 1000);
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT); // no auto-sleep while the game runs
#ifndef IB1_FINAL
        static int turn; // counting free memory holds up the threads that allocate
        if (turn++ % 12) continue;
        memory("now");
        textures_report();
        audio_report();
        alloc_report();
        files_report();
#endif
    }
}
