// FES2ShaderProgram::GenerateCurrentProgramKey, called for every draw, builds the
// key of the shader to use from the renderer's state, through some 150 debugging
// checks: about 7 us each time. The same state always gives the same key, so the
// results are kept.
//
// What it reads was listed from its code (libIB1.so 1.0.12 Dev, 0x76dd8c, with
// ProgramKeyData::Stop and PackProgramKeyData): the words of GShaderManager and
// GSystemSettings below, GES2RenderingDepthOnly, and a table that never changes.
// Four floats only decide one yes/no, worked out here the same way.
#include <kubridge.h>
#include <so_util/so_util.h>
#include <string.h>

#include "utils/logger.h"

extern so_module so_mod;

int ib1_opt = 1;    // 1 = results kept, 0 = always worked out by the engine
int ib1_verify;     // measuring only: every kept result is also worked out and compared
static unsigned calls, hits, wrong;

#define DATA 110    // sizeof(ProgramKeyData)
#define WORDS 44
#define SLOTS 256
typedef struct { uint32_t in[WORDS]; uint32_t used; uint64_t key; uint8_t data[DATA]; } slot;
static slot slots[SLOTS] __attribute__((aligned(64)));
static int busy;
static const uint8_t *mgr, *settings, *depth_only;
static void (*original)(void *self, uint64_t *key, uint8_t *data);

#define W(p, o) (*(const uint32_t *)((p) + (o)))
#define F(p, o) (*(const float *)((p) + (o)))

static inline uint32_t gather(uint32_t *w) {
    memcpy(w, mgr, 120);                    // 0 to 116
    w[30] = W(mgr, 136); w[31] = W(mgr, 144); w[32] = W(mgr, 164); w[33] = W(mgr, 188);
    w[34] = W(mgr, 456); w[35] = W(mgr, 460);
    w[36] = W(settings, 932);
    memcpy(&w[37], settings + 1084, 28 - 4); // 1084 to 1104
    w[43] = W(settings, 1108);
    // Same comparisons as the engine's, also with a NaN.
    uint32_t in_range = 0;
    if (w[36] && w[32] && W(mgr, 92) && F(mgr, 188) > 0.0f) {
        float at = F(mgr, 416), r = F(mgr, 444);
        if (at + r >= F(mgr, 168)) in_range = !(at - r >= F(mgr, 172));
    }
    return (W(depth_only, 0) << 1 | in_range) + 1; // never 0
}

static void ib1_program_key(void *self, uint64_t *key, uint8_t *data) {
    if (!ib1_opt || __atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) { original(self, key, data); return; }
    uint32_t w[WORDS], used = gather(w), h = used;
    for (int i = 0; i < WORDS; i++) h = (h ^ w[i]) * 16777619u;
    slot *s = &slots[(h ^ h >> 13 ^ h >> 22) % SLOTS];
    calls++;
    if (s->used == used && !memcmp(s->in, w, sizeof(w))) {
        hits++;
        if (ib1_verify) {
            original(self, key, data);
            if (*key != s->key || memcmp(data, s->data, DATA)) wrong++;
        } else {
            *key = s->key;
            memcpy(data, s->data, DATA);
        }
    } else {
        original(self, key, data);
        memcpy(s->in, w, sizeof(w));
        s->used = used; s->key = *key;
        memcpy(s->data, data, DATA);
    }
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
}

void keycache_report(void) {
    if (calls) l_info("key: %u asked, %u kept (%.1f%%)%s, %u wrong", calls, hits, 100.f * hits / calls, ib1_verify ? ", all worked out again" : "", wrong);
    calls = hits = 0;
}

void keycache_init(void) {
    uintptr_t f = so_symbol(&so_mod, "_ZN17FES2ShaderProgram25GenerateCurrentProgramKeyERyR14ProgramKeyData");
    mgr = (const uint8_t *)so_symbol(&so_mod, "GShaderManager");
    settings = (const uint8_t *)so_symbol(&so_mod, "GSystemSettings");
    depth_only = (const uint8_t *)so_symbol(&so_mod, "GES2RenderingDepthOnly");
    static const uint16_t start[4] = { 0xb5f0, 0xaf03, 0xe92d, 0x0f00 }; // the exact function studied
    uint32_t *at = (uint32_t *)((so_mod.patch_head + 3) & ~3);
    if (!(f & 1) || (f & 2) || !mgr || !settings || !depth_only || memcmp((void *)(f & ~1), start, 8)
        || (uintptr_t)at + 16 > so_mod.patch_base + so_mod.patch_size) {
        l_warn("key: not as expected, left alone");
        return;
    }
    uint32_t code[4] = { 0, 0, 0xf000f8df, (uint32_t)f + 8 };            // its start, then on to the rest
    memcpy(code, start, 8);
    kuKernelCpuUnrestrictedMemcpy(at, code, sizeof(code));
    kuKernelFlushCaches(at, sizeof(code));
    so_mod.patch_head = (uintptr_t)at + sizeof(code);
    original = (void *)((uintptr_t)at | 1);
    uint32_t jump[2] = { 0xf000f8df, (uint32_t)&ib1_program_key };       // ldr pc, [pc]
    kuKernelCpuUnrestrictedMemcpy((void *)(f & ~1), jump, sizeof(jump));
    kuKernelFlushCaches((void *)(f & ~1), sizeof(jump));
    l_info("key: results kept");
}
