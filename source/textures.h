#pragma once
#include <psp2/types.h>
#include <vitaGL.h>

// textures.tbl: a picture, by the hash of what the engine hands over; offset in textures.bin, or 0xffffffff.
typedef struct { uint64_t hash; uint32_t offset, size_fmt; } entry;

// ahead.c
void ahead_open(const entry *table, int count, SceUID file);
int ahead_package(const char *path);
void ahead_go(int package);
const void *ahead_take(int i);
void ahead_done(int i);
void ahead_report(void);

void textures_open(void);
void textures_report(void);
void dxt_block(const uint8_t *px, int w, int alpha, uint8_t *out);
// gear.c
void gear_init(void);
int gear_picture(GLenum target, int bw, int bh, int w, int h, int size, const uint8_t *data, int *wrong);
void ib1_glCompressedTexImage2D(GLenum target, GLint level, GLenum fmt, GLsizei w, GLsizei h, GLint border,
                                GLsizei size, const void *data);
void ib1_glTexParameteri(GLenum target, GLenum name, GLint v);
#ifdef TEX_PROBE
EGLBoolean ib1_eglSwapBuffers(EGLDisplay d, EGLSurface s);
#endif
