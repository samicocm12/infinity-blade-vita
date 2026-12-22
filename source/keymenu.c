// The "Controls" menu: a drawing of the console with what each button does, and a
// list to choose something else. It is opened by a button added to the game's own
// options screen. It is drawn by the processor straight into the finished picture,
// just before it is shown: the game's graphics state is never touched.
#include <malloc.h>
#include <math.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "controls.h"
#include "utils/logger.h"

#define W 960
#define H 544
#define RGB(r, g, b) ((uint32_t)(r) | (uint32_t)(g) << 8 | (uint32_t)(b) << 16 | 0xff000000u)

extern char ib1_lang[3];
static int french(void) { return !strcmp(ib1_lang, "fr"); }
#define T(en, fr) (french() ? fr : en)

// ---- drawing, into "px"
static uint32_t *px;
static int pw, ph; // its size

static void dot(int x, int y, uint32_t c, float a) {
    if (a <= 0 || x < 0 || y < 0 || x >= pw || y >= ph) return;
    uint32_t *p = &px[y * pw + x], o = *p;
    int k = a >= 1 ? 256 : (int)(a * 256);
    uint32_t rb = ((o & 0xff00ff) * (256 - k) + (c & 0xff00ff) * k) >> 8 & 0xff00ff;
    uint32_t g = ((o & 0xff00) * (256 - k) + (c & 0xff00) * k) >> 8 & 0xff00;
    *p = rb | g | 0xff000000u;
}
static uint32_t mix(uint32_t a, uint32_t b, float k) {
    int r = 0;
    for (int s = 0; s < 24; s += 8) r |= (int)((a >> s & 255) * (1 - k) + (b >> s & 255) * k) << s;
    return r | 0xff000000u;
}
// Rounded box: filled from colour a (top) to b (bottom), or only its edge when line > 0.
static void box(float x, float y, float w, float h, float r, uint32_t a, uint32_t b, float line, float alpha) {
    float cx = x + w / 2, cy = y + h / 2;
    for (int j = (int)y - 1; j <= (int)(y + h) + 1; j++) {
        uint32_t c = mix(a, b, h > 0 ? fminf(1, fmaxf(0, (j - y) / h)) : 0);
        for (int i = (int)x - 1; i <= (int)(x + w) + 1; i++) {
            float qx = fabsf(i + 0.5f - cx) - w / 2 + r, qy = fabsf(j + 0.5f - cy) - h / 2 + r;
            float mx = fmaxf(qx, 0), my = fmaxf(qy, 0);
            float d = sqrtf(mx * mx + my * my) + fminf(fmaxf(qx, qy), 0) - r;
            if (line > 0) d = fabsf(d + line / 2) - line / 2;
            dot(i, j, c, fminf(1, 0.5f - d) * alpha);
        }
    }
}
static void disc(float x, float y, float r, uint32_t a, uint32_t b) { box(x - r, y - r, 2 * r, 2 * r, r, a, b, 0, 1); }
static void ring(float x, float y, float r, float line, uint32_t c) { box(x - r, y - r, 2 * r, 2 * r, r, c, c, line, 1); }
static void line(float x0, float y0, float x1, float y1, float t, uint32_t c, float alpha) {
    float dx = x1 - x0, dy = y1 - y0, n = dx * dx + dy * dy;
    for (int j = (int)(fminf(y0, y1) - t) - 1; j <= (int)(fmaxf(y0, y1) + t) + 1; j++)
        for (int i = (int)(fminf(x0, x1) - t) - 1; i <= (int)(fmaxf(x0, x1) + t) + 1; i++) {
            float ax = i + 0.5f - x0, ay = j + 0.5f - y0, k = n > 0 ? fminf(1, fmaxf(0, (ax * dx + ay * dy) / n)) : 0;
            ax -= dx * k; ay -= dy * k;
            dot(i, j, c, fminf(1, 0.5f + t / 2 - sqrtf(ax * ax + ay * ay)) * alpha);
        }
}
static void arrow(float x, float y, float s, int dir, uint32_t c) { // 0 up, 1 right, 2 down, 3 left
    static const int vx[4] = { 0, 1, 0, -1 }, vy[4] = { -1, 0, 1, 0 };
    for (float k = 0; k <= 1; k += 0.5f / s) {
        float along = s * (0.7f - 1.4f * k), half = s * 0.85f * k;
        line(x + vx[dir] * along - vy[dir] * half, y + vy[dir] * along + vx[dir] * half,
             x + vx[dir] * along + vy[dir] * half, y + vy[dir] * along - vx[dir] * half, 1, c, 1);
    }
}

// ---- letters (assets/menufont.bin)
__asm__(".section .rodata\n.balign 4\nmenufont:\n.incbin \"" ASSETS "/menufont.bin\"\n.previous\n");
extern const uint8_t menufont[];
#define U16(p) (*(const uint16_t *)(p))
enum { SMALL, MEDIUM, BIG };
static const uint8_t *glyph(int size, unsigned code, int *height) {
    int n = U16(menufont + 6), i = 0;
    const uint8_t *codes = menufont + 8, *t = codes + 2 * n + size * (4 + 8 * n);
    *height = U16(t);
    while (i < n && U16(codes + 2 * i) != code) i++;
    if (i == n) i = '?' - 32;
    return t + 4 + 8 * i;
}
static unsigned next_char(const char **s) {
    const uint8_t *p = (const uint8_t *)*s;
    unsigned c = *p++;
    if (c >= 0xe0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
    else if (c >= 0xc0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63); p++; }
    *s = (const char *)p;
    return c;
}
static float width_of(int size, const char *s) {
    int h;
    float w = 0;
    while (*s) w += U16(glyph(size, next_char(&s), &h) + 2) / 16.f;
    return w;
}
// align: 0 from x, 1 around x. Too long for "room": smaller letters.
static void text(float x, float y, int size, int align, float room, uint32_t c, const char *s) {
    while (room > 0 && size > SMALL && width_of(size, s) > room) size--;
    int h, n = U16(menufont + 6);
    if (align) x -= width_of(size, s) / 2;
    glyph(size, 32, &h);
    y -= h / 2;
    const uint8_t *cover = menufont + 8 + 2 * n + 3 * (4 + 8 * n);
    while (*s) {
        const uint8_t *g = glyph(size, next_char(&s), &h), *b = cover + *(const uint32_t *)(g + 4);
        for (int j = 0; j < h; j++)
            for (int i = 0; i < g[0]; i++)
                if (b[j * g[0] + i]) dot((int)(x + 0.5f) + (int8_t)g[1] + i, (int)y + j, c, b[j * g[0] + i] / 255.f);
        x += U16(g + 2) / 16.f;
    }
}

// ---- words
static const char *action_text(int set, int a) {
    switch (a) {
        case A_LEFT: return T("Strike left", "Coup à gauche");
        case A_RIGHT: return T("Strike right", "Coup à droite");
        case A_UP: return T("Strike up", "Coup vers le haut");
        case A_DOWN: return T("Strike down", "Coup vers le bas");
        case A_UP_LEFT: return T("Strike up left", "Coup haut gauche");
        case A_UP_RIGHT: return T("Strike up right", "Coup haut droite");
        case A_DOWN_LEFT: return T("Strike down left", "Coup bas gauche");
        case A_DOWN_RIGHT: return T("Strike down right", "Coup bas droite");
        case A_DODGE_LEFT: return T("Dodge left", "Esquive gauche");
        case A_DODGE_RIGHT: return T("Dodge right", "Esquive droite");
        case A_SHIELD: return T("Shield (hold)", "Bouclier (tenir)");
        case A_SUPER: return T("Super attack", "Super attaque");
        case A_MAGIC: return T("Magic", "Magie");
        case A_INFO: return T("Enemy details", "Infos ennemi");
        case A_PAUSE: return set == SET_WORLD ? T("Pause / skip", "Pause / passer") : "Pause";
        case A_SKIP: return T("Skip scene (hold)", "Passer (tenir)");
        case A_LOOK_LEFT: return T("Look left", "Regarder à gauche");
        case A_LOOK_RIGHT: return T("Look right", "Regarder à droite");
        case A_LOOK_UP: return T("Look up", "Regarder en haut");
        case A_LOOK_DOWN: return T("Look down", "Regarder en bas");
        case A_STRIKES: return T("Strikes, 12 ways", "Coups, 12 directions");
        case A_CAMERA: return T("Camera", "Caméra");
    }
    return T("Nothing", "Aucune");
}

// ---- the page: where things are
typedef struct { short x, y, w, h; } area;
enum { I_TAB0 = N_BUTTONS, I_TAB1, I_RESET, I_ONOFF, I_CLOSE, N_ITEMS };
#define LX 14
#define RX 736
#define LW 210
static const area items[N_ITEMS] = {
    [B_L] = { LX, 84, LW, 40 }, [B_UP] = { LX, 131, LW, 40 }, [B_LEFT] = { LX, 178, LW, 40 }, [B_RIGHT] = { LX, 225, LW, 40 },
    [B_DOWN] = { LX, 272, LW, 40 }, [B_LSTICK] = { LX, 319, LW, 40 },
    [B_R] = { RX, 84, LW, 40 }, [B_TRIANGLE] = { RX, 131, LW, 40 }, [B_SQUARE] = { RX, 178, LW, 40 }, [B_CIRCLE] = { RX, 225, LW, 40 },
    [B_CROSS] = { RX, 272, LW, 40 }, [B_RSTICK] = { RX, 319, LW, 40 },
    [B_SELECT] = { 264, 384, LW, 40 }, [B_START] = { 486, 384, LW, 40 },
    [I_TAB0] = { 262, 52, 214, 36 }, [I_TAB1] = { 484, 52, 214, 36 },
    [I_RESET] = { 64, 478, 260, 46 }, [I_ONOFF] = { 350, 478, 260, 46 }, [I_CLOSE] = { 636, 478, 260, 46 },
};
// The controls themselves, on the drawing.
static const short spot[N_BUTTONS][2] = {
    [B_TRIANGLE] = { 679, 186 }, [B_CIRCLE] = { 700, 208 }, [B_CROSS] = { 679, 228 }, [B_SQUARE] = { 657, 208 },
    [B_UP] = { 281, 188 }, [B_RIGHT] = { 301, 208 }, [B_DOWN] = { 281, 229 }, [B_LEFT] = { 260, 208 },
    [B_L] = { 296, 148 }, [B_R] = { 664, 148 }, [B_SELECT] = { 658, 309 }, [B_START] = { 684, 309 },
    [B_LSTICK] = { 294, 266 }, [B_RSTICK] = { 666, 266 },
};
static const uint32_t BLUE = RGB(40, 120, 255), WHITE = RGB(240, 240, 240), GREY = RGB(150, 150, 155), GOLD = RGB(255, 190, 60);

static int opened, set, picked = B_CROSS, choosing = -1, n_choices, choice_at;
static uint8_t choices[N_ACTIONS];
static uint32_t *pages[2];
static uint32_t *volatile shown; // the finished page, for the display thread
static uint32_t *entry;          // the button added to the options screen
static volatile int entry_shown;
#define EX 604
#define EY 5
#define EW 240
#define EH 44

static area choice_area(int i) { return (area){ 150 + (i % 3) * 224, 128 + (i / 3) * 50, 212, 42 }; }

// The sign printed on a button.
static void sign(int b, float x, float y, float s) {
    const uint32_t c = WHITE;
    static const uint32_t face[4] = { RGB(90, 210, 170), RGB(240, 100, 100), RGB(120, 165, 245), RGB(230, 140, 200) };
    if (b <= B_SQUARE) {
        disc(x, y, s, RGB(52, 52, 56), RGB(22, 22, 24));
        ring(x, y, s, 1, RGB(100, 100, 105));
        float k = s * 0.5f, t = s > 10 ? 2 : 1.6f;
        uint32_t f = face[b];
        if (b == B_TRIANGLE) { line(x, y - k, x + k, y + k * 0.7f, t, f, 1); line(x + k, y + k * 0.7f, x - k, y + k * 0.7f, t, f, 1); line(x - k, y + k * 0.7f, x, y - k, t, f, 1); }
        else if (b == B_CIRCLE) ring(x, y, k + 1, t, f);
        else if (b == B_CROSS) { line(x - k * 0.8f, y - k * 0.8f, x + k * 0.8f, y + k * 0.8f, t, f, 1); line(x + k * 0.8f, y - k * 0.8f, x - k * 0.8f, y + k * 0.8f, t, f, 1); }
        else box(x - k * 0.85f, y - k * 0.85f, k * 1.7f, k * 1.7f, 0.5f, f, f, t, 1);
    } else if (b <= B_LEFT) {
        box(x - s * 0.85f, y - s * 0.85f, s * 1.7f, s * 1.7f, 4, RGB(62, 62, 66), RGB(28, 28, 30), 0, 1);
        arrow(x, y, s * 0.5f, b - B_UP, c);
    } else if (b <= B_R) {
        box(x - s * 1.1f, y - s * 0.7f, s * 2.2f, s * 1.4f, 6, RGB(74, 74, 80), RGB(34, 34, 36), 0, 1);
        if (s > 10) text(x, y, SMALL, 1, 0, c, b == B_L ? "L" : "R");
    } else if (b <= B_START) {
        box(x - s * 1.2f, y - s * 0.45f, s * 2.4f, s * 0.9f, s * 0.45f, RGB(74, 74, 80), RGB(34, 34, 36), 0, 1);
    } else {
        disc(x, y, s, RGB(30, 30, 32), RGB(60, 60, 64));
        disc(x, y, s * 0.72f, RGB(88, 88, 92), RGB(40, 40, 43));
        ring(x, y, s, 1, RGB(110, 110, 115));
    }
}

static void row(const area *a, int lit, uint32_t top, uint32_t bottom) {
    box(a->x, a->y, a->w, a->h, 5, lit ? RGB(30, 90, 215) : top, lit ? RGB(8, 38, 120) : bottom, 0, 1);
    box(a->x, a->y, a->w, a->h, 5, lit ? RGB(150, 195, 255) : RGB(96, 96, 100), lit ? RGB(60, 120, 230) : RGB(48, 48, 50), lit ? 2 : 1, 1);
}
static void backdrop(void) {
    for (int y = 0; y < ph; y++)
        for (int x = 0; x < pw; x++) px[y * pw + x] = x % 9 == 0 || y % 9 == 0 ? RGB(8, 8, 9) : RGB(20, 20, 22);
}

// The console, seen from the front (assets/vita.bin, made by assets/vita-image.ps1).
__asm__(".section .rodata\n.balign 4\nvita_bin:\n.incbin \"" ASSETS "/vita.bin\"\nvita_end:\n.previous\n");
extern const uint8_t vita_bin[], vita_end[];
#define VX 234
#define VY 133
#define VW 492
#define VH 222
static uint32_t *vita; // unpacked while the menu is open

static void unpack_vita(void) {
    z_stream z = { 0 };
    vita = malloc(VW * VH * 4);
    if (!vita) return;
    z.next_in = (uint8_t *)vita_bin; z.avail_in = vita_end - vita_bin;
    z.next_out = (uint8_t *)vita; z.avail_out = VW * VH * 4;
    int r = inflateInit2(&z, -15) == Z_OK ? inflate(&z, Z_FINISH) : Z_DATA_ERROR;
    inflateEnd(&z);
    if (r != Z_STREAM_END || z.avail_out) { l_warn("controls menu: picture not read"); memset(vita, 0, VW * VH * 4); }
}

static void console(void) {
    if (vita)
        for (int j = 0; j < VH; j++)
            for (int i = 0; i < VW; i++) dot(VX + i, VY + j, vita[j * VW + i], (vita[j * VW + i] >> 24) / 255.f);
    text(480, 212, MEDIUM, 1, 280, WHITE, set == SET_FIGHT ? T("IN A FIGHT", "EN COMBAT") : T("EXPLORING", "HORS COMBAT"));
    text(480, 242, SMALL, 1, 280, GREY, T("The touch screen", "L'écran tactile"));
    text(480, 262, SMALL, 1, 280, GREY, T("always works too", "marche toujours aussi"));
    if (picked >= N_BUTTONS) return;
    float r = picked >= B_LSTICK ? 23 : picked <= B_SQUARE ? 12 : 0;
    if (r) ring(spot[picked][0], spot[picked][1], r, 2, GOLD);
}
static void draw_page(void) {
    backdrop();
    text(480, 26, BIG, 1, 0, WHITE, T("CONTROLS", "COMMANDES"));
    for (int i = 0; i < N_SETS; i++) {
        const area *a = &items[I_TAB0 + i];
        box(a->x, a->y, a->w, a->h, 5, i == set ? RGB(60, 130, 255) : RGB(44, 44, 47), i == set ? RGB(10, 50, 160) : RGB(24, 24, 26), 0, 1);
        if (picked == I_TAB0 + i) box(a->x, a->y, a->w, a->h, 5, WHITE, WHITE, 2, 1);
        text(a->x + a->w / 2, a->y + a->h / 2, MEDIUM, 1, a->w - 16, i == set ? WHITE : GREY, i ? T("EXPLORING", "HORS COMBAT") : T("IN A FIGHT", "EN COMBAT"));
    }
    console();
    for (int b = 0; b < N_BUTTONS; b++) { // from each label to its control
        const area *a = &items[b];
        int lit = b == picked;
        float x0 = a->x < 200 ? a->x + a->w : a->x > 700 ? a->x : a->x + a->w / 2, y0 = b == B_SELECT || b == B_START ? a->y : a->y + a->h / 2;
        float x1 = spot[b][0], y1 = spot[b][1];
        uint32_t c = lit ? GOLD : RGB(120, 150, 200);
        if (lit && (b <= B_SQUARE || b >= B_LSTICK)) { // stop at the ring
            float dx = x0 - x1, dy = y0 - y1, k = (b >= B_LSTICK ? 23 : 12) / sqrtf(dx * dx + dy * dy);
            x1 += dx * k; y1 += dy * k;
        }
        line(x0, y0, x1, y1, lit ? 2.5f : 1.2f, c, lit ? 1 : 0.55f);
        if (!lit || (b > B_SQUARE && b < B_LSTICK)) disc(x1, y1, lit ? 4 : 2, c, c);
    }
    for (int b = 0; b < N_BUTTONS; b++) {
        const area *a = &items[b];
        int act = ib1_keys[set][b];
        row(a, b == picked, RGB(62, 62, 66), RGB(36, 36, 39));
        int wide = b == B_SELECT || b == B_START; // these carry their name
        if (!wide) sign(b, a->x + 22, a->y + a->h / 2, 14);
        const char *what = action_text(set, act);
        char both[64];
        if (wide) { snprintf(both, sizeof(both), "%s : %s", b == B_SELECT ? "SELECT" : "START", what); what = both; }
        text(wide ? a->x + a->w / 2 : a->x + 44, a->y + a->h / 2, MEDIUM, wide, wide ? a->w - 16 : a->w - 50, !ib1_buttons_on || act == A_NONE ? GREY : WHITE, what);
    }
    text(480, 450, SMALL, 1, 0, GREY, ib1_buttons_on ? T("Touch a control to change it, or use the arrows and X", "Touche une commande pour la changer, ou utilise les flèches et X")
                                                     : T("The buttons are off: only the touch screen is used", "Les boutons sont coupés : seul l'écran tactile sert"));
    for (int i = I_RESET; i <= I_CLOSE; i++) {
        row(&items[i], i == picked, RGB(62, 62, 66), RGB(30, 30, 33));
        text(items[i].x + items[i].w / 2, items[i].y + items[i].h / 2, MEDIUM, 1, items[i].w - 12, WHITE,
             i == I_RESET ? T("DEFAULTS", "PAR DÉFAUT") : i == I_CLOSE ? T("BACK", "RETOUR") : ib1_buttons_on ? T("BUTTONS: ON", "BOUTONS : OUI") : T("BUTTONS: OFF", "BOUTONS : NON"));
    }
    if (choosing < 0) return;
    for (int i = 0; i < W * H; i++) px[i] = (px[i] >> 2 & 0x3f3f3f) | 0xff000000u;
    int rows = (n_choices + 2) / 3;
    box(130, 62, 700, 78 + rows * 50, 8, RGB(40, 40, 43), RGB(22, 22, 24), 0, 1);
    box(130, 62, 700, 78 + rows * 50, 8, RGB(120, 120, 126), RGB(60, 60, 64), 2, 1);
    sign(choosing, 168, 94, 15);
    static const char *const en[] = { "TRIANGLE", "CIRCLE", "CROSS", "SQUARE", "UP", "RIGHT", "DOWN", "LEFT", "L", "R", "SELECT", "START", "LEFT STICK", "RIGHT STICK" };
    static const char *const fr[] = { "TRIANGLE", "ROND", "CROIX", "CARRÉ", "HAUT", "DROITE", "BAS", "GAUCHE", "L", "R", "SELECT", "START", "STICK GAUCHE", "STICK DROIT" };
    char title[80];
    snprintf(title, sizeof(title), T("%s: choose what it does", "%s : choisis son action"), french() ? fr[choosing] : en[choosing]);
    text(200, 94, MEDIUM, 0, 600, WHITE, title);
    for (int i = 0; i < n_choices; i++) {
        area a = choice_area(i);
        row(&a, i == choice_at, RGB(66, 66, 70), RGB(38, 38, 41));
        int now = ib1_keys[set][choosing] == choices[i];
        text(a.x + a.w / 2, a.y + a.h / 2, MEDIUM, 1, a.w - 12, now ? GOLD : WHITE, action_text(set, choices[i]));
    }
}

static void draw(void) {
    static int back;
    for (int i = 0; i < 2; i++)
        if (!pages[i] && !(pages[i] = memalign(64, W * H * 4))) { l_warn("controls menu: no memory"); opened = 0; return; }
    if (!vita) unpack_vita();
    px = pages[back ^= 1]; pw = W; ph = H;
    draw_page();
    shown = px;
}
static void draw_entry(void) {
    entry = malloc(EW * EH * 4);
    if (!entry) return;
    px = entry; pw = EW; ph = EH;
    memset(px, 0, EW * EH * 4); // alpha 0: left as it is
    box(0, 0, EW, EH, 5, RGB(130, 130, 135), RGB(70, 70, 74), 0, 1);
    box(3, 3, EW - 6, EH - 6, 4, RGB(40, 110, 240), RGB(4, 30, 120), 0, 1);
    box(3, 3, EW - 6, (EH - 6) / 2, 4, RGB(90, 150, 255), RGB(40, 100, 225), 0, 0.6f);
    text(EW / 2, EH / 2, MEDIUM, 1, EW - 16, WHITE, T("CONTROLS", "COMMANDES"));
}

// ---- using it
static int inside(const area *a, float x, float y) { return x >= a->x && x < a->x + a->w && y >= a->y && y < a->y + a->h; }

static void choose(int b) {
    choosing = b;
    n_choices = choice_at = 0;
    for (int a = 0; a < N_ACTIONS; a++)
        if (controls_allowed(set, b, a)) { if (a == ib1_keys[set][b]) choice_at = n_choices; choices[n_choices++] = a; }
}
static void activate(int i) {
    picked = i;
    if (i < N_BUTTONS) choose(i);
    else if (i <= I_TAB1) set = i - I_TAB0;
    else if (i == I_CLOSE) { opened = 0; l_info("controls menu: closed"); }
    else {
        if (i == I_RESET) controls_defaults(); else ib1_buttons_on = !ib1_buttons_on;
        controls_save();
    }
}
static void take(int i) {
    ib1_keys[set][choosing] = choices[i];
    l_info("controls menu: set %d, button %d does %d", set, choosing, choices[i]);
    choosing = -1;
    controls_save();
}
// The nearest thing in a direction, for the arrows.
static int towards(int from, int n, int dx, int dy) {
    area f = choosing < 0 ? items[from] : choice_area(from);
    int best = from;
    float least = 1e9f;
    for (int i = 0; i < n; i++) {
        area a = choosing < 0 ? items[i] : choice_area(i);
        float x = a.x + a.w / 2 - f.x - f.w / 2, y = a.y + a.h / 2 - f.y - f.h / 2;
        float ahead = x * dx + y * dy, aside = fabsf(x * dy) + fabsf(y * dx);
        if (i == from || ahead < 8) continue;
        if (ahead + 2 * aside < least) { least = ahead + 2 * aside; best = i; }
    }
    return best;
}

static int pad(void) { // 1 when something changed
    static unsigned old = ~0u;
    static uint64_t since;
    SceCtrlData c;
    if (sceCtrlPeekBufferPositiveExt2(0, &c, 1) < 1) return 0;
    unsigned b = c.buttons | ib1_test_buttons;
    if (c.lx < 50) b |= SCE_CTRL_LEFT;
    if (c.lx > 205) b |= SCE_CTRL_RIGHT;
    if (c.ly < 50) b |= SCE_CTRL_UP;
    if (c.ly > 205) b |= SCE_CTRL_DOWN;
    uint64_t t = sceKernelGetProcessTimeWide();
    if (opened == 1) { old = b; opened = 2; } // held since before
    unsigned hit = b & ~old;
    if (b != old) since = t;
    else if (t - since > 400000) { hit = b & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_UP | SCE_CTRL_DOWN); since = t - 280000; }
    old = b;
    int *at = choosing < 0 ? &picked : &choice_at, n = choosing < 0 ? N_ITEMS : n_choices;
    if (hit & SCE_CTRL_LEFT) *at = towards(*at, n, -1, 0);
    else if (hit & SCE_CTRL_RIGHT) *at = towards(*at, n, 1, 0);
    else if (hit & SCE_CTRL_UP) *at = towards(*at, n, 0, -1);
    else if (hit & SCE_CTRL_DOWN) *at = towards(*at, n, 0, 1);
    else if (hit & SCE_CTRL_CROSS) { if (choosing < 0) activate(picked); else take(choice_at); }
    else if (hit & SCE_CTRL_CIRCLE) { if (choosing < 0) activate(I_CLOSE); else choosing = -1; }
    else if (choosing < 0 && (hit & (ib1_masks[B_L] | ib1_masks[B_R]))) set ^= 1;
    return hit != 0;
}

static void touched(float x, float y) {
    if (choosing >= 0) {
        for (int i = 0; i < n_choices; i++) { area a = choice_area(i); if (inside(&a, x, y)) { take(i); return; } }
        choosing = -1; // beside the list: nothing changes
        return;
    }
    for (int i = 0; i < N_ITEMS; i++) if (inside(&items[i], x, y)) { activate(i); return; }
    for (int b = 0; b < N_BUTTONS; b++) // or the control itself, on the drawing
        if (fabsf(x - spot[b][0]) < 14 && fabsf(y - spot[b][1]) < 14) { activate(b); return; }
}

// On the thread that reads the touch screen.
int keymenu_touch(SceTouchData *d, int fresh) {
    static int down, ours;
    static float x, y;
    static uint64_t since;
    uint64_t t = sceKernelGetProcessTimeWide();
    if (ib1_scene != SCENE_OPTIONS) since = t;
    const area e = { EX, EY, EW, EH };
    int options = t - since > 350000; // once the screen has settled
    if (options && !entry) draw_entry();
    entry_shown = options && !opened && entry;
    static uint64_t used;
    if (opened) used = t;
    else if (pages[0] && t - used > 500000) { // long after its last picture: 4 MB back to the game
        shown = NULL;
        for (int i = 0; i < 2; i++) { free(pages[i]); pages[i] = NULL; }
        free(vita); vita = NULL;
    }
    if (opened && ib1_context != CTX_MENU) { opened = 0; choosing = -1; } // the game left its menu by itself
    if (!opened && !entry_shown && !ours) { down = d->reportNum > 0; return 0; }

    int touching = d->reportNum > 0;
    if (touching) { x = d->report[0].x / 2.f; y = d->report[0].y / 2.f; }
    if (touching && !down) ours = opened || inside(&e, x, y);
    int lifted = !touching && down && ours;
    down = touching;
    int keep = opened || ours; // this touch is not for the game
    if (lifted) {
        ours = 0;
        if (opened) { touched(x, y); if (opened) draw(); }
        else if (inside(&e, x, y)) { opened = 1; choosing = -1; l_info("controls menu: opened"); draw(); }
    } else if (opened && fresh && !touching && pad() && opened) draw();
    if (keep || opened) d->reportNum = 0;
    return opened != 0;
}

void keymenu_frame(uint32_t *fb) {
    const uint32_t *page = shown;
    if (opened && page) memcpy(fb, page, W * H * 4);
    else if (entry_shown)
        for (int j = 0; j < EH; j++)
            for (int i = 0; i < EW; i++) { uint32_t c = entry[j * EW + i]; if (c >> 24) fb[(EY + j) * W + EX + i] = c; }
}
