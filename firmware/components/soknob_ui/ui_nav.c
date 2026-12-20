/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_nav.c – Eingaben, Navigation und Übergänge (on_press … go, _slide, _live_* in emulator.py).
 *
 * Navigation als senkrechter Stapel:
 *
 *        Klang                 ↑ Wischen nach unten / ↓ Wischen nach oben
 *        Räume | Einstellungen
 *        ── Wiedergabe ──
 *        Musikauswahl (Zuletzt | Favoriten | Playlists) bzw. Warteschlange
 *        Wiedergabe & Sortierung
 *
 * Eingaben: Eine unsichtbare Fläche über allem nimmt Touch entgegen und erkennt Tippen, Wischen,
 * langes Drücken (0,5 s, Mehr-Menü) und Halten (3 s, Standby) – wie im Emulator, statt LVGLs
 * eigener Klick-Logik. Getippt wird über Trefferkreise, die die Screens beim Aufbau eintragen.
 *
 * Übergänge: Vor dem Wechsel wird der sichtbare Inhalt einmal als Bild festgehalten
 * (lv_snapshot_take). Danach baut sich der neue Screen auf, und beide gleiten gegeneinander:
 *   - senkrecht (Bereichswechsel): 3D-Würfel (cube_frame, Einstellung „Wechsel“), oder der neue
 *     schiebt sich über den alten, der langsamer weicht und abdunkelt (slide_frame im Emulator);
 *   - waagerecht (Seiten eines Bereichs): beide als runde Scheiben nebeneinander (page_frame).
 * Wischen koppelt den Übergang an den Finger; beim Loslassen geht es weiter oder federt zurück.
 * Auf dem Gerät kostet das pro Bild nur zwei Kopien (PPA), das Festhalten einmal ein Rendern.
 * Der Würfel rechnet jedes Bild selbst (ui_cube.c, spaltenweise); den neuen Screen hält er neu fest,
 * wenn sich dort etwas geändert hat (Laden, Einblenden), höchstens alle CUBE_RESNAP_MS. Ein
 * Festhalten zeichnet den ganzen Screen und kostet auf dem Gerät ~25 ms.
 */
#include "ui_priv.h"
#include "ui_script.h"
#include "ui_cube.h"
#include "ui_gesture.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Zeiten und Schwellen (screens/common.py) */
#define SWIPE_MIN      50   /* Pixel für einen Wisch */
#define SKIP_SWIPE_MIN 90   /* Wiedergabe: waagerecht wischen springt zum Nachbartitel */
#define TAP_MAX        16   /* bis hierhin zählt die Bewegung als Tippen (Finger zittert auf kleinem Display) */
#define LONG_PRESS_MS  500
#define HOLD_MS        3000
#define HOLD_SHOW_MS   800  /* ab hier zeigt ein Ring am Rand, wie lange noch */
/* Weiterlaufen oder Zurückfedern beim Loslassen: ui_gesture.c */
#define PAGE_GAP       18
#define SLIDE_PARALLAX 0.3f
#define CUBE_RESNAP_MS 250 /* Würfel: neuen Screen höchstens so oft neu festhalten */
#define RIPPLE_MS      380 /* Tippwelle: Dauer */
#define RIPPLES        3   /* höchstens so viele gleichzeitig */

/* senkrechte Lage im Stapel (POS im Emulator) */
static const int POS[SCR_COUNT] = {
    [SCR_SOUND] = -2, [SCR_ROOMS] = -1, [SCR_GROUPEDIT] = -1, [SCR_NOW] = 0, [SCR_MUSIC] = 1, [SCR_SETTINGS] = 2,
    [SCR_PLAYER] = 1, [SCR_QUEUE] = 1, /* seitlich nach langem Drücken, nach unten zurück */
};

const char *ui_editing;

static ui_screen_t s_screen = SCR_NOW;
static lv_obj_t *s_stage, *s_menu, *s_menu_bg, *s_old, *s_input, *s_hold_ring;
static lv_obj_t *s_cube;          /* Würfel: fertig gerechnetes Bild über allem */
static lv_image_dsc_t s_cube_dsc;
static uint16_t *s_cube_px;
static lv_obj_t *s_page_mask;     /* Seitenwechsel: schwarze Ecken über dem neuen Screen (rund ohne Ebene) */
static ui_header_t s_header;

/* ------------------------------------------------------------------ Trefferkreise */

#define MAX_HITS 48
typedef struct {
    int id;
    int32_t x, y, r;
} hit_t;
static hit_t s_hits[MAX_HITS];
static int s_n_hits;

void ui_hits_clear(void)
{
    s_n_hits = 0;
}

void ui_hit_add(int id, int32_t x, int32_t y, int32_t r)
{
    if (s_n_hits < MAX_HITS) s_hits[s_n_hits++] = (hit_t){id, x, y, r};
}

int ui_hit_test(int32_t x, int32_t y)
{
    /* Nächster Trefferkreis, mit Fingertoleranz: knapp daneben zählt noch, bei Überlappung gewinnt
     * der Kreis, dessen Rand am nächsten liegt */
    int best = HIT_NONE;
    float best_d = (float)UI_TOUCH_SLACK;
    for (int i = 0; i < s_n_hits; i++) {
        float d = hypotf((float)(x - s_hits[i].x), (float)(y - s_hits[i].y)) - (float)s_hits[i].r;
        if (d <= best_d) {
            best_d = d;
            best = s_hits[i].id;
        }
    }
    return best;
}

/* ------------------------------------------------------------------ Listen und Feder */

#define MAX_LISTS 24
static ui_list_t s_lists[MAX_LISTS];
static int s_n_lists;

ui_list_t *ui_list(const char *key, int count)
{
    ui_list_t *l = NULL;
    for (int i = 0; i < s_n_lists; i++) {
        if (!strcmp(s_lists[i].key, key)) l = &s_lists[i];
    }
    if (!l && s_n_lists < MAX_LISTS) l = &s_lists[s_n_lists++];
    else if (!l) { /* voll: die am längsten unbenutzte Liste ersetzen (nicht immer dieselbe) */
        l = &s_lists[0];
        for (int i = 1; i < MAX_LISTS; i++) {
            if ((int32_t)(s_lists[i].used - l->used) < 0) l = &s_lists[i];
        }
    }
    if (strcmp(l->key, key) != 0) {
        memset(l, 0, sizeof *l);
        snprintf(l->key, sizeof l->key, "%s", key);
    }
    l->used = lv_tick_get();
    if (count > 0 && l->sel > count - 1) l->sel = count - 1;
    if (l->sel < 0) l->sel = 0;
    return l;
}

void ui_list_move(ui_list_t *l, int count, int n)
{
    int before = l->sel, v = l->sel + n;
    l->sel = v < 0 ? 0 : v > count - 1 ? count - 1 : v;
    if (l->sel != before) {
        ui_haptic(0);
    } else {
        l->vel += UI_RUBBER_KICK * (n > 0 ? 1 : -1);
        ui_haptic(1);
    }
}

void ui_list_jump(ui_list_t *l, int sel)
{
    l->sel = sel < 0 ? 0 : sel;
    l->pos = (float)l->sel;
    l->vel = 0;
}

/* Gestaffeltes Einblenden nach dem Laden (motion.appear): Mitte zuerst, Nachbarn je STAGGER später */
#define APPEAR_STAGGER_MS 35
#define APPEAR_MS         UI_DUR_MEDIUM
float ui_list_appear(ui_list_t *l, int dist, float *dy)
{
    *dy = 0;
    if (!l->appear_t) return 1;
    if (l->appear_t == UI_APPEAR_NEXT) l->appear_t = lv_tick_get() | 1; /* beginnt mit diesem Bild */
    int32_t el = (int32_t)lv_tick_elaps(l->appear_t);
    float k = ui_ease_out((float)(el - dist * APPEAR_STAGGER_MS) / APPEAR_MS);
    *dy = (1 - k) * 14;
    if (el > APPEAR_MS + 4 * APPEAR_STAGGER_MS) l->appear_t = 0;
    return k;
}

void ui_lists_appear_again(void)
{
    for (int i = 0; i < s_n_lists; i++) s_lists[i].appear_t = UI_APPEAR_NEXT;
}

void ui_spring_step(float *pos, float *vel, float target, float dt, float omega, float zeta)
{
    int n = (int)ceilf(dt * 120);
    if (n < 1) n = 1;
    float h = dt / (float)n;
    for (int i = 0; i < n; i++) {
        *vel += (omega * omega * (target - *pos) - 2 * zeta * omega * *vel) * h;
        *pos += *vel * h;
    }
}

float ui_ease_out(float t)
{
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float u = 1 - t;
    return 1 - u * u * u * u;
}

float ui_ease_in_out(float t)
{
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2;
}

/* Federn aller Listen einen Schritt weiter */
static void step_lists(float dt)
{
    for (int i = 0; i < s_n_lists; i++) {
        ui_list_t *l = &s_lists[i];
        if (l->held) continue; /* folgt dem Finger */
        float target = (float)l->sel;
        if (fabsf(target - l->pos) > 0.002f || fabsf(l->vel) > 0.01f) {
            ui_spring_step(&l->pos, &l->vel, target, dt, UI_SPRING_LIST);
        } else {
            l->pos = target;
            l->vel = 0;
        }
    }
}

/* ------------------------------------------------------------------ Übergänge */

typedef enum { TR_SLIDE_Y, TR_CUBE, TR_PAGE_X, TR_FADE } tr_kind_t;

typedef struct {
    ui_screen_t screen;
    int music_page;
    const char *editing;
    char sound_uuid[SK_UUID_LEN];
} nav_snap_t;

static struct {
    bool active, live, has_revert;
    tr_kind_t kind;
    int dir;
    float p0, p1, p;
    uint32_t t0;
    lv_draw_buf_t *buf;
    lv_draw_buf_t *new_buf; /* Würfel: neuer Screen */
    uint32_t new_t;         /* … festgehalten um */
    bool stage_dirty;       /* seitdem etwas außerhalb des Würfels ungültig geworden */
    bool self;              /* der Würfel ändert gerade selbst etwas (zählt nicht als Änderung) */
    bool frozen;            /* Würfel: Bühne verborgen, wird nicht mehr aufgebaut (siehe apply_transition) */
    nav_snap_t revert;
} s_tr;

bool ui_nav_stage_frozen(void)
{
    return s_tr.frozen;
}

static void render(uint32_t now, float dt);

/* Bühne nach dem Würfel wieder zeigen und sofort aufbauen (verborgen lief nur der Zustand) */
static void thaw_stage(void)
{
    if (!s_tr.frozen) return;
    s_tr.frozen = false;
    lv_obj_set_hidden(s_stage, false);
    uint32_t now = lv_tick_get();
    render(now, 0);
    if (s_screen == SCR_NOW) scr_playback_tick(now);
}

/* Merkt, ob sich während des Würfels etwas am neuen Screen ändert (nur dann neu festhalten) */
static void stage_invalidated_cb(lv_event_t *e)
{
    (void)e;
    if (s_tr.active && !s_tr.self) s_tr.stage_dirty = true;
}

static nav_snap_t snapshot_nav(void)
{
    nav_snap_t s = {s_screen, scr_music_get_page(), ui_editing, ""};
    snprintf(s.sound_uuid, sizeof s.sound_uuid, "%s", scr_sound_get_uuid());
    return s;
}

static void show_screen(void);

static void restore_nav(const nav_snap_t *s)
{
    s_screen = s->screen;
    scr_music_set_page(s->music_page);
    ui_editing = s->editing;
    if (strcmp(scr_sound_get_uuid(), s->sound_uuid) != 0) scr_sound_set_uuid(s->sound_uuid);
    show_screen();
}

bool ui_nav_busy(void)
{
    return s_tr.active;
}

static void render(uint32_t now, float dt);

/* ------------------------------------------------------------------ runde Scheiben ohne Ebenen */

/* Der waagerechte Seitenwechsel zeigt beide Screens als runde Scheiben. Früher per clip_corner mit
 * Kreisradius: Dafür zeichnet LVGL jedes Objekt in jedem Bild in eine eigene ARGB8888-Ebene über den
 * ganzen Schirm (466 × 466 × 4 Bytes), maskiert sie und mischt sie zurück – zwei solche Ebenen je Bild
 * (alter und neuer Screen) kosteten auf dem Gerät ein Vielfaches einer einfachen Kopie.
 * Jetzt: Der alte Screen ist ein Schnappschuss; der Kreis wird einmal hineingerechnet (Ecken schwarz).
 * Über dem lebenden neuen Screen liegen vier schmale A8-Masken (schwarze Ecken), die mit ihm wandern –
 * wie der Randschatten der Wiedergabe. Pro Bild bleiben eine Kopie und eine Maskenmischung am Rand. */

/* Deckung des Kreises (0 außen … 1 innen) für Pixel x, y, mit weicher Kante über einen Pixel */
static float disc_cover(int32_t x, int32_t y)
{
    float dx = (float)x + 0.5f - UI_R, dy = (float)y + 0.5f - UI_R;
    float d = UI_R - sqrtf(dx * dx + dy * dy) + 0.5f;
    return d < 0 ? 0 : d > 1 ? 1 : d;
}

/* Breite des Randstreifens, außerhalb dessen der Kreis jede Zeile bzw. Spalte voll deckt */
#define DISC_STRIP ((int32_t)ceilf(UI_R - (UI_R - 1) * 0.70710678f) + 2)

/* Schnappschuss (RGB565) außerhalb des Kreises schwarz machen; je Zeile nur die Ränder */
static void disc_bake(lv_draw_buf_t *b)
{
    if (!b || b->header.cf != LV_COLOR_FORMAT_RGB565 || b->header.w != UI_D || b->header.h != UI_D) return;
    for (int32_t y = 0; y < UI_D; y++) {
        uint16_t *row = (uint16_t *)(b->data + (size_t)y * b->header.stride);
        float dy = (float)y + 0.5f - UI_R, inner = (UI_R - 1.0f) * (UI_R - 1.0f) - dy * dy;
        int32_t edge = inner > 0 ? UI_R - (int32_t)sqrtf(inner) + 1 : UI_R; /* bis hier kann Rand sein */
        for (int32_t i = 0; i < edge && i < UI_D - 1 - i; i++) {
            int32_t xs[2] = {i, UI_D - 1 - i};
            for (int k = 0; k < 2; k++) {
                float c = disc_cover(xs[k], y);
                if (c >= 1) continue;
                uint16_t p = row[xs[k]];
                uint32_t r = (uint32_t)(((p >> 11) & 0x1F) * c + 0.5f), g = (uint32_t)(((p >> 5) & 0x3F) * c + 0.5f),
                         bl = (uint32_t)((p & 0x1F) * c + 0.5f);
                row[xs[k]] = (uint16_t)((r << 11) | (g << 5) | bl);
            }
        }
    }
}

/* Vier A8-Streifen (oben, unten, links, rechts): deckend schwarz außerhalb des Kreises */
static void page_mask_create(lv_obj_t *parent)
{
    static lv_image_dsc_t dsc[4];
    const int32_t b = DISC_STRIP;
    const int32_t rect[4][4] = {{0, 0, UI_D, b}, {0, UI_D - b, UI_D, b}, {0, b, b, UI_D - 2 * b},
                                {UI_D - b, b, b, UI_D - 2 * b}};
    s_page_mask = ui_plain(parent);
    lv_obj_set_size(s_page_mask, UI_D, UI_D);
    lv_obj_set_hidden(s_page_mask, true);
    for (int i = 0; i < 4; i++) {
        int32_t x0 = rect[i][0], y0 = rect[i][1], w = rect[i][2], h = rect[i][3];
        uint8_t *px = malloc((size_t)w * h);
        if (!px) continue;
        for (int32_t y = 0; y < h; y++) {
            for (int32_t x = 0; x < w; x++) {
                px[(size_t)y * w + x] = (uint8_t)lroundf(255 * (1 - disc_cover(x0 + x, y0 + y)));
            }
        }
        lv_image_dsc_t *d = &dsc[i];
        memset(d, 0, sizeof *d);
        d->header.magic = LV_IMAGE_HEADER_MAGIC;
        d->header.cf = LV_COLOR_FORMAT_A8;
        d->header.w = (uint32_t)w;
        d->header.h = (uint32_t)h;
        d->header.stride = (uint32_t)w;
        d->data = px;
        d->data_size = (uint32_t)(w * h);
        lv_obj_t *img = lv_image_create(s_page_mask);
        lv_obj_set_clickable(img, false);
        lv_image_set_src(img, d);
        lv_obj_set_pos(img, x0, y0);
        lv_obj_set_style_image_recolor(img, UI_COL_BLACK, 0);
        lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    }
}

/* o direkt unter bzw. über ref legen (gleicher Elternteil), egal wo o vorher lag */
static void place_below(lv_obj_t *o, lv_obj_t *ref)
{
    int32_t io = lv_obj_get_index(o), ir = lv_obj_get_index(ref);
    lv_obj_move_to_index(o, io < ir ? ir - 1 : ir);
}

static void place_above(lv_obj_t *o, lv_obj_t *ref)
{
    int32_t io = lv_obj_get_index(o), ir = lv_obj_get_index(ref);
    lv_obj_move_to_index(o, io < ir ? ir : ir + 1);
}

/* Sichtbaren Inhalt festhalten und den Übergang vorbereiten */
static void begin(tr_kind_t kind, int dir)
{
    thaw_stage(); /* läuft noch ein Würfel: Bühne für den Schnappschuss wieder zeigen */
    if (s_tr.active) { /* läuft noch: sofort beenden */
        lv_draw_buf_destroy(s_tr.buf);
        s_tr.buf = NULL;
        if (s_tr.new_buf) lv_draw_buf_destroy(s_tr.new_buf);
        s_tr.new_buf = NULL;
        lv_obj_set_hidden(s_cube, true);
    }
    if (kind == TR_CUBE && !s_cube_px) {
        lv_display_add_event_cb(lv_display_get_default(), stage_invalidated_cb, LV_EVENT_INVALIDATE_AREA, NULL);
        s_cube_px = malloc((size_t)UI_D * UI_D * 2);
        if (!s_cube_px) {
            kind = TR_SLIDE_Y; /* kein Speicher: schieben */
        } else {
            s_cube_dsc.data = (const uint8_t *)s_cube_px;
            lv_image_set_src(s_cube, &s_cube_dsc);
        }
    }
    render(lv_tick_get(), 0); /* aktuellen Stand sicher gezeichnet */
    lv_obj_set_pos(s_stage, 0, 0);
    s_tr.buf = ui_snapshot(s_stage, LV_COLOR_FORMAT_RGB565);
    s_tr.active = s_tr.buf != NULL;
    if (!s_tr.active) return; /* kein Speicher: ohne Übergang wechseln */
    s_tr.kind = kind;
    s_tr.dir = dir;
    s_tr.p0 = 0;
    s_tr.p1 = 1;
    s_tr.p = 0;
    s_tr.live = false;
    s_tr.has_revert = false;
    s_tr.t0 = lv_tick_get();
    bool round = kind == TR_PAGE_X;
    if (round) disc_bake(s_tr.buf); /* einmal: alter Screen als runde Scheibe */
    lv_image_set_src(s_old, s_tr.buf);
    lv_obj_set_pos(s_old, 0, 0);
    lv_obj_set_style_opa(s_old, LV_OPA_COVER, 0);
    lv_obj_set_style_image_recolor_opa(s_old, 0, 0);
    lv_obj_set_pos(s_page_mask, 0, 0);
    lv_obj_set_hidden(s_page_mask, !round); /* neuer Screen: Ecken abdecken, wandert mit (apply_transition) */
    /* Schieben: neuer Inhalt liegt über dem alten; Überblenden: alter liegt oben und wird durchsichtig */
    if (kind == TR_FADE) place_above(s_old, s_page_mask); /* über Bühne und (verborgener) Maske */
    else place_below(s_old, s_stage);
    lv_obj_set_hidden(s_old, false);
    ui_lists_appear_again(); /* neue Inhalte blenden gestaffelt ein */
}

static void finish(void)
{
    thaw_stage();
    lv_obj_set_hidden(s_old, true);
    lv_obj_set_hidden(s_cube, true);
    lv_image_set_src(s_old, NULL);
    lv_draw_buf_destroy(s_tr.buf);
    s_tr.buf = NULL;
    if (s_tr.new_buf) lv_draw_buf_destroy(s_tr.new_buf);
    s_tr.new_buf = NULL;
    s_tr.active = false;
    lv_obj_set_pos(s_stage, 0, 0);
    lv_obj_set_hidden(s_page_mask, true);
    if (s_tr.p1 == 0.0f && s_tr.has_revert) restore_nav(&s_tr.revert); /* zurückgefedert */
}

/* Lage beider Bilder für Fortschritt p */
static void apply_transition(float p)
{
    float e = p < 0 ? 0 : p > 1 ? 1 : p;
    int d = s_tr.dir;
    switch (s_tr.kind) {
    case TR_SLIDE_Y: {
        lv_obj_set_pos(s_old, 0, (int32_t)lroundf(-d * e * UI_D * SLIDE_PARALLAX));
        lv_obj_set_style_image_recolor_opa(s_old, (lv_opa_t)(0.55f * e * 255), 0);
        lv_obj_set_pos(s_stage, 0, (int32_t)lroundf(d * (1 - e) * UI_D));
        break;
    }
    case TR_CUBE: {
        uint32_t now = lv_tick_get();
        s_tr.self = true;
        if (!s_tr.new_buf || (!s_tr.frozen && s_tr.stage_dirty && lv_tick_diff(now, s_tr.new_t) >= CUBE_RESNAP_MS)) {
            s_tr.stage_dirty = false;
            lv_obj_set_pos(s_stage, 0, 0);
            lv_obj_update_layout(s_stage);
            LV_PROFILER_BEGIN_TAG("sk_cube_snapshot");
            lv_draw_buf_t *nb = ui_snapshot(s_stage, LV_COLOR_FORMAT_RGB565);
            LV_PROFILER_END_TAG("sk_cube_snapshot");
            if (nb) {
                if (s_tr.new_buf) lv_draw_buf_destroy(s_tr.new_buf);
                s_tr.new_buf = nb;
                s_tr.new_t = now;
            }
        }
        if (!s_tr.new_buf || s_tr.buf->header.stride != UI_D * 2 || s_tr.new_buf->header.stride != UI_D * 2) {
            s_tr.kind = TR_SLIDE_Y; /* unerwartetes Format: schieben */
            lv_obj_set_hidden(s_cube, true);
            s_tr.self = false;
            apply_transition(p);
            return;
        }
        LV_PROFILER_BEGIN_TAG("sk_cube_frame");
        uint64_t t0 = ui_frames_clock();
        ui_cube_frame((const uint16_t *)s_tr.buf->data, (const uint16_t *)s_tr.new_buf->data, s_cube_px, UI_D, e, d,
                      true);
        ui_frames_extra(t0);
        LV_PROFILER_END_TAG("sk_cube_frame");
        lv_image_cache_drop(&s_cube_dsc); /* Inhalt ändert sich an Ort und Stelle */
        lv_obj_set_hidden(s_old, true);
        lv_obj_set_hidden(s_cube, false);
        lv_obj_invalidate(s_cube);
        /* Bühne einfrieren: Man sieht nur das Würfelbild. Am Gerät (18.12.) kostete das Weiterbauen der
         * verborgenen Screens ~8 ms je Bild und das erneute Festhalten (Listen blenden ein, Lauftext)
         * je Übergang 1–2 Schnappschüsse à ~25 ms. Neue Inhalte erscheinen dafür erst am Ende. */
        if (!s_tr.frozen) {
            s_tr.frozen = true;
            lv_obj_set_hidden(s_stage, true);
        }
        s_tr.self = false;
        break;
    }
    case TR_PAGE_X: {
        float shift = UI_D + PAGE_GAP;
        lv_obj_set_pos(s_old, (int32_t)lroundf(-d * e * shift), 0);
        int32_t x_new = (int32_t)lroundf(d * (1 - e) * shift);
        lv_obj_set_pos(s_stage, x_new, 0);
        lv_obj_set_pos(s_page_mask, x_new, 0); /* Ecken wandern mit dem neuen Screen */
        break;
    }
    case TR_FADE:
        lv_obj_set_style_opa(s_old, (lv_opa_t)((1 - e) * 255), 0);
        break;
    }
}

static void step_transition(uint32_t now)
{
    if (!s_tr.active) return;
    float p;
    if (s_tr.live) {
        p = s_tr.p;
    } else {
        float span = fabsf(s_tr.p1 - s_tr.p0);
        bool long_ = s_tr.kind == TR_CUBE || (s_tr.kind == TR_FADE && ui_cfg.transition == 0);
        float dur = (long_ ? UI_DUR_LONG : UI_DUR_MEDIUM) * span;
        if (dur < 120) dur = 120;
        float t = (float)lv_tick_diff(now, s_tr.t0) / dur;
        if (t >= 1) {
            finish();
            return;
        }
        /* ganzer Wechsel: weich an- und auslaufen; Rest nach dem Loslassen: nur auslaufen */
        float k = s_tr.p0 == 0.0f && s_tr.p1 == 1.0f ? ui_ease_in_out(t) : ui_ease_out(t);
        p = s_tr.p0 + (s_tr.p1 - s_tr.p0) * k;
    }
    apply_transition(p);
}

void ui_nav_slide(int direction)
{
    begin(TR_PAGE_X, direction);
    apply_transition(0);
}

/* ------------------------------------------------------------------ Screens wechseln */

ui_screen_t ui_nav_screen(void)
{
    return s_screen;
}


lv_obj_t *ui_menu_root(void)
{
    return s_menu;
}

struct ui_header_s *ui_menu_header(void)
{
    return &s_header;
}

static void show_screen(void)
{
    bool now = s_screen == SCR_NOW;
    lv_obj_set_hidden(scr_playback_root(), !now);
    if (now) scr_playback_tick(lv_tick_get()); /* verborgen lief nur der Zustand: jetzt aufbauen */
    lv_obj_set_hidden(s_menu, now);
    ui_toast_y(0);
    ui_dirty();
}

static void enter(ui_screen_t screen)
{
    switch (screen) {
    case SCR_MUSIC: scr_music_enter(); break;
    case SCR_QUEUE: scr_queue_enter(); break;
    case SCR_ROOMS: scr_rooms_enter(); break;
    case SCR_GROUPEDIT: scr_groupedit_enter(); break;
    case SCR_SOUND: scr_sound_enter(); break;
    default: break;
    }
}

static void go(ui_screen_t screen, int direction, bool side)
{
    if (screen == s_screen) return;
    if (!direction) direction = POS[screen] > POS[s_screen] ? 1 : -1;
    tr_kind_t kind = side ? TR_PAGE_X : ui_cfg.transition == 0 ? TR_CUBE : TR_SLIDE_Y;
    if (screen == SCR_NOW && s_screen == SCR_MUSIC && ui_fly_begin()) kind = TR_FADE; /* Cover fliegt, Rest blendet über */
    begin(kind, direction);
    s_screen = screen;
    ui_editing = NULL;
    scr_actions_close();
    show_screen();
    enter(screen);
    render(lv_tick_get(), 0);
    if (s_tr.active) apply_transition(0);
}

void ui_nav_go(ui_screen_t screen, int direction)
{
    go(screen, direction, false);
}

/* Musikauswahl: Ebene senkrecht wechseln (Zuletzt, Favoriten, Spotify), Übergang wie zwischen Screens */
static void music_level(int page, int direction)
{
    tr_kind_t kind = ui_cfg.transition == 0 ? TR_CUBE : TR_SLIDE_Y;
    begin(kind, direction);
    ui_editing = NULL;
    scr_actions_close();
    scr_music_level(page);
    render(lv_tick_get(), 0);
    if (s_tr.active) apply_transition(0);
}

/* Musikauswahl betreten: von unten auf die erste Ebene, von oben auf die letzte; ohne Ebenen überspringen */
static void go_music(int direction)
{
    int n = scr_music_pages();
    if (!n) {
        ui_nav_go(direction > 0 ? SCR_SETTINGS : SCR_NOW, direction);
        return;
    }
    scr_music_level(direction > 0 ? 0 : n - 1); /* Musik ist verborgen: wirkt erst nach dem Schnappschuss */
    ui_nav_go(SCR_MUSIC, direction);
}

/* Seitlicher Wechsel zu einem anderen Screen (Warteschlange ⇄ Player), flach geblättert wie Seiten */
static void go_side(ui_screen_t screen, int direction)
{
    go(screen, direction, true);
}

/* swipe() im Emulator: Richtung je Screen auswerten */
static void swipe(int dir_x, int dir_y)
{
    if (!ui_wake() || s_tr.active || (scr_status_showing() || scr_wifi_showing())) return;
    ui_editing = NULL;
    if (scr_actions_open_now()) { /* Wischen schließt das Mehr-Menü */
        scr_actions_close();
        return;
    }
    bool up = dir_y < 0, down = dir_y > 0;
    int side = dir_x < 0 ? 1 : dir_x > 0 ? -1 : 0; /* nach links wischen = nächste Seite */
    switch (s_screen) {
    case SCR_NOW:
        if (up) go_music(1);
        else if (down) ui_nav_go(SCR_ROOMS, 0);
        else if (side) scr_playback_skip(side);
        break;
    case SCR_MUSIC: {
        int page = scr_music_get_page(), n = scr_music_pages();
        if (up && page + 1 < n) music_level(page + 1, 1);
        else if (up) ui_nav_go(SCR_SETTINGS, 0);
        else if (down && page > 0 && page < n) music_level(page - 1, -1);
        else if (down) ui_nav_go(SCR_NOW, 0);
        else if (side) scr_music_turn(side); /* Pfeiltasten; Wischen mit dem Finger: scroll_* */
        break;
    }
    case SCR_SETTINGS:
        if (scr_settings_swipe()) break; /* Spotify-Anmeldung: Wischen bricht ab */
        if (down) go_music(-1);
        break;
    case SCR_QUEUE: /* Seite 1 von 2 nach langem Drücken, daneben der Player */
        if (down) ui_nav_go(SCR_NOW, 0);
        else if (side > 0) go_side(SCR_PLAYER, 1);
        break;
    case SCR_PLAYER:
        if (down) ui_nav_go(SCR_NOW, 0);
        else if (side < 0) go_side(SCR_QUEUE, -1);
        break;
    case SCR_ROOMS:
        if (up) ui_nav_go(SCR_NOW, 0);
        else if (down) ui_nav_go(SCR_SOUND, 0);
        else if (side) scr_rooms_turn(side);
        break;
    case SCR_SOUND:
        if (up) ui_nav_go(SCR_ROOMS, 0);
        else if (side) scr_sound_page(side);
        break;
    case SCR_GROUPEDIT:
        if (up) ui_nav_go(SCR_ROOMS, -1);
        else if (side) scr_groupedit_turn(side);
        break;
    default:
        break;
    }
    ui_dirty();
}

/* Wischen beginnt: Wechsel sofort ausführen, den Übergang aber an den Finger koppeln */
static bool live_start(int dx, int dy)
{
    if (s_tr.active || (scr_status_showing() || scr_wifi_showing())) return false;
    nav_snap_t snap = snapshot_nav();
    swipe(dx, dy);
    if (!s_tr.active) return false;
    s_tr.live = true;
    s_tr.revert = snap;
    s_tr.has_revert = true;
    return true;
}

static void live_release(float progress, float recent, float along, uint32_t dur_ms)
{
    if (!s_tr.active || !s_tr.live) return;
    bool commit = ui_gesture_commit(progress, recent, along, dur_ms);
    s_tr.live = false;
    s_tr.t0 = lv_tick_get();
    s_tr.p0 = progress;
    s_tr.p1 = commit ? 1.0f : 0.0f;
    if (commit) s_tr.has_revert = false;
}

/* ------------------------------------------------------------------ Tippen, Drehen, Halten */

/* ------------------------------------------------------------------ Tippwelle */

/* Weicher heller Kreis, der vom Finger aus wächst und verblasst (draw_ripples im Emulator).
 * Ein LVGL-Objekt mit Radius je Welle; pro Bild ändern sich nur Größe und Deckkraft. */
static struct {
    lv_obj_t *obj;
    int32_t x, y;
    uint32_t t0;
    bool on;
} s_ripple[RIPPLES];

static void ripple_add(int32_t x, int32_t y)
{
    int k = 0; /* freie Welle, sonst die älteste */
    for (int i = 0; i < RIPPLES; i++) {
        if (!s_ripple[i].on) {
            k = i;
            break;
        }
        if ((int32_t)(s_ripple[i].t0 - s_ripple[k].t0) < 0) k = i;
    }
    s_ripple[k].x = x;
    s_ripple[k].y = y;
    s_ripple[k].t0 = lv_tick_get();
    s_ripple[k].on = true;
}

static void ripple_step(uint32_t now)
{
    for (int i = 0; i < RIPPLES; i++) {
        lv_obj_t *o = s_ripple[i].obj;
        float t = s_ripple[i].on ? (float)lv_tick_diff(now, s_ripple[i].t0) / RIPPLE_MS : 1;
        if (t >= 1) {
            s_ripple[i].on = false;
            lv_obj_set_hidden(o, true);
            continue;
        }
        int32_t r = 12 + (int32_t)lroundf(40 * ui_ease_out(t));
        lv_obj_set_size(o, 2 * r, 2 * r);
        lv_obj_set_pos(o, s_ripple[i].x - r, s_ripple[i].y - r);
        lv_obj_set_style_bg_opa(o, (lv_opa_t)(0.2f * (1 - t) * 255), 0);
        lv_obj_set_hidden(o, false);
    }
}

static void tap(int32_t x, int32_t y)
{
    if (!ui_wake()) return;
    if (scr_wifi_showing()) {
        scr_wifi_tap(x, y);
        return;
    }
    if (scr_status_showing() || s_tr.active) return;
    ripple_add(x, y);
    if (scr_actions_open_now()) {
        scr_actions_tap(x, y);
        return;
    }
    if (s_screen == SCR_NOW) {
        if (scr_volume_tap()) { /* Gruppe: Raum für den Drehring wählen */
            ui_haptic(2);
            return;
        }
        scr_playback_tap(x, y);
        return;
    }
    int hit = ui_hit_test(x, y);
    if (hit) ui_haptic(2);
    switch (s_screen) {
    case SCR_MUSIC: scr_music_tap(hit); break;
    case SCR_SETTINGS: scr_settings_tap(y); break;
    case SCR_PLAYER: scr_player_tap(y); break;
    case SCR_QUEUE: scr_queue_tap(hit); break;
    case SCR_ROOMS: scr_rooms_tap(hit, y); break;
    case SCR_GROUPEDIT: scr_groupedit_tap(hit); break;
    case SCR_SOUND: scr_sound_tap(y); break;
    default: break;
    }
    ui_dirty();
}

static void long_press(int32_t x, int32_t y);

void ui_nav_detent(int n, uint32_t dt_ms)
{
    if (!ui_wake() || (scr_status_showing() || scr_wifi_showing()) || s_tr.active) return;
    if (scr_actions_open_now()) {
        scr_actions_turn(n);
        return;
    }
    switch (s_screen) {
    case SCR_NOW: scr_volume_turn(n, dt_ms); return;
    case SCR_MUSIC: scr_music_turn(n); break;
    case SCR_SETTINGS: scr_settings_turn(n); break;
    case SCR_PLAYER: scr_player_turn(n); break;
    case SCR_QUEUE: scr_queue_turn(n); break;
    case SCR_ROOMS: scr_rooms_turn(n); break;
    case SCR_GROUPEDIT: scr_groupedit_turn(n); break;
    case SCR_SOUND: scr_sound_turn(n); break;
    default: break;
    }
    ui_dirty();
}

static bool s_queue_on_release; /* Wiedergabe lang gedrückt: beim Loslassen Warteschlange öffnen */

static void long_press(int32_t x, int32_t y)
{
    if ((scr_status_showing() || scr_wifi_showing()) || s_tr.active || scr_actions_open_now()) return;
    if (s_screen == SCR_NOW) {
        if (ui.st.track.source != SK_SOURCE_NONE) {
            ui_haptic(3);
            s_queue_on_release = true; /* erst beim Loslassen: wer weiter hält, will zur Uhr */
        }
        return;
    }
    int hit = ui_hit_test(x, y);
    if (hit != HIT_SELECT && hit != HIT_LEFT && hit != HIT_RIGHT) return;
    if (s_screen == SCR_MUSIC) scr_music_long_press(hit);
    else if (s_screen == SCR_QUEUE) scr_queue_long_press(hit);
}

/* ------------------------------------------------------------------ Touch-Erkennung */

#define TRAIL 12 /* gemerkte Touch-Punkte für die Geschwindigkeit am Ende (ui_gesture_speed) */

typedef struct {
    bool down, long_done, hold_done;
    int axis; /* 0 offen, 1 waagerecht, 2 senkrecht */
    int sign; /* Fingerrichtung, die den Live-Wechsel treibt (0 = keiner) */
    int live_moves;   /* Touch-Punkte, seit der neue Screen aufgebaut ist (Live-Wechsel) */
    bool live_slow;   /* der Aufbau hielt länger auf als das Fenster für den Schwung */
    bool cover; /* Wiedergabe: Cover folgt dem Finger (waagerecht) */
    ui_list_t *scroll; /* Karussell folgt dem Finger (waagerecht) */
    int scroll_n;
    int32_t scroll_pitch;
    float scroll_pos0;
    lv_point_t p0, last;
    uint32_t t0;
    struct {
        uint32_t t;
        lv_point_t p;
    } trail[TRAIL];
    int n_trail;
} drag_t;

static drag_t s_drag;

#define SCROLL_RUBBER 0.35f /* über das Ende hinaus zieht die Liste nur gedämpft */
#define SCROLL_FLICK_MS 220 /* Schwung: so weit, wie der Finger in dieser Zeit noch käme */
#define SCROLL_MAX_VEL 30.0f /* Einträge pro Sekunde */

static int clamp_sel(float pos, int n)
{
    int s = (int)lroundf(pos);
    return s < 0 ? 0 : s > n - 1 ? n - 1 : s;
}

/* Karussell folgt dem Finger: nach links ziehen zeigt die nächsten Einträge */
static void scroll_drag(drag_t *d, int32_t dx)
{
    ui_list_t *l = d->scroll;
    float pos = d->scroll_pos0 - (float)dx / (float)d->scroll_pitch, last = (float)(d->scroll_n - 1);
    if (pos < 0) pos *= SCROLL_RUBBER;
    else if (pos > last) pos = last + (pos - last) * SCROLL_RUBBER;
    l->pos = pos;
    int sel = clamp_sel(pos, d->scroll_n);
    if (sel != l->sel) {
        l->sel = sel;
        ui_haptic(0);
    }
    ui_dirty();
}

/* Loslassen: mit dem Schwung des Fingers weiter, dann auf einem Eintrag einrasten (Feder in step_lists) */
static void scroll_release(drag_t *d, float speed)
{
    ui_list_t *l = d->scroll;
    float items = -speed / (float)d->scroll_pitch; /* Einträge pro ms */
    int sel = clamp_sel(l->pos + items * SCROLL_FLICK_MS, d->scroll_n);
    if (sel != l->sel) ui_haptic(0);
    l->sel = sel;
    float vel = items * 1000;
    l->vel = vel > SCROLL_MAX_VEL ? SCROLL_MAX_VEL : vel < -SCROLL_MAX_VEL ? -SCROLL_MAX_VEL : vel;
    l->held = false;
    ui_dirty();
}

static void on_press(lv_point_t p)
{
    if (s_drag.scroll) s_drag.scroll->held = false; /* letzte Geste nie losgelassen: Liste wieder frei */
    memset(&s_drag, 0, sizeof s_drag);
    s_drag.down = true;
    s_drag.p0 = s_drag.last = p;
    s_drag.t0 = lv_tick_get();
    s_queue_on_release = false;
}

static void on_motion(lv_point_t p)
{
    drag_t *d = &s_drag;
    if (!d->down || d->long_done) return;
    d->last = p;
    int32_t dx = p.x - d->p0.x, dy = p.y - d->p0.y;
    if (d->n_trail == TRAIL) memmove(&d->trail[0], &d->trail[1], (TRAIL - 1) * sizeof d->trail[0]), d->n_trail = TRAIL - 1;
    d->trail[d->n_trail].t = lv_tick_get();
    d->trail[d->n_trail++].p = p;
    if (!d->axis && dx * dx + dy * dy > TAP_MAX * TAP_MAX) {
        d->axis = abs(dx) > abs(dy) ? 1 : 2;
        if (scr_actions_open_now()) { /* Wischen schließt nur das Mehr-Menü */
            scr_actions_close();
            d->long_done = true;
            return;
        }
        bool free_ = ui_wake() && !s_tr.active && !(scr_status_showing() || scr_wifi_showing());
        if (d->axis == 1 && s_screen == SCR_NOW) { /* Wiedergabe: Cover zieht mit, Wechsel beim Loslassen */
            d->cover = free_;
        } else if (d->axis == 1 && (s_screen == SCR_MUSIC || s_screen == SCR_ROOMS || s_screen == SCR_GROUPEDIT)) {
            /* Karussell zieht mit dem Finger, beim Loslassen läuft es mit Schwung aus */
            if (free_ && scr_list_carousel_shown(&d->scroll, &d->scroll_n, &d->scroll_pitch)) {
                ui_editing = NULL;
                d->scroll->held = true;
                d->scroll->vel = 0;
                d->scroll_pos0 = d->scroll->pos;
            }
        } else {
            int sx = d->axis == 1 ? (dx < 0 ? -1 : 1) : 0, sy = d->axis == 2 ? (dy < 0 ? -1 : 1) : 0;
            uint32_t t_build = lv_tick_get();
            if (live_start(sx, sy)) {
                d->sign = (sx + sy) < 0 ? -1 : 1;
                d->live_moves = 0;
                d->live_slow = lv_tick_diff(lv_tick_get(), t_build) >= UI_GESTURE_WINDOW_MS;
                if (d->live_slow) printf("[nav] Wischen: Aufbau von Screen %d dauerte %u ms\n", (int)s_screen,
                                         (unsigned)lv_tick_diff(lv_tick_get(), t_build));
                return; /* dieser Punkt stammt von vor dem Aufbau, er zählt nicht als Bewegung danach */
            }
        }
    }
    if (d->sign) d->live_moves++;
    if (d->cover) scr_playback_drag(dx);
    if (d->scroll) scroll_drag(d, dx);
    if (d->sign && s_tr.active && s_tr.live) {
        float along = (float)(d->axis == 1 ? dx : dy) * (float)d->sign;
        float p01 = along / (UI_D * 0.85f);
        s_tr.p = p01 < 0 ? 0 : p01 > 1 ? 1 : p01;
    }
}

/* Geschwindigkeit am Ende der Geste entlang einer Achse (px/ms, Vorzeichen der Achse) */
static float trail_speed(const drag_t *d, int axis)
{
    /* Finger stand vor dem Abheben still: kein Schwung mehr */
    if (!d->n_trail || lv_tick_diff(lv_tick_get(), d->trail[d->n_trail - 1].t) > UI_GESTURE_WINDOW_MS) return 0;
    ui_gesture_sample_t s[TRAIL];
    for (int i = 0; i < d->n_trail; i++) {
        s[i].t = d->trail[i].t;
        s[i].pos = axis == 1 ? d->trail[i].p.x : d->trail[i].p.y;
    }
    return ui_gesture_speed(s, d->n_trail, UI_GESTURE_WINDOW_MS);
}

static void on_release(void)
{
    drag_t *d = &s_drag;
    if (!d->down) return;
    d->down = false;
    lv_obj_set_hidden(s_hold_ring, true);
    if (s_queue_on_release && !d->hold_done) {
        s_queue_on_release = false;
        ui_nav_go(SCR_QUEUE, 1);
        return;
    }
    if (d->scroll) { /* auch nach langem Drücken: die Liste darf nicht festgehalten bleiben */
        scroll_release(d, d->long_done ? 0 : trail_speed(d, 1));
        return;
    }
    if (d->long_done) return;
    int32_t dx = d->last.x - d->p0.x, dy = d->last.y - d->p0.y;
    if (d->cover) {
        scr_playback_drag_end(dx, trail_speed(d, 1)); /* px/ms am Ende der Geste */
        ui_dirty();
        return;
    }
    if (d->sign && d->live_slow && d->live_moves < 2) {
        /* Der Aufbau des neuen Screens hat den LVGL-Task so lange aufgehalten (beim ersten Mal z. B. die
         * Einstellungen, ~0,3 s), dass vom weiteren Wischen kein Punkt mehr ankam: Strecke und Schwung
         * sind unbekannt. Der Finger hatte die Schwelle in diese Richtung schon überschritten, also
         * gilt der Wechsel (sonst federte er unbemerkt zurück). */
        live_release(s_tr.active ? (s_tr.p > UI_GESTURE_COMMIT ? s_tr.p : UI_GESTURE_COMMIT) : 1.0f, 0, 0, 0);
        return;
    }
    if (d->sign) {
        float recent = trail_speed(d, d->axis) * (float)d->sign; /* in Wischrichtung */
        float along = (float)((d->axis == 1 ? dx : dy) * d->sign);
        live_release(s_tr.active ? s_tr.p : 1.0f, recent, along, lv_tick_diff(lv_tick_get(), d->t0));
        return;
    }
    if (dx * dx + dy * dy < TAP_MAX * TAP_MAX) {
        tap(d->p0.x, d->p0.y);
    } else if (abs(dx) > abs(dy)) {
        int limit = s_screen == SCR_NOW ? SKIP_SWIPE_MIN : SWIPE_MIN;
        if (abs(dx) >= limit) swipe(dx < 0 ? -1 : 1, 0);
    } else if (abs(dy) >= SWIPE_MIN) {
        swipe(0, dy < 0 ? -1 : 1);
    }
}

/* Langes Drücken und Halten prüfen (aus dem Takt) */
static void check_hold(uint32_t now)
{
    drag_t *d = &s_drag;
    if (!d->down || d->axis) {
        lv_obj_set_hidden(s_hold_ring, true);
        return;
    }
    uint32_t held = lv_tick_diff(now, d->t0);
    if (held >= HOLD_MS && !d->hold_done) {
        d->hold_done = d->long_done = true; /* Loslassen löst danach nichts mehr aus */
        lv_obj_set_hidden(s_hold_ring, true);
        ui_standby_enter(true);
        return;
    }
    if (!ui_sleeping() && !d->long_done && held >= LONG_PRESS_MS) {
        d->long_done = true;
        long_press(d->p0.x, d->p0.y);
    }
    if (held >= HOLD_SHOW_MS && !d->hold_done) { /* Ring am Rand füllt sich bis zum Standby */
        lv_obj_set_hidden(s_hold_ring, false);
        lv_arc_set_value(s_hold_ring, (int32_t)((held - HOLD_SHOW_MS) * 1000 / (HOLD_MS - HOLD_SHOW_MS)));
    }
}

static void input_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t p = {0, 0};
    if (indev) lv_indev_get_point(indev, &p);
    if (code == LV_EVENT_PRESSED) on_press(p);
    else if (code == LV_EVENT_PRESSING) on_motion(p);
    else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) on_release();
}

/* ------------------------------------------------------------------ öffentliche Eingaben */

void ui_input_key(ui_key_t key)
{
    switch (key) {
    case UI_KEY_UP: swipe(0, -1); break;
    case UI_KEY_DOWN: swipe(0, 1); break;
    case UI_KEY_LEFT: swipe(-1, 0); break;
    case UI_KEY_RIGHT: swipe(1, 0); break;
    case UI_KEY_ENTER: tap(UI_R, UI_R); break;
    case UI_KEY_BACK:
        if (!ui_wake()) return;
        if (scr_actions_open_now()) scr_actions_close();
        else ui_nav_go(SCR_NOW, 0);
        break;
    case UI_KEY_PLAY:
        if (!ui_wake()) return;
        if (s_screen == SCR_NOW) {
            ui_send(SK_CMD_PLAY_PAUSE, 0, 0, NULL);
            scr_playback_show_controls();
        } else {
            tap(UI_R, UI_R);
        }
        break;
    case UI_KEY_MUTE:
        if (ui_wake()) ui_send(SK_CMD_MUTE, 0, 0, NULL);
        break;
    case UI_KEY_VIEW:
        if (ui_wake()) scr_playback_toggle_view();
        break;
    case UI_KEY_ROTATION: {
        static const char *const NAMES[] = {N_("Normal"), N_("Dynamisch"), N_("Boost")};
        if (!ui_wake()) return;
        ui_cfg.rotation_mode = (ui_cfg.rotation_mode + 1) % 3;
        ui_settings_save();
        char t[48];
        snprintf(t, sizeof t, TR("Drehmodus: %s"), TR(NAMES[ui_cfg.rotation_mode]));
        ui_toast(t);
        break;
    }
    }
    ui_dirty();
}

void ui_input_button(ui_btn_event_t ev)
{
    switch (ev) {
    case UI_BTN_CLICK: /* wie beim Handy: Bildschirm aus bzw. ganz aufwecken */
        if (scr_actions_open_now()) {
            scr_actions_confirm(); /* Menü offen: Ring wählt, Taste bestätigt */
        } else if (ui_sleeping()) {
            ui_wake();
            if (ui_sleeping()) ui_wake(); /* aus „Display aus“ nicht erst zur Uhr */
        } else {
            ui_haptic(1);
            ui_standby_enter(false);
        }
        break;
    case UI_BTN_HOLD:
        if (ui_sleeping()) {
            ui_wake();
            if (ui_sleeping()) ui_wake();
        }
        ui_haptic(3);
        ui_power_menu();
        break;
    case UI_BTN_NONE: return;
    }
    ui_dirty();
}

void ui_input_tap(int x, int y)
{
    tap(x, y);
}

void ui_input_long_press(int x, int y)
{
    if (ui_wake()) long_press(x, y);
    if (s_queue_on_release) {
        s_queue_on_release = false;
        ui_nav_go(SCR_QUEUE, 1);
    }
}

void ui_input_hold(void)
{
    ui_standby_enter(true);
}

/* ------------------------------------------------------------------ Aufbau und Takt */

static void render(uint32_t now, float dt)
{
    (void)dt;
    if (s_screen == SCR_NOW) return; /* Wiedergabe hält sich selbst aktuell */
    ui_hits_clear();
    switch (s_screen) {
    case SCR_MUSIC: scr_music_render(now, dt); break;
    case SCR_SETTINGS: scr_settings_render(now, dt); break;
    case SCR_PLAYER: scr_player_render(now, dt); break;
    case SCR_QUEUE: scr_queue_render(now, dt); break;
    case SCR_ROOMS: scr_rooms_render(now, dt); break;
    case SCR_GROUPEDIT: scr_groupedit_render(now, dt); break;
    case SCR_SOUND: scr_sound_render(now, dt); break;
    default: break;
    }
    ui_vis_commit(); /* vorgemerktes Ausblenden ausführen (auch vor Schnappschüssen) */
}

void ui_nav_tick(uint32_t now, float dt)
{
    check_hold(now);
    ripple_step(now);
    ui_fly_tick(now);
    step_lists(dt);
    ui_glass_backdrop_img(s_menu_bg); /* Glas: weiches, dunkles Cover statt Schwarz */
    if (!s_tr.frozen) render(now, dt);
    step_transition(now);
}

/* ------------------------------------------------------------------ verzögertes Ausblenden */

#define HIDE_MAX 128
static lv_obj_t *s_hide[HIDE_MAX];
static int s_n_hide;

void ui_hide_later(lv_obj_t *o)
{
    if (lv_obj_is_hidden(o)) return; /* schon aus: nichts zu tun */
    for (int i = 0; i < s_n_hide; i++) {
        if (s_hide[i] == o) return;
    }
    if (s_n_hide < HIDE_MAX) s_hide[s_n_hide++] = o;
    else lv_obj_set_hidden(o, true); /* Liste voll: sofort */
}

void ui_show(lv_obj_t *o)
{
    for (int i = 0; i < s_n_hide; i++) {
        if (s_hide[i] == o) {
            s_hide[i] = s_hide[--s_n_hide];
            break;
        }
    }
    lv_obj_set_hidden(o, false);
}

void ui_vis_commit(void)
{
    for (int i = 0; i < s_n_hide; i++) lv_obj_set_hidden(s_hide[i], true);
    s_n_hide = 0;
}

void ui_nav_create(lv_obj_t *scr)
{
    s_old = lv_image_create(scr);
    lv_obj_set_clickable(s_old, false);
    lv_obj_set_style_image_recolor(s_old, UI_COL_BLACK, 0);
    lv_obj_set_hidden(s_old, true);

    s_stage = ui_plain(scr);
    lv_obj_set_size(s_stage, UI_D, UI_D);
    lv_obj_set_style_bg_color(s_stage, UI_COL_BLACK, 0);
    lv_obj_set_style_bg_opa(s_stage, LV_OPA_COVER, 0);
    page_mask_create(scr); /* direkt über der Bühne */

    s_cube = lv_image_create(scr); /* über der Bühne, unter Hinweisen und Dimmer */
    lv_obj_set_clickable(s_cube, false);
    s_cube_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_cube_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_cube_dsc.header.w = UI_D;
    s_cube_dsc.header.h = UI_D;
    s_cube_dsc.header.stride = UI_D * 2;
    s_cube_dsc.data_size = UI_D * UI_D * 2;
    lv_obj_set_hidden(s_cube, true);
    ui_fly_create(scr); /* fliegendes Cover über Bühne und Würfel */

    scr_playback_create(s_stage);
    scr_volume_create(scr_playback_root()); /* Lautstärkeanzeige gehört zur Wiedergabe */

    s_menu = ui_plain(s_stage);
    lv_obj_set_size(s_menu, UI_D, UI_D);
    lv_obj_set_style_bg_color(s_menu, UI_COL_PANEL, 0);
    lv_obj_set_style_bg_opa(s_menu, LV_OPA_COVER, 0);
    s_menu_bg = lv_image_create(s_menu);
    lv_obj_set_clickable(s_menu_bg, false);
    lv_obj_set_hidden(s_menu_bg, true);
    ui_header_create(&s_header, s_menu);
    scr_list_create(s_menu);
    scr_opts_create(s_menu);
    scr_actions_create(s_stage); /* über Wiedergabe und Menü */
    lv_obj_set_hidden(s_menu, true);

    for (int i = 0; i < RIPPLES; i++) { /* Tippwellen über dem Inhalt, unter Hinweis und Dimmer */
        lv_obj_t *o = ui_plain(scr);
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(o, UI_COL_WHITE, 0);
        lv_obj_set_hidden(o, true);
        s_ripple[i].obj = o;
    }

    /* Eingabefläche über allem (auch über Hinweisen und Startbild) */
    s_input = ui_plain(lv_layer_top());
    lv_obj_set_size(s_input, UI_D, UI_D);
    lv_obj_set_clickable(s_input, true);
    lv_obj_add_event_cb(s_input, input_cb, LV_EVENT_ALL, NULL);

    /* Halte-Ring: zeigt ab 0,8 s, wie lange es bis zum Standby noch dauert */
    s_hold_ring = lv_arc_create(lv_layer_top());
    lv_obj_set_size(s_hold_ring, UI_D - 8, UI_D - 8);
    lv_obj_center(s_hold_ring);
    lv_obj_set_clickable(s_hold_ring, false);
    lv_arc_set_rotation(s_hold_ring, 270);
    lv_arc_set_bg_angles(s_hold_ring, 0, 360);
    lv_arc_set_range(s_hold_ring, 0, 1000);
    lv_obj_set_style_arc_opa(s_hold_ring, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_hold_ring, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_hold_ring, UI_COL_WHITE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_hold_ring, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_hidden(s_hold_ring, true);

    show_screen();
}

/* Beim Einschlafen zurück zur Wiedergabe – nach dem Aufwecken sieht man, was läuft */
void ui_nav_home_silently(void)
{
    if (s_tr.active) finish();
    s_screen = SCR_NOW;
    ui_editing = NULL;
    scr_actions_close();
    show_screen();
}
