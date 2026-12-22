// Sound. The engine plays its effects through OpenAL and its music through three
// Java calls (MediaPlayer). This provides both: a small software mixer for the
// 30 OpenAL functions it imports, and an mp3 player for assets/music.
#include "audio.h"

#include <math.h>
#include <mpg123.h>
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils/logger.h"

enum {
    AL_SOURCE_RELATIVE = 0x202, AL_PITCH = 0x1003, AL_POSITION = 0x1004, AL_VELOCITY = 0x1006, AL_LOOPING = 0x1007,
    AL_BUFFER = 0x1009, AL_GAIN = 0x100A, AL_ORIENTATION = 0x100F, AL_SOURCE_STATE = 0x1010, AL_INITIAL = 0x1011,
    AL_PLAYING = 0x1012, AL_PAUSED = 0x1013, AL_STOPPED = 0x1014, AL_BUFFERS_QUEUED = 0x1015, AL_BUFFERS_PROCESSED = 0x1016,
    AL_REFERENCE_DISTANCE = 0x1020, AL_ROLLOFF_FACTOR = 0x1021, AL_MAX_DISTANCE = 0x1023,
    AL_FORMAT_MONO8 = 0x1100, AL_FORMAT_MONO16, AL_FORMAT_STEREO8, AL_FORMAT_STEREO16,
    AL_INVALID_NAME = 0xA001, AL_INVALID_ENUM, AL_INVALID_VALUE, AL_INVALID_OPERATION, AL_OUT_OF_MEMORY,
};
#define RATE 48000
#define GRAIN 512
#define SOURCES 64
#define BUFFERS 4096
#define QUEUE 16

typedef struct { int16_t *pcm; int frames, ch, rate, used; } buffer;
typedef struct {
    int used, state, loop, relative, n, done; // queue: n buffers, the first `done` already played
    unsigned q[QUEUE];
    double pos;
    float gain, pitch, xyz[3], l, r;
} source;
static buffer buf[BUFFERS];
static source src[SOURCES];
static struct { float gain, pos[3], at[3], up[3]; } ear = { .gain = 1, .at = {0, 0, -1}, .up = {0, 1, 0} };
static SceKernelLwMutexWork lock;
static int err, port = -1;
static struct { unsigned buffers, kb, plays, peak, clipped, late; } stat;

#define LOCK() sceKernelLockLwMutex(&lock, 1, NULL)
#define UNLOCK() sceKernelUnlockLwMutex(&lock, 1)

static source *S(unsigned id) { if (id >= 1 && id <= SOURCES && src[id - 1].used) return &src[id - 1]; err = AL_INVALID_NAME; return NULL; }
static buffer *B(unsigned id) { return id >= 1 && id < BUFFERS && buf[id].used ? &buf[id] : NULL; }

// Left and right gains. The engine does its own distance attenuation, so only
// the direction counts here.
static void pan(const source *s, const buffer *b, float *l, float *r) {
    float p = 0;
    if (b->ch == 1) {
        float v[3], n, right[3] = { ear.at[1] * ear.up[2] - ear.at[2] * ear.up[1], ear.at[2] * ear.up[0] - ear.at[0] * ear.up[2], ear.at[0] * ear.up[1] - ear.at[1] * ear.up[0] };
        for (int i = 0; i < 3; i++) v[i] = s->xyz[i] - (s->relative ? 0 : ear.pos[i]);
        n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (n > 1e-4f) p = s->relative ? v[0] / n : (v[0] * right[0] + v[1] * right[1] + v[2] * right[2]) / n;
        if (p > 1) p = 1;
        if (p < -1) p = -1;
    }
    float g = s->gain * ear.gain;
    if (b->ch == 2) { *l = *r = g; return; }
    *l = g * sqrtf((1 - p) / 2);
    *r = g * sqrtf((1 + p) / 2);
}

static void mix(source *s, int *out) {
    for (int i = 0; i < GRAIN;) {
        buffer *b = s->done < s->n ? B(s->q[s->done]) : NULL;
        if (s->done >= s->n) { s->state = AL_STOPPED; return; }
        if (!b || !b->frames) { s->done++; s->pos = 0; continue; }
        float l, r;
        pan(s, b, &l, &r);
        if (s->l < 0) { s->l = l; s->r = r; }
        double step = (double)b->rate * s->pitch / RATE;
        float dl = (l - s->l) / GRAIN, dr = (r - s->r) / GRAIN;
        for (; i < GRAIN; i++) {
            int k = (int)s->pos;
            if (k >= b->frames) break;
            int k2 = k + 1 < b->frames ? k + 1 : s->loop ? 0 : k;
            float f = (float)(s->pos - k), a, c;
            s->l += dl; s->r += dr;
            if (b->ch == 1) a = c = b->pcm[k] + (b->pcm[k2] - b->pcm[k]) * f;
            else { a = b->pcm[2 * k] + (b->pcm[2 * k2] - b->pcm[2 * k]) * f; c = b->pcm[2 * k + 1] + (b->pcm[2 * k2 + 1] - b->pcm[2 * k + 1]) * f; }
            out[2 * i] += (int)(a * s->l);
            out[2 * i + 1] += (int)(c * s->r);
            s->pos += step;
        }
        if (i < GRAIN) {
            if (s->loop && s->n == 1) { s->pos -= b->frames; if (s->pos < 0) s->pos = 0; }
            else { s->pos = 0; s->done++; }
        }
    }
}

static int mixer(SceSize n, void *p) {
    (void)n; (void)p;
    static int16_t out[2][GRAIN * 2];
    static int acc[GRAIN * 2];
    for (int k = 0;; k ^= 1) {
        memset(acc, 0, sizeof(acc));
        LOCK();
        for (int i = 0; i < SOURCES; i++) if (src[i].used && src[i].state == AL_PLAYING) mix(&src[i], acc);
        UNLOCK();
        for (int i = 0; i < GRAIN * 2; i++) {
            int v = acc[i], a = v < 0 ? -v : v;
            if ((unsigned)a > stat.peak) stat.peak = a;
            if (v > 32767) { v = 32767; stat.clipped++; }
            if (v < -32768) { v = -32768; stat.clipped++; }
            out[k][i] = v;
        }
        sceAudioOutOutput(port, out[k]);
    }
}

// ---- the OpenAL functions the engine imports
static void *al_open(const char *name) {
    (void)name;
    if (port < 0) {
        sceKernelCreateLwMutex(&lock, "ib1_al", 2, 0, NULL);
        port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, RATE, SCE_AUDIO_OUT_MODE_STEREO);
        SceUID t = sceKernelCreateThread("ib1_mixer", mixer, 70, 32 * 1024, 0, 0, NULL);
        l_info("audio: port 0x%08x, mixer thread 0x%08x", port, t);
        if (port < 0 || t < 0) return NULL;
        sceKernelStartThread(t, 0, NULL);
    }
    return (void *)0x1;
}
static void *al_context(void *d, const int *attr) { (void)d; (void)attr; return (void *)0x2; }
static int al_yes(void) { return 1; }
static int al_no(void) { return 0; }
static void al_void(void) {}
static const char *al_string(int e) { (void)e; return "PS Vita mixer"; }
static const char *alc_string(void *d, int e) { (void)d; (void)e; return "PS Vita\0"; }
static int al_error(void) { int e = err; err = 0; return e; }

static void al_gen_buffers(int n, unsigned *id) {
    static unsigned next = 1;
    LOCK();
    for (int i = 0; i < n; i++) {
        id[i] = 0;
        for (int k = 0; k < BUFFERS && !id[i]; k++, next = next + 1 < BUFFERS ? next + 1 : 1)
            if (!buf[next].used) { memset(&buf[next], 0, sizeof(buffer)); buf[next].used = 1; id[i] = next; }
        if (!id[i]) { err = AL_OUT_OF_MEMORY; l_error("audio: no free buffer"); }
    }
    UNLOCK();
}
static void al_delete_buffers(int n, const unsigned *id) {
    LOCK();
    for (int i = 0; i < n; i++) {
        buffer *b = B(id[i]);
        if (!b) continue;
        stat.kb -= b->frames * b->ch * 2 / 1024;
        stat.buffers--;
        free(b->pcm);
        memset(b, 0, sizeof(*b));
    }
    UNLOCK();
}
static void al_buffer_data(unsigned id, int fmt, const void *data, int size, int rate) {
    int ch = fmt == AL_FORMAT_STEREO8 || fmt == AL_FORMAT_STEREO16 ? 2 : 1, wide = fmt == AL_FORMAT_MONO16 || fmt == AL_FORMAT_STEREO16;
    if (fmt < AL_FORMAT_MONO8 || fmt > AL_FORMAT_STEREO16) { l_error("audio: buffer format 0x%x", fmt); err = AL_INVALID_ENUM; return; }
    int n = size / (wide ? 2 : 1);
    int16_t *p = data && n > 0 ? malloc(n * 2) : NULL;
    if (data && n > 0 && !p) { err = AL_OUT_OF_MEMORY; l_error("audio: no memory for %d bytes", size); return; }
    if (p && wide) memcpy(p, data, n * 2);
    else if (p) for (int i = 0; i < n; i++) p[i] = (((const uint8_t *)data)[i] - 128) << 8;
    LOCK();
    buffer *b = B(id);
    if (b) {
        if (!b->pcm) stat.buffers++;
        stat.kb += n * 2 / 1024 - b->frames * b->ch * 2 / 1024;
        free(b->pcm);
        b->pcm = p; b->ch = ch; b->rate = rate; b->frames = p ? n / ch : 0;
    } else { free(p); err = AL_INVALID_NAME; }
    UNLOCK();
}

static void al_gen_sources(int n, unsigned *id) {
    LOCK();
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (k < SOURCES && src[k].used) k++;
        if (k == SOURCES) { err = AL_OUT_OF_MEMORY; id[i] = 0; continue; }
        memset(&src[k], 0, sizeof(source));
        src[k] = (source){ .used = 1, .state = AL_INITIAL, .gain = 1, .pitch = 1, .l = -1 };
        id[i] = k + 1;
    }
    UNLOCK();
}
static void al_delete_sources(int n, const unsigned *id) {
    LOCK();
    for (int i = 0; i < n; i++) { source *s = S(id[i]); if (s) s->used = 0; }
    UNLOCK();
}
static void al_sourcef(unsigned id, int p, float v) {
    LOCK();
    source *s = S(id);
    if (s && p == AL_GAIN) s->gain = v;
    else if (s && p == AL_PITCH) s->pitch = v > 0.01f ? v : 0.01f;
    UNLOCK();
}
static void al_sourcefv(unsigned id, int p, const float *v) {
    LOCK();
    source *s = S(id);
    if (s && p == AL_POSITION) memcpy(s->xyz, v, 12);
    UNLOCK();
}
static void al_sourcei(unsigned id, int p, int v) {
    LOCK();
    source *s = S(id);
    if (s && p == AL_LOOPING) s->loop = v;
    else if (s && p == AL_SOURCE_RELATIVE) s->relative = v;
    else if (s && p == AL_BUFFER) {
        s->n = v ? 1 : 0; s->q[0] = v; s->done = 0; s->pos = 0;
        s->state = AL_INITIAL;
    }
    UNLOCK();
}
static void al_get_sourcei(unsigned id, int p, int *v) {
    LOCK();
    source *s = S(id);
    if (s) *v = p == AL_SOURCE_STATE ? s->state : p == AL_BUFFERS_QUEUED ? s->n : p == AL_BUFFERS_PROCESSED ? (s->loop ? 0 : s->done) :
                p == AL_LOOPING ? s->loop : p == AL_BUFFER ? (int)(s->n ? s->q[0] : 0) : 0;
    UNLOCK();
}
static void al_play(unsigned id) {
    LOCK();
    source *s = S(id);
    if (s) {
        if (s->state != AL_PAUSED) { s->pos = 0; s->done = s->state == AL_STOPPED && s->n > 1 && s->done < s->n ? s->done : 0; s->l = -1; }
        s->state = AL_PLAYING;
        stat.plays++;
    }
    UNLOCK();
}
static void al_stop(unsigned id) { LOCK(); source *s = S(id); if (s && s->state != AL_INITIAL) { s->state = AL_STOPPED; s->done = s->n; } UNLOCK(); }
static void al_pause(unsigned id) { LOCK(); source *s = S(id); if (s && s->state == AL_PLAYING) s->state = AL_PAUSED; UNLOCK(); }
static void al_queue(unsigned id, int n, const unsigned *b) {
    LOCK();
    source *s = S(id);
    for (int i = 0; s && i < n; i++) { if (s->n < QUEUE) s->q[s->n++] = b[i]; else { err = AL_INVALID_OPERATION; l_error("audio: queue full"); } }
    UNLOCK();
}
static void al_unqueue(unsigned id, int n, unsigned *b) {
    LOCK();
    source *s = S(id);
    if (s && n <= s->done) {
        memcpy(b, s->q, n * 4);
        memmove(s->q, s->q + n, (s->n - n) * 4);
        s->n -= n; s->done -= n;
    } else err = AL_INVALID_VALUE;
    UNLOCK();
}
static void al_listenerfv(int p, const float *v) {
    LOCK();
    if (p == AL_POSITION) memcpy(ear.pos, v, 12);
    else if (p == AL_ORIENTATION) { memcpy(ear.at, v, 12); memcpy(ear.up, v + 3, 12); }
    UNLOCK();
}

const so_default_dynlib audio_dynlib[] = {
    { "alcOpenDevice", (uintptr_t)&al_open }, { "alcCloseDevice", (uintptr_t)&al_yes }, { "alcCreateContext", (uintptr_t)&al_context },
    { "alcDestroyContext", (uintptr_t)&al_void }, { "alcGetProcAddress", (uintptr_t)&al_no }, { "alcGetString", (uintptr_t)&alc_string },
    { "alcIsExtensionPresent", (uintptr_t)&al_no }, { "alcMakeContextCurrent", (uintptr_t)&al_yes }, { "alcProcessContext", (uintptr_t)&al_void },
    { "alBufferData", (uintptr_t)&al_buffer_data }, { "alDeleteBuffers", (uintptr_t)&al_delete_buffers }, { "alDeleteSources", (uintptr_t)&al_delete_sources },
    { "alDistanceModel", (uintptr_t)&al_void }, { "alGenBuffers", (uintptr_t)&al_gen_buffers }, { "alGenSources", (uintptr_t)&al_gen_sources },
    { "alGetEnumValue", (uintptr_t)&al_no }, { "alGetError", (uintptr_t)&al_error }, { "alGetProcAddress", (uintptr_t)&al_no },
    { "alGetSourcei", (uintptr_t)&al_get_sourcei }, { "alGetString", (uintptr_t)&al_string }, { "alIsExtensionPresent", (uintptr_t)&al_no },
    { "alListenerfv", (uintptr_t)&al_listenerfv }, { "alSourcef", (uintptr_t)&al_sourcef }, { "alSourcefv", (uintptr_t)&al_sourcefv },
    { "alSourcei", (uintptr_t)&al_sourcei }, { "alSourcePause", (uintptr_t)&al_pause }, { "alSourcePlay", (uintptr_t)&al_play },
    { "alSourceQueueBuffers", (uintptr_t)&al_queue }, { "alSourceStop", (uintptr_t)&al_stop }, { "alSourceUnqueueBuffers", (uintptr_t)&al_unqueue },
    { NULL, 0 },
};

// ---- music: loops, and asking for the song already playing changes nothing,
// as in the original playSong().
static struct { char want[96], now[96]; float vol; int started, change; } music = { .vol = 1 };
static SceKernelLwMutexWork mlock;

static int player(SceSize n, void *p) {
    (void)n; (void)p;
    static int16_t pcm[2][1024 * 2], in[1024 * 2];
    mpg123_handle *m = NULL;
    int out = -1, rate = 0, k = 0, ch = 2;
    mpg123_init();
    while (1) {
        sceKernelLockLwMutex(&mlock, 1, NULL);
        int change = music.change;
        char name[96];
        strcpy(name, music.want);
        float vol = music.vol;
        music.change = 0;
        sceKernelUnlockLwMutex(&mlock, 1);
        if (change) {
            if (m) { mpg123_close(m); mpg123_delete(m); m = NULL; }
            if (name[0]) {
                char path[200];
                long r = 0;
                int enc = 0, e = 0;
                snprintf(path, sizeof(path), DATA_PATH "files/UnrealEngine3/music/%s.mp3", name);
                m = mpg123_new(NULL, &e);
                if (m) mpg123_param(m, MPG123_ADD_FLAGS, MPG123_QUIET | MPG123_GAPLESS, 0);
                if (!m || mpg123_open(m, path) != MPG123_OK || mpg123_getformat(m, &r, &ch, &enc) != MPG123_OK) {
                    l_warn("music: cannot play %s: %s", path, m ? mpg123_strerror(m) : "no decoder");
                    if (m) { mpg123_delete(m); m = NULL; }
                } else {
                    mpg123_format_none(m);
                    mpg123_format(m, r, ch, MPG123_ENC_SIGNED_16);
                    l_info("music: %s, %ld Hz, %d channels", name, r, ch);
                    if (out < 0) out = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, 1024, r, SCE_AUDIO_OUT_MODE_STEREO);
                    else if (r != rate) sceAudioOutSetConfig(out, 1024, r, SCE_AUDIO_OUT_MODE_STEREO);
                    if (out < 0) l_error("music: port 0x%08x", out);
                    rate = r;
                }
            }
        }
        if (!m || out < 0) { sceKernelDelayThread(20 * 1000); continue; }
        size_t want = 1024 * ch * 2, got = 0;
        for (int tries = 0; got < want && tries < 4; tries++) {
            size_t g = 0;
            int e = mpg123_read(m, (unsigned char *)(ch == 2 ? pcm[k] : in) + got, want - got, &g);
            got += g;
            if (e == MPG123_DONE) mpg123_seek(m, 0, SEEK_SET);
            else if (e != MPG123_OK && e != MPG123_NEW_FORMAT) { l_warn("music: %s", mpg123_strerror(m)); break; }
        }
        if (got < want) memset((char *)(ch == 2 ? pcm[k] : in) + got, 0, want - got);
        if (ch == 1) for (int i = 0; i < 1024; i++) pcm[k][2 * i] = pcm[k][2 * i + 1] = in[i];
        int v[2] = { (int)(vol * SCE_AUDIO_VOLUME_0DB), (int)(vol * SCE_AUDIO_VOLUME_0DB) };
        sceAudioOutSetVolume(out, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, v);
        sceAudioOutOutput(out, pcm[k]);
        k ^= 1;
    }
}

static void music_init(void) {
    if (music.started) return;
    music.started = 1;
    sceKernelCreateLwMutex(&mlock, "ib1_music", 2, 0, NULL);
    SceUID t = sceKernelCreateThread("ib1_music", player, 80, 64 * 1024, 0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);
}
void music_play(const char *name) {
    if (!name || !name[0]) return;
    music_init();
    sceKernelLockLwMutex(&mlock, 1, NULL);
    if (strcmp(name, music.want)) { snprintf(music.want, sizeof(music.want), "%s", name); music.change = 1; }
    sceKernelUnlockLwMutex(&mlock, 1);
}
void music_stop(void) {
    music_init();
    sceKernelLockLwMutex(&mlock, 1, NULL);
    if (music.want[0]) { music.want[0] = 0; music.change = 1; }
    sceKernelUnlockLwMutex(&mlock, 1);
}
void music_volume(float v) { music.vol = v < 0 ? 0 : v > 1 ? 1 : v; }

void audio_report(void) {
    l_info("audio: %u buffers (%u KB), %u sounds started, peak %u, %u clipped samples, music '%s' at %.2f",
           stat.buffers, stat.kb, stat.plays, stat.peak, stat.clipped, music.want, music.vol);
    stat.peak = 0;
}
