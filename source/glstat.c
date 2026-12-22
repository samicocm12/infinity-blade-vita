// MEASURING ONLY, off unless ux0:data/ib1/glstat.txt exists.
// Where does the render thread's time go: in the engine, or in the graphics
// library? One frame in eight has every hot GL call timed; all calls of that
// frame are counted. "c" in the file also switches the change being tried on
// and off every five seconds, so both can be compared on the same view; "v"
// has every kept shader key worked out again by the engine and compared.
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <so_util/so_util.h>
#include <stdio.h>
#include <string.h>
#include <vitaGL.h>

#include "utils/logger.h"

extern int ib1_opt, ib1_verify; // keycache.c: the change being tried
void keycache_report(void);

enum { DRAW, UNIFORM, TEXTURE, BUFFER, ATTRIB, STATE, TARGET, OTHER, N };
static const char *names[N] = { "draw", "uniform", "texture", "buffer", "attrib", "state", "target", "other" };
static struct { unsigned us, calls; } cls[N];
static int on, cycle, timing;

static inline unsigned now_us(void) { return sceKernelGetProcessTimeLow(); }

// Not told apart by thread: a call made elsewhere during a timed frame counts too.
#define TIMED(c, call) do { \
    if (!timing) { call; break; } \
    unsigned t_ = now_us(); \
    call; \
    cls[c].us += now_us() - t_; cls[c].calls++; } while (0)
#define V(c, name, params, args) static void t_##name params { TIMED(c, name args); }

V(DRAW, glDrawElements, (GLenum m, GLsizei n, GLenum t, const void *i), (m, n, t, i))
V(DRAW, glDrawArrays, (GLenum m, GLint f, GLsizei n), (m, f, n))
V(UNIFORM, glUniform1i, (GLint l, GLint v), (l, v))
V(UNIFORM, glUniform1fv, (GLint l, GLsizei n, const GLfloat *v), (l, n, v))
V(UNIFORM, glUniform2fv, (GLint l, GLsizei n, const GLfloat *v), (l, n, v))
V(UNIFORM, glUniform3fv, (GLint l, GLsizei n, const GLfloat *v), (l, n, v))
V(UNIFORM, glUniform4fv, (GLint l, GLsizei n, const GLfloat *v), (l, n, v))
V(UNIFORM, glUniformMatrix3fv, (GLint l, GLsizei n, GLboolean t, const GLfloat *v), (l, n, t, v))
V(UNIFORM, glUniformMatrix4fv, (GLint l, GLsizei n, GLboolean t, const GLfloat *v), (l, n, t, v))
V(TEXTURE, glActiveTexture, (GLenum t), (t))
V(TEXTURE, glBindTexture, (GLenum t, GLuint n), (t, n))
V(BUFFER, glBindBuffer, (GLenum t, GLuint b), (t, b))
V(BUFFER, glBufferData, (GLenum t, GLsizei s, const void *d, GLenum u), (t, s, d, u))
V(BUFFER, glBufferSubData, (GLenum t, GLintptr o, GLsizeiptr s, const void *d), (t, o, s, d))
V(BUFFER, glDeleteBuffers, (GLsizei n, const GLuint *b), (n, b))
V(ATTRIB, glVertexAttribPointer, (GLuint i, GLint s, GLenum t, GLboolean n, GLsizei d, const void *p), (i, s, t, n, d, p))
V(ATTRIB, glEnableVertexAttribArray, (GLuint i), (i))
V(ATTRIB, glDisableVertexAttribArray, (GLuint i), (i))
V(STATE, glUseProgram, (GLuint p), (p))
V(STATE, glEnable, (GLenum c), (c))
V(STATE, glDisable, (GLenum c), (c))
V(STATE, glBlendFuncSeparate, (GLenum a, GLenum b, GLenum c, GLenum d), (a, b, c, d))
V(STATE, glBlendEquationSeparate, (GLenum a, GLenum b), (a, b))
V(STATE, glColorMask, (GLboolean r, GLboolean g, GLboolean b, GLboolean a), (r, g, b, a))
V(STATE, glDepthFunc, (GLenum f), (f))
V(STATE, glDepthMask, (GLboolean f), (f))
V(STATE, glFrontFace, (GLenum f), (f))
V(STATE, glStencilFunc, (GLenum f, GLint r, GLuint m), (f, r, m))
V(STATE, glStencilMask, (GLuint m), (m))
V(STATE, glStencilOp, (GLenum a, GLenum b, GLenum c), (a, b, c))
V(TARGET, glBindFramebuffer, (GLenum t, GLuint f), (t, f))
V(TARGET, glClear, (GLbitfield m), (m))
V(TARGET, glViewport, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h))
V(TARGET, glScissor, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h))
static GLenum t_glGetError(void) { GLenum r = 0; TIMED(OTHER, r = glGetError()); return r; }

#define E(name) { #name, (uintptr_t)&t_##name }
static const so_default_dynlib timed[] = {
    E(glDrawElements), E(glDrawArrays), E(glUniform1i), E(glUniform1fv), E(glUniform2fv), E(glUniform3fv),
    E(glUniform4fv), E(glUniformMatrix3fv), E(glUniformMatrix4fv), E(glActiveTexture), E(glBindTexture),
    E(glBindBuffer), E(glBufferData), E(glBufferSubData), E(glDeleteBuffers), E(glVertexAttribPointer),
    E(glEnableVertexAttribArray), E(glDisableVertexAttribArray), E(glUseProgram), E(glEnable), E(glDisable),
    E(glBlendFuncSeparate), E(glBlendEquationSeparate), E(glColorMask), E(glDepthFunc), E(glDepthMask),
    E(glFrontFace), E(glStencilFunc), E(glStencilMask), E(glStencilOp), E(glBindFramebuffer), E(glClear),
    E(glViewport), E(glScissor), E(glGetError),
};

// Puts the timed calls in the import table. Without the file, changes nothing.
void glstat_init(so_default_dynlib *table, unsigned count) {
    char b[4] = {0};
    SceUID f = sceIoOpen(DATA_PATH "glstat.txt", SCE_O_RDONLY, 0);
    if (f < 0) return;
    sceIoRead(f, b, 1);
    sceIoClose(f);
    on = 1;
    cycle = b[0] == 'c';
    ib1_verify = b[0] == 'v';
    int put = 0;
    for (unsigned i = 0; i < sizeof(timed) / sizeof(*timed); i++)
        for (unsigned j = 0; j < count; j++)
            if (!strcmp(table[j].symbol, timed[i].symbol)) { table[j].func = timed[i].func; put++; break; }
    l_info("glstat: MEASURING, %d of %d calls timed%s", put, (int)(sizeof(timed) / sizeof(*timed)), cycle ? ", trying a change" : "");
}

// Called around the buffer swap, on the render thread.
void glstat_swap(int before) {
    static unsigned start, report, frames, timed_frames, work, worst, all_work;
    if (!on) return;
    unsigned t = now_us();
    if (!before) { start = t; timing = !(frames & 7); return; }
    if (!start) return;
    unsigned w = t - start;
    if (timing) { work += w; timed_frames++; }
    else { all_work += w; if (w > worst) worst = w; }
    timing = 0;
    frames++;
    if (t - report < 5000000) return;
    if (report && timed_frames && frames > timed_frames) {
        unsigned calls = 0, us = 0;
        char line[400];
        int n = 0;
        for (int i = 0; i < N; i++) {
            calls += cls[i].calls; us += cls[i].us;
            n += snprintf(line + n, sizeof(line) - n, " %s %u/%.2f", names[i], cls[i].calls / timed_frames, cls[i].us / 1000.f / timed_frames);
        }
        unsigned a = now_us();
        for (int i = 0; i < 200; i++) now_us();
        float clock_us = (now_us() - a) / 200.f; // what one reading costs: part of the figures
        l_info("glstat: change %s, %.1f fps, render %.2f ms (worst %.1f), %.2f when timed; GL %u calls %.2f ms, clock %.2f us", ib1_opt ? "on" : "off",
               frames * 1000000.f / (t - report), all_work / 1000.f / (frames - timed_frames), worst / 1000.f, work / 1000.f / timed_frames,
               calls / timed_frames, us / 1000.f / timed_frames, clock_us);
        l_info("glstat: calls/ms per frame:%s", line);
        keycache_report();
    }
    memset(cls, 0, sizeof(cls));
    frames = timed_frames = work = worst = all_work = 0;
    report = t;
    if (cycle) ib1_opt ^= 1;
}
