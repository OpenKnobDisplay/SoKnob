/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_playback.c – Wiedergabe (screens/playback.py): Cover- und Titelansicht, Design „Klassisch“
 * und „Glas“, Steuerung, Fortschrittsring, Titelwechsel.
 *
 * Wie im Emulator baut sich der Screen in jedem Takt aus dem Zustand neu auf (render()); die
 * LVGL-Objekte existieren fest und bekommen nur Lage, Deckkraft und Inhalt. Teures (Weichzeichnen,
 * Glasknöpfe) liegt fertig im Cover (ui_cover.c), pro Bild wird nur kopiert und überblendet.
 *
 * Coveransicht, von unten nach oben:
 *   Cover (wandert beim Wischen mit dem Finger, daneben das vorgeladene Nachbar-Cover)
 *   Abdunklung bzw. im Glas-Design das fertige Bild mit Glasknöpfen und Glaskarte
 *   Steuerung: Raumname am Rand, Transport, Album, Fortschritt, Modi, „Als Nächstes“
 *   Titel und Interpret – gleiten beim Ein-/Ausblenden der Steuerung an ihren Platz
 *   Fortschrittsring am Rand (während eines Titelwechsels: umlaufender Lichtschweif)
 *
 * Titelansicht: weicher Hintergrund (Glas: Menühintergrund), kleines Cover, Texte, Steuerung.
 *
 * Titelwechsel (_sync_track im Emulator): Ein neuer Titel erscheint erst, wenn sein Cover geladen
 * ist (höchstens ART_WAIT_MS), dann blendet der ganze Screen über. Gewischt fährt das Nachbar-Cover
 * herein und wird nahtlos übernommen; ⏮/⏭ zeigt sofort eine Vorschau des Nachbartitels.
 */
#include "ui_priv.h"
#include "ui_script.h"
#include "ui_glassproc.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ART_WAIT_MS    2500 /* so lange höchstens auf das neue Cover warten */
#define SKIP_GIVEUP_MS 4000 /* Vorschau zurücknehmen, wenn Sonos so lange nicht umschaltet */
#define EXPECT_GIVEUP_MS 9000 /* Titel aus einer Playlist: Sonos füllt erst die Warteschlange */
#define MARQUEE_SPEED  30   /* Lauftext in Pixel pro Sekunde */
#define NEIGHBOR_GAP   18   /* Wischen: Spalt zwischen Cover und Nachbar-Cover */
#define TEXT_PARALLAX  0.6f /* Titel und Interpret wandern beim Wischen langsamer als das Cover */
#define TEXT_FADE_OUT  0.6f /* … und sind nach diesem Anteil der Wischstrecke ausgeblendet */

/* Titel/Interpret: (y Oberkante, Schriftgröße, Rand) ohne Steuerung, mit Glas- und mit klassischer
 * Steuerung (TEXT_BARE, TEXT_GLASS, TEXT_CLASSIC im Emulator) */
static const int32_t T_BARE[2][3] = {{UI_R - 30, 30, 44}, {UI_R + 14, 20, 52}};
static const int32_t T_GLASS[2][3] = {{250, 26, 84}, {284, 19, 88}};
static const int32_t T_CLASSIC[2][3] = {{272, 28, 42}, {312, 21, 42}};

/* Transport: Mitte und Radius (Klassisch, Titelansicht; Glas siehe ui_glassproc.h) */
#define CL_CY 190
#define CL_R  46
#define TX_CY 352
#define TX_R  34

static lv_obj_t *s_root;
static lv_obj_t *s_bg[2], *s_nb, *s_shade, *s_glassbg;
static lv_obj_t *s_ctl, *s_room, *s_play_bg, *s_play, *s_prev, *s_next, *s_album, *s_bar, *s_tpos, *s_tdur,
    *s_modes, *s_next_lbl;
static lv_obj_t *s_title, *s_artist, *s_nb_title, *s_nb_artist;
static lv_obj_t *s_text_room, *s_text_album;
static ui_tile_t s_thumb;
static ui_glass_t s_gl_play, s_gl_prev, s_gl_next;
/* Fortschrittsring (Stellschrauben wie TRACK_RING_* in screens/common.py) */
#define RING_W          4    /* Strichstärke */
#define RING_INSET      10   /* Abstand vom Displayrand: schwebt über dem Cover */
#define RING_TRACK_OPA  61   /* Spur: Weiß, durchscheinend (0,24) */
#define RING_SHADE_W    30   /* weicher Randschatten unter dem Ring */
#define RING_SHADE_OPA  0.55f
#define RING_HEAD_R     5    /* leuchtender Punkt am Ende */
#define RING_GLOW_R     16   /* Lichthof in der Akzentfarbe */
#define RING_GLOW_OPA   217  /* 0,85 */
#define RING_PAUSED     0.45f /* pausiert: Punkt und Lichthof gedämpft */

static lv_obj_t *s_ring_shade[4], *s_ring, *s_comet, *s_head;
static lv_color_t s_ring_accent;
static lv_obj_t *s_idle, *s_idle_room, *s_idle_lbl[3];
static const char *const IDLE[3] = {N_("Keine Wiedergabe"), N_("Nach oben wischen für Musik"),
                                    N_("Nach unten wischen für Räume")};
static lv_obj_t *s_fade;
static lv_draw_buf_t *s_fade_buf;
static lv_obj_t *s_fade_new;          /* Standbild der neuen Ansicht unter der Überblendung */
static lv_draw_buf_t *s_fade_new_buf;
static bool s_fade_freeze;            /* nach dem nächsten Aufbau die neue Ansicht festhalten */

/* angezeigter Titel (kann dem gemeldeten hinterherlaufen) */
static sk_track_t s_shown;
static char s_shown_art[SK_URL_LEN], s_old_art[SK_URL_LEN];
static bool s_have_shown;
static uint32_t s_art_fade_t0;
static sk_track_t s_wait_track;
static bool s_waiting;
static uint32_t s_wait_since;

/* Sprung: angefordert, Vorschau, gewischt */
static struct {
    bool active, keep;
    uint32_t t_ms;   /* sk_now_ms() der Anforderung */
    uint32_t tick;   /* lv_tick_get() der Anforderung */
    sk_track_t from; /* Titel vor dem Sprung */
    uint32_t giveup; /* Vorschau nach so vielen ms ohne Umschalten zurücknehmen */
} s_skip;
static bool s_optimistic;
static int s_slide_in; /* gewischt: Richtung, aus der das neue Cover kommt */
static char s_slide_art[SK_URL_LEN];
static sk_item_t s_slide_item;
static bool s_has_slide_item;
static int s_skip_dir;
static bool s_old_blur;  /* Überblendung beginnt beim Platzhalter (weiches Cover), nicht beim Cover */
static uint32_t s_text_t0; /* Titel und Interpret blenden ab hier ein (neuer Titel ohne Vorschau) */
static bool s_text_fade;

/* Finger und Animationen */
static float s_dx; /* Verschiebung des Covers */
static float s_tw_from, s_tw_to;
static uint32_t s_tw_t0;
static bool s_tw_active;
static void (*s_tw_done)(void);
static bool s_dragging;
static float s_f; /* Steuerung 0…1 */
static uint32_t s_overlay_until;
static uint32_t s_last_tick;

/* ------------------------------------------------------------------ Hilfen */

static lv_obj_t *plain(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, int size, ui_font_weight_t w, lv_color_t c)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, ui_font(size, w), 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_anim_duration(l, lv_anim_speed(MARQUEE_SPEED), 0);
    return l;
}

/* Zentrierte Zeile auf Kreisbreite (text_center im Emulator); x = Mitte, zu lang: Lauftext */
static void line(lv_obj_t *l, int32_t x, int32_t y, int32_t size, int32_t margin, ui_font_weight_t w)
{
    size = ui_text_px(size); /* Einstellung „Textgröße“ */
    const lv_font_t *f = ui_font(size, w);
    if (lv_obj_get_style_text_font(l, 0) != f) lv_obj_set_style_text_font(l, f, 0);
    int32_t cw = ui_chord_width(y, margin), cw2 = ui_chord_width(y + size, margin);
    if (cw2 < cw) cw = cw2;
    if (cw < 20) cw = 20;
    lv_obj_set_size(l, cw, lv_font_get_line_height(f));
    lv_obj_set_pos(l, x - cw / 2, y);
    ui_marquee_fade(l);
}

static void fmt_time(char *out, size_t n, int sec)
{
    snprintf(out, n, "%d:%02d", sec / 60, sec % 60);
}

static bool playing(void)
{
    return ui.st.transport == SK_TRANSPORT_PLAYING || ui.st.transport == SK_TRANSPORT_TRANSITIONING;
}

static bool text_view(void)
{
    return sok_text_view(ui.st.room_uuid);
}

static ui_cover_t *cover(const char *url)
{
    ui_cover_t *c = url && url[0] ? ui_cover_get(url) : NULL;
    return c && !c->failed ? c : NULL;
}

static bool art_failed(const char *url)
{
    if (!url || !url[0]) return true;
    ui_cover_t *c = ui_cover_get(url);
    return c && c->failed;
}

/* Interpret aus dem Untertitel: Warteschlange „Interpret · Album“, Spotify „Titel · Interpret“ */
static void artist_of(const sk_item_t *it, char *out, size_t n)
{
    const char *sub = it->subtitle, *dot = strstr(sub, " · ");
    if (!strncmp(it->id, "spotify:", 8) && dot) sub = dot + strlen(" · "); /* Art des Eintrags überspringen */
    snprintf(out, n, "%s", sub);
    char *d = strstr(out, " · ");
    if (d) *d = 0;
}

/* ------------------------------------------------------------------ Nachbartitel */

/* Nächster Titel: aus der Warteschlange oder (Spotify Connect, Dienste) aus dem Event des Lautsprechers;
 * vorheriger Titel nur aus der Warteschlange */
static const sk_item_t *neighbor_item(int side)
{
    if (s_slide_in) return s_has_slide_item && side == s_slide_in ? &s_slide_item : NULL;
    if (s_have_shown && !sk_track_same(&s_shown, &ui.st.track)) return NULL;
    if (side > 0) return ui.st.has_next ? &ui.st.next_item : NULL;
    return ui.st.from_queue && ui.st.has_prev ? &ui.st.prev_item : NULL;
}

/* Lässt sich überspringen? Dann steht beim Wischen immer etwas daneben (Cover oder Platzhalter). */
static bool can_skip(void)
{
    return s_shown.source == SK_SOURCE_MUSIC || ui.st.track.source == SK_SOURCE_MUSIC;
}

static bool glass_cover(void);

/* Platzhalter, solange das Nachbar-Cover fehlt: das aktuelle Cover weich und dunkel (statt Schwarz) */
static const lv_image_dsc_t *placeholder(const char *art)
{
    ui_cover_t *c = art[0] ? cover(art) : NULL;
    if (!c || !c->has_extras) return NULL;
    return glass_cover() || !c->blur.data ? &c->backdrop : &c->blur; /* blur fehlt, wenn im Glas-Design geladen */
}

static const char *neighbor_art(int side)
{
    if (s_slide_in) return side == s_slide_in ? s_slide_art : "";
    const sk_item_t *it = neighbor_item(side);
    return it && cover(it->art_url) ? it->art_url : "";
}

/* Nachbar-Cover vorladen, damit sie beim Wischen schon da sind */
static void prefetch_neighbors(void)
{
    if (ui.st.has_next) ui_cover_get(ui.st.next_item.art_url);
    if (ui.st.has_prev) ui_cover_get(ui.st.prev_item.art_url);
}

/* ------------------------------------------------------------------ Überblenden des ganzen Screens */

static void fade_cb(void *var, int32_t v)
{
    (void)var;
    lv_obj_set_style_opa(s_fade, (lv_opa_t)v, 0);
}

static void fade_end(lv_anim_t *a)
{
    (void)a;
    lv_obj_set_hidden(s_fade, true);
    lv_image_set_src(s_fade, NULL);
    lv_draw_buf_destroy(s_fade_buf);
    s_fade_buf = NULL;
    lv_obj_set_hidden(s_fade_new, true);
    lv_image_set_src(s_fade_new, NULL);
    if (s_fade_new_buf) lv_draw_buf_destroy(s_fade_new_buf);
    s_fade_new_buf = NULL;
    s_fade_freeze = false;
}

/* Neue Ansicht einmal festhalten (nach ihrem ersten Aufbau im Takt). Sonst würde sie während der
 * Überblendung in jedem Bild ganz neu gezeichnet – Hintergrund, Glas, Texte, darüber das alte
 * Standbild gemischt: gemessen 38 ms je Bild, 16 Bilder/s. Mit Standbild verdeckt es alles darunter
 * (LVGL zeichnet ab dem obersten deckenden Objekt), je Bild bleiben zwei fertige Bilder zu mischen.
 * Während der 550 ms steht die neue Ansicht still (Fortschritt, Lauftext); fällt nicht auf. */
static void fade_freeze_new(void)
{
    s_fade_freeze = false;
    if (!s_fade_buf || s_fade_new_buf) return;
    lv_obj_set_hidden(s_fade, true);
    s_fade_new_buf = ui_snapshot(s_root, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_hidden(s_fade, false);
    if (!s_fade_new_buf) return;
    lv_image_set_src(s_fade_new, s_fade_new_buf);
    lv_obj_set_hidden(s_fade_new, false);
    lv_obj_move_foreground(s_fade_new);
    lv_obj_move_foreground(s_fade); /* altes Bild bleibt oben und blendet aus */
}

/* Aktuelles Bild festhalten und über den neuen Stand legen; es blendet dann aus (now_fade) */
static void fade_from_current(void)
{
    if (lv_obj_is_hidden(s_root) || ui_sleeping() || ui_nav_busy() || ui_nav_screen() != SCR_NOW) return;
    if (s_fade_buf) {
        lv_anim_delete(&s_fade_buf, fade_cb);
        fade_end(NULL);
    }
    s_fade_buf = ui_snapshot(s_root, LV_COLOR_FORMAT_RGB565);
    if (!s_fade_buf) return;
    lv_image_set_src(s_fade, s_fade_buf);
    lv_obj_set_style_opa(s_fade, LV_OPA_COVER, 0);
    lv_obj_set_hidden(s_fade, false);
    lv_obj_move_foreground(s_fade);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &s_fade_buf);
    lv_anim_set_exec_cb(&a, fade_cb);
    lv_anim_set_values(&a, 255, 0);
    lv_anim_set_duration(&a, UI_DUR_LONG);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_set_completed_cb(&a, fade_end);
    lv_anim_start(&a);
    s_fade_freeze = true;
}

/* ------------------------------------------------------------------ Verschieben mit Nachlauf */

static void tween_dx(float to, void (*done)(void))
{
    s_tw_from = s_dx;
    s_tw_to = to;
    s_tw_t0 = lv_tick_get();
    s_tw_active = true;
    s_tw_done = done;
}

static void step_tween(uint32_t now)
{
    if (!s_tw_active) return;
    float t = (float)lv_tick_diff(now, s_tw_t0) / UI_DUR_MEDIUM;
    if (t >= 1) {
        s_dx = s_tw_to;
        s_tw_active = false;
        void (*done)(void) = s_tw_done;
        s_tw_done = NULL;
        if (done) done();
        return;
    }
    s_dx = s_tw_from + (s_tw_to - s_tw_from) * ui_ease_out(t);
}

/* ------------------------------------------------------------------ Titel abgleichen */

static void show_track(const sk_track_t *t, const char *art)
{
    s_shown = *t;
    s_have_shown = true;
    if (strcmp(s_shown_art, art) != 0) {
        snprintf(s_old_art, sizeof s_old_art, "%s", s_shown_art);
        snprintf(s_shown_art, sizeof s_shown_art, "%s", art);
    }
}

static void end_slide(void)
{
    s_slide_in = 0;
    s_slide_art[0] = 0;
    if (s_has_slide_item) sk_item_clear(&s_slide_item);
    s_has_slide_item = false;
}

static void slide_back(void)
{
    if (!s_slide_in) return;
    s_dx = (float)(s_slide_in * UI_D);
    tween_dx(0, NULL);
    end_slide();
}

static void skip_arrived(bool keep)
{
    s_skip.active = false;
    if (keep) s_overlay_until = lv_tick_get() + UI_OVERLAY_MS;
}

static bool restarted_same(const sk_track_t *tr, uint32_t now)
{
    return sk_track_same(tr, &s_skip.from) && lv_tick_diff(now, s_skip.tick) > 600 && tr->position < 3 &&
           (int32_t)(ui.st.track_time_ms - s_skip.t_ms) > 0;
}

/* Welcher Titel angezeigt wird (_sync_track im Emulator) */
static void sync_track(uint32_t now)
{
    const sk_track_t *tr = &ui.st.track;
    if (ui.st.status != SK_STATUS_READY) return;
    const char *url = tr->art_url;
    bool have = cover(url) != NULL, failed = art_failed(url);
    if (url[0] && !have && !failed) ui_cover_want(url);
    bool seamless = s_slide_in && s_slide_art[0] && cover(s_slide_art);

    if (!s_have_shown) { /* erster Titel nach dem Start */
        if (have || failed || !url[0]) show_track(tr, have ? url : "");
        return;
    }
    if (s_optimistic && s_skip.active) { /* Vorschau nach ⏮/⏭ läuft */
        if (sk_track_same(tr, &s_skip.from)) {
            if (!restarted_same(tr, now) && lv_tick_diff(now, s_skip.tick) < s_skip.giveup) return;
            fade_from_current(); /* ⏮ hat nur neu gestartet (oder nichts kam): Vorschau zurücknehmen */
            show_track(tr, have ? url : "");
            s_old_art[0] = 0;
        } else { /* Sonos hat gewechselt: Vorschau übernehmen, ohne zweite Überblendung */
            show_track(tr, have ? url : s_shown_art);
            s_art_fade_t0 = now; /* gleiches Bild unter anderer Adresse: unsichtbar */
            s_waiting = false;
        }
        s_optimistic = false;
        skip_arrived(s_skip.keep);
        return;
    }
    if (!sk_track_same(tr, &s_shown)) { /* neuer Titel */
        if (!s_waiting || !sk_track_same(&s_wait_track, tr)) {
            s_wait_track = *tr;
            s_waiting = true;
            s_wait_since = now;
        }
        if (!(have || seamless || failed || lv_tick_diff(now, s_wait_since) > ART_WAIT_MS)) return;
        bool keep = s_skip.active && s_skip.keep;
        s_waiting = false;
        s_skip.active = false;
        if (s_slide_in && seamless) { /* Nachbar-Cover steht schon in der Mitte: nahtlos übernehmen */
            show_track(tr, have ? url : s_slide_art);
            s_old_art[0] = 0;
            s_dx = 0;
            end_slide();
        } else if (s_slide_in) { /* gewischt, Platzhalter steht in der Mitte: echtes Cover blendet darüber */
            show_track(tr, have ? url : "");
            s_old_blur = s_old_art[0] != 0;
            s_art_fade_t0 = now;
            if (!s_has_slide_item) { /* Titel war unbekannt: Text blendet ein */
                s_text_t0 = now;
                s_text_fade = true;
            }
            s_dx = 0;
            end_slide();
        } else {
            fade_from_current();
            show_track(tr, have ? url : "");
            s_old_art[0] = 0;
        }
        if (keep) s_overlay_until = now + UI_OVERLAY_MS;
        return;
    }
    s_waiting = false;
    if (s_skip.active && (restarted_same(tr, now) || lv_tick_diff(now, s_skip.tick) > s_skip.giveup + ART_WAIT_MS)) {
        /* ⏮ hat denselben Titel neu gestartet (oder der Sprung kam nie an): Bild kommt zurück */
        skip_arrived(s_skip.keep);
        slide_back();
    }
    /* gleicher Titel: Position, Status usw. übernehmen; neues Bild zum selben Titel blendet über */
    char art[SK_URL_LEN];
    snprintf(art, sizeof art, "%s", have ? url : failed ? "" : s_shown_art);
    if (strcmp(art, s_shown_art) != 0 && s_shown_art[0] && art[0]) s_art_fade_t0 = now;
    show_track(tr, art);
}

/* ------------------------------------------------------------------ Springen */

static void skip_done(void)
{
    ui_send(s_skip_dir > 0 ? SK_CMD_NEXT : SK_CMD_PREVIOUS, 0, 0, NULL);
    s_skip.active = true;
    s_skip.from = s_have_shown ? s_shown : ui.st.track;
    s_skip.t_ms = sk_now_ms();
    s_skip.tick = lv_tick_get();
    s_skip.giveup = SKIP_GIVEUP_MS;
    if (!s_slide_in && fabsf(s_dx) >= UI_D) s_slide_in = s_skip_dir; /* ohne vorgeladenes Nachbar-Cover */
}

/* Eintrag als angezeigten Titel übernehmen (Vorschau, bis Sonos umschaltet) */
static void show_preview(const sk_item_t *it, int dnum)
{
    sk_track_t t = s_have_shown ? s_shown : ui.st.track;
    snprintf(t.title, sizeof t.title, "%s", it->title);
    artist_of(it, t.artist, sizeof t.artist);
    t.album[0] = 0;
    snprintf(t.uri, sizeof t.uri, "%s", it->uri);
    snprintf(t.art_url, sizeof t.art_url, "%s", it->art_url);
    t.position = 0;
    t.duration = 0;
    t.number += dnum;
    t.source = SK_SOURCE_MUSIC;
    show_track(&t, it->art_url);
    s_old_art[0] = 0;
    s_optimistic = true;
}

/* ⏮/⏭ getippt und der Nachbartitel ist vorgeladen: sofort zu ihm überblenden (Vorschau) */
static void preview(int dir)
{
    if (s_optimistic) return;
    const sk_item_t *it = neighbor_item(dir);
    if (!it || !cover(it->art_url)) return;
    fade_from_current();
    show_preview(it, dir);
}

bool scr_playback_expect(const sk_item_t *it)
{
    if (!it || !cover(it->art_url) || ui.st.status != SK_STATUS_READY) return false;
    s_skip.active = true;
    s_skip.keep = false;
    s_skip.from = s_have_shown ? s_shown : ui.st.track;
    s_skip.t_ms = sk_now_ms();
    s_skip.tick = lv_tick_get();
    s_skip.giveup = EXPECT_GIVEUP_MS;
    s_optimistic = false;
    end_slide();
    s_dx = 0;
    show_preview(it, 0);
    return true;
}

static bool cover_follows_finger(void)
{
    return ui_nav_screen() == SCR_NOW && !ui_nav_busy() && !s_skip.active && ui.st.status == SK_STATUS_READY &&
           !text_view() && s_shown_art[0];
}

static bool controls_visible(void)
{
    return (int32_t)(s_overlay_until - lv_tick_get()) > 0 || !playing() || text_view() || !s_shown_art[0];
}

static void skip(int dir, bool swiped)
{
    if (s_shown.source != SK_SOURCE_MUSIC && ui.st.track.source != SK_SOURCE_MUSIC) {
        ui_toast(TR("Quelle unterstützt kein Überspringen"));
        tween_dx(0, NULL);
        return;
    }
    if (s_skip.active) { /* schon unterwegs: Sonos zählt mit, Anzeige wartet auf die Antwort */
        ui_send(dir > 0 ? SK_CMD_NEXT : SK_CMD_PREVIOUS, 0, 0, NULL);
        tween_dx(0, NULL);
        return;
    }
    bool keep = controls_visible() && s_f > 0.5f;
    s_skip.keep = keep;
    if (keep) s_overlay_until = lv_tick_get() + UI_OVERLAY_MS + ART_WAIT_MS;
    bool follow = swiped && cover_follows_finger();
    end_slide();
    const char *nb = follow ? neighbor_art(dir) : "";
    const sk_item_t *it = follow ? neighbor_item(dir) : NULL;
    if (follow) {
        snprintf(s_slide_art, sizeof s_slide_art, "%s", nb); /* leer: Platzhalter */
        if (it) {
            sk_item_copy(&s_slide_item, it);
            s_has_slide_item = true;
        }
        s_slide_in = dir; /* Nachbar gleitet in die Mitte und bleibt dort, bis Sonos umgeschaltet hat */
    }
    s_skip_dir = dir;
    if (follow) {
        tween_dx((float)(-dir * (UI_D + NEIGHBOR_GAP)), skip_done);
    } else {
        s_dx = 0;
        preview(dir);
        skip_done();
    }
}

void scr_playback_skip(int dir)
{
    skip(dir, false);
}

void scr_playback_drag(int32_t dx)
{
    if (!cover_follows_finger() || s_slide_in) return;
    s_dragging = true;
    s_tw_active = false;
    int side = dx < 0 ? 1 : -1;
    float k = neighbor_art(side)[0] || can_skip() ? 1.0f : 0.35f; /* ohne Nachbarn nur mit Widerstand */
    s_dx = dx * k;
}

bool scr_playback_dragging(void)
{
    return s_dragging;
}

void scr_playback_drag_end(int32_t dx, float speed)
{
    bool was = s_dragging;
    s_dragging = false;
    int side = dx < 0 ? 1 : -1;
    if (abs(dx) >= 90 || (fabsf(speed) > 0.6f && abs(dx) > 30)) {
        ui_haptic(2);
        skip(side, was);
    } else if (was) {
        tween_dx(0, NULL);
    }
}

/* ------------------------------------------------------------------ Tippen und Ansichten */

static void show_controls(void)
{
    s_overlay_until = lv_tick_get() + UI_OVERLAY_MS;
}

void scr_playback_show_controls(void)
{
    show_controls();
}

static bool glass_cover(void)
{
    ui_cover_t *c = cover(s_shown_art);
    return ui_glass_on() && c && c->has_glass;
}

static bool tv_layout(void)
{
    return text_view() || !s_shown_art[0];
}

void scr_playback_tap(int32_t x, int32_t y)
{
    bool tv = tv_layout();
    if (!tv && s_f < 0.5f) { /* erstes Tippen blendet die Steuerung ein */
        show_controls();
        return;
    }
    int32_t cy = tv ? TX_CY : glass_cover() ? UI_GLASS_PLAY_CY : CL_CY;
    int32_t r = tv ? TX_R : glass_cover() ? UI_GLASS_PLAY_R : CL_R, off = r + 62;
    /* Der nächste der drei Knöpfe gewinnt (mit Fingertoleranz); Play hat die größte Fläche */
    const int32_t bx[3] = {UI_R, UI_R - off, UI_R + off}, br[3] = {r + 10, r + 8, r + 8};
    int hit = -1;
    float best = (float)UI_TOUCH_SLACK;
    for (int i = 0; i < 3; i++) {
        float d = hypotf((float)(x - bx[i]), (float)(y - cy)) - (float)br[i];
        if (d <= best) best = d, hit = i;
    }
    int32_t next_y = lv_obj_get_y(s_next_lbl) + lv_obj_get_height(s_next_lbl) / 2;
    if (hit == 0) {
        ui_haptic(2);
        ui_send(SK_CMD_PLAY_PAUSE, 0, 0, NULL);
        show_controls();
    } else if (hit > 0) {
        ui_haptic(2);
        show_controls();
        skip(hit == 1 ? -1 : 1, false);
    } else if (!lv_obj_is_hidden(s_next_lbl) && abs(y - next_y) < 28) {
        scr_queue_open(); /* „Als Nächstes“ öffnet die Warteschlange */
    } else if (abs(y - cy) < r + 24) {
        show_controls(); /* knapp daneben in der Knopfzeile: Steuerung bleibt, statt zu verschwinden */
    } else if (!tv) {
        s_overlay_until = 0;
    }
}

void scr_playback_toggle_view(void)
{
    bool tv = !text_view();
    fade_from_current();
    sok_set_text_view(ui.st.room_uuid, tv);
    ui_toast(tv ? TR("Titelansicht") : TR("Coveransicht"));
}

lv_obj_t *scr_playback_root(void)
{
    return s_root;
}

const char *scr_playback_shown_art(void)
{
    return s_shown_art;
}

bool scr_playback_text_view(void)
{
    return tv_layout();
}

void scr_playback_set_accent(lv_color_t c)
{
    lv_obj_set_style_arc_color(s_ring, c, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_comet, c, LV_PART_INDICATOR);
    s_ring_accent = c;
    lv_obj_set_style_bg_color(s_bar, c, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(s_modes, c, 0);
}

/* ------------------------------------------------------------------ Zeichnen */

static void set_img(lv_obj_t *img, const lv_image_dsc_t *d)
{
    if (d && lv_image_get_src(img) != d) lv_image_set_src(img, d);
    lv_obj_set_hidden(img, d == NULL);
}

static void ring_shade(bool on)
{
    for (int i = 0; i < 4; i++) {
        if (s_ring_shade[i]) lv_obj_set_hidden(s_ring_shade[i], !on);
    }
}

/* Kopf des Rings: heller Punkt mit Lichthof am Ende des Fortschritts, pausiert gedämpft */
static void ring_head(int32_t permille)
{
    float k = playing() ? 1.0f : RING_PAUSED, a = ((float)permille * 0.36f - 90.0f) * 3.14159265f / 180.0f;
    float rr = UI_R - RING_INSET - RING_W / 2.0f;
    int32_t x = (int32_t)lroundf(UI_R + rr * cosf(a)) - RING_HEAD_R, y = (int32_t)lroundf(UI_R + rr * sinf(a)) - RING_HEAD_R;
    if (lv_obj_get_x(s_head) != x || lv_obj_get_y(s_head) != y) lv_obj_set_pos(s_head, x, y);
    lv_color_t c = ui_mix(UI_COL_WHITE, s_ring_accent, 0.35f + 0.65f * k);
    /* nur bei Änderung setzen: jeder Stil-Setzer zeichnet neu, der Lichthof ist teuer */
    ui_bg(s_head, c);
    if (!lv_color_eq(lv_obj_get_style_shadow_color(s_head, 0), s_ring_accent)) {
        lv_obj_set_style_shadow_color(s_head, s_ring_accent, 0);
    }
    lv_opa_t glow = (lv_opa_t)(RING_GLOW_OPA * k);
    if (lv_obj_get_style_shadow_opa(s_head, 0) != glow) lv_obj_set_style_shadow_opa(s_head, glow, 0);
}

static void ring_progress(void)
{
    const sk_track_t *t = &s_shown;
    bool waiting = (s_skip.active || s_waiting) && t->source != SK_SOURCE_NONE;
    lv_obj_set_hidden(s_comet, !waiting);
    if (waiting) { /* Lichtschweif läuft um, solange ein Titelwechsel unterwegs ist */
        int32_t a = (int32_t)(lv_tick_get() * 360 / 1100 % 360);
        lv_arc_set_angles(s_comet, (lv_value_precise_t)a, (lv_value_precise_t)(a + 70));
        lv_obj_set_hidden(s_ring, true);
        lv_obj_set_hidden(s_head, true);
        ring_shade(true);
        return;
    }
    bool same = sk_track_same(t, &ui.st.track);
    int pos = same ? ui_track_position(&ui.st.track) : t->position;
    bool has = t->duration > 0 && t->source != SK_SOURCE_NONE;
    lv_obj_set_hidden(s_ring, !has);
    lv_obj_set_hidden(s_head, !has);
    ring_shade(has);
    lv_obj_set_hidden(s_bar, !has || lv_obj_is_hidden(s_bar));
    lv_obj_set_hidden(s_tpos, !has || lv_obj_is_hidden(s_tpos));
    lv_obj_set_hidden(s_tdur, !has || lv_obj_is_hidden(s_tdur));
    if (!has) return;
    if (pos > t->duration) pos = t->duration;
    if (pos < 0) pos = 0;
    int32_t permille = (int32_t)((long)pos * 1000 / t->duration);
    if (lv_arc_get_value(s_ring) != permille) lv_arc_set_value(s_ring, permille);
    ring_head(permille);
    if (lv_bar_get_value(s_bar) != permille) lv_bar_set_value(s_bar, permille, LV_ANIM_OFF);
    char buf[16];
    fmt_time(buf, sizeof buf, pos);
    ui_text(s_tpos, buf);
    fmt_time(buf, sizeof buf, t->duration);
    ui_text(s_tdur, buf);
}

/* Zeile „Als Nächstes“ (nur bei Warteschlange und wenn Anzeige und Sonos übereinstimmen) */
static void next_line(int32_t y)
{
    bool on = ui.st.from_queue && ui.st.has_next && sk_track_same(&s_shown, &ui.st.track);
    lv_obj_set_hidden(s_next_lbl, !on);
    if (!on) return;
    char buf[2 * SK_TEXT_LEN + 32];
    if (ui.st.next_item.subtitle[0]) {
        snprintf(buf, sizeof buf, TR("Als Nächstes: %s – %s"), ui.st.next_item.title, ui.st.next_item.subtitle);
    } else {
        snprintf(buf, sizeof buf, TR("Als Nächstes: %s"), ui.st.next_item.title);
    }
    ui_text(s_next_lbl, buf);
    line(s_next_lbl, UI_R, y, 13, 34, UI_FONT_REGULAR);
}

static bool modes_line(int32_t y)
{
    char modes[96] = "";
    if (ui.st.shuffle) strcat(modes, TR("Zufall"));
    if (ui.st.repeat != SK_REPEAT_NONE) {
        if (modes[0]) strcat(modes, "  ·  ");
        strcat(modes, ui.st.repeat == SK_REPEAT_ONE ? TR("Wiederholen: Titel") : TR("Wiederholen: Alle"));
    }
    if (ui.st.muted) {
        if (modes[0]) strcat(modes, "  ·  ");
        strcat(modes, TR("Stumm"));
    }
    ui_text(s_modes, modes);
    lv_obj_set_hidden(s_modes, !modes[0]);
    line(s_modes, UI_R, y, 13, 60, UI_FONT_SEMIBOLD);
    return modes[0] != 0;
}

/* Transportknöpfe: Mitte cy, Radius r. glass_live: Glasflächen hier rechnen (Titelansicht);
 * glass_baked: das Glas liegt schon im Hintergrundbild (Coveransicht) */
static void transport(int32_t cy, int32_t r, bool glass_live, bool glass_baked)
{
    bool can = s_shown.source == SK_SOURCE_MUSIC;
    int32_t off = r + 62, rs = r * 72 / 100;
    bool glass = glass_live || glass_baked;
    lv_obj_set_hidden(s_play_bg, glass);
    if (!glass) {
        lv_obj_set_size(s_play_bg, 2 * r, 2 * r);
        lv_obj_set_pos(s_play_bg, UI_R - r, cy - r);
    }
    int32_t ps = r * 78 / 100, ss = glass ? r * 56 / 100 : r * 62 / 100;
    ui_icon_set(s_play, playing() ? UI_ICON_PAUSE : UI_ICON_PLAY, glass ? UI_COL_WHITE : UI_COL_BLACK);
    lv_obj_set_size(s_play, ps, ps);
    lv_obj_set_pos(s_play, UI_R - ps / 2, cy - ps / 2);
    lv_color_t col = can ? UI_COL_WHITE : UI_COL_DIM;
    ui_icon_set(s_prev, UI_ICON_PREV, col);
    ui_icon_set(s_next, UI_ICON_NEXT, col);
    lv_obj_set_size(s_prev, ss, ss);
    lv_obj_set_size(s_next, ss, ss);
    lv_obj_set_pos(s_prev, UI_R - off - ss / 2, cy - ss / 2);
    lv_obj_set_pos(s_next, UI_R + off - ss / 2, cy - ss / 2);
    if (glass_live) {
        ui_glass_style_t st;
        ui_glass_style(&st, UI_GLASS_PLAY_DARK, UI_COL_WHITE, UI_GLASS_PLAY_TINT);
        ui_glass_place(&s_gl_play, UI_R - r, cy - r, 2 * r, 2 * r, r, &st, 1);
        ui_glass_style(&st, UI_GLASS_SKIP_DARK, UI_COL_BLACK, 0);
        ui_glass_place(&s_gl_prev, UI_R - off - rs, cy - rs, 2 * rs, 2 * rs, rs, &st, 1);
        ui_glass_place(&s_gl_next, UI_R + off - rs, cy - rs, 2 * rs, 2 * rs, rs, &st, 1);
    } else {
        ui_glass_hide(&s_gl_play);
        ui_glass_hide(&s_gl_prev);
        ui_glass_hide(&s_gl_next);
    }
}

static void progress_at(int32_t y, bool on)
{
    lv_obj_set_hidden(s_bar, !on);
    lv_obj_set_hidden(s_tpos, !on);
    lv_obj_set_hidden(s_tdur, !on);
    lv_obj_set_pos(s_bar, UI_R - 92, y);
    lv_obj_set_pos(s_tpos, UI_R - 92 - 8 - 48, y - 7);
    lv_obj_set_pos(s_tdur, UI_R + 92 + 8, y - 7);
}

static void group_label(char *out, size_t n)
{
    out[0] = 0;
    if (ui.st.group >= 0) sk_group_label(&ui.st.topo, ui.st.group, out, n);
}

static void render_text_view(void)
{
    const sk_track_t *t = &s_shown;
    ui_cover_t *c = cover(s_shown_art);
    bool glass = ui_glass_on();
    /* Hintergrund: weich und dunkel (Klassisch) bzw. Menühintergrund (Glas) */
    const lv_image_dsc_t *bg = c && c->has_extras ? (glass || !c->blur.data ? &c->backdrop : &c->blur) : NULL;
    set_img(s_bg[0], bg);
    lv_obj_set_pos(s_bg[0], 0, 0);
    ui_opa(s_bg[0], 1);
    lv_obj_set_hidden(s_bg[1], true);
    lv_obj_set_hidden(s_nb, true);
    lv_obj_set_hidden(s_shade, true);
    lv_obj_set_hidden(s_glassbg, true);
    lv_obj_set_hidden(s_nb_title, true);
    lv_obj_set_hidden(s_nb_artist, true);
    lv_obj_set_hidden(s_ctl, false);
    ui_opa(s_ctl, 1);
    lv_obj_set_style_translate_x(s_ctl, 0, 0); /* falls mitten im Wischen umgeschaltet */
    lv_obj_set_hidden(s_room, true);
    lv_obj_set_hidden(s_album, true);

    char label[96];
    group_label(label, sizeof label);
    lv_obj_set_hidden(s_text_room, false);
    ui_text(s_text_room, label);
    line(s_text_room, UI_R, 58 - 10, 18, 60, UI_FONT_SEMIBOLD);

    const char *ph = t->source == SK_SOURCE_TV       ? "TV"
                     : t->source == SK_SOURCE_LINEIN ? "IN"
                     : t->source == SK_SOURCE_RADIO  ? "FM"
                                                     : t->title;
    ui_tile_set(&s_thumb, s_shown_art, ph);
    ui_tile_place(&s_thumb, UI_R, UI_TV_THUMB_CY, UI_TV_THUMB_SIZE, 1, 1);

    ui_text(s_title, t->title);
    ui_text(s_artist, t->artist);
    line(s_title, UI_R, 216, 26, 44, UI_FONT_SEMIBOLD); /* deutlich unter dem Cover */
    line(s_artist, UI_R, 252, 19, 44, UI_FONT_REGULAR);
    lv_obj_set_hidden(s_text_album, false);
    ui_text(s_text_album, strcmp(t->album, t->title) ? t->album : "");
    line(s_text_album, UI_R, 283, 16, 52, UI_FONT_REGULAR);

    transport(TX_CY, TX_R, glass, false);
    progress_at(0, false);
    bool m = modes_line(402 - 8);
    next_line(402 - 8 + (m ? 22 : 0));
}

static void render_cover_view(float dt)
{
    const sk_track_t *t = &s_shown;
    ui_cover_t *c = cover(s_shown_art);
    bool glass = glass_cover();
    float target = controls_visible() ? 1.0f : 0.0f;
    float step = dt * 1000.0f / UI_DUR_MEDIUM;
    s_f = s_f < target ? fminf(target, s_f + step) : fmaxf(target, s_f - step);
    float f = ui_ease_in_out(s_f);
    int32_t dx = (int32_t)lroundf(s_dx);

    lv_obj_set_hidden(s_thumb.box, true);
    lv_obj_set_hidden(s_text_room, true);
    lv_obj_set_hidden(s_text_album, true);

    /* Cover, beim Bildwechsel zum selben Titel (Radio) aus dem alten überblendet */
    set_img(s_bg[1], c ? &c->img : NULL);
    lv_obj_set_pos(s_bg[1], dx, 0);
    ui_cover_t *old = s_old_art[0] ? cover(s_old_art) : NULL;
    float at = (float)lv_tick_diff(lv_tick_get(), s_art_fade_t0) / UI_DUR_LONG;
    const lv_image_dsc_t *old_img = old ? (s_old_blur ? placeholder(s_old_art) : &old->img) : NULL;
    if (old_img && at < 1) {
        set_img(s_bg[0], old_img);
        lv_obj_set_pos(s_bg[0], dx, 0);
        ui_opa(s_bg[0], 1);
        ui_opa(s_bg[1], ui_ease_out(at));
    } else {
        lv_obj_set_hidden(s_bg[0], true);
        ui_opa(s_bg[1], 1);
        s_old_art[0] = 0;
        s_old_blur = false;
    }

    /* Nachbar-Cover hängt beim Wischen daneben */
    int side = dx < 0 ? 1 : -1;
    const char *nb = dx ? neighbor_art(side) : "";
    ui_cover_t *nc = nb[0] ? cover(nb) : NULL;
    const lv_image_dsc_t *nb_img = nc ? &nc->img : dx && can_skip() ? placeholder(s_shown_art) : NULL;
    set_img(s_nb, nb_img);
    if (nb_img) lv_obj_set_pos(s_nb, dx + side * (UI_D + NEIGHBOR_GAP), 0);

    /* Abdunklung: ohne Steuerung leicht (14 %), mit Steuerung 58 % bzw. Glasbild */
    lv_obj_set_hidden(s_shade, false);
    float shade = glass ? 0.14f * (1 - f) : 0.14f + (0.58f - 0.14f) * f;
    lv_opa_t so = (lv_opa_t)(shade * 255);
    if (lv_obj_get_style_bg_opa(s_shade, 0) != so) lv_obj_set_style_bg_opa(s_shade, so, 0);
    if (glass && f > 0.001f) {
        set_img(s_glassbg, &c->glass);
        lv_obj_set_pos(s_glassbg, dx, 0);
        ui_opa(s_glassbg, f);
    } else {
        lv_obj_set_hidden(s_glassbg, true);
    }

    /* Steuerung */
    lv_obj_set_hidden(s_ctl, f <= 0.001f);
    char label[96];
    group_label(label, sizeof label);
    lv_obj_set_hidden(s_room, false);
    static char s_room_text[96]; /* lv_arclabel hat keinen Getter */
    if (strcmp(s_room_text, label) != 0) {
        snprintf(s_room_text, sizeof s_room_text, "%s", label);
        lv_arclabel_set_text(s_room, s_room_text);
    }
    lv_obj_set_hidden(s_album, false);
    ui_text(s_album, strcmp(t->album, t->title) ? t->album : "");
    if (glass) {
        transport(UI_GLASS_PLAY_CY, UI_GLASS_PLAY_R, false, true);
        line(s_album, UI_R, 308, 15, 100, UI_FONT_REGULAR); /* y = Oberkante wie im Emulator */
        progress_at(334, true);
        bool m = modes_line(352 - 8);
        next_line(352 - 8 + (m ? 18 : 0));
    } else {
        transport(CL_CY, CL_R, false, false);
        line(s_album, UI_R, 344, 17, 42, UI_FONT_REGULAR);
        progress_at(386, true);
        bool m = modes_line(410 - 8);
        next_line(410 - 8 + (m ? 22 : 0));
    }

    /* Titel und Interpret gleiten zwischen den Lagen (geteiltes Element). Beim Wischen wandern sie
     * langsamer als das Cover mit und blenden aus; der Text des Nachbarn blendet entsprechend ein. */
    float a = fminf(1.0f, fabsf((float)dx) / (float)(UI_D + NEIGHBOR_GAP)); /* Anteil der Wischstrecke */
    float out = ui_ease_in_out(fminf(1.0f, a / TEXT_FADE_OUT));
    float in = 1.0f;
    if (s_text_fade) {
        float tt = (float)lv_tick_diff(lv_tick_get(), s_text_t0) / UI_DUR_LONG;
        if (tt >= 1) s_text_fade = false;
        else in = ui_ease_out(tt);
    }
    const int32_t(*shown)[3] = glass ? T_GLASS : T_CLASSIC;
    lv_obj_t *labels[2] = {s_title, s_artist};
    const char *texts[2] = {t->title, t->artist};
    int32_t v[2][3];
    /* Auch mit Steuerung wandern Text und Tasten mit und blenden aus (Wunsch Nutzer, 19.12.; der Emulator
     * ließ beides stehen). Der Raumname oben bleibt am Platz (gilt für beide Titel), blendet aber mit. */
    /* Mit Steuerung volle Fingerbewegung: sonst lief das Glas (hängt am Cover) den Tasten davon */
    float par = TEXT_PARALLAX + (1 - TEXT_PARALLAX) * f;
    int32_t move = (int32_t)lroundf(dx * par);
    lv_obj_set_style_translate_x(s_ctl, move, 0);
    lv_obj_set_style_translate_x(s_room, -move, 0);
    ui_opa(s_ctl, f * (1 - out) * in);
    for (int i = 0; i < 2; i++) {
        for (int k = 0; k < 3; k++) v[i][k] = (int32_t)lroundf(T_BARE[i][k] + (shown[i][k] - T_BARE[i][k]) * f);
        ui_text(labels[i], texts[i]);
        line(labels[i], UI_R + move, v[i][0], v[i][1], v[i][2], i == 0 ? UI_FONT_SEMIBOLD : UI_FONT_REGULAR);
        ui_opa(labels[i], (1 - out) * in);
    }
    ui_opa(s_album, (1 - out) * in);

    /* Titel des Nachbarn (Cover oder Platzhalter) blendet an derselben Stelle ein */
    const sk_item_t *it = nb_img ? neighbor_item(side) : NULL;
    lv_obj_set_hidden(s_nb_title, !it);
    lv_obj_set_hidden(s_nb_artist, !it);
    if (it) {
        char artist[SK_TEXT_LEN];
        artist_of(it, artist, sizeof artist);
        int32_t nx = UI_R + (int32_t)lroundf((dx + side * (UI_D + NEIGHBOR_GAP)) * par);
        float nin = ui_ease_in_out(fmaxf(0.0f, (a - (1 - TEXT_FADE_OUT)) / TEXT_FADE_OUT));
        ui_text(s_nb_title, it->title);
        ui_text(s_nb_artist, artist);
        line(s_nb_title, nx, v[0][0], v[0][1], v[0][2], UI_FONT_SEMIBOLD);
        line(s_nb_artist, nx, v[1][0], v[1][1], v[1][2], UI_FONT_REGULAR);
        ui_opa(s_nb_title, nin);
        ui_opa(s_nb_artist, nin);
    }
}

/* Zustand: Titelwechsel, Vorladen, Akzentfarbe. Läuft immer, auch verborgen (Menüs nutzen Cover und
 * Akzent als Hintergrund). */
static void step_state(uint32_t now)
{
    sync_track(now);
    prefetch_neighbors();
    step_tween(now);
    ui.shown_art = s_shown_art;
    ui_cover_t *c = cover(s_shown_art);
    ui.accent_cover = c ? c->accent : UI_COL_ACCENT;
}

/* Nebentexte (Album, Laufzeit, Raum) im Glas-Design heller: Sie liegen auf dem Cover bzw. dessen
 * Hintergrund und waren auf hellen Covern kaum lesbar. Nur bei Wechsel des Designs setzen. */
static int s_sub_glass = -1; /* zuletzt gesetzt (−1: neu aufgebaut) */
static void sub_colors(void)
{
    int glass = ui_glass_on();
    if (glass == s_sub_glass) return;
    s_sub_glass = glass;
    lv_color_t c = glass ? UI_COL_GLASS_SUB : UI_COL_GREY;
    lv_obj_t *const SUB[] = {s_text_room, s_text_album, s_album, s_tpos, s_tdur};
    for (size_t i = 0; i < sizeof SUB / sizeof SUB[0]; i++) lv_obj_set_style_text_color(SUB[i], c, 0);
}

static void render(uint32_t now, float dt)
{
    step_state(now);
    sub_colors();

    bool idle = ui.st.status == SK_STATUS_READY && s_have_shown && s_shown.source == SK_SOURCE_NONE &&
                ui.st.track.source == SK_SOURCE_NONE;
    lv_obj_set_hidden(s_idle, !idle);
    if (idle) {
        char label[96];
        group_label(label, sizeof label);
        ui_text(s_idle_room, label);
        for (int i = 0; i < 3; i++) ui_text(s_idle_lbl[i], TR(IDLE[i])); /* folgt der Sprache */
    }
    if (tv_layout()) {
        s_f = 1;
        render_text_view();
    } else {
        render_cover_view(dt);
    }
    ring_progress();
}

/* ------------------------------------------------------------------ Schnittstelle zum Rahmen */

/* Mehrere Apps (KnobOS): SoKnob liegt im Hintergrund. Cover des aktuellen Titels schon laden … */
void scr_playback_prefetch(void)
{
    const char *url = ui.st.track.art_url;
    if (ui.st.status == SK_STATUS_READY && url[0] && !cover(url) && !art_failed(url)) ui_cover_want(url);
}

/* … und beim Nachvorne-Kommen den aktuellen Titel ohne Überblendung übernehmen (wie beim Start) */
void scr_playback_snap(void)
{
    s_have_shown = false;
}

void scr_playback_on_state(void)
{
    /* alles Weitere im Takt (render), damit Titelwechsel und Animationen in einer Hand bleiben */
}

void scr_playback_tick(uint32_t now)
{
    float dt = s_last_tick ? (float)lv_tick_diff(now, s_last_tick) / 1000.0f : 0.016f;
    if (dt > 0.1f) dt = 0.1f;
    s_last_tick = now;
    /* Verborgen (Menüs, Listen): nur den Zustand führen. Den Aufbau der Bedienelemente sieht niemand,
     * er kostet am Gerät ~5 ms je Takt (viele kleine LVGL-Aufrufe; Code und Daten liegen im PSRAM).
     * Beim Einblenden baut ui_nav sofort einmal auf (scr_playback_tick), bevor gezeichnet wird. */
    if (!lv_obj_is_hidden(s_root)) ui_battery_place(RING_INSET + RING_W + 8); /* Akkusymbol innerhalb des Rings */
    if (lv_obj_is_hidden(s_root) || ui_nav_stage_frozen()) {
        step_state(now);
        return;
    }
    render(now, dt);
    if (s_fade_freeze) fade_freeze_new(); /* neue Ansicht ist aufgebaut: festhalten */
}

/* ------------------------------------------------------------------ Aufbau */

static lv_obj_t *arc(lv_obj_t *parent, int32_t inset, int32_t width)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_set_size(a, UI_D - 2 * inset, UI_D - 2 * inset);
    lv_obj_center(a);
    lv_obj_set_clickable(a, false);
    lv_arc_set_rotation(a, 270); /* Start bei 12 Uhr */
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_range(a, 0, 1000);
    lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(a, 0, LV_PART_KNOB);
    return a;
}

/* Randschatten als Alpha-Maske (A8, Farbe Schwarz über recolor), einmal berechnet. Früher zehn
 * Vollkreis-Bögen: Bögen rechnet LVGL in jedem Bild neu, das war der teuerste Zeichenschritt.
 * Vier Streifen (oben, unten, links, rechts) statt eines ganzen Bildes: Die Mitte bleibt frei,
 * so wird nur dort gemischt, wo Schatten liegt (wie _ring_shade im Emulator). */
static void shade_make(lv_obj_t *parent)
{
    static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    static lv_image_dsc_t dsc[4];
    /* Streifenbreite: so weit reicht der Schatten (Innenkante) an der Diagonale in das Quadrat */
    int32_t b = (int32_t)ceilf(UI_R - (UI_R - RING_SHADE_W) * 0.70710678f) + 1;
    const int32_t rect[4][4] = {{0, 0, UI_D, b}, {0, UI_D - b, UI_D, b}, {0, b, b, UI_D - 2 * b},
                                {UI_D - b, b, b, UI_D - 2 * b}};
    for (int i = 0; i < 4; i++) {
        int32_t x0 = rect[i][0], y0 = rect[i][1], w = rect[i][2], h = rect[i][3];
        uint8_t *px = malloc((size_t)w * h);
        if (!px) continue;
        for (int32_t y = 0; y < h; y++) {
            for (int32_t x = 0; x < w; x++) {
                float dx = (float)(x0 + x) + 0.5f - UI_R, dy = (float)(y0 + y) + 0.5f - UI_R;
                float d = UI_R - sqrtf(dx * dx + dy * dy); /* Abstand vom Displayrand nach innen */
                float a = 0;
                if (d >= 0 && d < RING_SHADE_W) {
                    float k = 1.0f - d / RING_SHADE_W;
                    /* LVGL mischt in 32 Stufen (8 Alphawerte je Stufe): Bayer-Rauschen verwischt die Kanten */
                    a = 255 * RING_SHADE_OPA * k * k + ((float)BAYER[(y0 + y) & 3][(x0 + x) & 3] - 7.5f) * 0.5f;
                }
                px[(size_t)y * w + x] = (uint8_t)(a < 0 ? 0 : a > 255 ? 255 : a + 0.5f);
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
        lv_obj_t *img = lv_image_create(parent);
        lv_obj_set_clickable(img, false);
        lv_image_set_src(img, d);
        lv_obj_set_pos(img, x0, y0);
        lv_obj_set_style_image_recolor(img, UI_COL_BLACK, 0);
        lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
        s_ring_shade[i] = img;
    }
}

static lv_obj_t *image(lv_obj_t *parent)
{
    lv_obj_t *i = lv_image_create(parent);
    lv_obj_set_clickable(i, false);
    lv_obj_set_hidden(i, true);
    return i;
}

void scr_playback_create(lv_obj_t *parent)
{
    s_root = plain(parent);
    lv_obj_set_size(s_root, UI_D, UI_D);
    lv_obj_set_style_bg_color(s_root, UI_COL_BG, 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);

    for (int i = 0; i < 2; i++) s_bg[i] = image(s_root);
    s_nb = image(s_root);
    s_shade = plain(s_root);
    lv_obj_set_size(s_shade, UI_D, UI_D);
    lv_obj_set_style_bg_color(s_shade, UI_COL_BLACK, 0);
    s_glassbg = image(s_root);

    /* Titelansicht: kleines Cover und Texte */
    ui_tile_create(&s_thumb, s_root);
    lv_obj_set_hidden(s_thumb.box, true);
    s_sub_glass = -1;
    s_text_room = text(s_root, 18, UI_FONT_SEMIBOLD, UI_COL_GREY);
    s_text_album = text(s_root, 16, UI_FONT_REGULAR, UI_COL_GREY);

    /* Steuerung */
    s_ctl = plain(s_root);
    lv_obj_set_size(s_ctl, UI_D, UI_D);
    s_room = lv_arclabel_create(s_ctl); /* Raumname entlang der Rundung oben */
    lv_obj_set_size(s_room, UI_D, UI_D);
    lv_obj_set_pos(s_room, 0, 0);
    lv_obj_set_style_text_font(s_room, ui_font(17, UI_FONT_SEMIBOLD), 0);
    lv_obj_set_style_text_color(s_room, UI_COL_LIGHT, 0);
    lv_arclabel_set_radius(s_room, UI_R - 40);
    lv_arclabel_set_angle_start(s_room, 180);
    lv_arclabel_set_angle_size(s_room, 180);
    lv_arclabel_set_dir(s_room, LV_ARCLABEL_DIR_CLOCKWISE);
    lv_arclabel_set_text_horizontal_align(s_room, LV_ARCLABEL_TEXT_ALIGN_CENTER);
    lv_arclabel_set_text(s_room, "");
    ui_glass_create(&s_gl_play, s_ctl);
    ui_glass_create(&s_gl_prev, s_ctl);
    ui_glass_create(&s_gl_next, s_ctl);
    s_play_bg = plain(s_ctl);
    lv_obj_set_style_radius(s_play_bg, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_play_bg, UI_COL_WHITE, 0);
    lv_obj_set_style_bg_opa(s_play_bg, LV_OPA_COVER, 0);
    s_play = ui_icon_create(s_ctl, UI_ICON_PLAY, 36, UI_COL_BLACK);
    s_prev = ui_icon_create(s_ctl, UI_ICON_PREV, 28, UI_COL_WHITE);
    s_next = ui_icon_create(s_ctl, UI_ICON_NEXT, 28, UI_COL_WHITE);
    s_album = text(s_ctl, 17, UI_FONT_REGULAR, UI_COL_GREY);
    s_bar = lv_bar_create(s_ctl);
    lv_obj_set_size(s_bar, 184, 4);
    lv_bar_set_range(s_bar, 0, 1000);
    lv_obj_set_style_bg_color(s_bar, UI_COL_PROGRESS, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_bar, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(s_bar, 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_bar, UI_COL_ACCENT, LV_PART_INDICATOR); /* sonst LVGL-Blau, bis die Akzentfarbe wechselt */
    s_tpos = text(s_ctl, 15, UI_FONT_REGULAR, UI_COL_GREY);
    s_tdur = text(s_ctl, 15, UI_FONT_REGULAR, UI_COL_GREY);
    lv_label_set_long_mode(s_tpos, LV_LABEL_LONG_MODE_CLIP);
    lv_label_set_long_mode(s_tdur, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(s_tpos, 48);
    lv_obj_set_width(s_tdur, 48);
    lv_obj_set_style_text_align(s_tpos, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_align(s_tdur, LV_TEXT_ALIGN_LEFT, 0);
    s_modes = text(s_ctl, 15, UI_FONT_SEMIBOLD, UI_COL_ACCENT);
    s_next_lbl = text(s_ctl, 15, UI_FONT_REGULAR, UI_COL_LIGHT);

    /* Titel und Interpret (auch des Nachbarn) über allem */
    /* Nur Titel und Interpret laufen durch; Nebenzeilen werden gekürzt („…“). Lauftext zeichnet in Ruhe
     * ständig neu (am Gerät ~7–12 ms je Bild); die lange Zeile „Als Nächstes“ lief fast immer.
     * Im Emulator laufen alle Zeilen; bewusst abweichend (18.12.). */
    lv_obj_t *const SHORT[] = {s_text_room, s_text_album, s_album, s_modes, s_next_lbl};
    for (size_t i = 0; i < sizeof SHORT / sizeof SHORT[0]; i++) lv_label_set_long_mode(SHORT[i], LV_LABEL_LONG_MODE_DOTS);
    s_title = text(s_root, 30, UI_FONT_SEMIBOLD, UI_COL_WHITE);
    s_artist = text(s_root, 20, UI_FONT_REGULAR, UI_COL_LIGHT);
    s_nb_title = text(s_root, 30, UI_FONT_SEMIBOLD, UI_COL_WHITE);
    s_nb_artist = text(s_root, 20, UI_FONT_REGULAR, UI_COL_LIGHT);
    lv_obj_set_hidden(s_nb_title, true);
    lv_obj_set_hidden(s_nb_artist, true);

    /* Fortschrittsring: weicher Randschatten (fertige Maske, nach innen schwächer), durchscheinende Spur,
     * Fortschritt in der Akzentfarbe und ein leuchtender Kopf; Lichtschweif während eines Titelwechsels */
    shade_make(s_root);
    s_ring = arc(s_root, RING_INSET, RING_W);
    lv_obj_set_style_arc_color(s_ring, UI_COL_WHITE, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(s_ring, RING_TRACK_OPA, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_ring, UI_COL_ACCENT, LV_PART_INDICATOR);
    s_head = plain(s_root);
    lv_obj_set_size(s_head, 2 * RING_HEAD_R, 2 * RING_HEAD_R);
    lv_obj_set_style_radius(s_head, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_head, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(s_head, RING_GLOW_R, 0);
    lv_obj_set_style_shadow_spread(s_head, 2, 0);
    s_ring_accent = UI_COL_ACCENT;
    s_comet = arc(s_root, RING_INSET, RING_W);
    lv_obj_set_style_arc_opa(s_comet, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_comet, UI_COL_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_hidden(s_comet, true);

    /* Keine Wiedergabe */
    s_idle = plain(s_root);
    lv_obj_set_size(s_idle, UI_D, UI_D);
    lv_obj_set_style_bg_color(s_idle, UI_COL_BG, 0);
    lv_obj_set_style_bg_opa(s_idle, LV_OPA_COVER, 0);
    s_idle_room = text(s_idle, 19, UI_FONT_SEMIBOLD, UI_COL_GREY);
    line(s_idle_room, UI_R, 70 - 10, 19, 42, UI_FONT_SEMIBOLD);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *l = text(s_idle, i ? 17 : 28, i ? UI_FONT_REGULAR : UI_FONT_SEMIBOLD,
                           i == 0 ? UI_COL_WHITE : i == 1 ? UI_COL_GREY : UI_COL_DIM);
        s_idle_lbl[i] = l;
        lv_label_set_text(l, TR(IDLE[i]));
        line(l, UI_R, i == 0 ? UI_R - 38 : i == 1 ? UI_R + 8 : UI_R + 32, i ? 17 : 28, 42,
             i ? UI_FONT_REGULAR : UI_FONT_SEMIBOLD);
    }
    lv_obj_set_hidden(s_idle, true);

    s_fade_new = image(s_root); /* Standbild der neuen Ansicht, beim Einsatz direkt unter s_fade */
    s_fade = image(s_root);     /* Überblendung bei Titelwechsel, liegt beim Einsatz ganz oben */
}
