// TEST ONLY: plays the game by itself to check how far a run goes.
// Off unless ux0:data/ib1/bot.txt exists. It only reads the game's variables
// (through the engine's own reflection) and acts through virtual fingers added
// to the Vita's touch screen, so the game sees ordinary touches. It never
// changes health, damage or progress.
//   bot.txt: "watch" only logs what happens, "play" also acts.
#include <kubridge.h>
#include <math.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/touch.h>
#include <so_util/so_util.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"
#include "utils/logger.h"

extern so_module so_mod;
typedef struct { void **data; int num, max; } array;
typedef struct { uint16_t *data; int num, max; } fstring;
typedef struct { int index, number; } fname;
#define AT(o, off, type) (*(type *)((char *)(o) + (off)))
#define CLASS(o) AT(o, 0x34, void *)
#define NAME(o) AT(o, 0x2c, fname)

#ifndef IB1_FINAL
static int mode; // 0 off, 1 watch, 2 play
#endif
static void (*p_tick)(void *, float);
static so_hook h_tick;
static void (*p_tostring)(const fname *, fstring *);
static int (*p_export)(void *prop, int index, fstring *out, const void *data, const void *delta, void *parent, int flags);
static void *(*p_find)(void *strct, const uint16_t *name);
static void (*p_free)(void *);
static void (*p_fname)(fname *, const char *, int);
static array *objects;

static uint64_t now_us(void) { return sceKernelGetProcessTimeWide(); }
#ifndef IB1_FINAL
// ---- virtual finger: one gesture at a time, played by the touch poll thread
static volatile struct { int on, seen; uint64_t start; int ms; float x0, y0, x1, y1; uint8_t id; uint64_t end; } g = { .id = 64 };

static int human; // "human" in bot.txt: a normal player's delays, mistakes and speed
static int gap_us = 45000; // rest between two gestures
static int busy(void) { return g.on || now_us() - g.end < (uint64_t)gap_us; }
static int g_bent; // a stroke through a corner, as spells are drawn
static float g_path[14][2]; // a spell's whole sign, for the bench's test of powers
static int g_points;
static float g_mx, g_my;
static int gesture(float x0, float y0, float x1, float y1, int ms) {
    if (mode < 2 || busy()) return 0;
    g.x0 = x0; g.y0 = y0; g.x1 = x1; g.y1 = y1; g.ms = ms; g_bent = g_points = 0;
    g.id = g.id >= 120 ? 64 : g.id + 1;
    g.seen = 0;
    g.start = now_us();
    g.on = 1;
    return 1;
}
static int stroke(float x0, float y0, float xm, float ym, float x1, float y1, int ms) {
    if (!gesture(x0, y0, x1, y1, ms)) return 0;
    g_mx = xm; g_my = ym; g_bent = 1;
    return 1;
}
static int tap(float x, float y) { return gesture(x, y, x, y, 60); }
static int tap_fast(float x, float y) { return gesture(x, y, x, y, 20); }
static void release(void) { if (g.on) g.ms = 0; }

void bot_finger(SceTouchData *d) {
    if (!g.on) return;
    int t = (int)((now_us() - g.start) / 1000);
    if (t > g.ms && g.seen) { g.on = 0; g.end = now_us(); return; }
    float k = g.ms > 0 ? (float)t / g.ms : 1;
    if (k > 1) k = 1;
    if (!g.seen) k = 0;
    g.seen = 1;
    if (d->reportNum < 6) {
        SceTouchReport *p = &d->report[d->reportNum++];
        memset(p, 0, sizeof(*p));
        p->id = g.id;
        p->force = 128;
        float ax = g.x0, ay = g.y0, bx = g.x1, by = g.y1;
        if (g_points > 1) {
            float at = k * (g_points - 1);
            int i = (int)at;
            if (i > g_points - 2) i = g_points - 2;
            k = at - i;
            ax = g_path[i][0]; ay = g_path[i][1]; bx = g_path[i + 1][0]; by = g_path[i + 1][1];
        } else if (g_bent) {
            if (k < 0.5f) { bx = g_mx; by = g_my; k *= 2; }
            else { ax = g_mx; ay = g_my; k = k * 2 - 1; }
        }
        p->x = (int)((ax + (bx - ax) * k) * 2);
        p->y = (int)((ay + (by - ay) * k) * 2);
    }
}
#endif

// ---- reading the game's variables
static void narrow(const fstring *s, char *o, int n) {
    int i = 0;
    for (; s->data && i < s->num && s->data[i] && i < n - 1; i++) o[i] = s->data[i] < 128 ? s->data[i] : '?';
    o[i] = 0;
}
static const char *name_of(void *o) {
    static char b[8][64];
    static int k;
    char *r = b[k = (k + 1) & 7];
    if (!o) return "-";
    fname nm = NAME(o);
    fstring s = {0};
    p_tostring(&nm, &s);
    narrow(&s, r, 64);
    if (s.data) p_free(s.data);
    return r;
}
static const char *class_of(void *o) { return o ? name_of(CLASS(o)) : "-"; }
static void *state_node(void *o) { void *f = o ? AT(o, 0x18, void *) : NULL; return f ? AT(f, 0x28, void *) : NULL; }

static void *prop(void *o, const char *name) {
    static struct { void *cls; const char *name; void *prop; } c[512];
    if (!o) return NULL;
    void *cls = CLASS(o);
    unsigned h = (((uintptr_t)cls >> 4) * 31 + (uintptr_t)name) & 511;
    for (int i = 0; i < 512; i++, h = (h + 1) & 511) {
        if (c[h].cls == cls && c[h].name == name) return c[h].prop;
        if (!c[h].cls) break;
    }
    uint16_t w[64];
    int i = 0;
    for (; name[i] && i < 63; i++) w[i] = name[i];
    w[i] = 0;
    void *p = p_find(cls, w);
    if (!p) l_warn("bot: no variable %s in %s", name, name_of(cls));
    c[h].cls = cls; c[h].name = name; c[h].prop = p;
    return p;
}
static void *field(void *o, const char *name) { void *p = prop(o, name); return p ? (char *)o + AT(p, 0x54, int) : NULL; }
static int geti(void *o, const char *n) { int *p = field(o, n); return p ? *p : 0; }
static float getf(void *o, const char *n) { float *p = field(o, n); return p ? *p : 0; }
static void *geto(void *o, const char *n) { void **p = field(o, n); return p ? *p : NULL; }
static const char *gets_(void *o, const char *n) {
    static char b[8][128];
    static int k;
    char *r = b[k = (k + 1) & 7];
    r[0] = 0;
    void *p = prop(o, n);
    if (!p) return r;
    fstring s = {0};
    p_export(p, 0, &s, o, o, o, 0);
    narrow(&s, r, 128);
    if (s.data) p_free(s.data);
    return r;
}
static int getb(void *o, const char *n) { return gets_(o, n)[0] == 'T'; }

#if __has_include("garde.c") // only in the PC bench's copy of the sources, never in a version for the console
#define TEST_HERO 1
#endif

// ---- finding the objects
static void *pc, *actors[1024];
static int pc_at; // its place in the engine's object list
static fname f_pc;
static char kind[1024]; // 0 treasure, 1 enemy, 2 the way on
static int n_actors;
static void rescan(void) {
    static fname f_touch[3];
    if (!f_pc.index) {
        p_fname(&f_pc, "SwordPC", 1);
        p_fname(&f_touch[0], "SwordTouchRewardActor", 1);
        p_fname(&f_touch[1], "SwordBossTouchActor", 1);
        p_fname(&f_touch[2], "SwordMobileTouchActor", 1);
    }
    pc = NULL;
    n_actors = 0;
    for (int i = 0; i < objects->num; i++) {
        void *o = objects->data[i];
        if (!o || !CLASS(o)) continue;
        int c = NAME(CLASS(o)).index;
        if (c == f_pc.index) { if (strncmp(name_of(o), "Default__", 9)) { pc = o; pc_at = i; } }
        else for (int k = 0; k < 3; k++)
            if (c == f_touch[k].index && n_actors < 1024) { kind[n_actors] = k; actors[n_actors++] = o; }
    }
}

// ---- what to do
static int pc_alive(void) {
    return pc && pc_at < objects->num && objects->data[pc_at] == pc && CLASS(pc) && NAME(CLASS(pc)).index == f_pc.index;
}

#ifndef IB1_FINAL // from here to context(): the test player
static float jitter(int n) { return (float)(rand() % (2 * n + 1) - n); }

// Swipes, across the middle of the screen: 0 left, 1 right, 2 up, 3 down
static int swipe(int d) {
    static const float v[4][4] = { {640,270,320,270}, {320,270,640,270}, {480,400,480,130}, {480,130,480,400} };
    float j = jitter(20);
    return gesture(v[d][0] + j, v[d][1] + j, v[d][2] + j, v[d][3] + j, 90);
}

// Results of each answer to each enemy attack, learnt while playing.
static struct { char act[40]; int tried[4], good[4]; } mem[24];
static int recall(const char *act) {
    for (int i = 0; i < 24; i++) {
        if (!mem[i].act[0]) snprintf(mem[i].act, sizeof(mem[i].act), "%s", act);
        if (!strcmp(mem[i].act, act)) return i;
    }
    return 0;
}

// The game announces each attack in its own log ("... got Attack_Big_Center").
static char heard[40];
void bot_hear(const char *text) {
    const char *p = mode ? strstr(text, " got ") : NULL;
    if (!p || !strstr(text, "Getting ")) return;
    int n = 0;
    for (p += 5; p[n] > ' ' && n < (int)sizeof(heard) - 1; n++) heard[n] = p[n];
    heard[n] = 0;
}

// Side the current blow comes from, as the game's own parry test sees it: L, R, C or D.
static char group[1500]; // the attack's own description, as text
static char blow_side(void *boss) {
    char *b = group;
    static int shown;
    void *p = prop(boss, "CurrentAttackGroup");
    if (!p) return '?';
    fstring s = {0};
    p_export(p, 0, &s, boss, NULL, boss, 0);
    narrow(&s, b, sizeof(group));
    if (s.data) p_free(s.data);
    if (shown++ < 3) l_info("bot: attack %.900s", b);
    const char *d = strstr(b, "AttackDirection=");
    if (!d) return '?';
    d += 16;
    if (!strncmp(d, "AD_", 3)) d += 3;
    return *d;
}

static void fight(void *boss, void *me) {
    static char last[400], act_now[40];
    static int slash, w_prev, parry_m = -1, parry_d, n_parry, n_block, n_dodge, n_fail;
    static int holding;
    int hp = geti(boss, "Health"), my = geti(me, "Health"), shield = geti(me, "CurrentShieldHealth");
    int window = getb(boss, "bParryWindowOpen"), vul = getb(boss, "bIsVulnerable");
    char act[40], bs[40], ms[40], line[400];
    snprintf(act, sizeof(act), "%s", heard[0] ? heard : "-");
    snprintf(bs, sizeof(bs), "%s", name_of(state_node(boss)));
    snprintf(ms, sizeof(ms), "%s", name_of(state_node(me)));
    int commit = getb(boss, "bAttackCommited"), clash = !strcmp(ms, "SwordClashMode");
    int np = geti(me, "TotalParryCount"), nb = geti(me, "TotalBlockCount"), nd = geti(me, "TotalDodgeCount"), nf = geti(me, "TotalParryFailedCount");
    snprintf(line, sizeof(line), "boss %d %s %s%s%s%s | me %d %s shield %d | parry %d/%d block %d dodge %d", hp, bs, act, window ? " WINDOW" : "",
             vul ? " VULNERABLE" : "", commit ? " commit" : "", my, ms, shield, np, np + nf, nb, nd);
    if (strcmp(line, last)) { strcpy(last, line); l_info("bot: %s", line); }

    if (np > n_parry && parry_m >= 0) { mem[parry_m].good[parry_d]++; l_info("bot: PARRIED %s with swipe %d", mem[parry_m].act, parry_d); parry_m = -1; }
    // The game may call a parry failed, then good a moment later: wait before concluding.
    static uint64_t failed;
    if (parry_m < 0) failed = 0;
    else if (nf > n_fail) failed = now_us();
    else if (failed && now_us() - failed > 700000) { l_info("bot: parry of %s with swipe %d failed", mem[parry_m].act, parry_d); parry_m = -1; failed = 0; }
    n_parry = np; n_block = nb; n_dodge = nd; n_fail = nf;
    (void)n_block; (void)n_dodge;

    if (hp <= 0 || my <= 0) { w_prev = window; return; }
    gap_us = clash ? (human ? 105000 : 15000) : human ? 160000 : 45000;
    if (clash) { tap_fast(480 + jitter(120), 270 + jitter(80)); return; } // blades locked: tap as fast as possible
    // Some blows open no parry window: step aside, on a side the attack allows.
    static char unparried[12][40], blow[40];
    static int n_unparried, committed, seen_window, aside, my_prev;
    if (commit && !committed) {
        blow_side(boss);
        const char *n = strstr(group, "Attacker_AttackAnim=\"");
        blow[0] = 0;
        if (n) sscanf(n + 21, "%39[^\"]", blow);
        seen_window = 0;
        aside = strlen(blow) > 2 && !strcmp(blow + strlen(blow) - 2, "_b");
        int asleep = human && rand() % 2;
        for (int i = 0; i < n_unparried; i++) if (!strcmp(unparried[i], blow)) aside = 1;
        if (asleep) aside = 0;
    }
    if (window) seen_window = 1;
    if (my < my_prev && !seen_window && (commit || committed) && blow[0] && !aside) {
        if (n_unparried < 12) { strcpy(unparried[n_unparried++], blow); l_info("bot: %s hurts without a parry window, will dodge it", blow); }
    }
    my_prev = my;
    committed = commit;
    if (aside && commit && !window) {
        int no_l = strstr(group, "BossOnly_NoDodgeLeft=True") != NULL, no_r = strstr(group, "BossOnly_NoDodgeRight=True") != NULL;
        if (holding) { release(); holding = 0; }
        if (no_l && no_r ? gesture(480, 492, 480, 492, 900) : no_l ? gesture(910, 512, 910, 512, 120) : gesture(50, 512, 50, 512, 120)) {
            l_info("bot: %s against %s", no_l && no_r ? "shield" : no_l ? "dodge right" : "dodge left", blow);
            aside = 0;
        }
        return;
    }
    static uint64_t ready;
    if (window && !w_prev && !holding) {
        char side = blow_side(boss);
        if (side == 'L' || side == 'R' || side == 'C' || side == 'D') snprintf(act, sizeof(act), "side_%c", side);
        snprintf(act_now, sizeof(act_now), "%s", act);
        int first = side == 'R' ? 0 : side == 'C' ? 3 : side == 'D' ? 2 : side == 'L' ? 1 : strstr(act, "Center") || strstr(act, "Down") ? 3 : 1;
        int m = recall(act), best = 0;
        float score = -1;
        for (int d = 0; d < 4; d++) {
            float s = (mem[m].good[d] + 1.0f) / (mem[m].tried[d] + 1.5f);
            if (d == first) s += side == '?' ? 0.01f : 1.0f; // meet the blade: the known answer comes first
            if (s > score) { score = s; best = d; }
        }
        if (g.on) release();
        parry_m = m; parry_d = best;
        ready = human ? now_us() + 40000 + rand() % 160000 : 0;
        if (human && rand() % 4 == 0) { parry_d = (best + 1 + rand() % 3) & 3; l_info("bot: human mistake"); }
        w_prev = 2; // swipe as soon as the finger is free
    }
    if (window && w_prev == 2) {
        if (now_us() < ready) return;
        if (swipe(parry_d)) { mem[parry_m >= 0 ? parry_m : 0].tried[parry_d]++; w_prev = 1; l_info("bot: swipe %d against %s", parry_d, act_now); }
        return;
    }
    if (!window) w_prev = 0;
    // An attack that keeps getting through the parry is blocked with the shield.
    int m = recall(act), tries = 0, ok = 0, attack = !strcmp(bs, "DoAttackActionAnim");
    for (int d = 0; d < 4; d++) { tries += mem[m].tried[d]; ok += mem[m].good[d]; }
    int blocking = attack && !vul && tries >= 6 && ok * 3 < tries && shield > 0;
    if (blocking && !holding) { if (gesture(480, 492, 480, 492, 4000)) { holding = 1; l_info("bot: shield up against %s", act); } return; }
    if (holding && !blocking) { release(); holding = 0; }
    if (holding) return;
    // Dazed after a broken guard, until its next attack: the time to strike.
    static int dazed;
    if (!strcmp(bs, "StabVulnerable") || !strcmp(bs, "HitReactAnim")) dazed = 1;
    else if (attack) dazed = 0;
    if ((vul && !attack) || dazed) {
        if (swipe(slash & 1)) slash++;
        return;
    }
    if (!strcmp(bs, "TutorialWaitingForPlayerInput")) {
        static uint64_t t;
        if (now_us() - t > 1200000) { t = now_us(); swipe(slash++ & 3); }
    }
    if (getb(me, "bSuperMoveAvailable") && !attack) { l_info("bot: super move"); tap(49, 70); }
}

// The game names its buttons ...Button or ...Bttn; ...BttnXxx are only displays.
static int is_button(const char *c) {
    size_t n = strlen(c);
    return strstr(c, "Button") || (n > 4 && !strcmp(c + n - 4, "Bttn"));
}

// Middle of a menu object on screen; positions may be relative to another one.
static void place(void *scene, void *o, float *x, float *y) {
    *x = getf(o, "Width") / 2 + getf(scene, "Left");
    *y = getf(o, "Height") / 2 + getf(scene, "Top");
    for (int i = 0; o && i < 8; i++, o = geto(o, "RelativeTo")) { *x += getf(o, "Left"); *y += getf(o, "Top"); }
}
static void *tagged(array *obj, const char *tag) {
    for (int i = 0; obj && i < obj->num; i++)
        if (obj->data[i] && !strcmp(gets_(obj->data[i], "Tag"), tag) && getb(obj->data[i], "bIsActive") && !getb(obj->data[i], "bIsHidden")) return obj->data[i];
    return NULL;
}
// Level gained: spend the points on attack, health and shield, then accept.
static int spend(void *scene, array *obj, int step) {
    static const char *want[] = { "DamageLevelBttn", "HealthLevelBttn", "DamageLevelBttn", "ShieldLevelBttn" };
    static int spent;
    float x, y;
    if (step == 0) spent = 0;
    if (step >= 8) return 0;
    void *ok = tagged(obj, "AcceptStatsUpgrade"), *up = NULL;
    for (int i = 0; i < 4 && !up && spent < 4; i++) up = tagged(obj, want[(spent + i) & 3]);
    if (ok && (!up || spent >= 2)) { place(scene, ok, &x, &y); spent = 9; up = ok; }
    else if (up) { place(scene, up, &x, &y); spent++; }
    else return 0;
    l_info("bot: level points, tap %s at %.0f,%.0f", gets_(up, "Tag"), x, y);
    return tap(x, y);
}

static void menu(void *scene) {
    static void *last;
    static uint64_t since, t;
    static int step;
    array *obj = field(scene, "MenuObjects");
    if (scene != last) {
        last = scene; since = now_us(); step = 0;
        l_info("bot: menu %s, %d objects", class_of(scene), obj ? obj->num : 0);
        for (int i = 0; obj && i < obj->num && i < 40; i++) {
            void *o = obj->data[i];
            if (o) l_info("bot:   %d %s tag=%s at %.0f,%.0f size %.0fx%.0f active=%d hidden=%d", i, class_of(o), gets_(o, "Tag"),
                          getf(o, "Left"), getf(o, "Top"), getf(o, "Width"), getf(o, "Height"), getb(o, "bIsActive"), getb(o, "bIsHidden"));
        }
    }
    if (now_us() - since < 1500000 || now_us() - t < 900000) return;
    t = now_us();
    int n = obj ? obj->num : 0;
    if (!strcmp(class_of(scene), "SwordInventoryScene") && spend(scene, obj, step)) { step++; return; }
    // Shops, options and pause: leave by their back button rather than buy or change anything.
    static const char *leave[] = { "Inventory", "Item", "Pause", "Option", "Credits", "SaveGame", "Achiev", "Mp", "Results" };
    for (unsigned w = 0; w < sizeof(leave) / sizeof(*leave) && step < 14; w++)
        if (strstr(class_of(scene), leave[w]))
            for (int i = 0; i < n; i++) {
                void *o = obj->data[i];
                if (!o || strcmp(class_of(o), "SwordBackBttn") || getb(o, "bIsHidden")) continue;
                tap(getf(o, "Left") + getf(o, "Width") / 2 + getf(scene, "Left"), getf(o, "Top") + getf(o, "Height") / 2 + getf(scene, "Top"));
                step++;
                return;
            }
    // Each visible button in turn, then the middle of the screen.
    for (int k = 0; k <= n; k++, step++) {
        int i = step % (n + 1);
        if (i == n) { // no button left: the page-turning corner, then the middle
            static int turn;
            switch (turn++ & 3) { // or a drag, asked by "look around"
                case 0: tap(908, 495); break;
                case 1: gesture(700, 300, 250, 300, 700); break;
                case 2: tap(480, 272); break;
                default: gesture(250, 300, 700, 300, 700);
            }
            step++;
            return;
        }
        void *o = obj->data[i];
        if (!o || !getb(o, "bIsActive") || getb(o, "bIsHidden") || !is_button(class_of(o))) continue;
        tap(getf(o, "Left") + getf(o, "Width") / 2 + getf(scene, "Left"), getf(o, "Top") + getf(o, "Height") / 2 + getf(scene, "Top"));
        step++;
        return;
    }
}

// Where an object of the world appears on screen, from the game camera.
static int project(void *actor, float *x, float *y) {
    void *cam = geto(pc, "PlayerCamera");
    float *c = cam ? field(cam, "CameraCache") : NULL, *l = field(actor, "Location");
    if (!c || !l) return 0;
    // CameraCache: time stamp, location, rotation (65536 = one turn), field of view
    const int *rot = (const int *)(c + 4);
    float k = 3.14159265f / 32768, p = rot[0] * k, w = rot[1] * k, fov = c[7];
    if (fov < 5 || fov > 170) return 0;
    float dx = l[0] - c[1], dy = l[1] - c[2], dz = l[2] - c[3];
    float cp = cosf(p), sp = sinf(p), cw = cosf(w), sw = sinf(w);
    float ahead = dx * cp * cw + dy * cp * sw + dz * sp;
    float right = -dx * sw + dy * cw;
    float up = -dx * sp * cw - dy * sp * sw + dz * cp;
    if (ahead < 20) return 0;
    float s = 480 / tanf(fov * k * 32768 / 360) / ahead;
    *x = 480 + right * s;
    *y = 272 - up * s;
    return *x > -60 && *x < 1020 && *y > 45 && *y < 760; // close treasures come out too low: explore() searches upwards
}

// The game's fight lessons ("tap to dodge") wait for one precise gesture. The
// text names it; when it is not known, each gesture is tried in turn.
static void tutorial(void *scene) {
    static int last = -1, step;
    static uint64_t t;
    int cur = geti(scene, "CurrentTutorial");
    if (cur != last) {
        last = cur; step = 0; t = now_us();
        l_info("bot: lesson %d", cur);
        void *p = prop(scene, "Tutorial");
        static int dumped;
        if (p && !dumped++) { // the lessons' own definitions, once
            fstring s = {0};
            static char b[900];
            p_export(p, 0, &s, scene, scene, scene, 0);
            for (int i = 0; s.data && i < s.num && i < 9000; i += 800) {
                fstring part = { s.data + i, s.num - i < 800 ? s.num - i : 800, 0 };
                narrow(&part, b, sizeof(b));
                l_info("bot: lessons %s", b);
            }
            if (s.data) p_free(s.data);
        }
        return;
    }
    if (cur == 6) { // combos: three strikes back and forth, then a pause
        if (busy() || (step % 3 == 0 && now_us() - t < 1500000)) return;
        if (swipe((step / 3 + step) & 1)) { if (step % 3 == 0) l_info("bot: combo lesson, try %d", step / 3); step++; t = now_us(); }
        return;
    }
    if (cur == 22 || cur == 23) { // magic: open it, then draw the sign of ice
        if (now_us() - t < 1600000 || busy()) return;
        t = now_us();
        l_info("bot: magic lesson %d, try %d", cur, step);
        if (step++ & 1) tap(910, 50); else stroke(340, 190, 620, 190, 620, 440, 700);
        return;
    }
    if (now_us() - t < 900000 || busy()) return;
    t = now_us();
    // What each lesson's text asks for (SwordTutorial.int), before trying everything.
    int k = step % 9;
    const char *asked = cur == 1 ? "2" : cur == 2 ? "24" : cur == 3 ? "0" : cur == 4 ? "1" : cur == 5 ? "0314" : cur == 17 ? "56" : cur == 21 ? "7" : NULL;
    if (asked && step < 12) k = asked[step % strlen(asked)] - '0';
    else if (cur >= 13 && cur <= 16 && step < 12) { // parry: swipe the way the blow goes
        char side = blow_side(geto(pc, "CurrentBoss"));
        k = 3 + (side == 'R' ? 0 : side == 'L' ? 1 : side == 'D' ? 2 : side == 'C' ? 3 : step & 1);
    }
    step++;
    l_info("bot: lesson %d, trying gesture %d", cur, k);
    if (k == 0) gesture(50, 512, 50, 512, 250);        // dodge left
    else if (k == 1) gesture(910, 512, 910, 512, 250); // dodge right
    else if (k == 2) gesture(480, 492, 480, 492, 700); // shield
    else if (k < 7) swipe(k - 3);
    else if (k == 7) tap(49, 70);                      // super move
    else tap(910, 50);                                 // magic
}

// A marker's animation clock only runs while the game shows it.
static int alive(void *o) {
    static struct { void *o; float c; uint64_t t; } live[2048];
    unsigned h = ((uintptr_t)o >> 4) * 2654435761u >> 21;
    for (int i = 0; i < 2048 && live[h].o && live[h].o != o; i++) h = (h + 1) & 2047;
    float c = getf(o, "CurrentTime") + geti(o, "LoopCount") * 100.0f;
    if (live[h].o != o) { live[h].o = o; live[h].c = c; live[h].t = 0; return 0; }
    if (live[h].c != c) { live[h].c = c; live[h].t = now_us(); }
    return live[h].t && now_us() - live[h].t < 500000;
}

// Times each way was taken: at a fork, the least used one is next.
// Kept on the card, by marker number, so that a new launch remembers them.
static int ways[256];
static int *visits(void *o) {
    static int loaded;
    if (!loaded) {
        loaded = 1;
        SceUID f = sceIoOpen(DATA_PATH "bot-ways.bin", SCE_O_RDONLY, 0);
        if (f >= 0) { sceIoRead(f, ways, sizeof(ways)); sceIoClose(f); }
    }
    const char *n = name_of(o), *u = strrchr(n, '_');
    int k = u ? atoi(u + 1) & 127 : 127;
    return &ways[k + (strstr(n, "Boss") ? 128 : 0)];
}
static void remember(void *o) {
    (*visits(o))++;
    SceUID f = sceIoOpen(DATA_PATH "bot-ways.bin", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (f >= 0) { sceIoWrite(f, ways, sizeof(ways)); sceIoClose(f); }
}
static int kind_way(void *o) { return strcmp(class_of(o), "SwordTouchRewardActor") != 0; }

static uint64_t searching; // last time the camera had to be turned
static void explore(void *banner) {
    static int turns_of_lesson;
    int look_lesson = geti(pc, "DoingLookTutorial") > 0; // up to 3: look around; 4: "touch the treasures or the potions"
    static uint64_t t, done_at[128];
    static void *done[128];
    static unsigned k;
    static int found_live;
    int now_live = 0;
    for (int i = 0; i < n_actors; i++) if (kind[i] && alive(actors[i])) now_live++;
    if (now_live != found_live) { found_live = now_live; l_info("bot: %d markers shown of %d", now_live, n_actors); }
    if (now_us() - t < 1300000) return;
    static uint64_t healed;
    void *heal = banner ? geto(banner, "HealBttn") : NULL;
    void *me = geto(pc, "Pawn");
    if (heal && me && getb(heal, "bIsActive") && !getb(heal, "bIsHidden") && now_us() - healed > 9000000 && geti(me, "Health") * 10 < geti(me, "HealthMax") * 6) {
        healed = now_us();
        l_info("bot: potion, health %d of %d", geti(me, "Health"), geti(me, "HealthMax"));
        if (tap(40, 480)) t = now_us();
        return;
    }
    void *pick = NULL;
    float x = 0, y = 0;
#ifdef TEST_HERO
    static uint64_t listed; // what is known of each treasure, for the test
    if (look_lesson && now_us() - listed > 15000000) {
        listed = now_us();
        for (int i = 0; i < n_actors; i++) {
            void *o = actors[i];
            if (kind[i] || !(getf(geto(pc, "WorldInfo"), "TimeSeconds") - getf(o, "LastRenderTime") < 0.3f)) continue; // only those on screen
            float *p = field(o, "Location"), px = 0, py = 0;
            int ok = project(o, &px, &py);
            l_info("bot: treasure %s place %.0f,%.0f,%.0f on screen %d %.0f,%.0f hidden=%d enabled=%s drawn %.2f s ago", name_of(o), p ? p[0] : 0, p ? p[1] : 0, p ? p[2] : 0, ok, px, py,
                   getb(o, "bHidden"), gets_(o, "bEnableMobileTouch"), getf(geto(pc, "WorldInfo"), "TimeSeconds") - getf(o, "LastRenderTime"));
        }
    }
#endif
    int visible = 0, in_view = 0, hidden = 1 << 30;
    void *hidden_way = NULL;
    int hidden_side = 0;
    for (int i = 0; i < n_actors && !pick; i++) { // treasures first
        void *o = actors[i];
        if (kind[i] || getb(o, "bHidden") || getb(o, "bDeleteMe") || !project(o, &x, &y)) continue;
        // The game itself ignores a touch on a treasure that is off or was not drawn just now.
        if (!getb(o, "bEnableMobileTouch") || getf(geto(pc, "WorldInfo"), "TimeSeconds") - getf(o, "LastRenderTime") > 0.3f) continue;
        int seen = 0;
        for (int j = 0; j < 128; j++) if (done[j] == o && now_us() - done_at[j] < (look_lesson ? 15000000 : 60000000)) seen = 1;
        if (!seen) pick = o;
    }
    if (look_lesson && (!pick || geti(pc, "DoingLookTutorial") < 3)) { // asks to look around by dragging
        static int side;
        if (gesture(side & 1 ? 300 : 660, 260, side & 1 ? 660 : 300, 260, 600)) { side++; turns_of_lesson++; t = now_us(); l_info("bot: looking around"); }
        return;
    }
    for (int pass = 1; pass < 2 && !pick; pass++) // then the way on
        for (int i = 0; i < n_actors; i++) {
            void *o = actors[i];
            if (!kind[i]) continue;
            float *p = field(o, "DrawPos"), *s = field(o, "DrawSize");
            if (!p || !s || s[0] <= 0 || (p[0] == 0 && p[1] == 0)) continue;
            if (!alive(o)) continue;
            int seen = 0;
            visible++;
            for (int j = 0; j < 128; j++) if (done[j] == o && now_us() - done_at[j] < 5000000) seen = 1;
            if (p[0] < 0 || p[0] > 960 || p[1] < 0 || p[1] > 544) {
                if (*visits(o) < hidden) { hidden = *visits(o); hidden_way = o; hidden_side = p[0] < 0; }
                continue;
            }
            in_view = 1;
            if (seen || (pick && *visits(o) > *visits(pick))) continue;
            pick = o; x = p[0]; y = p[1];
        }
    static uint64_t found, since_turn;
    static int turn;
    // A fork: a way out of sight that was taken less often is worth a look around.
    static void *sought;
    static uint64_t since_sought;
    if (pick && kind_way(pick) && hidden_way && hidden < *visits(pick)) {
        if (sought != hidden_way) { sought = hidden_way; since_sought = now_us(); l_info("bot: fork, %s (taken %d) in sight, looking for %s (taken %d)", name_of(pick), *visits(pick), name_of(hidden_way), hidden); }
        if (now_us() - since_sought < 12000000) {
            int left = turn / 6 & 1;
            if (gesture(left ? 360 : 600, 200, left ? 600 : 360, 200, 300)) { turn++; t = now_us() - 300000; }
            return;
        }
    }
    if (pick || in_view || !found) found = now_us();
    if (pick) { // touch it only once the camera is still
        static void *aim;
        static float ax, ay;
        static uint64_t since;
        int moved = pick != aim || fabsf(x - ax) > 3 || fabsf(y - ay) > 3; // since the last frame: it always sways a little
        aim = pick; ax = x; ay = y;
        if (moved) { since = now_us(); return; }
        if (now_us() - since < 300000) return;
    }
    if (!pick && visible && now_us() - found > 4000000) { // the way on is out of sight: turn the camera
        if (turn % 6 == 0)
            for (int i = 0; i < n_actors; i++) {
                float *p = field(actors[i], "Location"), *d = strcmp(class_of(actors[i]), "SwordTouchRewardActor") ? field(actors[i], "DrawPos") : NULL, *s = d ? field(actors[i], "DrawSize") : NULL;
                if (d && s && s[0] > 0) l_info("bot:   %s %s draw %.0f,%.0f size %.0f place %.0f,%.0f", class_of(actors[i]), name_of(actors[i]), d[0], d[1], s[0], p ? p[0] : 0, p ? p[1] : 0);
            }
        searching = now_us();
        static int start;
        if (now_us() - since_turn > 8000000) { start = hidden_side; turn = 0; } // begin on the marker's side
        int left = (turn / 6 & 1) ^ start;
        if (gesture(left ? 360 : 600, 200, left ? 600 : 360, 200, 300)) { turn++; t = now_us() - 300000; since_turn = now_us(); l_info("bot: turning the camera %s", left ? "left" : "right"); }
        return;
    }
    if (pick) {
        static void *near_;
        static int up;
        if (!kind_way(pick)) { // a treasure: from the place worked out, 40 points higher each time
            if (near_ != pick) { near_ = pick; up = 0; }
            float ty = y - 40 * up, tx = x < 30 ? 30 + 12 * up : x > 930 ? 930 - 12 * up : x + (480 - x) * 0.025f * up;
            if (ty > 520) ty = 520 - 12 * up;
            if (ty < 60) ty = 60;
            if (!tap(tx, ty)) return;
            if (up == 0) l_info("bot: treasure %s in sight at %.0f,%.0f", name_of(pick), x, y);
            if (++up < 8) { t = now_us() - 900000; return; }
            near_ = NULL;
        } else if (!tap(x, y)) return;
        turns_of_lesson++;
        done[k & 127] = pick; done_at[k++ & 127] = now_us();
        int been = kind_way(pick) ? *visits(pick) : 0;
        if (kind_way(pick)) remember(pick);
        l_info("bot: tap %s %s at %.0f,%.0f, taken %d times before", class_of(pick), name_of(pick), x, y, been);
    } else if (visible) return;
    else if (!tap(912, 517)) return; // skip the cinematic
    t = now_us();
}

// Gestures sent from the PC (vita-tap.sh): lines "x0 y0 x1 y1 ms" in go.txt,
// after a first line "id N" that changes with each order; played in turn; "pause" and "resume" stop and restart the player itself.
static int paused;
// Measuring: the engine waits for the GPU after each frame (GAndroidLowLatency).
// "wait 0" or "wait 1" sets it, "ab" alternates every 20 s, eight times.
static int *gpu_wait, ab_left;
static uint64_t ab_t;
static void ab(void) {
    if (!ab_left || !gpu_wait || now_us() - ab_t < 20000000) return;
    ab_t = now_us(); ab_left--;
    *gpu_wait = ab_left & 1;
    l_info("measure: GPU wait %d", *gpu_wait);
}
// "pin 0|1": the render thread alone on core 2 and the game thread on core 1,
// or both anywhere. "pins" alternates every 20 s, eight times.
extern int ib1_render_thread;
static int pin_left;
static uint64_t pin_t;
static void pin(int yes) {
    int a = sceKernelChangeThreadCpuAffinityMask(ib1_render_thread, yes ? SCE_KERNEL_CPU_MASK_USER_2 : SCE_KERNEL_CPU_MASK_USER_ALL);
    int b = sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), yes ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_ALL);
    l_info("measure: threads pinned %d (0x%x 0x%x)", yes, a, b);
}
static int remote(void) {
    if (pin_left && now_us() - pin_t > 20000000) { pin_t = now_us(); pin(--pin_left & 1); }
    ab();
    static float q[32][7]; // x0 y0 x1 y1 ms, or x0 y0 xm ym x1 y1 ms
    static int n, at;
    static uint64_t t, last;
    uint64_t now = now_us();
    if (at < n) {
        if (now - last > 400000 && (q[at][6] > 0 ? stroke(q[at][0], q[at][1], q[at][2], q[at][3], q[at][4], q[at][5], (int)q[at][6])
                                                 : gesture(q[at][0], q[at][1], q[at][2], q[at][3], (int)q[at][4]))) {
            l_info("bot: remote gesture %.0f,%.0f to %.0f,%.0f in %.0f ms", q[at][0], q[at][1], q[at][2], q[at][3], q[at][4]);
            at++; last = now;
        }
        return 1;
    }
    if (now - last < 600000 && n) return 1;
    if (now - t < 700000) return 0;
    t = now;
    static int last_id = -1;
    SceUID f = sceIoOpen(DATA_PATH "go.txt", SCE_O_RDONLY, 0);
    if (f < 0) { if (last_id < 0) last_id = 0; return 0; }
    char b[1200];
    int len = sceIoRead(f, b, sizeof(b) - 1);
    sceIoClose(f);
    b[len > 0 ? len : 0] = 0;
    int id = 0;
    if (sscanf(b, "id %d", &id) != 1 || id == last_id) return 0;
    int first = last_id < 0;
    last_id = id;
    if (first) return 0; // left from an earlier run
    n = at = 0;
    for (char *l = strtok(b, "\n"); l && n < 32; l = strtok(NULL, "\n")) {
        if (!strncmp(l, "pause", 5)) paused = 1;
        else if (!strncmp(l, "resume", 6)) paused = 0;
        else if (!strncmp(l, "btn ", 4)) { ib1_test_buttons = strtoul(l + 4, NULL, 16); l_info("bot: buttons %x", ib1_test_buttons); }
        else if (!strncmp(l, "wait ", 5)) { if (gpu_wait) { ab_left = 0; *gpu_wait = l[5] == '1'; l_info("measure: GPU wait %d", *gpu_wait); } }
        else if (!strncmp(l, "ab", 2)) { ab_left = 8; ab_t = 0; }
        else if (!strncmp(l, "pins", 4)) { pin_left = 8; pin_t = 0; }
        else if (!strncmp(l, "pin ", 4)) { pin_left = 0; pin(l[4] == '1'); }
        else if (!strncmp(l, "arm ", 4)) { // clock test, until the game is closed
            int r = scePowerSetArmClockFrequency(atoi(l + 4));
            l_info("measure: asked %d MHz: 0x%x, now %d MHz", atoi(l + 4), r, scePowerGetArmClockFrequency());
        }
        else {
            q[n][5] = q[n][6] = 0;
            int c = sscanf(l, "%f %f %f %f %f %f %f", &q[n][0], &q[n][1], &q[n][2], &q[n][3], &q[n][4], &q[n][5], &q[n][6]);
            if (c == 5 || c == 7) n++;
        }
    }
    l_info("bot: %d remote gestures, player %s", n, paused ? "paused" : "on");
    return n > 0;
}

// Going through all the engine's objects takes long enough to be seen as a slow
// frame, so not during a fight, where nothing new has to be found.

#ifdef TEST_HERO
// "hero" in bot.txt: the test player cannot die and kills with one blow, in a sped-up world.
static int hero, hero_key, hero_power, hero_buttons;
static float power_speed = 1;
static float hero_walk = 6, hero_fight = 3; // "hero 6 3" sets them
// "key" as well: he owns the Infinity Blade, which the gates of the lower dungeon ask for.
static void give_key(void *me) {
    typedef struct { fname name; int xp, count, mastered; } owned; // SwordPC.PlayerItemData
    static fname blade;
    array *a = field(me, "PlayerInventory");
    if (!a || !a->data || !a->num) return;
    if (!blade.index) p_fname(&blade, "Sword_26", 1);
    owned *o = (owned *)a->data;
    int i = 0;
    while (i < a->num && (o[i].name.index != blade.index || o[i].name.number != blade.number)) i++;
    if (i < a->num && o[i].count > 0) return;
    if (i == a->num) { if (a->num < a->max) a->num++; else i--; }
    o[i].name = blade; o[i].xp = 0; o[i].count = 1; o[i].mastered = 0;
    l_info("hero: owns the Infinity Blade, item %d of %d", i, a->num);
}
static void help_hero(void *me, void *boss) {
    static void *who;
    static char last[200];
    int *mine = field(me, "Health"), *his = boss ? field(boss, "Health") : NULL;
    if (!hero_power && mine && *mine > 0) *mine = 20000;
    if (boss != who) { who = boss; if (boss) l_info("hero: enemy %s %s, health %d", name_of(boss), gets_(me, "BossPrecacheSaveName"), his ? *his : 0); }
    if (hero_key) give_key(me);
    if (!hero_power && his && *his > 1) *his = 1; // one blow is enough
    void *world = geto(pc, "WorldInfo"); // the game's own clock: the engine moves everything with it
    float *speed = world ? field(world, "TimeDilation") : NULL;
    if (speed && (!hero_buttons || boss)) *speed = boss ? hero_power ? power_speed : hero_fight : geti(pc, "DoingLookTutorial") > 0 || now_us() - searching < 4000000 ? 1 : hero_walk; // sped up, the camera swings back before the way is seen
    char line[200];
    snprintf(line, sizeof(line), "generation %d, God King beaten %d, lost to him %d, last bosses beaten %d, world level %d, fights %d", geti(me, "GenerationCount"),
             geti(me, "GodKingDefeated"), geti(me, "DefeatedByGodKing"), geti(me, "UberBossKillCount"), geti(me, "WorldLevel"), geti(me, "FightFinishedCount"));
    if (strcmp(line, last)) { strcpy(last, line); l_info("hero: %s", line); }
}
// "hero buttons": scenes and results are passed with the console's buttons only, at the game's own speed.
static int press_buttons(void *top) {
    static uint64_t t, said;
    static int down;
    uint64_t now = now_us();
    if (ib1_arrow && now - said > 1000000) { said = now; l_info("hero: arrow, menu %s, L %d, speed %.1f", class_of(top), down, getf(geto(pc, "WorldInfo"), "TimeDilation")); }
    if (top && !strcmp(class_of(top), "SwordBattleResultsScene")) {
        if (now - t > 1500000) { t = now; ib1_test_buttons = 0x4000; l_info("hero: cross on the results"); }
        else if (now - t > 100000) ib1_test_buttons = 0;
        down = 0;
        return 1;
    }
    if (!ib1_arrow || ib1_context == CTX_MENU) { if (down || ib1_test_buttons) { ib1_test_buttons = 0; down = 0; } t = now; return 0; }
    if (!down && now - t > 2000000) { down = 1; ib1_test_buttons = 0x400; l_info("hero: L held"); }
    return 1;
}
// "hero power": tries every power of the swords, then every spell of the rings. One pair for each fight.
static const char *const pairs[][2] = { { "Sword_31", "Magic_16" }, { "Sword_30", "Magic_18" }, { "Sword_29", "Magic_3" }, { "Sword_32", "Magic_13" },
    { "Sword_24", "Magic_12" }, { "Sword_47", "Magic_10" }, { "Sword_41", "Magic_19" } };
static void *(*p_function)(void *, fname, int);
static void (*p_event)(void *, void *, void *, void *);
static void whole(void *o, const char *name, char *out, int n) { // a variable's full text
    void *p = prop(o, name);
    fstring s = {0};
    out[0] = 0;
    if (!p) return;
    p_export(p, 0, &s, o, o, o, 0);
    narrow(&s, out, n);
    if (s.data) p_free(s.data);
}
static void part(const char *s, int index, const char *key, char *out, int n) { // "((A=1,B=(2,3)),(...))": the value of "key" in one entry
    int depth = 0, at = -1;
    out[0] = 0;
    for (; *s; s++) {
        if (*s == '(' && ++depth == 2) at++;
        if (*s == ')') depth--;
        size_t k = strlen(key);
        if (at == index && depth == 2 && (s[0] == '(' || s[0] == ',') && !strncmp(s + 1, key, k) && s[k + 1] == '=') {
            s += k + 2;
            int d = 0, i = 0;
            for (; *s && i < n - 1; s++) {
                if (*s == '(') d++;
                if (*s == ')' && --d < 0) break;
                if (*s == ',' && !d) break;
                out[i++] = *s;
            }
            out[i] = 0;
            return;
        }
        if (at > index) return;
    }
}
static void equip(void *me, int slot, const char *name) {
    array *a = field(me, "EquippedItemNames");
    fname f, n;
    if (!a || slot >= a->num) return;
    p_fname(&f, "PawnEquipItem", 1);
    p_fname(&n, name, 1);
    void *fn = p_function(me, f, 0);
    if (!fn) { l_error("power: no PawnEquipItem"); return; }
    char parms[512] = {0};
    uint16_t w[24];
    const char *names[2] = { "EquipItemName", "ReplaceItemName" };
    for (int k = 0; k < 2; k++) {
        int i = 0;
        for (; names[k][i]; i++) w[i] = names[k][i];
        w[i] = 0;
        void *p = p_find(fn, w);
        if (!p) { l_error("power: no parameter %s", names[k]); return; }
        *(fname *)(parms + AT(p, 0x54, int)) = k ? ((fname *)a->data)[slot] : n;
    }
    p_event(me, fn, parms, NULL);
}
// "hero wear": puts on every item of the game, a set at a time. textures.c keeps a picture of what the game assembled.
int ib1_wear;
static int hero_wear;
static int wear(void *me) {
    static const struct { const char *kind; int slot, count; } kinds[4] = { { "Sword", 0, 55 }, { "Shield", 1, 29 }, { "Armor", 2, 9 }, { "Helmet", 3, 42 } };
    static uint64_t next;
    static int step;
    uint64_t t = now_us();
    if (!p_event) {
        p_event = (void *)so_symbol(&so_mod, "_ZN6AActor12ProcessEventEP9UFunctionPvS2_");
        p_function = (void *)so_symbol(&so_mod, "_ZNK7UObject12FindFunctionE5FNamej");
        char now[600];
        whole(me, "EquippedItemNames", now, sizeof(now));
        l_info("wear: at start %s", now);
        next = t + 4000000;
    }
    if (t < next || getb(pc, "bInBossFight")) return 1;
    next = t + 2500000;
    if (step >= 55) { if (step++ == 55) l_info("wear: ALL DONE"); return 1; }
    ib1_wear = ++step;
    for (int k = 0; k < 4; k++) {
        int i = (step - 1) % kinds[k].count + 1;
        if (k == 3 && i > 28 && i < 38) i -= 28; // no such helmets
        char name[32];
        snprintf(name, sizeof(name), "%s_%d", kinds[k].kind, i);
        l_info("wear: step %d %s", step, name);
        equip(me, kinds[k].slot, name);
    }
    return 1;
}
static int power(void *me, void *boss) { // 1: the test player keeps still
    static int round = -1, done_round = -1, phase, marks, spell, tries, cast, h, m, sh, n_spells;
    static uint64_t since, wait, slow; // slow: the game is slowed down, to see the effect on the pictures
    static char status[40], gestures[6000], spells[9000];
    const int rounds = sizeof(pairs) / sizeof(*pairs);
    int *mine = field(me, "Health"), *max = field(me, "HealthMax"), *shield = field(me, "CurrentShieldHealth");
    if (!mine || !max || !shield) return 0;
    if (!p_event) {
        p_event = (void *)so_symbol(&so_mod, "_ZN6AActor12ProcessEventEP9UFunctionPvS2_");
        p_function = (void *)so_symbol(&so_mod, "_ZNK7UObject12FindFunctionE5FNamej");
    }
    uint64_t t = now_us();
    if (!boss) {
        *max = 100000; if (*mine > 0) *mine = 5000;
        if (phase == 3) { phase = 0; done_round = round; }
        if (round < 0) round = done_round = hero_power - 2;
        if (round >= rounds) return 0;
        if (round == done_round && !getb(pc, "bCinematicMode")) {
            if (++round >= rounds) { l_info("power: ALL DONE"); return 0; }
            l_info("power: round %d, equips %s and %s", round, pairs[round][0], pairs[round][1]);
            equip(me, 0, pairs[round][0]);
            equip(me, 4, pairs[round][1]);
            phase = 0; wait = t + 4000000;
        }
        return t < wait;
    }
    if (round < 0 || round >= rounds) { int *x = field(boss, "Health"); if (x && *x > 1) *x = 1; return 0; }
    int *his = field(boss, "Health");
    const char *now = gets_(boss, "ElementalHitStatus");
    if (!phase) {
        phase = 1; marks = 0; since = t; status[0] = 0; h = *his; m = *mine; sh = *shield; power_speed = 1.5f;
        array *map = field(me, "CurMagicSpellsMap");
        n_spells = map ? map->num : 0; spell = tries = 0;
        whole(me, "MagicSpells", spells, sizeof(spells)); whole(me, "MagicGestures", gestures, sizeof(gestures));
        if (!round) for (int i = 0; gestures[i]; i += 900) { l_info("power: signs %.900s", gestures + i); if (strlen(gestures + i) <= 900) break; }
        l_info("power: fight %d with %s: attack type %s, bonus %d, %d spells; enemy %s resists fire %d ice %d elec %d poison %d life %d light %d dark %d", round, pairs[round][0],
               gets_(me, "EAttackType"), geti(me, "EAttackBonus"), n_spells, name_of(boss), getb(boss, "DefenseFireBonus"), getb(boss, "DefenseIceBonus"), getb(boss, "DefenseElecBonus"),
               getb(boss, "DefensePoisonBonus"), getb(boss, "DefenseLifeBonus"), getb(boss, "DefenseLightBonus"), getb(boss, "DefenseDarkBonus"));
    }
    if (strcmp(now, status)) { strcpy(status, now); l_info("power: enemy is marked %s", now); if (strcmp(now, "AET_Random") && strcmp(now, "AET_None") && strcmp(now, "False") && !marks++) slow = t + 5000000; }
    if (*his != h) l_info("power: enemy %+d", *his - h);
    if (*mine != m) l_info("power: hero %+d", *mine - m);
    if (*shield != sh) l_info("power: shield %+d", *shield - sh);
    if (phase == 1) power_speed = t < slow ? 0.15f : 1.5f;
    *max = 100000;
    if (phase < 3 && *his < 3000 && *his > 0) *his = 9000;
    if (*mine < 3000 && *mine > 0) *mine = 5000;
    h = *his; m = *mine; sh = *shield;
    if (phase == 1 && ((marks >= 1 && t - since > 9000000) || t - since > 50000000)) { l_info("power: sword part over, %d marks", marks); phase = 2; since = t; cast = geti(me, "TotalMagicSpellCount"); }
    if (phase == 2) {
        power_speed = t < slow ? 0.2f : 1;
        array *map = field(me, "CurMagicSpellsMap");
        int count = geti(me, "TotalMagicSpellCount");
        if (count > cast) { cast = count; l_info("power: SPELL %d WORKED after %d tries", spell, tries); spell++; tries = 0; wait = t + 13000000; slow = t + 10000000; }
        if (t < wait) return 1;
        if (tries > 9) { l_info("power: SPELL %d NOT CAST", spell); spell++; tries = 0; }
        if (spell >= n_spells || !map || spell >= map->num) { phase = 3; *his = 1; h = 1; since = t; l_info("power: spells over"); return 0; }
        const char *mode_now = name_of(state_node(me));
        float *level = field(me, "CurrentMagicLevel");
        if (level) *level = 1;
        if (strcmp(mode_now, "MagicMode")) {
            if (!strcmp(name_of(state_node(boss)), "DoAttackActionAnim")) return 0; // parries the blow first
            if (tap(910, 48)) { tries++; wait = t + 350000; }
            return 1;
        }
        char tag[64], sign[120], other[64], what[64];
        int which = ((int *)map->data)[spell];
        part(spells, which, "GestureTag", tag, sizeof(tag)); part(spells, which, "MagicSpellTag", what, sizeof(what));
        sign[0] = 0;
        for (int i = 0; i < 24; i++) { part(gestures, i, "GestureTag", other, sizeof(other)); if (tag[0] && !strcmp(other, tag)) { part(gestures, i, "Signature", sign, sizeof(sign)); break; } }
        if (busy()) return 1;
        float x[14] = {0}, y[14] = {0}, lx = 0, ly = 0, hx = 0, hy = 0;
        int n = 1;
        static const float dx[8] = { 1, .7f, 0, -.7f, -1, -.7f, 0, .7f }, dy[8] = { 0, -.7f, -1, -.7f, 0, .7f, 1, .7f };
        for (const char *c = sign; *c && n < 14; c++) if (*c >= '0' && *c <= '7') { x[n] = x[n - 1] + dx[*c - '0']; y[n] = y[n - 1] + dy[*c - '0']; n++; }
        for (int i = 0; i < n; i++) { if (x[i] < lx) lx = x[i]; if (x[i] > hx) hx = x[i]; if (y[i] < ly) ly = y[i]; if (y[i] > hy) hy = y[i]; }
        float size = 300 / (hy - ly > hx - lx ? hy - ly : hx - lx);
        if (size > 170) size = 170;
        if (n < 2) { l_error("power: no sign for %s (%s)", what, tag); spell++; return 1; }
        if (gesture(480, 270, 480, 270, 130 * (n - 1))) {
            for (int i = 0; i < n; i++) { g_path[i][0] = 480 + (x[i] - (lx + hx) / 2) * size; g_path[i][1] = 290 + (y[i] - (ly + hy) / 2) * size; }
            g_points = n;
            l_info("power: draws %s, sign %s %s, try %d", what, tag, sign, tries);
            wait = t + 130000 * (n - 1) + 900000;
        }
        return 1;
    }
    if (phase == 3) power_speed = 3;
    return 0;
}
#endif

static void think(void) {
    static uint64_t scan;
    static char last[300];
    uint64_t t = now_us();
    int same = pc_alive();
    if (!same || (t - scan > 700000 && !getb(pc, "bInBossFight"))) {
        if (t - scan < 300000) { if (!same) pc = NULL; return; }
        scan = t;
        rescan();
    }
    if (!pc) return;
    void *in = geto(pc, "PlayerInput"), *me = geto(pc, "Pawn"), *boss = geto(pc, "CurrentBoss");
    array *stack = in ? field(in, "MobileMenuStack") : NULL;
    // Info banners (boss level, potion) sit in the menu stack but block nothing.
    void *top = NULL, *banner = NULL;
    for (int i = 0; stack && i < stack->num && !top; i++) {
        if (strstr(class_of(stack->data[i]), "InfoPopup")) banner = stack->data[i];
        else top = stack->data[i];
    }
    int fighting = getb(pc, "bInBossFight");
    char line[300];
    snprintf(line, sizeof(line), "map %s fight=%d cine=%d menus=%d top=%s banner=%s boss=%s me=%s gold=%d level=%d xp=%d fights=%d actors=%d", gets_(me && prop(me, "MapSaveName") ? me : NULL, "MapSaveName"),
             fighting, getb(pc, "bCinematicMode"), stack ? stack->num : 0, class_of(top), class_of(banner), class_of(boss), class_of(me),
             me ? geti(me, "CurrentGold") : 0, me ? geti(me, "PawnLevel") : 0, me ? geti(me, "CurrentXP") : 0, me ? geti(me, "FightFinishedCount") : 0, n_actors);
    if (strcmp(line, last)) { strcpy(last, line); l_info("bot: %s", line); }
#ifdef TEST_HERO
    if (hero_wear && me && prop(me, "GodKingDefeated") && !getb(pc, "bCinematicMode") && wear(me)) return;
    if (hero && me && prop(me, "GodKingDefeated")) help_hero(me, fighting ? boss : NULL);
#endif
#ifdef TEST_HERO
    if (hero_power && me && prop(me, "GodKingDefeated") && !paused && power(me, fighting ? boss : NULL)) return;
#endif
#ifdef TEST_HERO
    if (hero_buttons && press_buttons(top)) return;
#endif
    if (remote() || paused) return;
    int lesson = top && !strcmp(class_of(top), "SwordTutorialPopup");
    if (lesson) { // a lesson with visible buttons is an ordinary page to turn
        array *obj = field(top, "MenuObjects");
        for (int i = 0; obj && i < obj->num; i++)
            if (obj->data[i] && is_button(class_of(obj->data[i])) && getb(obj->data[i], "bIsActive") && !getb(obj->data[i], "bIsHidden")) lesson = 0;
    }
    if (lesson && fighting) tutorial(top);
    else if (lesson) { explore(banner); menu(top); } // "look around", "tap treasures"
    else if (top) menu(top);
    else if (fighting && boss && me) fight(boss, me);
    else explore(banner);
}

#endif
// What is on screen, for the buttons (controls.c).
static int context(void) {
    static uint64_t scan;
    if (!pc_alive()) {
        pc = NULL;
        if (now_us() - scan < 1000000) return CTX_NONE;
        scan = now_us();
        rescan();
        if (!pc) return CTX_NONE;
    }
    void *in = geto(pc, "PlayerInput"), *top = NULL;
    array *stack = in ? field(in, "MobileMenuStack") : NULL;
    for (int i = 0; stack && i < stack->num && !top; i++)
        if (stack->data[i] && !strstr(class_of(stack->data[i]), "InfoPopup")) top = stack->data[i];
    int fighting = getb(pc, "bInBossFight");
    const char *kind_of_menu = top ? class_of(top) : "";
    // The arrow has its own life: it is also there after a won fight and over the hero's death, outside "cinematic mode".
    void *hud = geto(pc, "myHUD"), *arrow = hud ? geto(hud, "FastForwardBttn") : NULL;
    ib1_arrow = arrow && !getb(arrow, "bIsInvisible") && !getb(hud, "bFastForwardDisabled");
    if (ib1_arrow && (!top || !strcmp(kind_of_menu, "SwordFinalDeathScene") || !strcmp(kind_of_menu, "SwordRewardsScene"))) return CTX_CINE;
    ib1_scene = !strcmp(kind_of_menu, "SwordUserOptionsScene") ? SCENE_OPTIONS : !strcmp(kind_of_menu, "SwordPauseMenuScene") ? SCENE_PAUSE :
                !strcmp(kind_of_menu, "SwordBattleResultsScene") ? SCENE_RESULTS : SCENE_OTHER;
    if (top && !(fighting && !strcmp(kind_of_menu, "SwordTutorialPopup"))) return CTX_MENU;
    if (getb(pc, "bCinematicMode")) return CTX_CINE;
    if (!fighting) return CTX_EXPLORE;
    const char *state = name_of(state_node(geto(pc, "Pawn")));
    return !strcmp(state, "SwordClashMode") ? CTX_CLASH : !strcmp(state, "MagicMode") ? CTX_MAGIC : CTX_FIGHT;
}

// The words spoken by the characters came out too low, their second line cut by the edge of the screen: a tenth higher.
static void (*p_subtitles)(void *, void *, int *);
static so_hook h_subtitles;
static void subtitles(void *self, void *canvas, int *region) {
    int r[4] = { region[0], region[1], region[2], region[3] }; // left, top, right, bottom
    r[3] -= (r[3] - r[1]) / 9;
    memcpy((void *)h_subtitles.addr, h_subtitles.orig_instr, 8);
    kuKernelFlushCaches((void *)h_subtitles.addr, 8);
    p_subtitles(self, canvas, r);
    memcpy((void *)h_subtitles.addr, h_subtitles.patch_instr, 8);
    kuKernelFlushCaches((void *)h_subtitles.addr, 8);
}

// Each change of equipment leaves the former clothes in memory: the game clears them
// when the place changes, or after 100 minutes. After a good many, no room was left.
// Asked here once the changes are over, never in a fight; done by the engine itself.
static void (*p_clear)(void *, unsigned);
static void clear_clothes(int context) {
    extern unsigned ib1_assembled; // gear.c
    static unsigned seen, cleared;
    static uint64_t since;
    unsigned n = __atomic_load_n(&ib1_assembled, __ATOMIC_ACQUIRE);
    if (n != seen) { seen = n; since = sceKernelGetProcessTimeWide(); }
    if (n - cleared < 6 || context == CTX_FIGHT || context == CTX_CLASH || context == CTX_MAGIC || context == CTX_NONE) return;
    if (n - cleared < 24 && sceKernelGetProcessTimeWide() - since < 1200000) return;
    void *world = geto(pc, "WorldInfo");
    if (!p_clear || !world) return;
    cleared = n;
    p_clear(world, 0);
    l_info("clothes: %u pictures made, the engine is asked to clear the old ones", n);
}

static void tick(void *self, float dt) {
    memcpy((void *)h_tick.addr, h_tick.orig_instr, 8);
    kuKernelFlushCaches((void *)h_tick.addr, 8);
    p_tick(self, dt);
    memcpy((void *)h_tick.addr, h_tick.patch_instr, 8);
    kuKernelFlushCaches((void *)h_tick.addr, 8);
    static int n;
    if (++n <= 60) return;
    int c = context();
    clear_clothes(c);
    if (c != ib1_context) { ib1_context = c; l_info("button: context %d", c); }
#ifndef IB1_FINAL
    static int arrow = -1;
    if (arrow != ib1_arrow) { arrow = ib1_arrow; l_info("button: arrow %d, context %d, speed %.0f", arrow, c, getf(geto(pc, "WorldInfo"), "TimeDilation")); }
#endif
    if (c != CTX_MENU) ib1_scene = SCENE_OTHER;
#ifndef IB1_FINAL
    if (mode) think();
#endif
}

void bot_init(void) {
    controls_init();
#ifndef IB1_FINAL
    char b[32] = {0};
    SceUID f = sceIoOpen(DATA_PATH "bot.txt", SCE_O_RDONLY, 0);
    if (f >= 0) { sceIoRead(f, b, sizeof(b) - 1); sceIoClose(f); }
#endif
    p_tick = (void *)so_symbol(&so_mod, "_ZN19UGameViewportClient4TickEf");
    p_tostring = (void *)so_symbol(&so_mod, "_ZNK5FName8ToStringER7FString");
    p_export = (void *)so_symbol(&so_mod, "_ZNK9UProperty10ExportTextEiR7FStringPKhS3_P7UObjecti");
    p_find = (void *)so_symbol(&so_mod, "_Z9FindFieldI9UPropertyEPT_P7UStructPKw");
    p_free = (void *)so_symbol(&so_mod, "_Z7appFreePv");
    p_fname = (void *)so_symbol(&so_mod, "_ZN5FNameC1EPKc9EFindName");
    objects = (void *)so_symbol(&so_mod, "_ZN7UObject11GObjObjectsE");
#ifndef IB1_FINAL
    gpu_wait = (void *)so_symbol(&so_mod, "GAndroidLowLatency");
#endif
    if (!p_tick || !p_tostring || !p_export || !p_find || !p_free || !p_fname || !objects) { l_error("bot: engine symbols missing"); return; }
#ifndef IB1_FINAL
    human = strstr(b, "human") != NULL;
#ifdef TEST_HERO
    hero = strstr(b, "hero") != NULL;
    hero_key = strstr(b, "key") != NULL;
    hero_buttons = strstr(b, "buttons") != NULL;
    hero_wear = strstr(b, "wear") != NULL;
    const char *pw = strstr(b, "power"); // "power5" starts at the sixth pair
    hero_power = pw ? 1 + atoi(pw + 5) : 0;
    if (hero) sscanf(strstr(b, "hero") + 4, "%f %f", &hero_walk, &hero_fight);
#endif
    mode = f < 0 ? 0 : strncmp(b, "play", 4) ? 1 : 2;
#endif
    h_tick = hook_addr((uintptr_t)p_tick, (uintptr_t)tick);
    p_clear = (void *)so_symbol(&so_mod, "_ZN10AWorldInfo22ForceGarbageCollectionEj");
    p_subtitles = (void *)so_symbol(&so_mod, "_ZN16FSubtitleManager16DisplaySubtitlesEP7FCanvasR8FIntRect");
    if (p_subtitles) h_subtitles = hook_addr((uintptr_t)p_subtitles, (uintptr_t)subtitles);
    extern const uint16_t *(*ib1_game_language)(void); // keymenu.c
    ib1_game_language = (void *)so_symbol(&so_mod, "_ZN7UObject11GetLanguageEv");
#ifndef IB1_FINAL
    if (mode) l_info("bot: TEST MODE, %s", mode == 2 ? human ? "playing like a normal player" : "playing through virtual touches" : "watching only");
#endif
}
