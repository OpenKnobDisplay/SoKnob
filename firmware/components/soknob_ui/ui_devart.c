/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_devart.c – gezeichnete Lautsprecher (device_art.py), siehe ui_devart.h.
 *
 * Alles wird in SS-facher Auflösung gezeichnet (Punkt liegt drin oder nicht) und am Ende über
 * SS × SS Pixel gemittelt – das ergibt glatte Kanten ohne eigene Kantenglättung. Schatten und
 * Lichtkegel werden wie im Emulator weichgezeichnet (drei Kastenfilter ≈ Gauß).
 */
#include "ui_devart.h"

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define SS 3 /* Überabtastung */

typedef struct {
    uint8_t top[3], bot[3], cap[3], dot[3], edge[3], slot[3], led[3];
} palette_t;

static const palette_t PALETTES[3] = {
    [UI_DEV_GREY] = {{150, 150, 156}, {96, 96, 102}, {176, 176, 182}, {70, 70, 76}, {190, 190, 196}, {30, 30, 34}, {240, 240, 240}},
    [UI_DEV_WHITE] = {{250, 250, 251}, {206, 206, 212}, {255, 255, 255}, {178, 178, 186}, {170, 170, 178}, {52, 52, 58}, {255, 255, 255}},
    [UI_DEV_BLACK] = {{74, 74, 80}, {26, 26, 29}, {96, 96, 104}, {12, 12, 14}, {120, 120, 128}, {6, 6, 7}, {230, 230, 235}},
};

/* Nominale Größe (Breite, Höhe) relativ zur Kachel, ungefähr maßstäblich zueinander */
static const float SIZES[UI_DEV_COUNT][2] = {
    [UI_DEV_SPEAKER] = {0.27f, 0.38f}, [UI_DEV_ERA] = {0.26f, 0.40f},   [UI_DEV_LARGE] = {0.54f, 0.29f},
    [UI_DEV_SOUNDBAR] = {0.66f, 0.11f}, [UI_DEV_ARC] = {0.84f, 0.12f},  [UI_DEV_BASE] = {0.64f, 0.08f},
    [UI_DEV_SUB] = {0.38f, 0.38f},     [UI_DEV_SUBMINI] = {0.27f, 0.31f}, [UI_DEV_MOVE] = {0.28f, 0.42f},
    [UI_DEV_ROAM] = {0.15f, 0.30f},    [UI_DEV_AMP] = {0.36f, 0.10f},   [UI_DEV_LAMP] = {0.30f, 0.52f},
    [UI_DEV_FRAME] = {0.42f, 0.42f},
};

/* Reihenfolge ist wichtig ("sub mini" vor "sub", "era 100" vor "era 300") */
static const struct {
    const char *keys[4];
    ui_dev_family_t fam;
} FAMILIES[] = {
    {{"arc"}, UI_DEV_ARC},
    {{"beam", "ray", "playbar"}, UI_DEV_SOUNDBAR},
    {{"playbase"}, UI_DEV_BASE},
    {{"sub mini"}, UI_DEV_SUBMINI},
    {{"sub"}, UI_DEV_SUB},
    {{"move"}, UI_DEV_MOVE},
    {{"roam"}, UI_DEV_ROAM},
    {{"era 100"}, UI_DEV_ERA},
    {{"five", "play:5", "play:3", "era 300"}, UI_DEV_LARGE},
    {{"amp", "port", "connect"}, UI_DEV_AMP},
    {{"lamp", "leuchte"}, UI_DEV_LAMP},
    {{"frame", "rahmen"}, UI_DEV_FRAME},
};

ui_dev_family_t ui_dev_family(const char *model_name)
{
    char n[48];
    size_t i = 0;
    for (; model_name && model_name[i] && i < sizeof n - 1; i++) n[i] = (char)tolower((unsigned char)model_name[i]);
    n[i] = 0;
    for (size_t f = 0; f < sizeof FAMILIES / sizeof FAMILIES[0]; f++) {
        for (int k = 0; k < 4 && FAMILIES[f].keys[k]; k++) {
            if (strstr(n, FAMILIES[f].keys[k])) return FAMILIES[f].fam;
        }
    }
    return UI_DEV_SPEAKER;
}

ui_dev_color_t ui_dev_color(const char *color)
{
    if (!color) return UI_DEV_GREY;
    char c[16];
    size_t i = 0;
    for (; color[i] && i < sizeof c - 1; i++) c[i] = (char)tolower((unsigned char)color[i]);
    c[i] = 0;
    return !strcmp(c, "white") ? UI_DEV_WHITE : !strcmp(c, "black") ? UI_DEV_BLACK : UI_DEV_GREY;
}

/* ------------------------------------------------------------------ Zeichenfläche */

typedef struct {
    int size;      /* Kantenlänge in Pixeln (überabgetastet) */
    uint8_t *rgb;  /* Geräte */
    uint8_t *mask; /* wo Geräte gezeichnet sind */
    uint8_t *shadow;
} canvas_t;

static void put(canvas_t *c, int x, int y, const uint8_t col[3])
{
    size_t i = (size_t)y * c->size + x;
    memcpy(c->rgb + i * 3, col, 3);
    c->mask[i] = 255;
}

static void mix3(const uint8_t a[3], const uint8_t b[3], float t, uint8_t out[3])
{
    for (int k = 0; k < 3; k++) out[k] = (uint8_t)lroundf(a[k] + (b[k] - a[k]) * t);
}

/* Liegt (px, py) im abgerundeten Rechteck [x0, x1) × [y0, y1) mit Radius r? */
static bool in_rrect(float px, float py, float x0, float y0, float x1, float y1, float r)
{
    if (px < x0 || px >= x1 || py < y0 || py >= y1) return false;
    float cx = px < x0 + r ? x0 + r : px > x1 - r ? x1 - r : px;
    float cy = py < y0 + r ? y0 + r : py > y1 - r ? y1 - r : py;
    float dx = px - cx, dy = py - cy;
    return dx * dx + dy * dy <= r * r;
}

/* Abgerundetes Rechteck mit senkrechtem Verlauf top → bot, auf Wunsch mit Rand (_rounded im Emulator) */
static void rounded(canvas_t *c, float fx0, float fy0, float fx1, float fy1, float radius, const uint8_t top[3],
                    const uint8_t bot[3], const uint8_t *edge)
{
    int x0 = (int)fx0, y0 = (int)fy0, x1 = (int)fx1, y1 = (int)fy1;
    int w = x1 - x0, h = y1 - y0;
    if (w < 2 || h < 2) return;
    float r = fminf(radius, fminf(w / 2.0f, h / 2.0f));
    r = floorf(r);
    for (int y = y0 < 0 ? 0 : y0; y < y1 && y < c->size; y++) {
        uint8_t col[3];
        mix3(top, bot, h > 1 ? (float)(y - y0) / (float)(h - 1) : 0, col);
        for (int x = x0 < 0 ? 0 : x0; x < x1 && x < c->size; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            if (!in_rrect(px, py, (float)x0, (float)y0, (float)x1, (float)y1, r)) continue;
            bool rim = edge && !in_rrect(px, py, (float)(x0 + SS), (float)(y0 + SS), (float)(x1 - SS),
                                         (float)(y1 - SS), fmaxf(0, r - SS));
            put(c, x, y, rim ? edge : col);
        }
    }
}

static void ellipse(canvas_t *c, float x0, float y0, float x1, float y1, const uint8_t col[3], const uint8_t *edge)
{
    float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
    if (rx <= 0 || ry <= 0) return;
    for (int y = (int)floorf(y0); y <= (int)ceilf(y1); y++) {
        if (y < 0 || y >= c->size) continue;
        for (int x = (int)floorf(x0); x <= (int)ceilf(x1); x++) {
            if (x < 0 || x >= c->size) continue;
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
            float d = dx * dx + dy * dy;
            if (d > 1) continue;
            bool rim = false;
            if (edge && rx > SS && ry > SS) {
                float ix = (x + 0.5f - cx) / (rx - SS), iy = (y + 0.5f - cy) / (ry - SS);
                rim = ix * ix + iy * iy > 1;
            }
            put(c, x, y, rim ? edge : col);
        }
    }
}

/* Lautsprechergitter: versetzte Punktreihen (_dots im Emulator) */
static void dots(canvas_t *c, float x0, float y0, float x1, float y1, float spacing, float r, const uint8_t col[3])
{
    if (spacing <= 0) return;
    int row = 0;
    for (float y = y0 + spacing / 2; y < y1; y += spacing * 0.87f, row++) {
        for (float x = x0 + spacing / 2 + (row % 2 ? spacing / 2 : 0); x < x1; x += spacing) {
            ellipse(c, x - r, y - r, x + r, y + r, col, NULL);
        }
    }
}

/* Trapez (Lampenschirm): oben [tx0, tx1] bei y0, unten [bx0, bx1] bei y1 */
static void trapezoid(canvas_t *c, float tx0, float tx1, float bx0, float bx1, float y0, float y1,
                      const uint8_t col[3], const uint8_t edge[3])
{
    for (int y = (int)y0; y <= (int)y1 && y < c->size; y++) {
        if (y < 0) continue;
        float t = (y + 0.5f - y0) / (y1 - y0);
        if (t < 0 || t > 1) continue;
        float l = tx0 + (bx0 - tx0) * t, r = tx1 + (bx1 - tx1) * t;
        for (int x = (int)l; x <= (int)r && x < c->size; x++) {
            if (x < 0 || x + 0.5f < l || x + 0.5f > r) continue;
            bool rim = x + 0.5f < l + 1 || x + 0.5f > r - 1 || y + 0.5f < y0 + 1 || y + 0.5f > y1 - 1;
            put(c, x, y, rim ? edge : col);
        }
    }
}

static void shadow_ellipse(canvas_t *c, float x0, float y0, float x1, float y1)
{
    float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
    for (int y = (int)floorf(y0); y <= (int)ceilf(y1); y++) {
        if (y < 0 || y >= c->size) continue;
        for (int x = (int)floorf(x0); x <= (int)ceilf(x1); x++) {
            if (x < 0 || x >= c->size) continue;
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
            if (dx * dx + dy * dy <= 1) c->shadow[(size_t)y * c->size + x] = 150;
        }
    }
}

/* Ein Kanal weichzeichnen: drei gleitende Mittelwerte ≈ Gauß mit σ (ui_img_blur für RGB) */
static void blur1(uint8_t *px, int w, int h, float sigma)
{
    int r = (int)lroundf((sqrtf(4.0f * sigma * sigma + 1.0f) - 1.0f) / 2.0f);
    if (r < 1) return;
    int n = w > h ? w : h;
    uint8_t *line = malloc((size_t)n);
    if (!line) return;
    for (int pass = 0; pass < 3; pass++) {
        for (int dir = 0; dir < 2; dir++) {
            int len = dir ? h : w, count = dir ? w : h;
            size_t step = dir ? (size_t)w : 1, next = dir ? 1 : (size_t)w;
            for (int k = 0; k < count; k++) {
                uint8_t *p = px + (size_t)k * next;
                for (int i = 0; i < len; i++) line[i] = p[i * step];
                int sum = 0;
                for (int i = -r; i <= r; i++) sum += line[i < 0 ? 0 : i >= len ? len - 1 : i];
                for (int i = 0; i < len; i++) {
                    p[i * step] = (uint8_t)(sum / (2 * r + 1));
                    int add = i + r + 1, sub = i - r;
                    sum += line[add >= len ? len - 1 : add] - line[sub < 0 ? 0 : sub];
                }
            }
        }
    }
    free(line);
}

/* ------------------------------------------------------------------ Geräte */

static const uint8_t SHADE[3] = {236, 232, 222};
static const uint8_t FRAME_TOP[3] = {126, 150, 170}, FRAME_BOT[3] = {70, 92, 110};

static void lighter(const uint8_t in[3], uint8_t out[3])
{
    for (int k = 0; k < 3; k++) out[k] = (uint8_t)(in[k] + 30 > 255 ? 255 : in[k] + 30);
}

/* Gerät mit Unterkante bei bottom, waagerecht mittig auf cx (überabgetastete Pixel) */
static void draw_device(canvas_t *c, int fam, float cx, float bottom, float scale, int color)
{
    const palette_t *p = &PALETTES[color];
    float tile = (float)c->size;
    float w = SIZES[fam][0] * tile * scale, h = SIZES[fam][1] * tile * scale;
    float x0 = cx - w / 2, y0 = bottom - h, x1 = cx + w / 2, y1 = bottom;
    shadow_ellipse(c, cx - w * 0.55f, bottom - w * 0.05f, cx + w * 0.55f, bottom + w * 0.07f);
    uint8_t slot2[3];
    lighter(p->slot, slot2);

    switch (fam) {
    case UI_DEV_SPEAKER:
    case UI_DEV_ERA:
    case UI_DEV_MOVE:
    case UI_DEV_ROAM: {
        float rf = fam == UI_DEV_SPEAKER ? 0.16f : fam == UI_DEV_ERA ? 0.48f : fam == UI_DEV_MOVE ? 0.45f : 0.32f;
        rounded(c, x0, y0, x1, y1, rf * w, p->top, p->bot, p->edge);
        if (fam == UI_DEV_SPEAKER) { /* Oberseite mit Bedienfeld */
            float cap_h = h * 0.07f;
            rounded(c, x0 + w * 0.06f, y0 + SS * 2, x1 - w * 0.06f, y0 + cap_h, cap_h / 2, p->cap, p->top, NULL);
        }
        dots(c, x0 + w * 0.12f, y0 + h * 0.16f, x1 - w * 0.12f, y1 - h * 0.08f, w * 0.085f, w * 0.016f, p->dot);
        break;
    }
    case UI_DEV_LARGE:
        rounded(c, x0, y0, x1, y1, h * 0.2f, p->top, p->bot, p->edge);
        dots(c, x0 + w * 0.06f, y0 + h * 0.14f, x1 - w * 0.06f, y1 - h * 0.1f, h * 0.085f, h * 0.016f, p->dot);
        break;
    case UI_DEV_SOUNDBAR:
    case UI_DEV_ARC:
    case UI_DEV_BASE: {
        float rf = fam == UI_DEV_SOUNDBAR ? 0.38f : fam == UI_DEV_ARC ? 0.5f : 0.2f;
        rounded(c, x0, y0, x1, y1, rf * h, p->top, p->bot, p->edge);
        dots(c, x0 + h * 0.5f, y0 + h * 0.2f, x1 - h * 0.5f, y1 - h * 0.15f, h * 0.17f, h * 0.032f, p->dot);
        float led = h * 0.05f;
        ellipse(c, cx - led, y0 + h * 0.12f - led, cx + led, y0 + h * 0.12f + led, p->led, NULL);
        break;
    }
    case UI_DEV_SUB: {
        rounded(c, x0, y0, x1, y1, w * 0.1f, p->top, p->bot, p->edge);
        float sw = w * 0.16f, sh = h * 0.64f;
        rounded(c, cx - sw / 2, y0 + (h - sh) / 2, cx + sw / 2, y0 + (h + sh) / 2, sw / 2, p->slot, slot2, NULL);
        break;
    }
    case UI_DEV_SUBMINI: {
        float eh = h * 0.16f; /* Höhe der elliptischen Oberseite */
        rounded(c, x0, y0 + eh / 2, x1, y1, w * 0.12f, p->top, p->bot, p->edge);
        ellipse(c, x0, y0, x1, y0 + eh, p->cap, p->edge);
        float sw = w * 0.6f, sh = h * 0.12f;
        rounded(c, cx - sw / 2, y0 + h * 0.5f, cx + sw / 2, y0 + h * 0.5f + sh, sh / 2, p->slot, slot2, NULL);
        break;
    }
    case UI_DEV_AMP: {
        rounded(c, x0, y0, x1, y1, h * 0.22f, p->top, p->bot, p->edge);
        float led = h * 0.07f;
        ellipse(c, cx - led, y0 + h * 0.3f - led, cx + led, y0 + h * 0.3f + led, p->led, NULL);
        break;
    }
    case UI_DEV_LAMP: {
        float base_h = h * 0.55f;
        rounded(c, cx - w * 0.3f, y1 - base_h, cx + w * 0.3f, y1, w * 0.12f, p->top, p->bot, p->edge);
        dots(c, cx - w * 0.24f, y1 - base_h + h * 0.05f, cx + w * 0.24f, y1 - h * 0.04f, w * 0.08f, w * 0.015f, p->dot);
        trapezoid(c, cx - w * 0.22f, cx + w * 0.22f, cx - w * 0.5f, cx + w * 0.5f, y0, y1 - base_h, SHADE, p->edge);
        break;
    }
    case UI_DEV_FRAME: {
        rounded(c, x0, y0, x1, y1, w * 0.04f, p->top, p->bot, p->edge);
        float m = w * 0.1f;
        rounded(c, x0 + m, y0 + m, x1 - m, y1 - m, w * 0.02f, FRAME_TOP, FRAME_BOT, NULL);
        break;
    }
    default:
        break;
    }
}

/* ------------------------------------------------------------------ Raum-Zusammenstellung */

typedef struct {
    int fam, color;
    float cx, bottom, scale;
} place_t;

static float fit(int fam, float max_w, float max_h, float cap)
{
    float s = fminf(max_w / SIZES[fam][0], max_h / SIZES[fam][1]);
    return fminf(s, cap);
}

/* Positionen in Kachel-Einheiten 0..1, in Zeichenreihenfolge (_layout im Emulator) */
static int layout(const ui_dev_part_t *parts, int n, place_t *out)
{
    const ui_dev_part_t *by_role[5] = {0};
    for (int i = n - 1; i >= 0; i--) {
        if (parts[i].role < 5) by_role[parts[i].role] = &parts[i]; /* erstes Gerät je Rolle gewinnt */
    }
    ui_dev_part_t fallback = {0, UI_DEV_SPEAKER, UI_DEV_GREY};
    const ui_dev_part_t *main = by_role[0] ? by_role[0] : &fallback;
    const ui_dev_part_t *pair = by_role[1], *sub = by_role[2], *rl = by_role[3], *rr = by_role[4];
    int k = 0;
    if (rl || rr) { /* Surround hinten, kleiner */
        if (rl) out[k++] = (place_t){rl->family, rl->color, 0.17f, 0.5f, fit(rl->family, 0.18f, 0.25f, 1.6f)};
        if (rr) out[k++] = (place_t){rr->family, rr->color, 0.83f, 0.5f, fit(rr->family, 0.18f, 0.25f, 1.6f)};
    }
    if (pair) { /* Stereopaar nebeneinander */
        float b = sub ? 0.74f : 0.8f;
        out[k++] = (place_t){main->family, main->color, 0.29f, b, fit(main->family, 0.36f, 0.5f, 1.6f)};
        out[k++] = (place_t){pair->family, pair->color, 0.71f, b, fit(pair->family, 0.36f, 0.5f, 1.6f)};
    } else if (sub || rl || rr) {
        out[k++] = (place_t){main->family, main->color, sub ? 0.42f : 0.5f, 0.74f,
                             fit(main->family, sub ? 0.56f : 0.7f, 0.42f, 1.6f)};
    } else {
        out[k++] = (place_t){main->family, main->color, 0.5f, 0.8f, fit(main->family, 0.74f, 0.6f, 1.6f)};
    }
    if (sub) out[k++] = (place_t){sub->family, sub->color, 0.82f, 0.88f, fit(sub->family, 0.21f, 0.25f, 1.6f)};
    return k;
}

int ui_devart_render(const ui_dev_part_t *parts, int n, int size, uint8_t *out)
{
    int big = size * SS;
    size_t px = (size_t)big * big;
    canvas_t c = {big, calloc(px, 3), calloc(px, 1), calloc(px, 1)};
    uint8_t *bg = malloc(px * 3), *glow = calloc(px, 1);
    int rc = -1;
    if (!c.rgb || !c.mask || !c.shadow || !bg || !glow) goto done;
    for (int i = 0; i < n; i++) {
        if (parts[i].family >= UI_DEV_COUNT || parts[i].color > UI_DEV_BLACK) goto done;
    }

    /* Hintergrund: senkrechter Verlauf, dazu ein weicher Lichtkegel von oben, damit schwarze Geräte
     * nicht im Hintergrund verschwinden */
    static const uint8_t BG_TOP[3] = {52, 52, 58}, BG_BOT[3] = {24, 24, 28}, GLOW[3] = {120, 120, 130};
    float s = (float)big;
    for (int y = 0; y < big; y++) {
        uint8_t col[3];
        mix3(BG_TOP, BG_BOT, (float)y / (float)(big - 1), col);
        for (int x = 0; x < big; x++) memcpy(bg + ((size_t)y * big + x) * 3, col, 3);
    }
    {
        float cx = s * 0.5f, cy = s * 0.175f, rx = s * 0.4f, ry = s * 0.425f;
        for (int y = 0; y < big; y++) {
            for (int x = 0; x < big; x++) {
                float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
                if (dx * dx + dy * dy <= 1) glow[(size_t)y * big + x] = 70;
            }
        }
        blur1(glow, big, big, s * 0.12f);
    }

    place_t pl[8];
    int np = layout(parts, n, pl);
    for (int i = 0; i < np; i++) draw_device(&c, pl[i].fam, pl[i].cx * s, pl[i].bottom * s, pl[i].scale, pl[i].color);
    blur1(c.shadow, big, big, s * 0.02f);

    /* zusammensetzen: Lichtkegel, Schatten, Geräte – und gleich auf size verkleinern */
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int acc[3] = {0, 0, 0};
            for (int sy = 0; sy < SS; sy++) {
                for (int sx = 0; sx < SS; sx++) {
                    size_t i = (size_t)(y * SS + sy) * big + (size_t)(x * SS + sx);
                    if (c.mask[i]) {
                        for (int k = 0; k < 3; k++) acc[k] += c.rgb[i * 3 + k];
                        continue;
                    }
                    float g = glow[i] / 255.0f, sh = 1 - c.shadow[i] / 255.0f;
                    for (int k = 0; k < 3; k++) acc[k] += (int)lroundf((bg[i * 3 + k] * (1 - g) + GLOW[k] * g) * sh);
                }
            }
            for (int k = 0; k < 3; k++) out[((size_t)y * size + x) * 3 + k] = (uint8_t)(acc[k] / (SS * SS));
        }
    }
    rc = 0;
done:
    free(c.rgb);
    free(c.mask);
    free(c.shadow);
    free(bg);
    free(glow);
    return rc;
}
