#pragma once
#include <vitaGL.h>

void textures_open(void);
void textures_report(void);
void ib1_glCompressedTexImage2D(GLenum target, GLint level, GLenum fmt, GLsizei w, GLsizei h, GLint border,
                                GLsizei size, const void *data);
void ib1_glTexParameteri(GLenum target, GLenum name, GLint v);
#ifdef TEX_PROBE
EGLBoolean ib1_eglSwapBuffers(EGLDisplay d, EGLSurface s);
#endif
