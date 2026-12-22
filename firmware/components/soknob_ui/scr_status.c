/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_status.c – Startbild beim Laden und Fehlerzustand (screens/splash.py).
 *
 * Aufbau wie im Emulator, je Design eigenes Aussehen:
 *   - Logo: kleiner Drehknopf, dessen Bogen beim Start (INTRO_MS) bis zum Anschlag aufläuft, mit Zeiger
 *   - Schriftzug „SoKnob“ (nur „So“ kräftig) gleitet von unten herein
 *   - darüber klein die Version der Firmware (am Gerät)
 *   - Infozeilen und je gefundenem Lautsprecher ein Punkt, der im gleichmäßigen Takt aufploppt
 *   - solange gesucht wird, läuft ein Kometenschweif am Displayrand
 * Klassisch: schwarz, Knopf aus dunklem Metall, Bogen in der Akzentfarbe.
 * Glas: farbiger Nebel als Hintergrund, Knopf als Glasscheibe, Bogen weiß.
 *
 * Das Startbild bleibt mindestens SPLASH_MIN_MS stehen (Einlaufen); ist Sonos bereit, steht das Ergebnis
 * („7 Lautsprecher in 5 Räumen“) noch SPLASH_READ_MS zum Lesen da, dann blendet es in den aktuellen Titel
 * über. Bei Verbindungsverlust (auch nach dem Wecken, wenn der Funkchip aus war) erscheint es wieder,
 * dann ohne Einlaufen und Lesezeit: Sobald die Lautsprecher bereit sind, blendet es schnell aus.
 *
 * Auf dem Gerät: Nebel und Glasscheibe werden einmal gerechnet; pro Bild ändern sich nur Winkel,
 * Größen und Deckkraft fertiger LVGL-Objekte.
 */
#include "ui_priv.h"
#include "ui_apps.h"
#include "ui_imgproc.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SPLASH_MIN_MS  1600 /* Startbild mindestens so lange zeigen (Einlaufen) */
#define SPLASH_READ_MS 700  /* nach dem Verbinden: so lange bleibt das Ergebnis lesbar stehen */
#define SPLASH_FADE_MS 900  /* Überblendung in den aktuellen Titel */
#define AGAIN_FADE_MS  400  /* erneut gezeigt (Verbindungsverlust, Wecken): schnell weg, wenn bereit */
#define INTRO_MS       1500 /* Logo und Schriftzug laufen ein */
#define DIAL_R         66   /* Radius des Bogens im Logo */
#define DIAL_W         6
#define DIAL_FROM      135 /* Bogen wie ein Drehregler: unten offen (0° = 3 Uhr, im Uhrzeigersinn) */
#define DIAL_SPAN      270
#define GLASS_R        (DIAL_R + 22) /* Glasscheibe (Glas-Design) */
#define COMET_LEN      70.0f  /* Länge des Kometenschweifs (Grad) */
#define COMET_SPEED    220.0f /* Grad pro Sekunde */
#define COMET_PARTS    24     /* Schweif in Stücken, nach hinten immer schwächer (fein genug, dass
                               * keine Stufen sichtbar sind) */
#define DOT_POP_MS     700    /* gefundenes Gerät: Punkt ploppt in dieser Zeit auf */
#define DOT_GAP        15
#define DOT_R          3.5f
#define DOTS_MAX       16     /* mehr Punkte passen nicht in die Zeile – darüber zählt nur die Zahl */
#define DOT_START_MS   1600   /* erster Punkt frühestens so lange nach dem Start */
#define DOT_STEP_MS    150    /* gleichmäßiger Takt zwischen den Punkten */
#define DOTS_TOTAL_MS  1200   /* bei vielen Geräten wird der Takt kürzer */
#define VERSION_Y      100 /* Version klein über dem Logo (nur am Gerät) */
#define LINE1_Y        382
#define LINE2_Y        405
#define DOTS_Y         430
#define MAX_TIMES      64
#define GLASS_ACCENT_WHITE 0.3f /* Glas: so viel Weiß im Akzent von Bogen, Schweif und Punkten */
#define COL_ERROR      lv_color_make(255, 140, 140)

static lv_obj_t *s_root, *s_bg, *s_knob[2], *s_dial, *s_pointer, *s_mark, *s_line1, *s_line2, *s_ver;
static lv_obj_t *s_comet[COMET_PARTS], *s_dots[DOTS_MAX];
static lv_span_t *s_span_so, *s_span_knob;
static lv_point_precise_t s_ptr_pts[2];
static ui_glass_t s_glass;

/* Nebel (Glas-Design): RGB888 als Glas-Hintergrund, RGB565 zum Anzeigen; einmal gerechnet */
static uint8_t *s_aurora;
static uint16_t *s_aurora565;
static lv_image_dsc_t s_aurora_dsc;

static uint32_t s_boot, s_ready_t; /* Start der Anzeige, Zeitpunkt „bereit“ (0 = noch nicht) */
static bool s_again; /* erneut gezeigt: ohne Einlaufen, Lese- und Punktezeit */
static bool s_ready, s_done;       /* s_done: ausgeblendet */
static float s_warm;                /* Vorabrechnen (ui_nav_warm): erst danach wird ausgeblendet */
static uint32_t s_warm_t;
static uint32_t s_times[MAX_TIMES]; /* Erscheinen der Gerätepunkte */
static int s_n_times;

/* ------------------------------------------------------------------ Nebel */

static void make_aurora(void)
{
    enum { S = 58 };
    uint8_t *small = malloc(S * S * 3);
    s_aurora = malloc((size_t)UI_D * UI_D * 3);
    s_aurora565 = malloc((size_t)UI_D * UI_D * 2);
    if (!small || !s_aurora || !s_aurora565) {
        free(small);
        return;
    }
    static const uint8_t BG[3] = {8, 9, 16};
    const struct {
        int cx, cy, r;
        lv_color_t c;
    } blobs[3] = {{14, 40, 20, UI_COL_ACCENT}, {44, 18, 22, LV_COLOR_MAKE(60, 80, 250)},
                  {40, 50, 14, LV_COLOR_MAKE(170, 60, 220)}};
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            uint8_t *p = small + (y * S + x) * 3;
            memcpy(p, BG, 3);
            for (int i = 0; i < 3; i++) { /* Farbe zu 55 % über dem Grund (mix im Emulator) */
                int dx = x - blobs[i].cx, dy = y - blobs[i].cy;
                if (dx * dx + dy * dy > blobs[i].r * blobs[i].r) continue;
                lv_color_t m = ui_mix(blobs[i].c, lv_color_make(BG[0], BG[1], BG[2]), 0.55f);
                p[0] = m.red, p[1] = m.green, p[2] = m.blue;
            }
        }
    }
    ui_img_blur(small, S, S, 9.0f);
    ui_img_resize(small, S, S, s_aurora, UI_D, UI_D);
    free(small);
    ui_img_to_rgb565(s_aurora, UI_D, UI_D, s_aurora565, true);
    s_aurora_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_aurora_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_aurora_dsc.header.w = UI_D;
    s_aurora_dsc.header.h = UI_D;
    s_aurora_dsc.header.stride = UI_D * 2;
    s_aurora_dsc.data_size = UI_D * UI_D * 2;
    s_aurora_dsc.data = (const uint8_t *)s_aurora565;
}

/* ------------------------------------------------------------------ Aufbau */

static lv_obj_t *arc(int32_t radius, int32_t width)
{
    lv_obj_t *a = lv_arc_create(s_root);
    lv_obj_remove_style_all(a);
    lv_obj_set_size(a, 2 * radius, 2 * radius);
    lv_obj_set_pos(a, UI_R - radius, UI_R - radius);
    lv_obj_set_clickable(a, false);
    lv_arc_set_range(a, 0, 1000);
    lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_INDICATOR);
    return a;
}

static lv_obj_t *disc(int32_t r, int32_t cy, lv_color_t c)
{
    lv_obj_t *o = ui_plain(s_root);
    lv_obj_set_size(o, 2 * r, 2 * r);
    lv_obj_set_pos(o, UI_R - r, cy - r);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

void scr_status_create(lv_obj_t *parent)
{
    s_root = ui_plain(parent);
    lv_obj_set_size(s_root, UI_D, UI_D);
    lv_obj_set_style_bg_color(s_root, UI_COL_BLACK, 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);

    s_bg = lv_image_create(s_root);
    lv_obj_set_clickable(s_bg, false);
    lv_obj_set_hidden(s_bg, true);
    ui_glass_create(&s_glass, s_root);

    /* Klassisch: dunkle Scheibe mit hellerer Oberkante */
    s_knob[0] = disc(DIAL_R - 14, UI_R, lv_color_make(30, 30, 34));
    s_knob[1] = disc(DIAL_R - 16, UI_R - 1, lv_color_make(36, 36, 41));

    s_dial = arc(DIAL_R + DIAL_W / 2, DIAL_W);
    lv_arc_set_bg_angles(s_dial, DIAL_FROM, DIAL_FROM + DIAL_SPAN);
    lv_arc_set_rotation(s_dial, 0);
    lv_arc_set_angles(s_dial, DIAL_FROM, DIAL_FROM);
    lv_obj_set_style_arc_rounded(s_dial, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(s_dial, true, LV_PART_INDICATOR);

    s_pointer = lv_line_create(s_root);
    lv_obj_set_size(s_pointer, UI_D, UI_D);
    lv_obj_set_pos(s_pointer, 0, 0);
    lv_obj_set_style_line_width(s_pointer, 4, 0);
    lv_obj_set_style_line_rounded(s_pointer, true, 0);
    lv_obj_set_clickable(s_pointer, false);

    for (int i = 0; i < COMET_PARTS; i++) {
        s_comet[i] = arc(UI_R - 7, 3);
        lv_obj_set_style_arc_opa(s_comet[i], LV_OPA_TRANSP, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(s_comet[i], false, LV_PART_MAIN);
    }
    for (int i = 0; i < DOTS_MAX; i++) {
        s_dots[i] = ui_plain(s_root);
        lv_obj_set_style_radius(s_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_dots[i], LV_OPA_COVER, 0);
    }

    /* Wortmarke: nur „So“ kräftig (Markenregel) */
    s_mark = lv_spangroup_create(s_root);
    lv_obj_set_width(s_mark, LV_SIZE_CONTENT);
    s_span_so = lv_spangroup_add_span(s_mark);
    lv_span_set_text(s_span_so, "So");
    lv_style_set_text_font(lv_span_get_style(s_span_so), ui_font(34, UI_FONT_SEMIBOLD));
    lv_style_set_text_color(lv_span_get_style(s_span_so), UI_COL_WHITE);
    s_span_knob = lv_spangroup_add_span(s_mark);
    lv_span_set_text(s_span_knob, "Knob");
    lv_style_set_text_font(lv_span_get_style(s_span_knob), ui_font(34, UI_FONT_LIGHT));
    lv_spangroup_refresh(s_mark);

    s_line1 = ui_label(s_root, 15, UI_FONT_SEMIBOLD, UI_COL_GREY);
    s_line2 = ui_label(s_root, 14, UI_FONT_REGULAR, UI_COL_DIM);
    s_ver = ui_label(s_root, 13, UI_FONT_REGULAR, UI_COL_DIM);
    const char *ver = scr_opts_version();
    lv_label_set_text(s_ver, ver ? ver : "");
    lv_obj_update_layout(s_ver);
    lv_obj_set_pos(s_ver, UI_R - lv_obj_get_width(s_ver) / 2, VERSION_Y);
    lv_obj_set_hidden(s_ver, !ver);

    s_boot = lv_tick_get();
    scr_status_on_state();
    scr_status_tick(s_boot);
}

/* ------------------------------------------------------------------ Ablauf */

static uint32_t fade_start(void)
{
    if (s_again) return s_ready_t;
    uint32_t t = s_boot + SPLASH_MIN_MS, r = s_ready_t + SPLASH_READ_MS;
    if ((int32_t)(r - t) > 0) t = r;
    if (s_n_times) { /* alle Punkte sind da und lesbar */
        uint32_t d = s_times[s_n_times - 1] + DOT_POP_MS + SPLASH_READ_MS;
        if ((int32_t)(d - t) > 0) t = d;
    }
    if (s_warm < 1) return lv_tick_get() + 1; /* noch nicht: rechnet noch */
    if ((int32_t)(s_warm_t - t) > 0) t = s_warm_t;
    return t;
}

void scr_status_on_state(void)
{
    bool ready = ui.st.status == SK_STATUS_READY;
    if (ready && !s_ready) s_ready_t = lv_tick_get();
    if (!ready && s_done) { /* Verbindung verloren: Startbild wieder zeigen */
        s_done = false;
        s_again = true;
        s_boot = lv_tick_get() - SPLASH_MIN_MS; /* Logo steht sofort, kein Einlaufen */
        s_n_times = 0;
        lv_obj_set_style_opa(s_root, LV_OPA_COVER, 0);
        lv_obj_set_hidden(s_root, false);
    }
    s_ready = ready;
}

bool scr_status_showing(void)
{
    return !s_done && (!s_ready || (int32_t)(lv_tick_get() - fade_start()) < 0);
}

/* Gefundene Geräte in den Punkte-Takt einreihen; liefert, wie viele schon zu sehen sind (_queue_dots) */
static int queue_dots(int n, uint32_t now)
{
    if (n < s_n_times) s_n_times = 0; /* neue Suche */
    if (n > MAX_TIMES) n = MAX_TIMES;
    uint32_t step = DOT_STEP_MS, spread = DOTS_TOTAL_MS / (uint32_t)(n > 0 ? n : 1);
    if (spread < step) step = spread;
    while (s_n_times < n) {
        uint32_t due = s_n_times ? s_times[s_n_times - 1] + step : s_boot + DOT_START_MS;
        s_times[s_n_times++] = (int32_t)(due - now) > 0 ? due : now;
    }
    int shown = 0;
    for (int i = 0; i < s_n_times; i++) shown += (int32_t)(now - s_times[i]) >= 0;
    return shown;
}

static float clamp01(float v)
{
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

void scr_status_tick(uint32_t now)
{
    if (s_done) return;
    const sk_sonos_state_t *st = &ui.st;
    float t = (float)lv_tick_diff(now, s_boot) / INTRO_MS;
    float e = ui_ease_out(clamp01(t)), e_text = ui_ease_out(clamp01(t - 0.25f));
    bool error = st->status == SK_STATUS_ERROR, searching = st->status == SK_STATUS_DISCOVERING;
    bool glass = ui_glass_on();

    /* Lautsprecher da, das Ergebnis steht zum Lesen: diese Zeit zum Vorabrechnen nutzen, eine Seite je Takt.
     * Erst jetzt, weil Räume und Listen ihre Schriftzeichen aus den Daten bekommen. */
    if (s_ready && s_warm < 1 && !ui_apps_running() && lv_tick_diff(now, s_boot) >= INTRO_MS) {
        uint32_t t0 = lv_tick_get();
        s_warm = ui_nav_warm();
        s_warm_t = lv_tick_get();
        printf("[ui] Startbild: Seite vorab gezeichnet, %u ms\n", (unsigned)lv_tick_elaps(t0));
    } else if (ui_apps_running()) {
        s_warm = 1; /* KnobOS: rechnet unter seinem eigenen Startbild */
    }

    /* Überblenden in den ersten Screen */
    if (s_ready) {
        int32_t since = (int32_t)(now - fade_start());
        int32_t fade_ms = s_again ? AGAIN_FADE_MS : SPLASH_FADE_MS;
        if (since >= fade_ms) {
            s_done = true;
            lv_obj_set_hidden(s_root, true);
            return;
        }
        float k = since > 0 ? ui_ease_in_out((float)since / fade_ms) : 0;
        ui_opa(s_root, 1 - k);
    }

    /* Hintergrund und Knopf */
    /* Akzent wie im Klassisch-Design: gleitet vom Standard zur Farbe des Covers. Im Glas aufgehellt
     * (GLASS_ACCENT_WHITE Weißanteil), damit Bogen und Schweif auf dem Nebel leuchten */
    lv_color_t mid = lv_color_make(40, 40, 60);
    lv_color_t accent = error ? COL_ERROR : glass ? ui_mix(UI_COL_WHITE, ui.accent, GLASS_ACCENT_WHITE) : ui.accent;
    if (glass && !s_aurora) make_aurora();
    bool fog = glass && s_aurora;
    if (fog && lv_image_get_src(s_bg) != &s_aurora_dsc) lv_image_set_src(s_bg, &s_aurora_dsc);
    lv_obj_set_hidden(s_bg, !fog);
    if (fog) { /* Glasscheibe: einmal gerechnet, wächst beim Einlaufen leicht und wird sichtbar */
        ui_glass_style_t gs;
        ui_glass_style(&gs, 0.12f, UI_COL_BLACK, 0);
        ui_glass_place_on(&s_glass, s_aurora, 1, UI_R - GLASS_R, UI_R - GLASS_R, 2 * GLASS_R, 2 * GLASS_R, GLASS_R,
                          &gs, e);
        lv_image_set_pivot(s_glass.img, GLASS_R, GLASS_R);
        lv_image_set_scale(s_glass.img, (uint32_t)lroundf(256 * (0.86f + 0.14f * e)));
    } else {
        ui_glass_hide(&s_glass);
    }
    for (int i = 0; i < 2; i++) {
        lv_obj_set_hidden(s_knob[i], glass);
        ui_opa(s_knob[i], e);
    }

    /* Bogen bis zum Anschlag, Zeiger am Ende */
    int32_t end = DIAL_FROM + (int32_t)lroundf(DIAL_SPAN * e);
    lv_arc_set_angles(s_dial, DIAL_FROM, end > DIAL_FROM ? end : DIAL_FROM);
    lv_color_t track = glass ? ui_mix(mid, UI_COL_WHITE, 1 - 0.18f * e) : ui_mix(lv_color_make(40, 40, 44), UI_COL_BLACK, e);
    lv_obj_set_style_arc_color(s_dial, track, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_dial, accent, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(s_dial, e > 0.01f ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_INDICATOR);
    float a = (float)end * (float)M_PI / 180, r_in = glass ? DIAL_R - 26 : DIAL_R - 40, r_out = glass ? DIAL_R - 14 : DIAL_R - 26;
    s_ptr_pts[0] = (lv_point_precise_t){UI_R + r_in * cosf(a), UI_R + r_in * sinf(a)};
    s_ptr_pts[1] = (lv_point_precise_t){UI_R + r_out * cosf(a), UI_R + r_out * sinf(a)};
    lv_line_set_points(s_pointer, s_ptr_pts, 2);
    lv_obj_set_style_line_color(s_pointer, glass ? ui_mix(UI_COL_WHITE, mid, e) : UI_COL_WHITE, 0);
    lv_obj_set_hidden(s_pointer, e <= 0.05f);
    ui_opa(s_pointer, glass ? 1 : e);

    /* Wortmarke gleitet von unten herein */
    lv_style_set_text_color(lv_span_get_style(s_span_knob), glass ? UI_COL_LIGHT : UI_COL_GREY);
    lv_obj_update_layout(s_mark);
    int32_t w = lv_obj_get_width(s_mark);
    lv_obj_set_pos(s_mark, UI_R - w / 2, UI_R + DIAL_R + 40 + (int32_t)lroundf((1 - e_text) * 14) - 4);
    ui_opa(s_mark, e_text);
    lv_obj_set_hidden(s_mark, e_text <= 0.01f);
    if (scr_opts_version()) ui_opa(s_ver, e_text); /* mit dem Schriftzug */

    /* Kometenschweif am Rand, solange gesucht wird */
    float strength = (searching ? 0.9f : 0.0f) * e;
    /* LVGL rechnet Bögen in ganzen Grad: Grenzen der Stücke auf ganze Grad legen, damit benachbarte
     * Stücke ohne Lücke und ohne Überlappung aneinanderstoßen */
    int32_t head = (int32_t)fmodf((float)now / 1000.0f * COMET_SPEED, 360.0f) - 90 + 360;
    for (int i = 0; i < COMET_PARTS; i++) {
        lv_obj_t *c = s_comet[i];
        float opa = strength * powf(1 - (i + 0.5f) / COMET_PARTS, 1.6f); /* Mitte des Stücks */
        int32_t a1 = head - (int32_t)lroundf(COMET_LEN * i / COMET_PARTS);
        int32_t a0 = head - (int32_t)lroundf(COMET_LEN * (i + 1) / COMET_PARTS);
        lv_obj_set_hidden(c, opa <= 0.01f || a1 <= a0);
        if (opa <= 0.01f || a1 <= a0) continue;
        int32_t s0 = a0 % 360;
        lv_arc_set_bg_angles(c, s0, s0 + (a1 - a0));
        if (!lv_color_eq(lv_obj_get_style_arc_color(c, LV_PART_MAIN), accent)) {
            lv_obj_set_style_arc_color(c, accent, LV_PART_MAIN);
        }
        lv_opa_t o = (lv_opa_t)(opa * 255);
        if (lv_obj_get_style_arc_opa(c, LV_PART_MAIN) != o) lv_obj_set_style_arc_opa(c, o, LV_PART_MAIN);
    }

    /* Gerätepunkte: ploppen mit leichtem Überschwingen auf */
    int shown = queue_dots(st->found, now), k = s_n_times < DOTS_MAX ? s_n_times : DOTS_MAX;
    if (k > st->found) k = st->found;
    float x0 = UI_R - (k - 1) * DOT_GAP / 2.0f;
    for (int i = 0; i < DOTS_MAX; i++) {
        float age = i < k ? (float)(int32_t)(now - s_times[i]) / DOT_POP_MS : 0;
        lv_obj_set_hidden(s_dots[i], age <= 0);
        if (age <= 0) continue;
        float p = clamp01(age), sc = 1 + 0.35f * sinf((float)M_PI * p) * (1 - p) * 2;
        int32_t d = (int32_t)lroundf(2 * DOT_R * p * sc);
        if (d < 1) d = 1;
        lv_obj_set_size(s_dots[i], d, d);
        lv_obj_set_pos(s_dots[i], (int32_t)lroundf(x0 + i * DOT_GAP) - d / 2, DOTS_Y - d / 2);
        ui_bg(s_dots[i], accent);
    }

    /* Infozeilen: zählen im Takt der Punkte mit; das Ergebnis mit Räumen erst, wenn alle Punkte da sind */
    char found[64] = "";
    int rooms = 0;
    for (int i = 0; i < st->topo.n_groups; i++) rooms += st->topo.groups[i].n_members;
    if (st->found && rooms && shown >= st->found) {
        snprintf(found, sizeof found, rooms == 1 ? TR("%d Lautsprecher in %d Raum") : TR("%d Lautsprecher in %d Räumen"), st->found, rooms);
    } else if (shown) {
        snprintf(found, sizeof found, TR("%d Lautsprecher gefunden"), shown);
    }
    const char *l1 = "", *l2 = "";
    lv_color_t c1 = glass ? UI_COL_LIGHT : UI_COL_GREY, c2 = glass ? UI_COL_GREY : UI_COL_DIM;
    bool bold = true;
    if (error) {
        l1 = TR(st->message);
        l2 = TR("Gleiches WLAN wie die Lautsprecher?");
        c1 = COL_ERROR;
    } else if (t > 0.6f && (found[0] || searching)) {
        if (found[0]) {
            l1 = found;
            if (searching) l2 = TR(st->message);
        } else {
            l1 = st->message[0] ? TR(st->message) : TR("Verbinde …");
            bold = false;
        }
    }
    const lv_font_t *f1 = ui_font(bold ? 15 : 14, bold ? UI_FONT_SEMIBOLD : UI_FONT_REGULAR);
    if (lv_obj_get_style_text_font(s_line1, 0) != f1) lv_obj_set_style_text_font(s_line1, f1, 0);
    ui_text(s_line1, l1);
    ui_text(s_line2, l2);
    ui_color(s_line1, c1);
    ui_color(s_line2, c2);
    ui_label_center(s_line1, LINE1_Y, 28, false); /* knapper Rand: die Zeilen liegen tief im Kreis */
    ui_label_center(s_line2, LINE2_Y, 22, false);
}
