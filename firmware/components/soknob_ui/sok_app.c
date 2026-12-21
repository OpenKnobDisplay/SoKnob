/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sok_app.c – die App SoKnob als Modul des Rahmens (ui_module.h).
 *
 * Holt im Takt neue Zustände und Listen vom Sonos-Task und vom Spotify-Thread, fertige Cover und
 * Vorschaubilder vom Lade-Thread und reicht sie an die Screens weiter. Dazu die Hilfen der Screens für
 * Befehle an den Sonos-Task. Alles hier läuft im LVGL-Thread; mit dem Netz wird nur über Kopien und
 * Kommandos gesprochen.
 */
#include "ui_priv.h"
#include "ui_module.h"
#include "ui_script.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

ui_ctx_t ui;

static uint32_t s_toast_seq, s_sp_error_seq;
static char s_last_room[SK_UUID_LEN];

/* ------------------------------------------------------------------ Hilfen für die Screens */

int ui_display_volume(void)
{
    if (ui.volume_ui >= 0 && lv_tick_elaps(ui.last_turn_ms) < UI_VOLUME_HOLD_MS) return ui.volume_ui;
    return ui.st.volume;
}

int ui_track_position(const sk_track_t *t)
{
    int pos = t->position;
    if (ui.st.transport == SK_TRANSPORT_PLAYING || ui.st.transport == SK_TRANSPORT_TRANSITIONING) {
        pos += (int)((sk_now_ms() - ui.st.track_time_ms) / 1000);
    }
    return pos;
}

const sk_group_t *ui_group(void)
{
    return ui.st.group >= 0 && ui.st.group < ui.st.topo.n_groups ? &ui.st.topo.groups[ui.st.group] : NULL;
}

const sk_player_t *ui_player(const char *uuid)
{
    for (int i = 0; i < ui.st.topo.n_players; i++) {
        if (!strcmp(ui.st.topo.players[i].uuid, uuid)) return &ui.st.topo.players[i];
    }
    return NULL;
}

void ui_send(sk_cmd_type_t type, int value, int value2, const char *uuid)
{
    sk_cmd_t c = {.type = type, .value = value, .value2 = value2};
    if (uuid) snprintf(c.uuid, sizeof c.uuid, "%s", uuid);
    sk_sonos_send(&c);
}

static void send_item_track(sk_cmd_type_t type, const sk_item_t *it, int value, const char *track)
{
    sk_item_t *copy = malloc(sizeof *copy);
    if (!copy) return;
    sk_item_copy(copy, it);
    sk_cmd_t c = {.type = type, .value = value, .item = copy};
    if (track) snprintf(c.track, sizeof c.track, "%s", track);
    if (!sk_sonos_send(&c)) {
        sk_item_clear(copy);
        free(copy);
    }
}

static void send_item(sk_cmd_type_t type, const sk_item_t *it, int value)
{
    send_item_track(type, it, value, NULL);
}

void ui_play_item_track(const sk_item_t *it, int start, const sk_item_t *track)
{
    sk_item_t keep;
    sk_item_copy(&keep, it); /* it kann in „Zuletzt“ liegen, das sich gleich ändert */
    /* Kennung des Titels: letzter Teil von spotify:track:<ID>; steht so auch in der Adresse in der
     * Warteschlange. Damit findet der Sonos-Kern den Titel auch, wenn „Zufall“ gemischt hat. */
    const char *key = NULL;
    if (track) {
        key = strrchr(track->id, ':');
        key = key && key[1] ? key + 1 : NULL;
    }
    send_item_track(SK_CMD_PLAY_ITEM, &keep, start, key);
    sok_add_recent(&keep);
    char t[200];
    snprintf(t, sizeof t, TR("Spielt: %s"), track ? track->title : keep.title);
    ui_toast(t);
    sk_item_clear(&keep);
    ui_nav_go(SCR_NOW, 0);
}

void ui_play_item(const sk_item_t *it)
{
    ui_play_item_track(it, 0, NULL);
}

void ui_enqueue(const sk_item_t *it, bool as_next)
{
    send_item(SK_CMD_ENQUEUE, it, as_next);
}

/* ------------------------------------------------------------------ Zustand vom Sonos-Task */

static void poll_lists(void)
{
    for (int i = 0; i < SK_LIST_COUNT; i++) {
        sk_sonos_get_list((sk_list_id_t)i, &ui.lists[i], &ui.list_seq[i], &ui.list_loaded[i]);
    }
}

static void on_state(void)
{
    if (strcmp(s_last_room, ui.st.room_uuid) != 0) { /* anderer Raum: lokale Werte gelten nicht mehr */
        snprintf(s_last_room, sizeof s_last_room, "%s", ui.st.room_uuid);
        ui.volume_ui = -1;
        if (ui.st.room_uuid[0] && strcmp(sok_cfg.last_room, ui.st.room_uuid) != 0) {
            snprintf(sok_cfg.last_room, sizeof sok_cfg.last_room, "%s", ui.st.room_uuid);
            ui_settings_save();
        }
        if (ui_nav_screen() == SCR_SOUND) scr_sound_set_uuid(ui.st.room_uuid);
    }
    scr_status_on_state();
    scr_playback_on_state();
    if (ui.st.toast_seq != s_toast_seq) {
        s_toast_seq = ui.st.toast_seq;
        ui_toast(ui.st.toast);
    }
}

/* ------------------------------------------------------------------ Modul */

/* Glas-Hintergrund aus dem angezeigten Cover (ohne Cover: Verlauf in der Akzentfarbe, ui_glass.c) */
static ui_cover_t *shown_cover(void)
{
    ui_cover_t *c = ui.shown_art && ui.shown_art[0] ? ui_cover_get(ui.shown_art) : NULL;
    return c && c->has_extras ? c : NULL;
}

static const uint8_t *glass_frost(void)
{
    ui_cover_t *c = shown_cover();
    return c ? c->frost : NULL;
}

static const lv_image_dsc_t *glass_backdrop(void)
{
    ui_cover_t *c = shown_cover();
    return c ? &c->backdrop : NULL;
}

static const ui_glass_source_t GLASS_SOURCE = {.frost = glass_frost, .backdrop = glass_backdrop};

static void mod_init(void)
{
    ui_glass_set_source(&GLASS_SOURCE);
    ui_tile_set_loader(ui_thumb, ui_thumb_placeholder); /* Kacheln: Cover bzw. Platzhalter-Verlauf */
    ui_frames_set_worker("Cover-Thread", ui_cover_work_ms);
    sk_sonos_set_max_volume(sok_cfg.max_volume);
    ui.volume_ui = -1;
    ui.st.group = -1;
    ui.accent = UI_COL_ACCENT;
    ui.accent_cover = UI_COL_ACCENT;
    ui.shown_art = "";
    ui_cover_init();
}

static void mod_create(lv_obj_t *parent)
{
    ui_nav_create(parent);
}

static void mod_create_top(lv_obj_t *parent)
{
    scr_status_create(parent); /* Startbild liegt beim Start über allem, auch über Hinweisen */
    sk_sonos_get_state(&ui.st, 0);
}

static void mod_poll(uint32_t now, float dt)
{
    (void)now, (void)dt;
    if (sk_sonos_get_state(&ui.st, ui.st.seq)) on_state();
    if (sk_spotify_get_state(&ui.sp, ui.sp.seq)) { /* Spotify: Fehler als Hinweis */
        if (ui.sp.error_seq != s_sp_error_seq) {
            s_sp_error_seq = ui.sp.error_seq;
            char t[128];
            snprintf(t, sizeof t, "%s%s", strncmp(ui.sp.error, "Spotify", 7) ? "Spotify: " : "", ui.sp.error);
            ui_toast(t);
        }
        ui_dirty();
    }
    poll_lists();
    ui_thumbs_poll();
    ui_cover_set_glass(ui_glass_on()); /* Glasknöpfe der Coveransicht nur im Glas-Design vorberechnen */
    if (ui_cover_pump()) ui_dirty();
}

static void mod_tick(uint32_t now, float dt, bool awake)
{
    scr_status_tick(now);
    if (!awake) return;
    scr_playback_tick(now);
    scr_volume_tick(now, dt);
    scr_actions_tick(now);
    ui_nav_tick(now, dt);
}

static void mod_sleep(void)
{
    ui_send(SK_CMD_SLEEP, 0, 0, NULL);
}

static void mod_wake(void)
{
    ui_send(SK_CMD_WAKE, 0, 0, NULL);
}

/* Ohne Bedienung zurück zur Wiedergabe. Nicht, solange ein Wert bearbeitet wird, ein Übergang läuft oder
 * die Spotify-Anmeldung offen ist. Einmalig: danach ist SCR_NOW erreicht. */
static void mod_home(bool silently)
{
    if (silently) {
        ui_nav_home_silently();
    } else if (ui_nav_screen() != SCR_NOW && !ui_editing && !ui_nav_busy() && !scr_splink_active()) {
        ui_nav_go(SCR_NOW, 0);
    }
}

static bool mod_at_home(void)
{
    return ui_nav_screen() == SCR_NOW;
}

static bool mod_online(void)
{
    return ui.st.status == SK_STATUS_READY;
}

static bool mod_busy(void)
{
    return ui.st.room_playing;
}

static bool mod_accent_hint(lv_color_t *out)
{
    if (!ui.shown_art || !ui.shown_art[0]) return false;
    *out = ui.accent_cover;
    return true;
}

static void mod_accent_changed(lv_color_t c)
{
    ui.accent = c;
    scr_volume_set_accent(c);
    scr_playback_set_accent(c);
}

/* Symbol für die App-Auswahl (KnobOS): ein Lautsprecher mit Hoch- und Tieftöner */
static void sok_icon(lv_obj_t *parent, int32_t size)
{
    int32_t w = size * 44 / 100, h = size * 62 / 100;
    lv_obj_t *body = ui_plain(parent);
    lv_obj_set_size(body, w, h);
    lv_obj_center(body);
    lv_obj_set_style_radius(body, w / 5, 0);
    lv_obj_set_style_bg_color(body, UI_COL_WHITE, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
    const struct {
        int32_t d, y;
    } DRV[] = {{w * 30 / 100, h * 24 / 100}, {w * 66 / 100, h * 66 / 100}};
    for (int i = 0; i < 2; i++) {
        lv_obj_t *c = ui_plain(body);
        lv_obj_set_size(c, DRV[i].d, DRV[i].d);
        lv_obj_set_pos(c, (w - DRV[i].d) / 2, DRV[i].y - DRV[i].d / 2);
        lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(c, lv_color_make(40, 44, 48), 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    }
}

static const ui_module_t MODULE = {
    .name = "SoKnob",
    .register_settings = sok_settings_register,
    .init = mod_init,
    .create = mod_create,
    .create_top = mod_create_top,
    .poll = mod_poll,
    .tick = mod_tick,
    .detent = ui_nav_detent,
    .key = ui_nav_key,
    .tap = ui_nav_tap,
    .long_press = ui_nav_long_press,
    .sleep = mod_sleep,
    .wake = mod_wake,
    .home = mod_home,
    .at_home = mod_at_home,
    .online = mod_online,
    .busy = mod_busy,
    .accent_hint = mod_accent_hint,
    .accent_changed = mod_accent_changed,
    .show = ui_nav_show,
    .icon = sok_icon,
    .color = 0x1F7A6B,
    .settings = sok_settings_opts,
};

const ui_module_t *sok_module(void)
{
    return &MODULE;
}
