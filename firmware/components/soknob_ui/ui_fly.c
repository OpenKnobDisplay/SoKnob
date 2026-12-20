/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_fly.c – fliegendes Cover (start_fly, begin_fly, draw_fly in screens/motion.py).
 *
 * Wer in der Musikauswahl etwas abspielt, sieht dessen Cover von seinem Platz in der Liste an den
 * Cover-Platz der Wiedergabe fliegen: in der Coveransicht auf die ganze Fläche, in der Titelansicht
 * auf das kleine Cover. Der Flug beschreibt einen leichten Bogen nach oben und wirft einen Schatten;
 * der Rest des Bildschirms blendet derweil weich über (statt Würfel). Wurde ein einzelner Titel
 * angetippt (ui_fly_expect), zeigt die Wiedergabe ihn beim Landen gleich als Vorschau und das Cover
 * blendet sofort aus. Sonst (Playlist, Favorit) bleibt es stehen, bis Sonos den neuen Titel samt Cover
 * meldet (höchstens FLY_HOLD_MS). Abweichung vom Emulator, der immer wartet.
 *
 * Auf dem Gerät: ein Bild, das pro Bild nur verschoben und skaliert wird (PPA), dazu ein Schatten.
 * Geflogen wird zuerst mit dem Vorschaubild; ist das große Cover inzwischen geladen, übernimmt es.
 */
#include "ui_priv.h"

#include <math.h>
#include <stdio.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define FLY_HOLD_MS 4000 /* so lange bleibt das gelandete Cover stehen, bis der neue Titel gemeldet ist */
#define FLY_ARC     24   /* Bogen nach oben (Pixel) */

static lv_obj_t *s_box, *s_img;
static struct {
    bool pending, on;
    char url[SK_URL_LEN];
    int32_t sx, sy, ss;           /* Start: Mitte und Größe */
    uint32_t t0, end;             /* Start, Beginn des Ausblendens (0 = noch nicht) */
    char key[320];                /* URI|Titel beim Start: Ankunft = anderer Titel */
    sk_item_t expect;             /* angetippter Titel (Vorschau), has_expect */
    bool has_expect, previewed; /* previewed: Wiedergabe zeigt den Titel schon */
} s_fly;

static void track_key(char *out, size_t n)
{
    snprintf(out, n, "%.200s|%.100s", ui.st.track.uri, ui.st.track.title);
}

void ui_fly_prepare(const char *url)
{
    s_fly.pending = false;
    if (s_fly.has_expect) sk_item_clear(&s_fly.expect);
    s_fly.has_expect = false;
    if (!url || !url[0] || !ui_thumb(url)) return; /* nur mit fertigem Bild (images.has im Emulator) */
    snprintf(s_fly.url, sizeof s_fly.url, "%s", url);
    scr_list_sel_rect(&s_fly.sx, &s_fly.sy, &s_fly.ss);
    s_fly.pending = true;
}

void ui_fly_expect(const sk_item_t *track)
{
    if (!s_fly.pending || !track) return;
    sk_item_copy(&s_fly.expect, track);
    s_fly.has_expect = true;
}

bool ui_fly_begin(void)
{
    if (!s_fly.pending) return false;
    s_fly.pending = false;
    s_fly.on = true;
    s_fly.t0 = lv_tick_get();
    s_fly.end = 0;
    s_fly.previewed = false;
    track_key(s_fly.key, sizeof s_fly.key);
    ui_cover_want(s_fly.url); /* großes Cover vorziehen: übernimmt nach der Landung */
    return true;
}

void ui_fly_create(lv_obj_t *parent)
{
    s_box = ui_plain(parent);
    lv_obj_set_style_clip_corner(s_box, true, 0);
    lv_obj_set_style_bg_color(s_box, UI_COL_BLACK, 0);
    lv_obj_set_style_bg_opa(s_box, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(s_box, UI_COL_BLACK, 0);
    lv_obj_set_style_shadow_width(s_box, 2 * 12, 0);
    lv_obj_set_style_shadow_offset_y(s_box, 10, 0);
    s_img = lv_image_create(s_box);
    lv_image_set_inner_align(s_img, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_set_clickable(s_img, false);
    lv_obj_set_hidden(s_box, true);
}

static void stop(void)
{
    s_fly.on = false;
    if (s_fly.has_expect) sk_item_clear(&s_fly.expect);
    s_fly.has_expect = false;
    lv_obj_set_hidden(s_box, true);
    lv_image_set_src(s_img, NULL);
}

void ui_fly_tick(uint32_t now)
{
    if (!s_fly.on) return;
    if (ui_nav_screen() != SCR_NOW) {
        stop();
        return;
    }
    ui_dirty();
    /* Ziel: ganze Fläche (Coveransicht) bzw. kleines Cover (Titelansicht) */
    bool text = scr_playback_text_view();
    int32_t dx = UI_R, dy = text ? UI_TV_THUMB_CY : UI_R, ds = text ? UI_TV_THUMB_SIZE : UI_D, r_end = text ? UI_TV_THUMB_SIZE / 9 : 0;
    float t = (float)lv_tick_diff(now, s_fly.t0) / UI_DUR_LONG;
    float p = ui_ease_in_out(t > 1 ? 1 : t);

    /* Landung abwarten: bis der neue Titel samt Cover angezeigt wird, dann weich ausblenden */
    char key[sizeof s_fly.key];
    track_key(key, sizeof key);
    const char *art = ui.st.track.art_url;
    bool arrived = strcmp(key, s_fly.key) != 0 && (!art[0] || strcmp(scr_playback_shown_art(), art) == 0);
    /* angetippter Titel: Vorschau, sobald sein Cover da ist; dann gleich nach der Landung ausblenden */
    if (s_fly.has_expect && scr_playback_expect(&s_fly.expect)) {
        sk_item_clear(&s_fly.expect);
        s_fly.has_expect = false;
        s_fly.previewed = true;
    }
    arrived = arrived || s_fly.previewed;
    if (p >= 1 && !s_fly.end && (arrived || lv_tick_diff(now, s_fly.t0) > FLY_HOLD_MS)) s_fly.end = now;
    float fade = s_fly.end ? 1 - (float)lv_tick_diff(now, s_fly.end) / UI_DUR_MEDIUM : 1;
    if (fade <= 0) {
        stop();
        return;
    }

    /* Bild: großes Cover, sobald geladen, sonst das Vorschaubild */
    ui_cover_t *c = ui_cover_get(s_fly.url);
    const lv_image_dsc_t *src = c && !c->failed && c->pixels ? &c->img : ui_thumb(s_fly.url);
    if (!src) {
        stop();
        return;
    }
    if (lv_image_get_src(s_img) != src) lv_image_set_src(s_img, src);

    int32_t size = s_fly.ss + (int32_t)lroundf((ds - s_fly.ss) * p);
    float cx = s_fly.sx + (dx - s_fly.sx) * p;
    float cy = s_fly.sy + (dy - s_fly.sy) * p - sinf((float)M_PI * p) * FLY_ARC; /* leichter Bogen nach oben */
    int32_t radius = s_fly.ss / 9 + (int32_t)lroundf((r_end - s_fly.ss / 9) * p);
    lv_obj_set_size(s_box, size, size);
    lv_obj_set_size(s_img, size, size);
    lv_obj_set_pos(s_box, (int32_t)lroundf(cx) - size / 2, (int32_t)lroundf(cy) - size / 2);
    lv_obj_set_style_radius(s_box, radius, 0);
    /* Schatten nur im Flug, am stärksten auf halber Strecke */
    lv_opa_t sh = p < 1 ? (lv_opa_t)(120 * sinf((float)M_PI * p) + 30) : 0;
    if (lv_obj_get_style_shadow_opa(s_box, 0) != sh) lv_obj_set_style_shadow_opa(s_box, sh, 0);
    ui_opa(s_box, fade);
    lv_obj_set_hidden(s_box, false);
}
