/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_app.c – Rahmen der Oberfläche (class App in emulator.py, ohne Eingaben: die stehen in ui_nav.c).
 *
 * Ein LVGL-Timer (alle 16 ms) holt neue Zustände und Listen vom Sonos-Task, fertige Cover und
 * Vorschaubilder vom Lade-Thread und reicht sie an die Screens weiter. Dazu kommen Abdunkeln,
 * Schlafmodus, Helligkeit und die Akkuanzeige. Alles hier läuft im LVGL-Thread; mit dem Netz wird nur über Kopien
 * und Kommandos gesprochen.
 */
#include "lvgl_private.h" /* Display: ausstehende Bereiche */
#include "ui_priv.h"
#include "ui_script.h"
#include "ui_battery.h"
#include "sk_setup.h" /* WLAN-Stand nach dem Tiefschlaf */

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define TICK_MS      16
/* Der UI-Takt baut die Screens aus dem Zustand neu auf und kostet am Gerät 1–9 ms. Steht noch ein Bild
 * aus, wartet er darauf (Takte dazwischen sieht niemand, sie kosten nur Bildrate), höchstens TICK_IDLE_MS.
 * Ohne ausstehendes Bild läuft er normal alle TICK_MS. Am Gerät (18.12.): im Würfel kamen vorher zwei
 * Takte auf jedes Bild; eine feste 33-ms-Pause nach Takten ohne Bild bremste das Blättern. */
#define TICK_IDLE_MS 33
#define TOAST_MS     2200
#define DIM_LEVEL    0.25f
#define FADE_OUT_MS  350  /* Standby: erst die Wiedergabe ausblenden, dann die Uhr */
#define ACCENT_SPEED 5.0f /* Akzentfarbe gleitet zur Farbe des Covers (1/s) */
/* Akkuanzeige oben in der Mitte über dem Raumnamen (dort ist der Kreis noch ~120 px breit) */
#define BATT_POLL_MS 1000 /* so oft den Akkustand lesen (I2C, ~0,2 ms); USB an/ab wirkt so binnen 1 s auf die Helligkeit */
#define BATT_W       24   /* Gehäuse ohne Pluspol */
#define BATT_H       12
#define BATT_Y       9
#define BATT_COL_LOW lv_color_make(255, 90, 80)

ui_ctx_t ui;

static lv_obj_t *s_toast, *s_dimmer;
static void (*s_set_brightness)(float level); /* Gerät: Panel-Helligkeit; NULL = Fläche (Simulator) */
static void (*s_haptic)(int ms, float strength); /* Gerät: Vibrationsmotor; NULL = keiner */
static int s_brightness_sent = -1;            /* zuletzt ans Panel gesendete Stufe (0–255) */
static ui_glass_t s_toast_glass; /* Glas: Hinweis als Glaspille */
static uint32_t s_toast_seq, s_sp_error_seq, s_last_tick, s_last_input, s_last_detent, s_sleep_t0;
static int32_t s_toast_y;
static bool s_dimmed, s_sleeping;
static int s_sleep_view;  /* 0 auto (nach Zeit), 1 Uhr, 2 aus (per Halten) */
static float s_level = 0; /* angezeigte Helligkeit 0–1 (blendet beim Start weich ein) */
static float s_accent[3]; /* gleitende Akzentfarbe */
static char s_last_room[SK_UUID_LEN];
static bool (*s_read_battery)(ui_battery_t *out); /* Gerät: AXP2101; NULL = kein Akku */
static lv_obj_t *s_batt, *s_batt_fill;
static ui_battery_view_t s_batt_view;
static uint32_t s_batt_t;
static bool s_batt_polled, s_batt_armed = true;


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
    ui_settings_add_recent(&keep);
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

int ui_accel(uint32_t dt)
{
    switch (ui_cfg.rotation_mode) {
    case 0: return 1;                             /* Normal */
    case 1: return dt < 35 ? 3 : dt < 90 ? 2 : 1; /* Dynamisch */
    default: return dt < 35 ? 6 : dt < 90 ? 3 : dt < 160 ? 2 : 1; /* Boost */
    }
}

void ui_haptic(int kind)
{
    /* Länge (ms) und Stärke je Art wie HAPTICS im Emulator: tick, bump, confirm, long */
    static const struct {
        int ms;
        float strength;
    } HAPTICS[] = {{6, 0.35f}, {22, 1.0f}, {14, 0.7f}, {28, 0.8f}};
    if (!s_haptic || kind < 0 || kind >= (int)(sizeof HAPTICS / sizeof HAPTICS[0])) return;
    s_haptic(HAPTICS[kind].ms, HAPTICS[kind].strength);
}

void ui_dirty(void)
{
    /* LVGL zeichnet ohnehin nur Geändertes; hier später ggf. den Takt beschleunigen */
}

/* ------------------------------------------------------------------ Hinweis */

static void toast_opa_cb(void *obj, int32_t v)
{
    lv_obj_set_style_opa(obj, (lv_opa_t)v, 0);
    if (!lv_obj_is_hidden(s_toast_glass.img)) lv_obj_set_style_opa(s_toast_glass.img, (lv_opa_t)v, 0);
}

void ui_toast_y(int32_t y)
{
    s_toast_y = y ? y : UI_D - 50;
}

void ui_toast(const char *text)
{
    /* einzeilig; passt der Text nicht in die Kreisbreite, läuft er durch */
    int32_t max_w = ui_chord_width(s_toast_y, 34);
    lv_label_set_long_mode(s_toast, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(s_toast, LV_SIZE_CONTENT);
    lv_label_set_text(s_toast, text);
    lv_obj_update_layout(s_toast);
    if (lv_obj_get_width(s_toast) > max_w) {
        lv_obj_set_width(s_toast, max_w);
        lv_label_set_long_mode(s_toast, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    }
    lv_obj_align(s_toast, LV_ALIGN_TOP_MID, 0, s_toast_y - 15);
    lv_obj_set_hidden(s_toast, false);
    bool glass = ui_glass_on();
    lv_obj_set_style_bg_opa(s_toast, glass ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    if (glass) {
        lv_obj_update_layout(s_toast);
        int32_t w = lv_obj_get_width(s_toast), h = lv_obj_get_height(s_toast);
        ui_glass_style_t st;
        ui_glass_style(&st, UI_GLASS_TOAST_DARK, UI_COL_BLACK, 0);
        ui_glass_place(&s_toast_glass, lv_obj_get_x(s_toast), lv_obj_get_y(s_toast), w, h, h / 2, &st, 0.02f);
        lv_obj_set_style_opa(s_toast_glass.img, 0, 0);
    } else {
        ui_glass_hide(&s_toast_glass);
    }
    lv_anim_delete(s_toast, toast_opa_cb);
    lv_anim_t a; /* einblenden, stehen lassen, ausblenden */
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_toast);
    lv_anim_set_exec_cb(&a, toast_opa_cb);
    lv_anim_set_values(&a, 0, 255);
    lv_anim_set_duration(&a, UI_DUR_SHORT);
    lv_anim_set_reverse_delay(&a, TOAST_MS);
    lv_anim_set_reverse_duration(&a, UI_DUR_SHORT);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* ------------------------------------------------------------------ Ausschalten, Neustart */

static void (*s_power_off)(void);
static void (*s_deep_sleep)(bool on);

/* Tiefschlaf: im Standby, wenn deep_after lang nirgends Musik lief und niemand bediente */
#define DEEP_WAKE_WAIT_MS 15000 /* nach dem Wecken höchstens so lange aufs WLAN warten */
static bool s_deep;         /* Tiefschlaf gewünscht (Bild wird dunkel) */
static bool s_deep_applied; /* Gerät hat abgeschaltet */
static bool s_wake_pending; /* geweckt, Sonos-Task wartet aufs WLAN */
static uint32_t s_quiet_t;  /* zuletzt Bedienung oder Musik */
static uint32_t s_wake_t;
static uint32_t s_deep_guard; /* bis hierhin weckt nichts (Finger vom Menüpunkt liegt noch auf) */
static void (*s_restart)(void);

static void enter_sleep(int view, bool fade);

/* Menü des Knopfs (ui_input_button): 0 = ausschalten, 1 = neu starten, 2 = sofort Tiefschlaf */
static void power_action(int arg)
{
    if (arg == 2) {
        enter_sleep(2, true);
        s_deep = true; /* step_deep schaltet ab, sobald das Bild dunkel ist */
        s_deep_guard = lv_tick_get() + 800;
        printf("[ui] Tiefschlaf aus dem Menü\n");
        return;
    }
    void (*fn)(void) = arg == 0 ? s_power_off : s_restart;
    if (!fn) {
        ui_toast(TR("Nur am Gerät"));
        return;
    }
    ui_save_settings_now();
    fn();
}

void ui_power_menu(void)
{
    static const char *labels[3];
    static const ui_action_fn fns[3] = {power_action, power_action, power_action};
    static const int args[3] = {2, 0, 1};
    labels[0] = TR("Tiefschlaf");
    labels[1] = TR("Ausschalten");
    labels[2] = TR("Neu starten");
    sk_item_t it;
    memset(&it, 0, sizeof it);
    snprintf(it.title, sizeof it.title, "SoKnob");
    snprintf(it.subtitle, sizeof it.subtitle, "%s", TR("Gerät"));
    scr_actions_open(&it, labels, fns, args, 3);
}

/* ------------------------------------------------------------------ Schlafen und Wecken */

bool ui_sleeping(void)
{
    return s_sleeping;
}

static bool wants_clock(void)
{
    return s_sleep_view == 1 || (s_sleep_view == 0 && ui_cfg.standby != STANDBY_OFF);
}

static void enter_sleep(int view, bool fade)
{
    if (!s_sleeping) {
        s_sleeping = true;
        ui_send(SK_CMD_SLEEP, 0, 0, NULL);
        ui_nav_home_silently();
    }
    s_sleep_view = view;
    s_sleep_t0 = lv_tick_get() - (fade ? 0 : FADE_OUT_MS);
    if (fade) scr_standby_show(-1, false);
}

/* Sehr langes Halten: Betrieb → Uhr, Uhr → Display aus (hold_standby im Emulator) */
void ui_standby_enter(bool by_hold)
{
    if (!by_hold) {
        enter_sleep(0, true);
        return;
    }
    ui_haptic(3);
    if (!s_sleeping) {
        s_last_input = lv_tick_get();
        enter_sleep(1, true);
    } else if (wants_clock()) {
        enter_sleep(2, true);
    }
}

static void set_calm(bool calm);

bool ui_wake(void)
{
    set_calm(false);
    s_last_input = lv_tick_get();
    s_dimmed = false;
    if (s_deep && (int32_t)(s_deep_guard - lv_tick_get()) > 0) return false; /* Rest des Tippens */
    if (s_deep) { /* aus dem Tiefschlaf gleich ganz wach; Sonos erst, wenn das WLAN wieder steht */
        s_deep = false;
        if (s_deep_applied && s_deep_sleep) s_deep_sleep(false);
        s_wake_pending = s_deep_applied && s_deep_sleep;
        s_deep_applied = false;
        s_wake_t = lv_tick_get();
        s_sleeping = false;
        s_sleep_view = 0;
        scr_standby_show(-1, false);
        if (s_wake_pending) ui_toast(TR("Verbinde …"));
        else ui_send(SK_CMD_WAKE, 0, 0, NULL);
        return false;
    }
    if (s_sleeping && s_sleep_view == 2) { /* per Halten ausgeschaltet: erst zurück zur Uhr */
        enter_sleep(1, false);
        return false;
    }
    if (s_sleeping) {
        s_sleeping = false;
        s_sleep_view = 0;
        scr_standby_show(-1, false);
        ui_send(SK_CMD_WAKE, 0, 0, NULL);
        return false;
    }
    return true;
}

static bool s_preview; /* Einstellungen: Uhr-Vorschau sichtbar */

/* Uhr-Vorschau, solange eine Uhr-Einstellung bearbeitet wird (nicht bei „Display aus“) */
static void step_preview(void)
{
    char line[96];
    bool on = !s_sleeping && ui_cfg.standby != STANDBY_OFF && ui_opt_clock_preview(line, sizeof line);
    static int shown_view = -1;
    if (on) {
        if (!s_preview || shown_view != ui_cfg.standby) scr_standby_show(ui_cfg.standby, false);
        shown_view = ui_cfg.standby;
        scr_standby_preview(line);
    } else if (s_preview) {
        scr_standby_preview(NULL);
        scr_standby_show(-1, false);
        shown_view = -1;
    }
    s_preview = on;
}

static float clock_level(void)
{
    return 0.02f + 0.98f * powf(ui_cfg.standby_brightness / 100.0f, 1.6f);
}

/* Ziel-Helligkeit; Gammakurve, damit die Stufen 10 … 100 % gleichmäßig wirken */
static float brightness_goal(uint32_t now)
{
    if (s_sleeping) {
        if (!wants_clock() || lv_tick_diff(now, s_sleep_t0) < FADE_OUT_MS) return 0;
        return clock_level();
    }
    if (s_preview) return clock_level(); /* Vorschau in der Helligkeit der Uhr */
    float b = 0.05f + 0.95f * powf(*ui_brightness_cfg() / 100.0f, 1.6f);
    return b * (s_dimmed ? DIM_LEVEL : 1.0f);
}

static bool s_on_battery; /* letzte Messung der Akkuanzeige: Akku da, kein USB-Strom */

static bool on_battery(void)
{
    return s_on_battery;
}

bool ui_on_battery(void)
{
    return s_on_battery;
}

int *ui_brightness_cfg(void)
{
    return s_on_battery ? &ui_cfg.brightness_battery : &ui_cfg.brightness;
}

static void step_deep(uint32_t now)
{
    if (!s_sleeping || ui.st.any_playing) s_quiet_t = now;
    if (s_sleeping && !s_deep && ui_cfg.deep_after && lv_tick_diff(now, s_quiet_t) >= (uint32_t)ui_cfg.deep_after * 1000 &&
        (ui_cfg.deep_on_usb || on_battery())) {
        s_deep = true;
        s_sleep_view = 2; /* Uhr blendet aus, auch wenn sie eingestellt ist */
    }
    /* erst abschalten, wenn das Bild ausgeblendet ist */
    if (s_deep && !s_deep_applied && s_level < 0.01f) {
        s_deep_applied = true;
        ui_send(SK_CMD_DEEP, 0, 0, NULL);
        if (s_deep_sleep) s_deep_sleep(true);
    }
    if (s_wake_pending) {
        sk_net_status_t ns;
        sk_net_status(&ns);
        if (ns.state == SK_NET_CONNECTED || lv_tick_diff(now, s_wake_t) >= DEEP_WAKE_WAIT_MS) {
            s_wake_pending = false;
            ui_send(SK_CMD_WAKE, 0, 0, NULL);
        }
    }
}

static void step_power(uint32_t now, float dt)
{
    /* now stammt vom Taktbeginn; eine Eingabe im selben Takt setzt s_last_input danach. lv_tick_diff
     * hielt das für einen Überlauf (~49 Tage Ruhe) und schickte sofort in den Standby – so erschien nach
     * Tippen auf „WLAN“ (Start des Hotspots dauert) die Uhr statt der Einrichtung. */
    int32_t since = (int32_t)(now - s_last_input);
    uint32_t idle = since > 0 ? (uint32_t)since : 0;
    if (!s_sleeping && ui_cfg.sleep_after && idle >= (uint32_t)ui_cfg.sleep_after * 1000) {
        enter_sleep(0, true);
    } else if (!s_dimmed && !s_sleeping && ui_cfg.dim_after && idle >= (uint32_t)ui_cfg.dim_after * 1000) {
        s_dimmed = true;
    }
    /* Ohne Bedienung zurück zur Wiedergabe. Nicht, solange ein Wert bearbeitet wird, das Mehr-Menü offen
     * ist oder Spotify-Anmeldung bzw. WLAN-Einrichtung laufen. Einmalig: danach ist SCR_NOW erreicht. */
    if (!s_sleeping && idle >= UI_HOME_AFTER_MS && ui_nav_screen() != SCR_NOW && !ui_editing && !ui_nav_busy() &&
        !scr_actions_open_now() && !scr_splink_active() && !scr_wifi_showing()) {
        ui_nav_go(SCR_NOW, 0);
    }
    /* Uhr erscheint, sobald das Bild ausgeblendet ist; per Halten aufgerufen auch bei „Display aus“ */
    if (s_sleeping && wants_clock() && lv_tick_diff(now, s_sleep_t0) >= FADE_OUT_MS) {
        scr_standby_show(ui_cfg.standby == STANDBY_OFF ? STANDBY_DIGITAL : ui_cfg.standby, false);
    } else if (s_sleeping && !wants_clock() && s_level < 0.01f) {
        scr_standby_show(STANDBY_OFF, false);
    }
    step_deep(now);
    step_preview();
    scr_standby_tick(now);
    /* Helligkeit gleitet (Start, Aufwecken, Dimmen, Schlafen) statt zu springen. Auf dem Gerät
     * regelt das die Panel-Helligkeit; im Simulator eine schwarze Fläche über allem. */
    float goal = brightness_goal(now);
    if (fabsf(goal - s_level) > 0.004f) s_level += (goal - s_level) * (1 - expf(-dt * 10));
    else s_level = goal;
    if (s_set_brightness) { /* Gerät: Panel regeln, nur bei geänderter Stufe senden */
        int step = (int)(s_level * 255 + 0.5f);
        if (step != s_brightness_sent) {
            s_brightness_sent = step;
            s_set_brightness(s_level);
        }
        return;
    }
    lv_opa_t o = (lv_opa_t)((1 - s_level) * 255);
    lv_obj_set_hidden(s_dimmer, o == 0);
    if (lv_obj_get_style_bg_opa(s_dimmer, 0) != o) lv_obj_set_style_bg_opa(s_dimmer, o, 0);
}

/* ------------------------------------------------------------------ Akkuanzeige */

/* Symbol wie in der Werks-Firmware: Umriss mit Pluspol, Füllung nach Ladestand; nur im Akkubetrieb */
static void battery_create(void)
{
    s_batt = ui_plain(lv_layer_top());
    lv_obj_set_size(s_batt, BATT_W + 3, BATT_H);
    lv_obj_set_pos(s_batt, UI_R - (BATT_W + 3) / 2, BATT_Y);
    lv_obj_t *body = ui_plain(s_batt);
    lv_obj_set_size(body, BATT_W, BATT_H);
    lv_obj_set_style_border_width(body, 2, 0);
    lv_obj_set_style_border_color(body, UI_COL_LIGHT, 0);
    lv_obj_set_style_border_opa(body, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(body, 3, 0);
    lv_obj_t *tip = ui_plain(s_batt);
    lv_obj_set_size(tip, 2, BATT_H / 2);
    lv_obj_set_pos(tip, BATT_W + 1, BATT_H / 4);
    lv_obj_set_style_bg_color(tip, UI_COL_LIGHT, 0);
    lv_obj_set_style_bg_opa(tip, LV_OPA_COVER, 0);
    s_batt_fill = ui_plain(s_batt);
    lv_obj_set_pos(s_batt_fill, 4, 4);
    lv_obj_set_style_bg_opa(s_batt_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_batt_fill, 1, 0);
    lv_obj_set_size(s_batt_fill, 1, BATT_H - 8);
    lv_obj_set_hidden(s_batt_fill, true);
    lv_obj_set_hidden(s_batt, true);
}

static int s_batt_percent = 100; /* letzter Ladestand (100 ohne Akku oder ohne Messung) */
static ui_battery_t s_batt_last;  /* letzte Messung für die Einstellung „Akku“ */
static bool s_batt_ok;

bool ui_battery_last(ui_battery_t *out)
{
    *out = s_batt_last;
    return s_read_battery && s_batt_polled && s_batt_ok;
}

/* Genug Strom für ein Update über WLAN? Am USB immer, am Akku erst ab UI_UPDATE_MIN_BATTERY % (bricht der
 * Strom beim Schreiben ab, startet das alte Programm, aber das Update ist verloren) */
bool ui_power_ok_for_update(void)
{
    return !s_on_battery || s_batt_percent >= UI_UPDATE_MIN_BATTERY;
}

static void step_battery(uint32_t now)
{
    if (!s_read_battery) return;
    if (!s_batt_polled || lv_tick_diff(now, s_batt_t) >= BATT_POLL_MS) {
        s_batt_polled = true;
        s_batt_t = now;
        ui_battery_t b = {0};
        bool ok = s_read_battery(&b);
        s_batt_last = b;
        s_batt_ok = ok;
        s_on_battery = ok && b.present && !b.usb;
        s_batt_percent = ok && b.present ? b.percent : 100;
        if (ui_battery_warn(&b, ok, &s_batt_armed)) ui_toast(TR("Akku fast leer"));
        ui_battery_view_t v = ui_battery_view(&b, ok);
        if (v.fill != s_batt_view.fill || v.low != s_batt_view.low) {
            int inner = BATT_W - 8;
            int w = inner * v.fill / 100;
            lv_obj_set_size(s_batt_fill, w > 0 ? w : 1, BATT_H - 8);
            lv_obj_set_hidden(s_batt_fill, v.fill == 0);
            lv_obj_set_style_bg_color(s_batt_fill, v.low ? BATT_COL_LOW : UI_COL_LIGHT, 0);
        }
        s_batt_view = v;
    }
    /* im Standby aus: steht sonst stundenlang an derselben Stelle (Einbrennen) */
    bool show = s_batt_view.show && !s_sleeping;
    if (lv_obj_is_hidden(s_batt) == show) lv_obj_set_hidden(s_batt, !show);
}

/* ------------------------------------------------------------------ Takt */

static void step_accent(float dt)
{
    lv_color_t target = UI_COL_ACCENT;
    if (ui_cfg.accent == 0 && ui.shown_art && ui.shown_art[0]) target = ui.accent_cover;
    float t[3] = {target.red, target.green, target.blue}, k = 1 - expf(-dt * ACCENT_SPEED);
    for (int i = 0; i < 3; i++) {
        if (fabsf(t[i] - s_accent[i]) > 0.5f) s_accent[i] += (t[i] - s_accent[i]) * k;
        else s_accent[i] = t[i];
    }
    lv_color_t c = lv_color_make((uint8_t)lroundf(s_accent[0]), (uint8_t)lroundf(s_accent[1]),
                                 (uint8_t)lroundf(s_accent[2]));
    if (!lv_color_eq(c, ui.accent)) {
        ui.accent = c;
        scr_volume_set_accent(c);
        scr_playback_set_accent(c);
    }
}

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
        if (ui.st.room_uuid[0] && strcmp(ui_cfg.last_room, ui.st.room_uuid) != 0) {
            snprintf(ui_cfg.last_room, sizeof ui_cfg.last_room, "%s", ui.st.room_uuid);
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

/* Steht noch ein Bild aus (ungültige Bereiche, die LVGL noch nicht gezeichnet hat)? */
static bool frame_pending(void)
{
    const lv_display_t *d = lv_display_get_default();
    return d && (d->inv_p > 0 || d->rendering_in_progress);
}

/* ------------------------------------------------------------------ Ruhiger Standby */

/* Im Standby ändert sich höchstens einmal pro Minute etwas (Uhr). Dann laufen UI-Takt, Bildaufbau und
 * Touch-Abfrage seltener: der Prozessor schläft öfter (Vorarbeit für Light-Sleep). Jede Eingabe stellt
 * über ui_wake() sofort wieder auf schnell. */
#define CALM_TICK_MS  250 /* UI-Takt und Bildaufbau */
#define CALM_TOUCH_MS 100 /* Touch-Abfrage: Tippen weckt weiterhin ohne spürbare Verzögerung */
static lv_timer_t *s_tick_timer;
static bool s_calm;

static void set_calm(bool calm)
{
    if (calm == s_calm) return;
    s_calm = calm;
    if (s_tick_timer) lv_timer_set_period(s_tick_timer, calm ? CALM_TICK_MS : TICK_MS);
    lv_display_t *d = lv_display_get_default();
    lv_timer_t *refr = d ? lv_display_get_refr_timer(d) : NULL;
    if (refr) lv_timer_set_period(refr, calm ? CALM_TICK_MS : LV_DEF_REFR_PERIOD);
    for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in)) {
        if (lv_indev_get_type(in) != LV_INDEV_TYPE_POINTER) continue;
        lv_timer_t *rt = lv_indev_get_read_timer(in);
        if (rt) lv_timer_set_period(rt, calm ? CALM_TOUCH_MS : LV_DEF_REFR_PERIOD);
    }
    if (!calm && s_tick_timer) lv_timer_ready(s_tick_timer); /* gleich den nächsten Takt */
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    uint32_t now = lv_tick_get();
    if (s_last_tick && frame_pending() && lv_tick_diff(now, s_last_tick) < TICK_IDLE_MS) return;
    uint64_t t0 = ui_frames_clock();
    float dt = s_last_tick ? (float)lv_tick_diff(now, s_last_tick) / 1000.0f : TICK_MS / 1000.0f;
    if (dt > 0.1f) dt = 0.1f;
    s_last_tick = now;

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
    step_accent(dt);
    scr_status_tick(now);
    /* Einrichtung: nur bei Änderung wecken (Einbrennen); aus „Display aus“ führt das erste Wecken
     * erst zur Uhr, daher dann ein zweites Mal */
    if (scr_wifi_tick(now) && !ui_wake() && ui_sleeping()) ui_wake();
    if (!s_sleeping) {
        scr_playback_tick(now);
        scr_volume_tick(now, dt);
        scr_actions_tick(now);
        ui_nav_tick(now, dt);
    }
    step_power(now, dt);
    step_battery(now);
    scr_opts_ota_poll();
    ui_frames_tick(t0);
    /* ruhig, sobald das Bild im Standby steht (Helligkeit angekommen, keine Vorschau, kein Hinweis) */
    set_calm(s_sleeping && s_level == brightness_goal(now) && !s_preview && !s_wake_pending);
}

/* ------------------------------------------------------------------ Schnittstelle */

bool ui_init(const ui_config_t *cfg)
{
    s_set_brightness = cfg->set_brightness;
    s_haptic = cfg->haptic;
    s_read_battery = cfg->battery;
    s_power_off = cfg->power_off;
    s_deep_sleep = cfg->deep_sleep;
    s_restart = cfg->restart;
    scr_opts_rotation_init(cfg->rotation, cfg->set_rotation);
    scr_opts_system_init(cfg->version, cfg->factory_reset, cfg->ota_status, cfg->ota_start);
    bool fonts_ok = true;
    if (cfg->fonts) {
        for (int i = 0; i < UI_FONT_WEIGHT_COUNT; i++) {
            fonts_ok &= ui_fonts_add((ui_font_weight_t)i, cfg->fonts[i].data, cfg->fonts[i].size);
        }
    } else {
        fonts_ok = ui_fonts_init(cfg->font_dir);
    }
    ui_settings_load(cfg);
    sk_sonos_set_max_volume(ui_cfg.max_volume);
    ui.volume_ui = -1;
    ui.st.group = -1;
    ui.accent = UI_COL_ACCENT;
    ui.accent_cover = UI_COL_ACCENT;
    ui.shown_art = "";
    s_accent[0] = UI_COL_ACCENT.red;
    s_accent[1] = UI_COL_ACCENT.green;
    s_accent[2] = UI_COL_ACCENT.blue;
    s_toast_y = UI_D - 50;
    s_last_input = lv_tick_get();
    ui_cover_init();

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, UI_COL_BLACK, 0);
    lv_obj_set_scrollable(scr, false);

    ui_nav_create(scr);

    /* Hinweis-Pille unten (D - 50 wie im Emulator), zu lange Texte laufen durch */
    ui_glass_create(&s_toast_glass, scr); /* unter der Schrift */
    s_toast = lv_label_create(scr);
    lv_obj_set_style_text_font(s_toast, ui_font(15, UI_FONT_SEMIBOLD), 0);
    lv_obj_set_style_text_color(s_toast, UI_COL_WHITE, 0);
    lv_obj_set_style_bg_color(s_toast, lv_color_make(36, 36, 40), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_toast, 15, 0);
    lv_obj_set_style_pad_hor(s_toast, 14, 0);
    lv_obj_set_style_pad_ver(s_toast, 6, 0);
    lv_obj_set_hidden(s_toast, true);

    scr_status_create(scr);  /* Startbild liegt beim Start über allem */
    scr_standby_create(scr); /* Standby-Uhr darüber */
    scr_wifi_create(scr);    /* WLAN-Einrichtung über allem */

    s_dimmer = ui_plain(lv_layer_top()); /* Helligkeit (nur Simulator), unter der Eingabefläche */
    lv_obj_set_size(s_dimmer, UI_D, UI_D);
    lv_obj_set_style_bg_color(s_dimmer, UI_COL_BLACK, 0);
    lv_obj_set_style_bg_opa(s_dimmer, LV_OPA_COVER, 0);
    lv_obj_move_to_index(s_dimmer, 0);
    if (s_set_brightness) lv_obj_set_hidden(s_dimmer, true);
    battery_create();
    lv_obj_move_to_index(s_batt, 0); /* unter der Abdunkelung (Simulator) */

    sk_sonos_get_state(&ui.st, 0);
    s_tick_timer = lv_timer_create(tick_cb, TICK_MS, NULL);
    ui_debug_init(cfg); /* zuletzt: Anzeige liegt über allem */
    return fonts_ok;
}

void ui_input_detent(int n)
{
    uint32_t now = lv_tick_get(), dt = lv_tick_diff(now, s_last_detent);
    s_last_detent = now;
    /* Das Gerät liefert Rasten gebündelt, wenn die UI gerade zeichnete (z. B. n = 3 nach 100 ms).
     * Beschleunigung (ui_accel) bewertet den Abstand je Raste, nicht je Bündel – sonst wirkte
     * „Dynamisch“ bei langsamen Bildern wie „Normal“. Im Emulator kommt jede Raste einzeln. */
    if (n) ui_nav_detent(n, dt / (uint32_t)abs(n));
}
