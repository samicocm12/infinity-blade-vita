// TEST VERSION ONLY, off unless ux0:data/ib1/sprite.txt exists.
// Are the flat particles (sparks, smoke, lightning) really drawn, and with what? One line a second for each of their programs.
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <so_util/so_util.h>
#include <stdio.h>
#include <string.h>
#include <vitaGL.h>

#include "utils/logger.h"

#define MANY 2048
static unsigned char kind[MANY], prog_kind[MANY]; // by shader, by program: 1 flat particle, +2 several pictures, +4/+8 alignment
static unsigned draws[MANY];
static uint64_t said[MANY];
static GLuint cur, tex, arrays;
static struct { GLint n; GLenum t; GLsizei stride; const void *p; GLuint buf; } at[16];
static GLenum b_src, b_dst;
static int blend;
static float uni[64][4];
static void (*o_source)(GLuint, GLsizei, const GLchar **, const GLint *);

static void s_source(GLuint sh, GLsizei n, const GLchar **str, const GLint *len) {
    if (sh < MANY) {
        kind[sh] = 0;
        for (int i = 0; i < n; i++) {
            if (!strstr(str[i], "Rotation_Sizer")) continue;
            kind[sh] = 1;
            for (int j = 0; j < n; j++) {
                const char *d = strstr(str[j], "define SUBUV_PARTICLES ");
                if (d && d[23] == '1') kind[sh] |= 2;
                d = strstr(str[j], "define PARTICLE_SCREEN_ALIGNMENT ");
                if (d) l_info("sprite: shader %u %.60s", sh, d);
            }
        }
        if (kind[sh]) l_info("sprite: shader %u kind %d", sh, kind[sh]);
    }
    o_source(sh, n, str, len);
}
static void s_attach(GLuint p, GLuint sh) { if (p < MANY && sh < MANY && kind[sh]) prog_kind[p] = kind[sh]; glAttachShader(p, sh); }
static void s_link(GLuint p) {
    glLinkProgram(p);
    if (p >= MANY || !prog_kind[p]) return;
    static const char *names[] = { "Position", "OldPosition", "Size", "Rotation_Sizer", "TexCoords0", "ParticleColor", "Interp_Sizer" };
    char line[200]; int n = 0; GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    for (int i = 0; i < 7; i++) n += snprintf(line + n, sizeof(line) - n, " %s=%d", names[i], glGetAttribLocation(p, names[i]));
    l_info("sprite: program %u kind %d linked %d:%s", p, prog_kind[p], ok, line);
}
static void s_use(GLuint p) { cur = p; glUseProgram(p); }
static void s_tex(GLenum t, GLuint n) { tex = n; glBindTexture(t, n); }
static void s_uni4(GLint l, GLsizei n, const GLfloat *v) { if (l >= 0 && l < 64) memcpy(uni[l], v, 16); glUniform4fv(l, n, v); }
static void s_buf(GLenum t, GLuint b) { if (t == GL_ARRAY_BUFFER) arrays = b; glBindBuffer(t, b); }
static void s_blend(GLenum a, GLenum b, GLenum c, GLenum d) { b_src = a; b_dst = b; glBlendFuncSeparate(a, b, c, d); }
static void s_on(GLenum c) { if (c == GL_BLEND) blend = 1; glEnable(c); }
static void s_off(GLenum c) { if (c == GL_BLEND) blend = 0; glDisable(c); }
static void s_attrib(GLuint i, GLint n, GLenum t, GLboolean z, GLsizei d, const void *p) {
    if (i < 16) { at[i].n = n; at[i].t = t; at[i].stride = d; at[i].p = p; at[i].buf = arrays; }
    glVertexAttribPointer(i, n, t, z, d, p);
}
static void note(const char *how, GLenum m, GLsizei n) {
    if (cur >= MANY || !prog_kind[cur]) return;
    draws[cur]++;
    uint64_t t = sceKernelGetProcessTimeWide();
    if (t - said[cur] < 300000) return;
    said[cur] = t;
    char line[900]; int k = 0;
    static const char *names[] = { "Position", "Size", "Rotation_Sizer", "TexCoords0", "ParticleColor", "Interp_Sizer" };
    for (int i = 0; i < 6; i++) {
        int l = glGetAttribLocation(cur, names[i]);
        if (l < 0 || l > 15) { k += snprintf(line + k, sizeof(line) - k, " %s absent", names[i]); continue; }
        k += snprintf(line + k, sizeof(line) - k, " %s@%d %dx%x/%d b%u", names[i], l, at[l].n, at[l].t, at[l].stride, at[l].buf);
        if (!at[l].buf && at[l].p) {
            if (at[l].t == GL_FLOAT) { const float *f = at[l].p; for (int j = 0; j < at[l].n; j++) k += snprintf(line + k, sizeof(line) - k, "%c%.2f", j ? ',' : '=', f[j]); }
            else k += snprintf(line + k, sizeof(line) - k, "=%08x", *(unsigned *)at[l].p);
        }
    }
    for (int i = 0; i < 2; i++) {
        int l = glGetUniformLocation(cur, i ? "CameraUp" : "CameraRight");
        k += snprintf(line + k, sizeof(line) - k, " %s@%d", i ? "Up" : "Right", l);
        if (l >= 0 && l < 64) k += snprintf(line + k, sizeof(line) - k, "=%.2f,%.2f,%.2f", uni[l][0], uni[l][1], uni[l][2]);
    }
    l_info("sprite: program %u kind %d %s mode %x count %d (%u draws) texture %u blend %d %x/%x:%s", cur, prog_kind[cur], how, m, n, draws[cur], tex, blend, b_src, b_dst, line);
    draws[cur] = 0;
}
static void s_elements(GLenum m, GLsizei n, GLenum t, const void *i) { note("elements", m, n); glDrawElements(m, n, t, i); }
static void s_arrays(GLenum m, GLint f, GLsizei n) { note("arrays", m, n); glDrawArrays(m, f, n); }

void sprite_init(so_default_dynlib *table, unsigned count) {
    SceUID f = sceIoOpen(DATA_PATH "sprite.txt", SCE_O_RDONLY, 0);
    if (f < 0) return;
    sceIoClose(f);
    static const so_default_dynlib mine[] = {
        { "glShaderSource", (uintptr_t)&s_source }, { "glAttachShader", (uintptr_t)&s_attach }, { "glLinkProgram", (uintptr_t)&s_link },
        { "glUseProgram", (uintptr_t)&s_use }, { "glBindTexture", (uintptr_t)&s_tex }, { "glBindBuffer", (uintptr_t)&s_buf },
        { "glBlendFuncSeparate", (uintptr_t)&s_blend }, { "glEnable", (uintptr_t)&s_on }, { "glDisable", (uintptr_t)&s_off },
        { "glUniform4fv", (uintptr_t)&s_uni4 }, { "glVertexAttribPointer", (uintptr_t)&s_attrib }, { "glDrawElements", (uintptr_t)&s_elements }, { "glDrawArrays", (uintptr_t)&s_arrays } };
    int put = 0;
    for (unsigned i = 0; i < sizeof(mine) / sizeof(*mine); i++)
        for (unsigned j = 0; j < count; j++)
            if (!strcmp(table[j].symbol, mine[i].symbol)) { if (!i) o_source = (void *)table[j].func; table[j].func = mine[i].func; put++; break; }
    l_info("sprite: watching, %d calls", put);
}