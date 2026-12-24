/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_list.c – gemeinsame Listenansichten (screens/lists.py): Karussell und Titelzeilen.
 *
 * Karussell: Cover nebeneinander, das gewählte groß in der Mitte, Titel und Untertitel darunter.
 * Zeilen: Cover links, Titel und Interpret rechts; die gewählte Zeile steht groß in der Mitte.
 * Beim Drehen gleitet alles stufenlos (Feder in ui_list_t). Beide nutzen einen festen Pool von
 * Objekten: Eintrag i liegt immer im Platz i mod POOL, so bleibt ein Cover beim Gleiten in
 * „seinem“ Objekt und flackert nicht.
 */
#include "ui_priv.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CAR_POOL   6
#define ROW_POOL   8
#define ROW_GAP    82
#define CAR_SPACE  (ui_glass_on() ? 162 : 150) /* im Glas mehr Abstand: Nachbarn berühren den Rahmen nicht */
#define TOP_BTN_Y  102

/* ------------------------------------------------------------------ Objekte */

static lv_obj_t *s_car, *s_rows; /* Behälter der beiden Ansichten */

/* Karussell */
static ui_tile_t s_ct[CAR_POOL];
static lv_obj_t *s_c_outline, *s_c_badge[CAR_POOL], *s_c_check[CAR_POOL];
static lv_obj_t *s_c_title, *s_c_sub, *s_c_detail, *s_c_hint, *s_c_empty;
static lv_obj_t *s_skel[5]; /* Platzhalter beim Laden */
static ui_glass_t s_c_frame; /* Glas: Rahmen in der Mitte, die Cover gleiten hindurch */

/* Zeilen */
typedef struct {
    lv_obj_t *hl, *title, *sub, *eq[3];
    lv_obj_t *glass; /* Glas: Hintergrund der gewählten Zeile (Kind von hl), zeigt s_hl_glass */
    uint32_t glass_ver;
    ui_tile_t tile;
} row_t;
static row_t s_r[ROW_POOL];
/* Glasbild für die gewählte Zeile, einmal für alle Zeilen gerechnet (gleiche Größe, gleicher Ausschnitt).
 * Sein eigenes Bildobjekt bleibt verborgen; die Zeilen zeigen dieselben Pixel (s_hl_glass.dsc). */
static ui_glass_t s_hl_glass;
static uint32_t s_hl_ver; /* zählt hoch, wenn das Glasbild neu gerechnet wurde */
static lv_obj_t *s_r_count, *s_rskel[9];

/* beide */
static lv_obj_t *s_top_btn, *s_bottom_btn;
static int32_t s_sel_x = UI_R, s_sel_y = UI_R, s_sel_size = 172; /* Lage des gewählten Covers (sel_rect) */

void scr_list_sel_rect(int32_t *x, int32_t *y, int32_t *size)
{
    *x = s_sel_x;
    *y = s_sel_y;
    *size = s_sel_size;
}

static lv_obj_t *box(lv_obj_t *parent, lv_color_t c, int32_t radius)
{
    lv_obj_t *o = ui_plain(parent);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

/* Haken aus zwei Linien (Schriften haben kein verlässliches ✓) */
static lv_obj_t *check_mark(lv_obj_t *parent)
{
    static const lv_point_precise_t pts[] = {{3, 9}, {8, 14}, {16, 5}};
    lv_obj_t *l = lv_line_create(parent);
    lv_line_set_points(l, pts, 3);
    lv_obj_set_style_line_width(l, 3, 0);
    lv_obj_set_style_line_color(l, UI_COL_BLACK, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_obj_set_clickable(l, false);
    return l;
}

void scr_list_create(lv_obj_t *parent)
{
    s_car = ui_plain(parent);
    lv_obj_set_size(s_car, UI_D, UI_D);
    for (int i = 0; i < 3; i++) s_skel[i] = box(s_car, UI_COL_WHITE, 12);
    for (int i = 3; i < 5; i++) s_skel[i] = box(s_car, UI_COL_WHITE, 9);
    ui_glass_create(&s_c_frame, s_car);
    for (int i = 0; i < CAR_POOL; i++) ui_tile_create(&s_ct[i], s_car);
    s_c_outline = ui_plain(s_car);
    lv_obj_set_style_border_color(s_c_outline, UI_COL_ACCENT, 0);
    lv_obj_set_style_border_width(s_c_outline, 3, 0);
    for (int i = 0; i < CAR_POOL; i++) {
        s_c_badge[i] = box(s_car, UI_COL_ACCENT, LV_RADIUS_CIRCLE);
        s_c_check[i] = check_mark(s_c_badge[i]);
    }
    s_c_title = ui_label(s_car, 25, UI_FONT_SEMIBOLD, UI_COL_WHITE);
    s_c_sub = ui_label(s_car, 16, UI_FONT_REGULAR, UI_COL_GREY);
    s_c_detail = ui_label(s_car, 15, UI_FONT_REGULAR, UI_COL_DIM);
    s_c_hint = ui_label(s_car, 15, UI_FONT_REGULAR, UI_COL_DIM);
    s_c_empty = ui_label(s_car, 19, UI_FONT_SEMIBOLD, UI_COL_GREY);
    ui_label_center(s_c_empty, UI_R - 10, 42, false);

    s_rows = ui_plain(parent);
    lv_obj_set_size(s_rows, UI_D, UI_D);
    for (int i = 0; i < 9; i++) s_rskel[i] = box(s_rows, UI_COL_WHITE, 6);
    for (int i = 0; i < ROW_POOL; i++) {
        row_t *r = &s_r[i];
        r->hl = box(s_rows, lv_color_make(34, 34, 38), 20);
        r->glass = lv_image_create(r->hl);
        lv_obj_set_clickable(r->glass, false);
        lv_obj_set_hidden(r->glass, true);
        ui_tile_create(&r->tile, s_rows);
        r->title = ui_label(s_rows, 21, UI_FONT_SEMIBOLD, UI_COL_WHITE);
        r->sub = ui_label(s_rows, 15, UI_FONT_REGULAR, UI_COL_GREY);
        lv_obj_set_style_text_align(r->title, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_style_text_align(r->sub, LV_TEXT_ALIGN_LEFT, 0);
        for (int b = 0; b < 3; b++) r->eq[b] = box(s_rows, UI_COL_ACCENT, 0);
    }
    s_r_count = ui_label(s_rows, 15, UI_FONT_REGULAR, UI_COL_DIM);
    lv_obj_t *store = lv_obj_create(s_rows); /* verborgen: Ein- und Ausblenden darin zeichnet nichts neu */
    lv_obj_set_hidden(store, true);
    ui_glass_create(&s_hl_glass, store);

    s_top_btn = ui_pill_create(parent, 14, 28);
    s_bottom_btn = ui_pill_create(parent, 15, 32);
    scr_list_hide();
}

/* Karussell, das gerade zu sehen ist (für das Ziehen mit dem Finger in ui_nav.c) */
static ui_list_t *s_shown_list;
static int s_shown_count;

bool scr_list_carousel_shown(ui_list_t **l, int *count, int32_t *pitch)
{
    if (!s_shown_list || s_shown_count <= 0 || lv_obj_is_hidden(s_car)) return false;
    *l = s_shown_list;
    *count = s_shown_count;
    *pitch = CAR_SPACE;
    return true;
}

void scr_list_hide(void)
{
    s_shown_list = NULL;
    lv_obj_set_hidden(s_car, true);
    lv_obj_set_hidden(s_rows, true);
    lv_obj_set_hidden(s_top_btn, true);
    lv_obj_set_hidden(s_bottom_btn, true);
}

static void buttons(const ui_listview_t *v, int32_t bottom_y)
{
    lv_obj_set_hidden(s_top_btn, !v->top_button);
    if (v->top_button) {
        ui_pill_set(s_top_btn, v->top_button, UI_R, TOP_BTN_Y);
        ui_hit_add(v->top_hit, UI_R, TOP_BTN_Y, 34);
    }
    lv_obj_set_hidden(s_bottom_btn, !v->bottom_button);
    if (v->bottom_button) {
        ui_pill_set(s_bottom_btn, v->bottom_button, UI_R, bottom_y);
        ui_hit_add(v->bottom_hit, UI_R, bottom_y, 36);
    }
}

static float pulse(uint32_t now, float phase)
{
    return 0.05f + 0.035f * (0.5f + 0.5f * sinf((float)now / 250.0f - phase));
}

/* ------------------------------------------------------------------ Karussell */

void scr_list_carousel(const ui_listview_t *v, uint32_t now, float dt)
{
    (void)dt;
    lv_obj_set_hidden(s_car, false);
    lv_obj_set_hidden(s_rows, true);
    sok_opts_hide();
    ui_header_set(ui_menu_header(), v->title, v->subtitle, v->pages, v->page);
    int32_t cy = v->top_button ? 218 : 205;
    s_sel_x = UI_R, s_sel_y = cy, s_sel_size = 172;
    if (v->bottom_button) ui_toast_y(cy + 148); /* Hinweis über der Unterzeile, nicht über dem Knopf */
    buttons(v, cy + 190);

    bool loading = v->count < 0, empty = v->count == 0;
    ui_list_t *l = ui_list(v->key, v->count);
    s_shown_list = l;
    s_shown_count = v->count;
    /* Laden: pulsierende Flächen statt Cover */
    static const int32_t SK[5][4] = {{-150, 0, 100, 100}, {150, 0, 100, 100}, {0, 0, 172, 172},
                                     {0, 117, 180, 18}, {0, 146, 112, 12}};
    for (int i = 0; i < 5; i++) {
        lv_obj_set_hidden(s_skel[i], !loading);
        if (!loading) continue;
        lv_obj_set_size(s_skel[i], SK[i][2], SK[i][3]);
        lv_obj_set_pos(s_skel[i], UI_R + SK[i][0] - SK[i][2] / 2, cy + SK[i][1] - SK[i][3] / 2);
        ui_opa(s_skel[i], pulse(now, 0));
    }
    if (loading) l->appear_t = UI_APPEAR_NEXT; /* nach dem Laden gestaffelt einblenden */
    lv_obj_set_hidden(s_c_empty, !empty);
    if (empty) ui_text(s_c_empty, v->empty);
    bool show = !loading && !empty;
    lv_obj_set_hidden(s_c_title, !show);
    lv_obj_set_hidden(s_c_sub, !show);
    lv_obj_set_hidden(s_c_detail, !show || !v->detail_of);
    lv_obj_set_hidden(s_c_hint, !show || v->bottom_button || !v->hint);
    /* Rahmen erst am Ende ein- oder ausblenden: Verstecken und wieder Zeigen im selben Takt meldet
     * LVGL als Änderung, die Kachel wurde so dauernd neu gezeichnet (Raumansicht, 18.12.) */
    bool outline = false;
    ui_color(s_c_detail, ui_dim());
    ui_color(s_c_hint, ui_dim());
    if (show && ui_glass_on()) {
        ui_glass_style_t st;
        ui_glass_style(&st, ui_glass_lv()->sel_dark, ui.accent, ui_glass_lv()->sel_tint);
        ui_glass_place(&s_c_frame, UI_R - 97, cy - 97, 194, 194, 30, &st, 1);
    } else {
        ui_glass_hide(&s_c_frame);
    }
    if (!show) {
        lv_obj_set_hidden(s_c_outline, true);
        for (int i = 0; i < CAR_POOL; i++) {
            lv_obj_set_hidden(s_ct[i].box, true);
            lv_obj_set_hidden(s_c_badge[i], true);
        }
        return;
    }

    bool used[CAR_POOL] = {0};
    int order[CAR_POOL], n_order = 0;
    float offs[CAR_POOL];
    for (int i = (int)floorf(l->pos) - 3; i <= (int)ceilf(l->pos) + 3; i++) {
        if (i < 0 || i >= v->count) continue;
        float off = (float)i - l->pos;
        if (fabsf(off) > 2.4f) continue;
        int slot = i % CAR_POOL;
        ui_tile_t *t = &s_ct[slot];
        used[slot] = true;
        offs[n_order] = fabsf(off);
        order[n_order++] = slot;
        float k = fminf(fabsf(off), 1.0f);
        int32_t size = (int32_t)lroundf((172 - 70 * k) / 4) * 4;
        float dy, fade = ui_list_appear(l, abs(i - l->sel), &dy);
        int32_t x = UI_R + (int32_t)lroundf(off * CAR_SPACE);
        const char *url = NULL, *name = "";
        v->tile(i, &url, &name);
        ui_tile_set(t, url, name);
        ui_tile_place(t, x, cy + (int32_t)dy, size, 1 - 0.6f * k, fade);
        if (v->active && k < 0.5f && v->active(i)) {
            outline = true;
            int32_t s2 = size + 10;
            lv_obj_set_size(s_c_outline, s2, s2);
            lv_obj_set_pos(s_c_outline, x - s2 / 2, cy - s2 / 2);
            ui_style_num(s_c_outline, LV_STYLE_RADIUS, size / 9 + 5, 0); /* nur bei Änderung (jeder Takt) */
        }
        int b = v->badge && k < 0.98f ? v->badge(i) : -1;
        lv_obj_set_hidden(s_c_badge[slot], b < 0);
        if (b >= 0) {
            int32_t r = k > 0 ? 11 : 13;
            lv_obj_set_size(s_c_badge[slot], 2 * r, 2 * r);
            lv_obj_set_pos(s_c_badge[slot], x + size / 2 - 14 - r, cy - size / 2 + 14 - r);
            ui_bg(s_c_badge[slot], b ? UI_COL_ACCENT : lv_color_make(30, 30, 34));
            ui_style_num(s_c_badge[slot], LV_STYLE_BORDER_WIDTH, b ? 0 : 2, 0);
            ui_style_color(s_c_badge[slot], LV_STYLE_BORDER_COLOR, UI_COL_GREY, 0);
            lv_obj_set_hidden(s_c_check[slot], !b);
            lv_obj_set_pos(s_c_check[slot], r - 10, r - 10);
        }
    }
    for (int s = 0; s < CAR_POOL; s++) {
        if (!used[s]) {
            lv_obj_set_hidden(s_ct[s].box, true);
            lv_obj_set_hidden(s_c_badge[s], true);
        }
    }
    /* von außen nach innen stapeln, damit das gewählte Cover oben liegt (nur bei Änderung umordnen) */
    for (int a = 1; a < n_order; a++) {
        for (int b = a; b > 0 && offs[b] > offs[b - 1]; b--) {
            float tf = offs[b];
            offs[b] = offs[b - 1];
            offs[b - 1] = tf;
            int ti = order[b];
            order[b] = order[b - 1];
            order[b - 1] = ti;
        }
    }
    lv_obj_set_hidden(s_c_outline, !outline);
    ui_style_color(s_c_outline, LV_STYLE_BORDER_COLOR, UI_COL_ACCENT, 0); /* folgt der Einstellung „Akzentfarbe“ */
    bool sorted = true;
    for (int a = 1; a < n_order; a++) {
        if (lv_obj_get_index(s_ct[order[a]].box) < lv_obj_get_index(s_ct[order[a - 1]].box)) sorted = false;
    }
    for (int a = 0; !sorted && a < n_order; a++) {
        lv_obj_move_to_index(s_ct[order[a]].box, (int32_t)lv_obj_get_index(s_c_outline) - 1);
    }

    char buf[160];
    int sel = l->sel;
    ui_style_ptr(s_c_title, LV_STYLE_TEXT_FONT, ui_font(ui_text_px(25), UI_FONT_SEMIBOLD), 0); /* „Textgröße“ */
    ui_style_ptr(s_c_sub, LV_STYLE_TEXT_FONT, ui_font(ui_text_px(16), UI_FONT_REGULAR), 0);
    ui_text(s_c_title, v->title_of(sel));
    ui_label_center(s_c_title, cy + 116, 42, true); /* Abstand zum Cover und zum Glasrahmen */
    ui_text(s_c_sub, v->sub_of(sel, buf, sizeof buf));
    ui_label_center(s_c_sub, cy + 145, 42, true);
    if (v->detail_of) {
        ui_text(s_c_detail, v->detail_of(sel, buf, sizeof buf));
        ui_label_center(s_c_detail, cy + 166, 34, false);
    }
    if (v->hint && !v->bottom_button) {
        if (*v->hint) snprintf(buf, sizeof buf, "%d / %d   ·   %s", sel + 1, v->count, v->hint);
        else snprintf(buf, sizeof buf, "%d / %d", sel + 1, v->count); /* leerer Hinweis: nur die Position */
        ui_text(s_c_hint, buf);
        ui_label_center(s_c_hint, cy + 187, 36, false); /* unten wird der Kreis schmal */
    }
    ui_hit_add(HIT_SELECT, UI_R, cy, 90);
    ui_hit_add(HIT_LEFT, UI_R - CAR_SPACE, cy, 55);
    ui_hit_add(HIT_RIGHT, UI_R + CAR_SPACE, cy, 55);
}

/* ------------------------------------------------------------------ Zeilen */

/* Schriftgröße auf wenige Stufen runden (auf dem Gerät sind Schriften fest eingebettet) */
static int step_size(float s, int lo)
{
    int v = (int)lroundf(s / 2) * 2;
    return v < lo ? lo : v;
}

/* Text so setzen, dass seine Grundlinie bei y liegt */
static void place_baseline(lv_obj_t *l, int32_t x, int32_t y, int32_t w)
{
    const lv_font_t *f = lv_obj_get_style_text_font(l, 0);
    int32_t h = lv_font_get_line_height(f);
    lv_obj_set_width(l, w < 10 ? 10 : w);
    lv_obj_set_pos(l, x, y - (h - f->base_line));
}

void scr_list_rows(const ui_listview_t *v, uint32_t now, float dt)
{
    (void)dt;
    lv_obj_set_hidden(s_rows, false);
    lv_obj_set_hidden(s_car, true);
    s_shown_list = NULL;
    sok_opts_hide();
    ui_header_set(ui_menu_header(), v->title, v->subtitle, v->pages, v->page);
    int32_t cy = v->top_button ? 250 : 238;
    s_sel_x = 72 + 42, s_sel_y = cy, s_sel_size = 84;
    int32_t top_edge = v->top_button ? 120 : 92, bottom_edge = v->bottom_button ? UI_D - 80 : UI_D - 74;
    if (v->bottom_button) ui_toast_y(UI_D - 100);
    buttons(v, UI_D - 58);

    bool loading = v->count < 0;
    ui_list_t *l = ui_list(v->key, v->count);
    for (int i = 0; i < 9; i++) lv_obj_set_hidden(s_rskel[i], !loading);
    if (loading) {
        l->appear_t = UI_APPEAR_NEXT;
        static const int32_t ROWS[3][2] = {{-82, 60}, {0, 84}, {82, 60}};
        for (int i = 0; i < 3; i++) {
            int32_t y = cy + ROWS[i][0], size = ROWS[i][1], x0 = 72 + (size < 84 ? 10 : 0);
            float p = pulse(now, (float)i * 0.6f);
            lv_obj_t **b = &s_rskel[i * 3];
            lv_obj_set_size(b[0], size, size);
            lv_obj_set_pos(b[0], x0, y - size / 2);
            ui_style_num(b[0], LV_STYLE_RADIUS, size / 9, 0);
            lv_obj_set_size(b[1], 150 * size / 84, 12);
            int32_t tx = v->tile ? x0 + size + 16 : x0 + 4;
            lv_obj_set_hidden(b[0], !v->tile);
            lv_obj_set_pos(b[1], tx, y - 14);
            lv_obj_set_size(b[2], 90 * size / 84, 8);
            lv_obj_set_pos(b[2], tx, y + 6);
            for (int k = 0; k < 3; k++) ui_opa(b[k], p);
        }
    }
    lv_obj_set_hidden(s_r_count, loading || v->bottom_button);
    bool used[ROW_POOL] = {0};
    bool playing_now = ui.st.transport == SK_TRANSPORT_PLAYING || ui.st.transport == SK_TRANSPORT_TRANSITIONING;
    for (int i = (int)floorf(l->pos) - 3; !loading && i <= (int)ceilf(l->pos) + 3; i++) {
        if (i < 0 || i >= v->count) continue;
        int slot = i % ROW_POOL;
        row_t *r = &s_r[slot];
        float off = (float)i - l->pos, a_off = fabsf(off), k = fminf(a_off, 1.0f);
        float dy, fade = ui_list_appear(l, abs(i - l->sel), &dy);
        float y = (float)cy + copysignf(ROW_GAP * k + 64 * fmaxf(0, a_off - 1), off) + dy;
        float scale = 1 - 0.28f * k;
        int32_t size = (int32_t)lroundf(84 * scale / 4) * 4;
        float half = size / 2.0f + 4;
        float alpha = (1 - 0.6f * k) * fmaxf(0, fminf(1, 2.3f - a_off));
        alpha *= fmaxf(0, fminf(1, fminf((y - half - top_edge) / 22, (bottom_edge - y - half) / 22)));
        if (a_off < 1.5f) { /* Tippen: Mitte spielt, obere/untere Zeile wählt */
            int id = i == l->sel ? HIT_SELECT : i < l->sel ? HIT_LEFT : HIT_RIGHT;
            for (int hx = UI_R - 120; hx <= UI_R + 80; hx += 100) ui_hit_add(id, hx, (int32_t)(y - dy), 44);
        }
        if (alpha * fade <= 0.02f) continue;
        used[slot] = true;
        int32_t x0 = 72 + (int32_t)(10 * k), iy = (int32_t)lroundf(y);
        int32_t right = UI_R + ui_chord_width(iy, 46) / 2;
        if (v->tile) {
            const char *url = NULL, *name = "";
            v->tile(i, &url, &name);
            ui_tile_set(&r->tile, url, name);
            ui_tile_place(&r->tile, x0 + size / 2, iy, size, alpha, fade);
        } else {
            lv_obj_set_hidden(r->tile.box, true);
        }

        /* Hintergrund der gewählten Zeile blendet mit der Auswahl ein */
        float hl = (1 - k) * (1 - k);
        lv_obj_set_hidden(r->hl, k >= 1);
        if (k < 1) {
            /* Feste Größe (wie die gewählte Zeile in Ruhe), wandert nur mit der Zeile und blendet aus.
             * Im Glas-Design wäre sonst bei jeder Bewegung ein neues Glasbild fällig (Größe ändert sich
             * mit der Skalierung und der Kreisbreite): gemessen ~28 ms je Takt, Liste mit 2 Bildern/s.
             * Das Glas zeigt den Hintergrund an der Ruhelage und wird nur bei neuem Hintergrund neu
             * gerechnet; beim Wandern verschiebt sich nur das fertige Bild (Frost, fällt nicht auf). */
            const int32_t pad = 10, hx = 72 - 12, hh = 84 + 2 * pad, hw = UI_R + ui_chord_width(cy, 46) / 2 + 4 - hx;
            int32_t hy = iy - hh / 2;
            lv_obj_set_pos(r->hl, hx, hy);
            lv_obj_set_size(r->hl, hw, hh);
            ui_opa(r->hl, hl * fade);
            bool glass = ui_glass_on();
            lv_opa_t bg = glass ? LV_OPA_TRANSP : LV_OPA_COVER;
            if (lv_obj_get_style_bg_opa(r->hl, 0) != bg) lv_obj_set_style_bg_opa(r->hl, bg, 0);
            if (glass) {
                ui_glass_style_t st;
                ui_glass_style(&st, ui_glass_lv()->sel_dark, ui.accent, ui_glass_lv()->sel_tint);
                int32_t rest_y = cy - hh / 2; /* Ruhelage: Ausschnitt des Hintergrunds */
                const uint8_t *px = s_hl_glass.px;
                uint32_t seq = s_hl_glass.seq;
                ui_glass_place(&s_hl_glass, hx, rest_y, hw, hh, 22, &st, 1); /* rechnet nur bei Bedarf */
                if (s_hl_glass.px != px || s_hl_glass.seq != seq || !s_hl_ver) s_hl_ver++;
                if (r->glass_ver != s_hl_ver && s_hl_glass.px) { /* neue Pixel oder Größe: neu zuweisen */
                    lv_image_set_src(r->glass, NULL);
                    lv_image_set_src(r->glass, &s_hl_glass.dsc);
                    r->glass_ver = s_hl_ver;
                }
                lv_obj_set_hidden(r->glass, !s_hl_glass.px);
            } else {
                lv_obj_set_hidden(r->glass, true);
            }
        }
        alpha *= fade;
        bool playing = v->playing && v->playing(i);
        int32_t tx = v->tile ? x0 + size + 16 : x0 + 4, maxw = right - tx - (playing ? 26 : 6);
        ui_style_ptr(r->title, LV_STYLE_TEXT_FONT, ui_font(step_size(ui_text_px(21) * scale, 14), UI_FONT_SEMIBOLD), 0);
        ui_style_ptr(r->sub, LV_STYLE_TEXT_FONT, ui_font(step_size(ui_text_px(15) * scale, 12), UI_FONT_REGULAR), 0);
        char buf[160];
        ui_text(r->title, v->title_of(i));
        ui_text(r->sub, v->sub_of(i, buf, sizeof buf));
        bool scroll = i == l->sel && a_off < 0.05f; /* gewählte Zeile: zu lange Texte laufen durch */
        lv_label_long_mode_t mode = scroll ? LV_LABEL_LONG_MODE_SCROLL_CIRCULAR : LV_LABEL_LONG_MODE_DOTS;
        if (lv_label_get_long_mode(r->title) != mode) lv_label_set_long_mode(r->title, mode);
        if (lv_label_get_long_mode(r->sub) != mode) lv_label_set_long_mode(r->sub, mode);
        place_baseline(r->title, tx, iy - 3, maxw);
        lv_obj_set_width(r->sub, maxw < 10 ? 10 : maxw);
        lv_obj_set_pos(r->sub, tx, iy + 5);
        ui_marquee_fade(r->title);
        ui_marquee_fade(r->sub);
        /* Auf dem Glas der gewählten Zeile (in der Akzentfarbe getönt) weiß: Akzent auf Akzent ist nicht zu lesen;
         * dass der Titel läuft, zeigt der Equalizer. */
        const bool on_glass = ui_glass_on() && i == l->sel && a_off < 0.5f;
        const lv_color_t mark = on_glass ? UI_COL_WHITE : ui.accent;
        ui_color(r->title, playing ? mark : UI_COL_WHITE);
        ui_color(r->sub, on_glass ? UI_COL_LIGHT : UI_COL_GREY);
        ui_opa(r->title, alpha);
        ui_opa(r->sub, alpha);
        for (int b = 0; b < 3; b++) { /* kleiner Equalizer am rechten Rand */
            lv_obj_set_hidden(r->eq[b], !playing);
            if (!playing) continue;
            /* in 80-ms-Stufen (12,5 Bilder/s): sonst zeichnet die Liste in Ruhe in jedem Takt neu */
            uint32_t t = now / 80 * 80;
            float h = 6 + (playing_now ? 8 * (0.5f + 0.5f * sinf((float)t / 1000.0f * 7 + b * 1.9f)) : 2);
            lv_obj_set_size(r->eq[b], 3, (int32_t)h);
            lv_obj_set_pos(r->eq[b], right - 14 + b * 5, iy + 7 - (int32_t)h);
            ui_bg(r->eq[b], mark);
            ui_opa(r->eq[b], alpha);
        }
    }
    for (int s = 0; s < ROW_POOL; s++) {
        row_t *r = &s_r[s];
        lv_obj_set_hidden(r->hl, !used[s] || lv_obj_is_hidden(r->hl));
        lv_obj_set_hidden(r->title, !used[s]);
        lv_obj_set_hidden(r->sub, !used[s]);
        if (!used[s]) {
            lv_obj_set_hidden(r->tile.box, true);
            for (int b = 0; b < 3; b++) lv_obj_set_hidden(r->eq[b], true);
        }
    }
    if (!loading && !v->bottom_button) {
        char buf[96];
        if (v->count > 0) {
            snprintf(buf, sizeof buf, "%d / %d%s%s", l->sel + 1, v->count, v->footer ? "   ·   " : "",
                     v->footer ? v->footer : "");
        } else {
            snprintf(buf, sizeof buf, "%s", v->empty);
        }
        ui_text(s_r_count, buf);
        ui_color(s_r_count, ui_dim());
        ui_label_center(s_r_count, v->count > 0 ? UI_D - 64 : UI_R - 10, 50, false);
    }
}
