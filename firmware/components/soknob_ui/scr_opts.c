/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_opts.c – Wertelisten (screens/opts.py): Einstellungen, Wiedergabe & Sortierung, Klang.
 *
 * Der gewählte Wert steht groß in der Mitte (Name, Wert, Regler/Schalter/Punkte), die Nachbarn
 * klein darüber und darunter. Bedienung: Antippen, dann drehen (Wert wird grün); Schalter wechseln
 * beim Antippen direkt. Die Liste gleitet wie alle Listen über eine Feder.
 */
#include "sk_setup.h"
#include "ui_battery.h"
#include "ui_priv.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define ROW_POOL 7
#define MAX_DOTS 40 /* mehr Einträge als Punkte: die letzten fehlten (bei 16 Punkten und 20 Einstellungen) */

static lv_obj_t *s_root, *s_spinner, *s_empty, *s_hint;
static ui_glass_t s_card; /* Glas: Karte hinter dem gewählten Wert (steht fest, die Werte gleiten hindurch) */
static lv_obj_t *s_label, *s_value;                         /* gewählter Wert */
static lv_obj_t *s_track, *s_fill, *s_knob, *s_zero;        /* Regler */
static lv_obj_t *s_switch, *s_switch_knob;                  /* Schalter */
static lv_obj_t *s_choice[8];                               /* Auswahlpunkte */
static lv_obj_t *s_edit_arc[2];                             /* grüne Bögen beim Bearbeiten */
static lv_obj_t *s_rows[ROW_POOL];
static lv_obj_t *s_pos[MAX_DOTS];                           /* Positionspunkte am Rand */

/* ------------------------------------------------------------------ Werte lesen und setzen */

/* WLAN für die Anzeige: 0 verbunden, 1 getrennt, 2 Einrichtung (WIFI_L) */
static int wifi_value(void)
{
    sk_net_status_t st;
    sk_net_status(&st);
    int v = st.state == SK_NET_CONNECTED ? 0
          : st.state == SK_NET_SETUP || st.state == SK_NET_TESTING || st.state == SK_NET_DONE ? 2
                                                                                                  : 1;
    sk_wipe(&st, sizeof st);
    return v;
}

enum {
    /* Einstellungen */
    O_BRIGHTNESS = 1, O_ROTATION, O_MAX_VOLUME, O_DIM, O_SLEEP, O_STANDBY, O_STANDBY_BRIGHT, O_OFF, O_VIEW,
    O_TRANSITION, O_DESIGN, O_GLASS, O_ACCENT, O_ROOM_ART, O_ORIENT, O_LINK, O_LANGUAGE, O_SPOTIFY, O_WIFI, O_DEBUG,
    O_RESET, O_VERSION, O_UPDATE, O_BATTERY, O_TEXT_SIZE, O_LIFT,
    /* Musikoptionen */
    O_SORT, O_GROUP_TYPE, O_SHOW_RECENT, O_SHOW_FAVS, O_TRACK_STYLE, O_SHUFFLE, O_REPEAT,
    /* Klang: O_SOUND + sk_sound_key_t */
    O_SOUND = 100,
};

static int s_sound_ui[SK_SND_COUNT]; /* lokal geänderte Klangwerte (bis Sonos sie bestätigt) */
static uint16_t s_sound_ui_set;
static char s_sound_uuid[SK_UUID_LEN];

/* Hat das Gerät einen Akku? Einmal erkannt, gilt es bis zum Neustart (eine fehlgeschlagene Messung soll
 * weder die Liste springen lassen noch die Beschriftung der Helligkeit wechseln). */
static bool battery_seen(void)
{
    static bool seen;
    ui_battery_t b;
    if (!seen && ui_battery_last(&b) && b.present) seen = true;
    return seen;
}

/* Akku für die Anzeige: Ladestand und Zustand in einer Zahl, damit ein Wechsel neu zeichnet */
static int battery_value(void)
{
    ui_battery_t b;
    bool ok = ui_battery_last(&b);
    return (int)ui_battery_mode(&b, ok) * 1000 + ui_battery_percent(&b);
}

static void battery_text(int v, char *buf, size_t n)
{
    int p = v % 1000;
    switch ((ui_battery_mode_t)(v / 1000)) {
    case UI_BATT_NONE: snprintf(buf, n, "%s", TR("Kein Akku")); break;
    case UI_BATT_DISCHARGING: snprintf(buf, n, TR("%d %%"), p); break;
    case UI_BATT_CHARGING: snprintf(buf, n, TR("%d %% · lädt"), p); break;
    case UI_BATT_USB: snprintf(buf, n, TR("%d %% · USB"), p); break;
    }
}

/* ------------------------------------------------------------------ Ausrichtung (Bild drehen) */

/* Der Winkel gilt erst nach einem Neustart (der Display-Treiber legt ihn beim Start fest). Beim Drehen
 * am Wert soll das Gerät nicht bei jeder Raste neu starten: Erst wenn der Wert ORIENT_WAIT_MS ruht,
 * wird gespeichert und neu gestartet; zurück auf den alten Wert bricht ab. */
#define ORIENT_WAIT_MS 2500
static int s_orient, s_orient_boot;
static void (*s_orient_save)(int degrees);
static lv_timer_t *s_orient_timer;

void scr_opts_rotation_init(int degrees, void (*set)(int degrees))
{
    s_orient = s_orient_boot = degrees;
    s_orient_save = set;
}

/* ------------------------------------------------------------------ Version und Werkseinstellungen */

#define RESET_ARM_MS 5000 /* so lange wartet „Wirklich?“ auf das zweite Tippen */

static const char *s_version;
static void (*s_factory_reset)(void);
static uint32_t s_reset_armed; /* lv_tick_get() des ersten Tippens, 0 = nicht scharf */

static void (*s_ota_status)(ui_ota_t *out);
static void (*s_ota_start)(bool install);
static ui_ota_t s_ota; /* zuletzt gelesener Zustand (scr_opts_ota_poll) */

void scr_opts_system_init(const char *version, void (*factory_reset)(void), void (*ota_status)(ui_ota_t *out),
                          void (*ota_start)(bool install))
{
    s_version = version;
    s_factory_reset = factory_reset;
    s_ota_status = ota_status;
    s_ota_start = ota_start;
}

/* Nach dem Start einmal leise nach einem Update suchen: AUTO_CHECK_MS, nachdem die Lautsprecher
 * gefunden sind (das Netz steht dann sicher, und der Start ist vorbei). Installiert wird nie von selbst;
 * eine neuere Version meldet ein kurzer Hinweis, sobald das Display wach ist. */
#define AUTO_CHECK_MS 10000

/* Update-Zustand abholen (UI-Takt); bei Änderung neu zeichnen. Im Simulator ohne Wirkung. */
void scr_opts_ota_poll(void)
{
    if (!s_ota_status) return;
    ui_ota_t o;
    s_ota_status(&o);
    if (memcmp(&o, &s_ota, sizeof o)) {
        s_ota = o;
        ui_dirty();
    }
    static uint32_t ready_t;
    static bool auto_done, hint;
    if (!auto_done && s_ota.state == UI_OTA_IDLE && ui.st.status == SK_STATUS_READY) {
        if (!ready_t) ready_t = lv_tick_get() | 1;
        else if (lv_tick_diff(lv_tick_get(), ready_t) >= AUTO_CHECK_MS) {
            auto_done = hint = true;
            s_ota_start(false);
        }
    }
    if (hint && s_ota.state != UI_OTA_CHECKING && s_ota.state != UI_OTA_IDLE) {
        if (s_ota.state != UI_OTA_AVAILABLE) hint = false; /* aktuell oder Fehler: nichts melden */
        else if (!ui_sleeping()) {
            hint = false;
            char buf[64];
            snprintf(buf, sizeof buf, TR("Update %s verfügbar"), s_ota.version);
            ui_toast(buf);
        }
    }
}

const char *scr_opts_version(void)
{
    return s_version;
}

bool scr_opts_update_ready(void)
{
    return s_ota_start && s_ota.state == UI_OTA_AVAILABLE;
}

bool scr_opts_ota_running(void)
{
    return s_ota.state == UI_OTA_LOADING || s_ota.state == UI_OTA_RESTART;
}

/* Tippen auf „Update“: suchen bzw. die gefundene Version installieren */
static void update_tap(void)
{
    if (!s_ota_start) {
        ui_toast(TR("Nur am Gerät"));
        return;
    }
    switch (s_ota.state) {
    case UI_OTA_OFF:
    case UI_OTA_CHECKING:
    case UI_OTA_LOADING:
    case UI_OTA_RESTART: return;
    case UI_OTA_AVAILABLE:
        if (!ui_power_ok_for_update()) {
            ui_haptic(1); /* bump */
            ui_toast(TR("Akku zu leer: erst laden oder USB anstecken"));
            return;
        }
        ui_haptic(3); /* long */
        s_ota_start(true);
        return;
    default:
        ui_haptic(2); /* confirm */
        s_ota_start(false);
        return;
    }
}

static void update_text(char *buf, size_t n)
{
    switch (s_ota_start ? s_ota.state : UI_OTA_OFF) {
    case UI_OTA_OFF: snprintf(buf, n, "%s", TR("Aus")); break;
    case UI_OTA_IDLE: snprintf(buf, n, "%s", TR("Suchen")); break;
    case UI_OTA_CHECKING: snprintf(buf, n, "%s", TR("Suche …")); break;
    case UI_OTA_CURRENT: snprintf(buf, n, "%s", TR("Aktuell")); break;
    case UI_OTA_AVAILABLE: snprintf(buf, n, TR("%s bereit"), s_ota.version); break;
    case UI_OTA_LOADING: snprintf(buf, n, TR("Lädt %d %%"), s_ota.percent); break;
    case UI_OTA_RESTART: snprintf(buf, n, "%s", TR("Neustart …")); break;
    case UI_OTA_ERROR: snprintf(buf, n, "%s", TR("Fehler")); break;
    }
}

static const char *update_hint(void)
{
    if (!s_ota_start) return TR("Nur am Gerät");
    switch (s_ota.state) {
    case UI_OTA_OFF: return TR("Keine Update-Adresse");
    case UI_OTA_AVAILABLE: return TR("Tippen installiert");
    case UI_OTA_CHECKING:
    case UI_OTA_RESTART: return TR("Bitte warten");
    case UI_OTA_LOADING: return TR("Nicht ausschalten");
    default: return TR("Tippen sucht");
    }
}

static bool reset_armed(void)
{
    if (s_reset_armed && lv_tick_diff(lv_tick_get(), s_reset_armed) > RESET_ARM_MS) s_reset_armed = 0;
    return s_reset_armed != 0;
}

/* Erstes Tippen fragt nach („Wirklich?“), zweites binnen RESET_ARM_MS löscht und startet neu */
static void reset_tap(void)
{
    if (!s_factory_reset) return;
    if (!reset_armed()) {
        s_reset_armed = lv_tick_get() | 1; /* nie 0 */
        ui_haptic(1); /* bump */
        return;
    }
    ui_haptic(3); /* long */
    s_factory_reset(); /* kehrt am Gerät nicht zurück */
}

static void orient_restart(lv_timer_t *t)
{
    (void)t;
    s_orient_timer = NULL;
    if (s_orient == s_orient_boot) return;
    ui_settings_flush(); /* noch nicht geschriebene Einstellungen nicht verlieren */
    s_orient_save(s_orient); /* speichert und startet neu */
}

static void orient_set(int v)
{
    if (!s_orient_save) {
        ui_toast(TR("Nur am Gerät"));
        return;
    }
    s_orient = v;
    if (s_orient_timer) lv_timer_delete(s_orient_timer), s_orient_timer = NULL;
    if (v == s_orient_boot) {
        ui_toast(TR("Ausrichtung bleibt"));
        return;
    }
    ui_toast(TR("Neustart gleich …"));
    s_orient_timer = lv_timer_create(orient_restart, ORIENT_WAIT_MS, NULL);
    lv_timer_set_repeat_count(s_orient_timer, 1);
}

int ui_opt_get(const ui_opt_t *o)
{
    switch (o->id) {
    case O_BRIGHTNESS: return *ui_brightness_cfg(); /* USB oder Akku, je nach Stromquelle */
    case O_ROTATION: return ui_cfg.rotation_mode;
    case O_MAX_VOLUME: return ui_cfg.max_volume;
    case O_DIM: return ui_cfg.dim_after;
    case O_SLEEP: return ui_cfg.sleep_after;
    case O_STANDBY: return *ui_standby_cfg(); /* wie die Helligkeit je Stromquelle */
    case O_STANDBY_BRIGHT: return ui_cfg.standby_brightness;
    case O_OFF: return ui_cfg.off_after;
    case O_VIEW: return ui_settings_text_view(ui.st.room_uuid);
    case O_TRANSITION: return ui_cfg.transition;
    case O_DESIGN: return ui_cfg.design;
    case O_GLASS: return ui_cfg.glass_level;
    case O_ACCENT: return ui_cfg.accent;
    case O_TEXT_SIZE: return ui_cfg.text_size;
    case O_LIFT: return ui_cfg.lift_wake;
    case O_ROOM_ART: return ui_cfg.room_art;
    case O_LINK: return ui.st.link;
    case O_SPOTIFY: return ui.sp.status;
    case O_WIFI: return wifi_value();
    case O_LANGUAGE: return sk_i18n_get();
    case O_DEBUG: return ui_cfg.debug;
    case O_RESET: return reset_armed();
    case O_VERSION: return 0;
    case O_BATTERY: return battery_value();
    case O_UPDATE: return (int)s_ota.state;
    case O_ORIENT: return s_orient;
    case O_SORT: return ui_cfg.sort;
    case O_GROUP_TYPE: return ui_cfg.group_by_type;
    case O_SHOW_RECENT: return ui_cfg.show_recent;
    case O_SHOW_FAVS: return ui_cfg.show_favorites;
    case O_TRACK_STYLE: return ui_cfg.track_style;
    case O_SHUFFLE: return ui.st.shuffle;
    case O_REPEAT: return ui.st.repeat;
    default:
        if (o->id >= O_SOUND && o->id < O_SOUND + SK_SND_COUNT) {
            int k = o->id - O_SOUND;
            return s_sound_ui_set & (1u << k) ? s_sound_ui[k] : ui.st.sound.value[k];
        }
        return 0;
    }
}

void ui_opt_set(const ui_opt_t *o, int v)
{
    int *cfg = NULL;
    switch (o->id) {
    case O_BRIGHTNESS: cfg = ui_brightness_cfg(); break;
    case O_ROTATION: cfg = &ui_cfg.rotation_mode; break;
    case O_MAX_VOLUME:
        cfg = &ui_cfg.max_volume;
        sk_sonos_set_max_volume(v);
        break;
    case O_DIM: cfg = &ui_cfg.dim_after; break;
    case O_SLEEP: cfg = &ui_cfg.sleep_after; break;
    case O_STANDBY: cfg = ui_standby_cfg(); break;
    case O_STANDBY_BRIGHT: cfg = &ui_cfg.standby_brightness; break;
    case O_OFF: cfg = &ui_cfg.off_after; break;
    case O_VIEW: ui_settings_set_text_view(ui.st.room_uuid, v != 0); return;
    case O_TRANSITION: cfg = &ui_cfg.transition; break;
    case O_DESIGN: cfg = &ui_cfg.design; break;
    case O_GLASS: cfg = &ui_cfg.glass_level; break;
    case O_ACCENT: cfg = &ui_cfg.accent; break;
    case O_TEXT_SIZE: cfg = &ui_cfg.text_size; break;
    case O_LIFT: cfg = &ui_cfg.lift_wake; break;
    case O_ROOM_ART: cfg = &ui_cfg.room_art; break;
    case O_LINK: return; /* nur Anzeige */
    case O_SPOTIFY: return; /* Antippen öffnet die Anmeldung (scr_opts_tap) */
    case O_WIFI: return;    /* Antippen öffnet die Einrichtung (scr_opts_tap) */
    case O_RESET: return;   /* Antippen, dann bestätigen (scr_opts_tap) */
    case O_VERSION: return; /* nur Anzeige */
    case O_BATTERY: return; /* nur Anzeige */
    case O_UPDATE: return;  /* Antippen sucht bzw. installiert (scr_opts_tap) */
    case O_LANGUAGE: ui_settings_set_language(v); return;
    case O_ORIENT: orient_set(v); return;
    case O_DEBUG:
        ui_cfg.debug = v;
        ui_settings_save();
        ui_debug_apply();
        return;
    case O_SORT: cfg = &ui_cfg.sort; break;
    case O_GROUP_TYPE: cfg = &ui_cfg.group_by_type; break;
    case O_SHOW_RECENT: cfg = &ui_cfg.show_recent; break;
    case O_SHOW_FAVS: cfg = &ui_cfg.show_favorites; break;
    case O_TRACK_STYLE: cfg = &ui_cfg.track_style; break;
    case O_SHUFFLE: ui_send(SK_CMD_PLAY_MODE, v, ui.st.repeat, NULL); return;
    case O_REPEAT: ui_send(SK_CMD_PLAY_MODE, ui.st.shuffle, v, NULL); return;
    default:
        if (o->id >= O_SOUND && o->id < O_SOUND + SK_SND_COUNT) {
            int k = o->id - O_SOUND;
            s_sound_ui[k] = v;
            s_sound_ui_set |= 1u << k;
            ui_send(SK_CMD_SET_SOUND, k, v, s_sound_uuid);
        }
        return;
    }
    *cfg = v;
    ui_settings_save();
}

/* Angezeigte Bezeichnung. Helligkeit und Schlafmodus gelten je Stromquelle; mit Akku steht dabei, welche
 * gerade gilt.
 * (o->label bleibt der Schlüssel fürs Bearbeiten, ui_editing.) */
static const char *opt_label(const ui_opt_t *o)
{
    if (o->id == O_BRIGHTNESS && battery_seen()) {
        return ui_on_battery() ? TR("Helligkeit (Akku)") : TR("Helligkeit (USB)");
    }
    if (o->id == O_STANDBY && battery_seen()) {
        return ui_on_battery() ? TR("Im Schlafmodus (Akku)") : TR("Im Schlafmodus (USB)");
    }
    return TR(o->label);
}

static void opt_text(const ui_opt_t *o, int v, char *buf, size_t n)
{
    if (o->id == O_BATTERY) {
        battery_text(v, buf, n);
    } else if (o->id == O_VERSION) {
        snprintf(buf, n, "%s", s_version ? s_version : TR("Simulator"));
    } else if (o->id == O_UPDATE) {
        update_text(buf, n);
    } else if (o->kind == OPT_BOOL) {
        snprintf(buf, n, "%s", v ? TR("An") : TR("Aus"));
    } else if (o->kind == OPT_CHOICE || o->kind == OPT_INFO || o->kind == OPT_ACTION) {
        snprintf(buf, n, "%d", v);
        for (int i = 0; i < o->n_values; i++) {
            if (o->values[i] == v) snprintf(buf, n, "%s", TR(o->labels[i]));
        }
    } else if (o->vmin < 0 && v) {
        snprintf(buf, n, "%+d%s", v, o->unit ? o->unit : "");
    } else {
        snprintf(buf, n, "%d%s", v, o->unit ? o->unit : "");
    }
}

static void opt_adjust(const ui_opt_t *o, int n)
{
    int cur = ui_opt_get(o), v = cur;
    if (o->kind == OPT_RANGE) {
        v = cur + n * o->step;
        v = v < o->vmin ? o->vmin : v > o->vmax ? o->vmax : v;
    } else if (o->kind == OPT_CHOICE) {
        int i = 0;
        for (int k = 0; k < o->n_values; k++) {
            if (o->values[k] == cur) i = k;
        }
        i += n;
        i = i < 0 ? 0 : i > o->n_values - 1 ? o->n_values - 1 : i;
        v = o->values[i];
    } else {
        v = n > 0;
    }
    if (v != cur) ui_opt_set(o, v);
    ui_haptic(v != cur ? 0 : 1);
}

/* ------------------------------------------------------------------ Aufbau */

static lv_obj_t *dot(lv_obj_t *parent, int32_t r)
{
    lv_obj_t *o = ui_plain(parent);
    lv_obj_set_size(o, 2 * r, 2 * r);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

static lv_obj_t *edge_arc(lv_obj_t *parent, int32_t start)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_set_size(a, UI_D - 20, UI_D - 20);
    lv_obj_center(a);
    lv_obj_set_clickable(a, false);
    lv_arc_set_bg_angles(a, (uint32_t)start, (uint32_t)(start + 40));
    lv_obj_set_style_arc_width(a, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, UI_COL_ACCENT, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, LV_PART_KNOB);
    return a;
}

void scr_opts_create(lv_obj_t *parent)
{
    s_root = ui_plain(parent);
    lv_obj_set_size(s_root, UI_D, UI_D);
    ui_glass_create(&s_card, s_root); /* zuerst: liegt unter allem */
    s_spinner = ui_spinner_create(s_root, UI_R, UI_R, 24);
    s_empty = ui_label(s_root, 19, UI_FONT_SEMIBOLD, UI_COL_GREY);
    ui_label_center(s_empty, UI_R - 10, 42, false);
    for (int i = 0; i < ROW_POOL; i++) s_rows[i] = ui_label(s_root, 17, UI_FONT_REGULAR, UI_COL_LIGHT);
    s_label = ui_label(s_root, 19, UI_FONT_SEMIBOLD, UI_COL_WHITE); /* weiß: grau war auf Glas und hellen Covern schlecht lesbar */
    s_value = ui_label(s_root, 38, UI_FONT_SEMIBOLD, UI_COL_WHITE);
    s_track = ui_plain(s_root);
    lv_obj_set_style_bg_color(s_track, UI_COL_TRACK, 0);
    lv_obj_set_style_bg_opa(s_track, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_track, 3, 0);
    s_fill = ui_plain(s_root);
    lv_obj_set_style_bg_opa(s_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_fill, 3, 0);
    s_zero = ui_plain(s_root);
    lv_obj_set_size(s_zero, 2, 16);
    lv_obj_set_style_bg_color(s_zero, UI_COL_GREY, 0);
    lv_obj_set_style_bg_opa(s_zero, LV_OPA_COVER, 0);
    s_knob = dot(s_root, 8);
    s_switch = ui_plain(s_root);
    lv_obj_set_size(s_switch, 58, 32);
    lv_obj_set_style_radius(s_switch, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_switch, LV_OPA_COVER, 0);
    s_switch_knob = dot(s_switch, 12);
    lv_obj_set_style_bg_color(s_switch_knob, UI_COL_WHITE, 0);
    for (int i = 0; i < 8; i++) s_choice[i] = dot(s_root, 4);
    s_edit_arc[0] = edge_arc(s_root, 160);
    s_edit_arc[1] = edge_arc(s_root, 340);
    for (int i = 0; i < MAX_DOTS; i++) s_pos[i] = dot(s_root, 3);
    s_hint = ui_label(s_root, 15, UI_FONT_REGULAR, UI_COL_DIM);
    ui_label_center(s_hint, UI_D - 60, 40, false);
    scr_splink_create(parent);
    scr_opts_hide();
}

void scr_opts_hide(void)
{
    lv_obj_set_hidden(s_root, true);
    if (scr_splink_active() && ui_nav_screen() != SCR_SETTINGS) scr_splink_cancel(); /* Seite verlassen */
    if (!scr_splink_active()) scr_splink_hide();
}

static void hide_selected(void)
{
    lv_obj_t *objs[] = {s_label, s_value, s_track, s_fill, s_knob, s_zero, s_switch, s_edit_arc[0], s_edit_arc[1]};
    for (size_t i = 0; i < sizeof objs / sizeof objs[0]; i++) ui_vis(objs[i], true);
    for (int i = 0; i < 8; i++) ui_vis(s_choice[i], true);
}

/* Regler: bipolare Bereiche (z. B. −10…10) füllen von der Mitte aus */
static void slider(int32_t cy, int v, int vmin, int vmax, bool active)
{
    const int32_t w = 200, x0 = UI_R - w / 2;
    lv_color_t col = active ? UI_COL_ACCENT : UI_COL_LIGHT;
    float span = (float)(vmax - vmin);
    int32_t vx = x0 + (int32_t)lroundf((float)(v - vmin) / span * w);
    ui_vis(s_track, false);
    lv_obj_set_size(s_track, w, 6);
    lv_obj_set_pos(s_track, x0, cy - 3);
    int32_t a = x0, b = vx;
    ui_vis(s_zero, !(vmin < 0 && vmax > 0));
    if (vmin < 0 && vmax > 0) {
        int32_t zx = x0 + (int32_t)lroundf((float)(0 - vmin) / span * w);
        a = zx < vx ? zx : vx;
        b = zx < vx ? vx : zx;
        lv_obj_set_pos(s_zero, zx - 1, cy - 8);
    }
    ui_vis(s_fill, b - a < 1);
    lv_obj_set_size(s_fill, b - a < 6 ? 6 : b - a, 6);
    lv_obj_set_pos(s_fill, a, cy - 3);
    ui_bg(s_fill, col);
    ui_vis(s_knob, false);
    lv_obj_set_pos(s_knob, vx - 8, cy - 8);
    ui_bg(s_knob, col);
}

void scr_opts_render(const char *title, const char *subtitle, const char *key, const ui_opt_t *opts, int n,
                     int pages, int page, const char *empty, uint32_t now, float dt)
{
    (void)now;
    (void)dt;
    scr_list_hide();
    ui_vis(s_root, false);
    ui_header_set(ui_menu_header(), title, subtitle, pages, page);
    ui_vis(s_spinner, n >= 0);
    ui_vis(s_empty, n != 0);
    ui_vis(s_hint, n <= 0);
    if (n == 0) ui_text(s_empty, empty);
    hide_selected();
    for (int i = 0; i < ROW_POOL; i++) ui_vis(s_rows[i], true);
    for (int i = 0; i < MAX_DOTS; i++) ui_vis(s_pos[i], true);
    ui_color(s_hint, ui_dim());
    if (n > 0 && ui_glass_on()) {
        ui_glass_style_t st;
        ui_glass_style(&st, ui_glass_lv()->sel_dark, ui.accent, ui_glass_lv()->sel_tint);
        ui_glass_place(&s_card, UI_R - 162, UI_R - 86, 324, 148, 34, &st, 1);
    } else {
        ui_glass_hide(&s_card);
    }
    if (n <= 0) return;

    ui_list_t *l = ui_list(key, n);
    int sel = l->sel;
    char buf[96];
    for (int i = 0; i < n; i++) {
        const ui_opt_t *o = &opts[i];
        float off = (float)i - l->pos;
        if (fabsf(off) > 2.6f) continue;
        float y = UI_R + off * 50 + copysignf(fminf(1.0f, fabsf(off)), off) * 58;
        if (!(y > 112 && y < UI_D - 82)) continue; /* nicht in Titel oder Hinweiszeile ragen */
        int32_t iy = (int32_t)lroundf(y);
        int v = ui_opt_get(o);
        if (i == sel && fabsf(off) < 0.5f) {
            bool editing = ui_editing == o->label;
            ui_vis(s_label, false);
            ui_vis(s_value, false);
            ui_text(s_label, opt_label(o));
            ui_label_center(s_label, iy - 62, 42, false);
            opt_text(o, v, buf, sizeof buf);
            ui_text(s_value, buf);
            ui_label_center(s_value, iy - 14, 42, false);
            ui_color(s_value, editing ? UI_COL_ACCENT : UI_COL_WHITE);
            if (o->kind == OPT_RANGE) {
                slider(iy + 30, v, o->vmin, o->vmax, editing);
            } else if (o->kind == OPT_BOOL) {
                ui_vis(s_switch, false);
                lv_obj_set_pos(s_switch, UI_R - 29, iy + 32 - 16);
                ui_bg(s_switch, v ? UI_COL_ACCENT : UI_COL_TRACK);
                lv_obj_set_pos(s_switch_knob, v ? 58 - 28 : 4, 4);
            } else if (o->kind == OPT_CHOICE) {
                for (int j = 0; j < o->n_values && j < 8; j++) {
                    int32_t x = UI_R + (int32_t)lroundf((j - (o->n_values - 1) / 2.0f) * 14);
                    ui_vis(s_choice[j], false);
                    lv_obj_set_pos(s_choice[j], x - 4, iy + 30 - 4);
                    bool on = o->values[j] == v;
                    ui_bg(s_choice[j], on ? (editing ? UI_COL_ACCENT : UI_COL_LIGHT) : UI_COL_TRACK);
                }
            }
            ui_vis(s_edit_arc[0], !editing);
            ui_vis(s_edit_arc[1], !editing);
        } else {
            lv_obj_t *r = s_rows[i % ROW_POOL];
            char t[64];
            opt_text(o, v, t, sizeof t);
            snprintf(buf, sizeof buf, "%s   %s", opt_label(o), t);
            ui_vis(r, false);
            ui_text(r, buf);
            ui_color(r, fabsf(off) < 1.3f ? UI_COL_LIGHT : UI_COL_DIM);
            if (ui_glass_on()) { /* Glas: mit dem Abstand zur Karte transparenter (gleitet beim Drehen mit) */
                float k = fminf(1.0f, fmaxf(0.0f, fabsf(off) - 1.0f));
                const ui_glass_level_t *gl = ui_glass_lv();
                ui_opa(r, gl->row_near + (gl->row_far - gl->row_near) * k);
                /* in der Tiefe kleiner und unscharf (zwei Stufen: Schrift und Unschärfe nur beim Wechsel neu);
                 * die Zeile, die gerade zur Karte gleitet, wird wieder scharf */
                bool far = fabsf(off) > 0.75f;
                ui_style_ptr(r, LV_STYLE_TEXT_FONT,
                             ui_font(far ? gl->row_size_far : UI_GLASS_ROW_SIZE, UI_FONT_REGULAR), 0);
                int32_t blur = far ? gl->row_blur : 0;
                if (lv_obj_get_style_blur_radius(r, 0) != blur) lv_obj_set_style_blur_radius(r, blur, 0);
            } else {
                ui_opa(r, 1);
                ui_style_ptr(r, LV_STYLE_TEXT_FONT, ui_font(17, UI_FONT_REGULAR), 0);
                if (lv_obj_get_style_blur_radius(r, 0) != 0) lv_obj_set_style_blur_radius(r, 0, 0);
            }
            ui_label_center(r, iy - 10, 60, false);
        }
    }
    /* Positionsanzeige am rechten Rand (wie eine Scrollleiste, dem Kreis folgend) */
    /* 6° Abstand, bei vielen Einträgen enger, damit die Leiste höchstens 100° des Rands belegt */
    float step_deg = n > 1 ? fminf(6.0f, 100.0f / (float)(n - 1)) : 6.0f;
    for (int i = 0; n > 1 && i < n && i < MAX_DOTS; i++) {
        float a = ((float)i - (n - 1) / 2.0f) * step_deg * (float)M_PI / 180;
        float rr = UI_R - 20;
        ui_vis(s_pos[i], false);
        lv_obj_set_pos(s_pos[i], UI_R + (int32_t)lroundf(rr * cosf(a)) - 3, UI_R + (int32_t)lroundf(rr * sinf(a)) - 3);
        ui_bg(s_pos[i], i == sel ? ui.accent : UI_COL_TRACK);
    }
    const ui_opt_t *o = &opts[sel];
    ui_text(s_hint, ui_editing == o->label ? TR("Drehen · Tippen beendet")
                    : o->kind == OPT_BOOL  ? TR("Tippen schaltet um")
                    : o->kind == OPT_INFO  ? TR("Nur Anzeige")
                    : o->kind == OPT_ACTION && o->id == O_WIFI ? TR("Tippen richtet ein")
                    : o->id == O_UPDATE ? update_hint()
                    : o->id == O_RESET ? (!s_factory_reset ? TR("Nur am Gerät")
                                          : reset_armed() ? TR("Erneut tippen löscht alles")
                                                          : TR("Tippen, dann bestätigen"))
                    : o->kind == OPT_ACTION ? (ui.sp.status == SK_SP_UNLINKED ? TR("Tippen verbindet") : TR("Nur Anzeige"))
                                           : TR("Antippen, dann drehen"));
}

void scr_opts_tap(const char *key, const ui_opt_t *opts, int n, int32_t y)
{
    if (n <= 0) return;
    ui_list_t *l = ui_list(key, n);
    int sel = l->sel;
    int row = abs(y - UI_R) < 62 ? sel : sel + (y < UI_R ? -1 : 1);
    if (row != sel) {
        if (row >= 0 && row < n) l->sel = row;
        ui_editing = NULL;
        return;
    }
    const ui_opt_t *o = &opts[sel];
    if (o->kind == OPT_INFO) return; /* nur Anzeige */
    if (o->kind == OPT_ACTION) {
        if (o->id == O_SPOTIFY && ui.sp.status == SK_SP_UNLINKED) scr_spotify_link_open();
        if (o->id == O_WIFI) sk_net_request_setup();
        if (o->id == O_RESET) reset_tap();
        if (o->id == O_UPDATE) update_tap();
        return;
    }
    if (o->kind == OPT_BOOL) ui_opt_set(o, !ui_opt_get(o));
    else ui_editing = ui_editing == o->label ? NULL : o->label;
}

void scr_opts_turn(const char *key, const ui_opt_t *opts, int n, int step)
{
    if (n <= 0) return;
    ui_list_t *l = ui_list(key, n);
    s_reset_armed = 0; /* Drehen bricht „Wirklich?“ ab */
    if (ui_editing) {
        for (int i = 0; i < n; i++) {
            if (opts[i].label == ui_editing) opt_adjust(&opts[i], step);
        }
    } else {
        ui_list_move(l, n, step);
    }
}

/* ------------------------------------------------------------------ Einstellungen (Räume, Seite 2) */

static const int ROT_V[] = {0, 1, 2};
static const char *const ROT_L[] = {N_("Normal"), N_("Dynamisch"), N_("Boost")};
static const int DIM_V[] = {0, 10, 30, 60, 120};
static const char *const DIM_L[] = {N_("Aus"), N_("10 s"), N_("30 s"), N_("1 min"), N_("2 min")};
static const int SLEEP_V[] = {0, 60, 120, 300, 600};
static const char *const SLEEP_L[] = {N_("Aus"), N_("1 min"), N_("2 min"), N_("5 min"), N_("10 min")};
static const int STANDBY_V[] = {STANDBY_OFF, STANDBY_ANALOG, STANDBY_DIGITAL};
static const char *const STANDBY_L[] = {N_("Display aus"), N_("Uhr analog"), N_("Uhr digital")};
static const int TWO_V[] = {0, 1};
static const int OFF_V[] = {0, 300, 900, 1800, 3600};
static const char *const OFF_L[] = {N_("Nie"), N_("5 min"), N_("15 min"), N_("30 min"), N_("60 min")};
static const char *const VIEW_L[] = {N_("Cover"), N_("Titel")};
static const char *const TRANS_L[] = {N_("3D-Würfel"), N_("Schieben")};
#define MAX_LANGS 16
static const int LANG_V[MAX_LANGS] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static const char *LANG_L[MAX_LANGS]; /* Sprachnamen in der eigenen Sprache, aus den Sprachdateien */
static const char *const DESIGN_L[] = {N_("Klassisch"), N_("Glas")};
static const char *const TEXTSIZE_L[] = {N_("Normal"), N_("Groß")};
static const int THREE_V[] = {0, 1, 2};
static const char *const GLASS_L[] = {N_("Dezent"), N_("Normal"), N_("Kräftig")};
static const int ACCENT_V[] = {0, 1, 2, 3, 4, 5, 6, 7}; /* 0 = aus dem Cover, sonst ACCENTS in ui_settings.c */
static const char *const ACCENT_L[] = {N_("Aus Cover"), N_("Grün"), N_("Blau"), N_("Violett"),
                                       N_("Pink"), N_("Rot"), N_("Orange"), N_("Gelb")};
static const char *const ROOMART_L[] = {N_("Geräte"), N_("Kacheln")};
static const int LINK_V[] = {SK_LINK_EVENTS, SK_LINK_POLL, SK_LINK_NONE};
static const char *const LINK_L[] = {N_("Events"), N_("Abfragen"), N_("Wird geprüft")};
static const char *const SORT_L[] = {N_("Original"), N_("A–Z")};
static const char *const STYLE_L[] = {N_("Zeilen"), N_("Karussell")};
static const int REPEAT_V[] = {SK_REPEAT_NONE, SK_REPEAT_ALL, SK_REPEAT_ONE};
static const char *const REPEAT_L[] = {N_("Aus"), N_("Alle"), N_("Titel")};

static const int ORIENT_V[] = {0, 90, 180, 270};
static const char *const ORIENT_L[] = {N_("USB 7 Uhr"), N_("USB 4 Uhr"), N_("USB 1 Uhr"), N_("USB 10 Uhr")};

static const int WIFI_V[] = {0, 1, 2};
static const char *const WIFI_L[] = {N_("Verbunden"), N_("Getrennt"), N_("Einrichtung")};
static const int RESET_V[] = {0, 1};
static const char *const RESET_L[] = {N_("Alles löschen"), N_("Wirklich?")};
static const int SP_V[] = {SK_SP_UNKNOWN, SK_SP_UNAVAILABLE, SK_SP_UNLINKED, SK_SP_LINKED};
static const char *const SP_L[] = {N_("Wird geprüft"), N_("Nicht verfügbar"), N_("Nicht verbunden"), N_("Verbunden")};

#define CHOICE(v, l) OPT_CHOICE, 0, 0, 1, v, l, (int)(sizeof v / sizeof v[0])

static ui_opt_t SETTINGS[] = { /* nicht const: Zahl der Sprachen steht erst zur Laufzeit fest */
    {O_BATTERY, N_("Akku"), OPT_INFO, 0, 0, 1, NULL, NULL, 0, NULL}, /* nur mit Akku (battery_only) */
    {O_BRIGHTNESS, N_("Helligkeit"), OPT_RANGE, 10, 100, 10, NULL, NULL, 0, " %"},
    {O_ROTATION, N_("Drehmodus"), CHOICE(ROT_V, ROT_L), NULL},
    {O_MAX_VOLUME, N_("Maximallautstärke"), OPT_RANGE, 20, 100, 5, NULL, NULL, 0, NULL},
    {O_DIM, N_("Autodimmen"), CHOICE(DIM_V, DIM_L), NULL},
    {O_SLEEP, N_("Schlafmodus"), CHOICE(SLEEP_V, SLEEP_L), NULL},
    {O_STANDBY, N_("Im Schlafmodus"), CHOICE(STANDBY_V, STANDBY_L), NULL},
    {O_STANDBY_BRIGHT, N_("Helligkeit Uhr"), OPT_RANGE, 5, 60, 5, NULL, NULL, 0, " %"},
    /* Akkubetrieb: im Standby ganz aus (Power-Chip), wenn im Raum so lange keine Musik lief; einschalten
     * mit der Gehäusetaste */
    {O_OFF, N_("Ausschalten (Akku)"), CHOICE(OFF_V, OFF_L), NULL},
    {O_LIFT, N_("Anheben weckt"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL}, /* nur mit Lagesensor */
    {O_VIEW, N_("Ansicht in diesem Raum"), CHOICE(TWO_V, VIEW_L), NULL},
    {O_TRANSITION, N_("Wechsel ↑↓"), CHOICE(TWO_V, TRANS_L), NULL},
    {O_LANGUAGE, N_("Sprache"), OPT_CHOICE, 0, 0, 1, LANG_V, LANG_L, 1, NULL}, /* n_values: init_languages() */
    {O_DESIGN, N_("Design"), CHOICE(TWO_V, DESIGN_L), NULL},
    {O_GLASS, N_("Glaseffekt"), CHOICE(THREE_V, GLASS_L), NULL}, /* nur im Glas-Design */
    {O_ACCENT, N_("Akzentfarbe"), CHOICE(ACCENT_V, ACCENT_L), NULL},
    {O_TEXT_SIZE, N_("Textgröße"), CHOICE(TWO_V, TEXTSIZE_L), NULL}, /* Titel und Listen (ui_text_px) */
    {O_ROOM_ART, N_("Raumdarstellung"), CHOICE(TWO_V, ROOMART_L), NULL},
    {O_SORT, N_("Reihenfolge"), CHOICE(TWO_V, SORT_L), NULL}, /* Musikauswahl */
    {O_GROUP_TYPE, N_("Nach Typ gruppieren"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_SHOW_RECENT, N_("Zuletzt gespielt"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_SHOW_FAVS, N_("Favoriten"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_TRACK_STYLE, N_("Titellisten"), CHOICE(TWO_V, STYLE_L), NULL},
    {O_SPOTIFY, N_("Spotify"), OPT_ACTION, 0, 0, 1, SP_V, SP_L, (int)(sizeof SP_V / sizeof SP_V[0]), NULL},
    {O_WIFI, N_("WLAN"), OPT_ACTION, 0, 0, 1, WIFI_V, WIFI_L, (int)(sizeof WIFI_V / sizeof WIFI_V[0]), NULL},
    {O_ORIENT, N_("Ausrichtung"), CHOICE(ORIENT_V, ORIENT_L), NULL}, /* Bild drehen, Neustart */
    {O_LINK, N_("Verbindung"), OPT_INFO, 0, 0, 1, LINK_V, LINK_L, (int)(sizeof LINK_V / sizeof LINK_V[0]), NULL}, /* nur Anzeige */
    {O_DEBUG, N_("Debug"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL}, /* Fehlersuche, ui_debug.c */
    {O_RESET, N_("Werkseinstellungen"), OPT_ACTION, 0, 0, 1, RESET_V, RESET_L, 2, NULL},
    {O_VERSION, N_("Version"), OPT_INFO, 0, 0, 1, NULL, NULL, 0, NULL}, /* nur Anzeige */
    {O_UPDATE, N_("Update"), OPT_ACTION, 0, 0, 1, NULL, NULL, 0, NULL}, /* über WLAN (OTA), Text: update_text */
};
#define N_SETTINGS ((int)(sizeof SETTINGS / sizeof SETTINGS[0]))

/* Uhr-Vorschau: solange „Im Schlafmodus“ oder „Helligkeit Uhr“ bearbeitet wird (wie _clock_preview im
 * Emulator); line bekommt „Bezeichnung: Wert“ */
bool ui_opt_clock_preview(char *line, size_t n)
{
    for (int i = 0; ui_editing && i < N_SETTINGS; i++) {
        const ui_opt_t *o = &SETTINGS[i];
        if (o->label != ui_editing || (o->id != O_STANDBY && o->id != O_STANDBY_BRIGHT)) continue;
        char v[48];
        opt_text(o, ui_opt_get(o), v, sizeof v);
        snprintf(line, n, "%s: %s", opt_label(o), v);
        return true;
    }
    return false;
}

/* Sprachen aus den Sprachdateien in die Auswahl übernehmen (einmal beim ersten Anzeigen) */
static void init_languages(void)
{
    static bool done;
    if (done) return;
    done = true;
    int n = sk_i18n_count() < MAX_LANGS ? sk_i18n_count() : MAX_LANGS;
    for (int i = 0; i < n; i++) LANG_L[i] = sk_i18n_pack(i)->name;
    for (int i = 0; i < N_SETTINGS; i++) {
        if (SETTINGS[i].id == O_LANGUAGE) SETTINGS[i].n_values = n;
    }
}

/* „Akku“ steht an erster Stelle und nur, wenn der Power-Chip einen Akku meldet (der Akku ist optional).
 * Einmal erkannt, bleibt der Eintrag bis zum Neustart, damit die Liste bei einer fehlgeschlagenen Messung
 * nicht springt. Ohne Akku beginnt die Liste einen Eintrag später. */
/* Nur für Geräte mit Akku: ohne Akku nie sichtbar (der Akku ist optional) */
static bool battery_only(int id)
{
    return id == O_BATTERY || id == O_OFF;
}

/* Liegt ein Update bereit, steht „Update“ ganz oben (nach „Akku“), damit es beim Öffnen auffällt.
 * Umgestellt wird nur, solange die Einstellungen nicht offen sind (sonst spränge die Liste). */
static bool update_first(void)
{
    static bool first;
    if (ui_nav_screen() != SCR_SETTINGS) first = scr_opts_update_ready();
    return first;
}

static const ui_opt_t *settings_shown(int *n)
{
    static ui_opt_t shown[N_SETTINGS];
    bool bat = battery_seen(), upd = update_first();
    int k = 0;
    for (int i = 0; i < N_SETTINGS; i++) {
        const ui_opt_t *o = &SETTINGS[i];
        if ((!bat && battery_only(o->id)) || (upd && o->id == O_UPDATE) || (o->id == O_LIFT && !ui_motion_present()) ||
            (o->id == O_GLASS && !ui_glass_on()))
            continue;
        shown[k++] = *o;
        if (upd && o->id == O_BATTERY) shown[k++] = SETTINGS[N_SETTINGS - 1]; /* Update gleich dahinter */
    }
    if (upd && !bat) { /* ohne Akku ganz vorn */
        memmove(shown + 1, shown, (size_t)k * sizeof shown[0]);
        shown[0] = SETTINGS[N_SETTINGS - 1];
        k++;
    }
    *n = k;
    return shown;
}

void scr_settings_render(uint32_t now, float dt)
{
    if (scr_splink_render()) return; /* Spotify verbinden */
    init_languages();
    int n_opts;
    const ui_opt_t *opts = settings_shown(&n_opts);
    scr_opts_render(TR("Einstellungen"), NULL, "opts:settings", opts, n_opts, 0, 0, "", now, dt);
}

void scr_settings_tap(int32_t y)
{
    if (scr_splink_active()) return;
    init_languages();
    int n_opts;
    const ui_opt_t *opts = settings_shown(&n_opts);
    scr_opts_tap("opts:settings", opts, n_opts, y);
}

bool scr_settings_swipe(void)
{
    if (!scr_splink_active()) return false;
    scr_splink_cancel();
    return true;
}

void scr_settings_turn(int n)
{
    if (scr_splink_active()) return;
    init_languages();
    int n_opts;
    const ui_opt_t *opts = settings_shown(&n_opts);
    scr_opts_turn("opts:settings", opts, n_opts, n);
}

/* ------------------------------------------------------------------ Player (langes Drücken) */

static const ui_opt_t PLAYER[] = {
    {O_SHUFFLE, N_("Zufall"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_REPEAT, N_("Wiederholen"), CHOICE(REPEAT_V, REPEAT_L), NULL},
};
#define N_PLAYER ((int)(sizeof PLAYER / sizeof PLAYER[0]))

void scr_player_render(uint32_t now, float dt)
{
    /* Seite 2 von 2, links daneben die Warteschlange */
    scr_opts_render(TR("Player"), TR("‹ Warteschlange"), "opts:player", PLAYER, N_PLAYER, 2, 1, "", now, dt);
}

void scr_player_tap(int32_t y)
{
    scr_opts_tap("opts:player", PLAYER, N_PLAYER, y);
}

void scr_player_turn(int n)
{
    scr_opts_turn("opts:player", PLAYER, N_PLAYER, n);
}

/* ------------------------------------------------------------------ Klang */

static const ui_opt_t SOUND_DEFS[SK_SND_COUNT] = {
    {O_SOUND + SK_SND_BASS, N_("Bass"), OPT_RANGE, -10, 10, 1, NULL, NULL, 0, NULL},
    {O_SOUND + SK_SND_TREBLE, N_("Höhen"), OPT_RANGE, -10, 10, 1, NULL, NULL, 0, NULL},
    {O_SOUND + SK_SND_LOUDNESS, N_("Loudness"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_SOUND + SK_SND_NIGHT, N_("Nachtmodus"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_SOUND + SK_SND_DIALOG, N_("Sprachverbesserung"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_SOUND + SK_SND_SUB_ON, N_("Subwoofer"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_SOUND + SK_SND_SUB_GAIN, N_("Subwoofer-Pegel"), OPT_RANGE, -15, 15, 1, NULL, NULL, 0, NULL},
    {O_SOUND + SK_SND_SURROUND_ON, N_("Surround"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL},
    {O_SOUND + SK_SND_SURROUND_LEVEL, N_("Surround-Pegel"), OPT_RANGE, -15, 15, 1, NULL, NULL, 0, NULL},
};

const char *scr_sound_get_uuid(void)
{
    return s_sound_uuid;
}

void scr_sound_set_uuid(const char *uuid)
{
    snprintf(s_sound_uuid, sizeof s_sound_uuid, "%s", uuid);
    s_sound_ui_set = 0;
    ui_editing = NULL;
    ui_send(SK_CMD_LOAD_SOUND, 0, 0, uuid);
}

void scr_sound_enter(void)
{
    scr_sound_set_uuid(scr_rooms_selected_uuid()); /* der in den Räumen gewählte, nicht nur der gesteuerte */
}

/* Gruppe des Raums, dessen Klang gerade gezeigt wird (zum Blättern zwischen ihren Räumen) */
static const sk_group_t *sound_group(void)
{
    int g = sk_find_group(&ui.st.topo, s_sound_uuid);
    return g >= 0 ? &ui.st.topo.groups[g] : NULL;
}

/* vorhandene Klangwerte des gewählten Raums; -1 = lädt noch */
static int sound_opts(ui_opt_t *out, char *key, size_t key_len)
{
    snprintf(key, key_len, "opts:sound:%s", s_sound_uuid);
    if (strcmp(ui.st.sound_uuid, s_sound_uuid) != 0 || !ui.st.sound_loaded) return -1;
    int n = 0;
    for (int k = 0; k < SK_SND_COUNT; k++) {
        if (ui.st.sound.present & (1u << k)) out[n++] = SOUND_DEFS[k];
    }
    return n;
}

static int member_index(const sk_group_t *g, const char *uuid)
{
    for (int i = 0; g && i < g->n_members; i++) {
        if (!strcmp(ui.st.topo.players[g->members[i]].uuid, uuid)) return i;
    }
    return 0;
}

void scr_sound_render(uint32_t now, float dt)
{
    ui_opt_t opts[SK_SND_COUNT];
    char key[64];
    int n = sound_opts(opts, key, sizeof key);
    const sk_group_t *g = sound_group();
    int members = g ? g->n_members : 0, idx = member_index(g, s_sound_uuid);
    const sk_player_t *p = ui_player(s_sound_uuid);
    char sub[96];
    snprintf(sub, sizeof sub, "%s%s", p ? p->name : "", members > 1 ? TR("  ·  ‹ › Raum wechseln") : "");
    scr_opts_render(TR("Klang"), sub, key, opts, n, members > 1 ? members : 0, idx, TR("Keine Klangeinstellungen"), now, dt);
}

void scr_sound_tap(int32_t y)
{
    ui_opt_t opts[SK_SND_COUNT];
    char key[64];
    int n = sound_opts(opts, key, sizeof key);
    /* Bezeichner zeigen auf SOUND_DEFS: ui_editing bleibt über Kopien hinweg gültig */
    scr_opts_tap(key, opts, n, y);
}

void scr_sound_turn(int step)
{
    ui_opt_t opts[SK_SND_COUNT];
    char key[64];
    int n = sound_opts(opts, key, sizeof key);
    scr_opts_turn(key, opts, n, step);
}

bool scr_sound_page(int side)
{
    const sk_group_t *g = sound_group();
    if (!g || g->n_members < 2) return false;
    int i = (member_index(g, s_sound_uuid) + side + g->n_members) % g->n_members;
    ui_nav_slide(side);
    scr_sound_set_uuid(ui.st.topo.players[g->members[i]].uuid);
    return true;
}
