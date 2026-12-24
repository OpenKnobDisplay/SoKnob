/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sok_opts.c – Wertelisten der App SoKnob (screens/opts.py): Einstellungsseite, Player, Klang.
 *
 * Die Einstellungsseite zeigt die Geräte-Einstellungen des Rahmens (ui_device_opts) und fügt die der
 * App SoKnob an festen Stellen ein (MUS_SETTINGS: jeweils vor einem Geräte-Eintrag). Werte lesen und setzen
 * die Einträge selbst (Zeiger bzw. Rückrufe im ui_opt_t); die Darstellung übernimmt scr_opts.c.
 */
#include "ui_apps.h"
#include "ui_priv.h"

#include <stdio.h>
#include <string.h>

#define CHOICE(v, l) OPT_CHOICE, 0, 0, 1, v, l, (int)(sizeof v / sizeof v[0])

/* Kennungen der SoKnob-Einträge: ab 200, damit sie sich nicht mit denen des Rahmens überschneiden */
enum {
    M_MAX_VOLUME = 200, M_VIEW, M_ROOM_ART, M_SORT, M_GROUP_TYPE, M_SHOW_RECENT, M_SHOW_FAVS, M_TRACK_STYLE,
    M_SPOTIFY, M_LINK, M_SHUFFLE, M_REPEAT,
    M_SOUND = 300, /* Klang: M_SOUND + sk_sound_key_t */
};

static const int TWO_V[] = {0, 1};
static const char *const VIEW_L[] = {N_("Cover"), N_("Titel")};
static const char *const ROOMART_L[] = {N_("Geräte"), N_("Kacheln")};
static const int LINK_V[] = {SK_LINK_EVENTS, SK_LINK_POLL, SK_LINK_NONE};
static const char *const LINK_L[] = {N_("Events"), N_("Abfragen"), N_("Wird geprüft")};
static const char *const SORT_L[] = {N_("Original"), N_("A–Z")};
static const char *const STYLE_L[] = {N_("Zeilen"), N_("Karussell")};
static const int REPEAT_V[] = {SK_REPEAT_NONE, SK_REPEAT_ALL, SK_REPEAT_ONE};
static const char *const REPEAT_L[] = {N_("Aus"), N_("Alle"), N_("Titel")};
static const int SP_V[] = {SK_SP_UNKNOWN, SK_SP_UNAVAILABLE, SK_SP_UNLINKED, SK_SP_LINKED};
static const char *const SP_L[] = {N_("Wird geprüft"), N_("Nicht verfügbar"), N_("Nicht verbunden"), N_("Verbunden")};

/* ------------------------------------------------------------------ Werte */

static void set_max_volume(int v)
{
    sok_cfg.max_volume = v;
    sk_sonos_set_max_volume(v);
    ui_settings_save();
}

static int get_view(void)
{
    return sok_text_view(ui.st.room_uuid);
}

static void set_view(int v)
{
    sok_set_text_view(ui.st.room_uuid, v != 0);
}

static int get_link(void)
{
    return ui.st.link;
}

static int get_spotify(void)
{
    return ui.sp.status;
}

static void tap_spotify(void)
{
    if (ui.sp.status == SK_SP_UNLINKED) scr_spotify_link_open();
}

static const char *hint_spotify(void)
{
    return ui.sp.status == SK_SP_UNLINKED ? TR("Tippen verbindet") : TR("Nur Anzeige");
}

static int get_shuffle(void)
{
    return ui.st.shuffle;
}

static int get_repeat(void)
{
    return ui.st.repeat;
}

static void set_shuffle(int v)
{
    ui_send(SK_CMD_PLAY_MODE, v, ui.st.repeat, NULL);
}

static void set_repeat(int v)
{
    ui_send(SK_CMD_PLAY_MODE, ui.st.shuffle, v, NULL);
}

/* ------------------------------------------------------------------ Einstellungsseite */

/* SoKnob-Einträge und der Geräte-Eintrag, vor dem sie stehen (wie bisher in der gemeinsamen Liste) */
typedef struct {
    int before;
    ui_opt_t opt;
} sok_setting_t;

static const sok_setting_t MUS_SETTINGS[] = {
    {O_DIM, {M_MAX_VOLUME, N_("Maximallautstärke"), OPT_RANGE, 20, 100, 5, NULL, NULL, 0, NULL,
             .val = &sok_cfg.max_volume, .set = set_max_volume}}, /* .val zum Lesen, .set gibt die Grenze weiter */
    {O_TRANSITION, {M_VIEW, N_("Ansicht in diesem Raum"), CHOICE(TWO_V, VIEW_L), NULL, .get = get_view, .set = set_view}},
    {O_WIFI, {M_ROOM_ART, N_("Raumdarstellung"), CHOICE(TWO_V, ROOMART_L), NULL, .val = &sok_cfg.room_art}},
    {O_WIFI, {M_SORT, N_("Reihenfolge"), CHOICE(TWO_V, SORT_L), NULL, .val = &sok_cfg.sort}},
    {O_WIFI, {M_GROUP_TYPE, N_("Nach Typ gruppieren"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL,
              .val = &sok_cfg.group_by_type}},
    {O_WIFI, {M_SHOW_RECENT, N_("Zuletzt gespielt"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL,
              .val = &sok_cfg.show_recent}},
    {O_WIFI, {M_SHOW_FAVS, N_("Favoriten"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL, .val = &sok_cfg.show_favorites}},
    {O_WIFI, {M_TRACK_STYLE, N_("Titellisten"), CHOICE(TWO_V, STYLE_L), NULL, .val = &sok_cfg.track_style}},
    {O_WIFI, {M_SPOTIFY, N_("Spotify"), OPT_ACTION, 0, 0, 1, SP_V, SP_L, (int)(sizeof SP_V / sizeof SP_V[0]), NULL,
              .get = get_spotify, .tap = tap_spotify, .hint = hint_spotify}},
    {O_DEBUG, {M_LINK, N_("Verbindung"), OPT_INFO, 0, 0, 1, LINK_V, LINK_L, (int)(sizeof LINK_V / sizeof LINK_V[0]),
               NULL, .get = get_link}}, /* nur Anzeige */
};
#define N_MUS ((int)(sizeof MUS_SETTINGS / sizeof MUS_SETTINGS[0]))
#define MAX_SHOWN 48

/* Für die App „Einstellungen“ (KnobOS): nur die Einträge von SoKnob, ohne Spotify-Anmeldung (die braucht
 * die eigene Seite von SoKnob) */
const ui_opt_t *sok_settings_opts(int *n)
{
    static ui_opt_t shown[N_MUS];
    int k = 0;
    for (int m = 0; m < N_MUS; m++)
        if (MUS_SETTINGS[m].opt.id != M_SPOTIFY) shown[k++] = MUS_SETTINGS[m].opt;
    *n = k;
    return shown;
}

static const ui_opt_t *settings_shown(int *n)
{
    static ui_opt_t shown[MAX_SHOWN];
    if (ui_apps_running()) { /* mehrere Apps: Geräte-Einstellungen stehen in der App „Einstellungen“ */
        int k = 0;
        for (int m = 0; m < N_MUS && k < MAX_SHOWN; m++) shown[k++] = MUS_SETTINGS[m].opt;
        *n = k;
        return shown;
    }
    int n_dev;
    const ui_opt_t *dev = ui_device_opts(&n_dev, ui_nav_screen() == SCR_SETTINGS);
    int k = 0;
    for (int i = 0; i < n_dev && k < MAX_SHOWN; i++) {
        for (int m = 0; m < N_MUS && k < MAX_SHOWN; m++) {
            if (MUS_SETTINGS[m].before == dev[i].id) shown[k++] = MUS_SETTINGS[m].opt;
        }
        if (k < MAX_SHOWN) shown[k++] = dev[i];
    }
    *n = k;
    return shown;
}

void scr_settings_render(uint32_t now, float dt)
{
    if (scr_splink_render()) return; /* Spotify verbinden */
    int n_opts;
    const ui_opt_t *opts = settings_shown(&n_opts);
    scr_opts_render(TR("Einstellungen"), NULL, "opts:settings", opts, n_opts, 0, 0, "", now, dt);
}

void scr_settings_tap(int32_t y)
{
    if (scr_splink_active()) return;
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
    int n_opts;
    const ui_opt_t *opts = settings_shown(&n_opts);
    scr_opts_turn("opts:settings", opts, n_opts, n);
}

/* Wertelisten ausblenden; die Spotify-Anmeldung endet, sobald die Einstellungsseite verlassen wird */
void sok_opts_hide(void)
{
    scr_opts_hide();
    if (scr_splink_active() && ui_nav_screen() != SCR_SETTINGS) scr_splink_cancel(); /* Seite verlassen */
    if (!scr_splink_active()) scr_splink_hide();
}

/* ------------------------------------------------------------------ Player (langes Drücken) */

static const ui_opt_t PLAYER[] = {
    {M_SHUFFLE, N_("Zufall"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL, .get = get_shuffle, .set = set_shuffle},
    {M_REPEAT, N_("Wiederholen"), CHOICE(REPEAT_V, REPEAT_L), NULL, .get = get_repeat, .set = set_repeat},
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

static int s_sound_ui[SK_SND_COUNT]; /* lokal geänderte Klangwerte (bis Sonos sie bestätigt) */
static uint16_t s_sound_ui_set;
static char s_sound_uuid[SK_UUID_LEN];

/* Ein Rückruf je Klangwert (ui_opt_t trägt keinen Zusatzwert) */
static int sound_get(int k)
{
    return s_sound_ui_set & (1u << k) ? s_sound_ui[k] : ui.st.sound.value[k];
}

static void sound_set(int k, int v)
{
    s_sound_ui[k] = v;
    s_sound_ui_set |= 1u << k;
    ui_send(SK_CMD_SET_SOUND, k, v, s_sound_uuid);
}

#define SOUND_FNS(k)                                                                                                \
    static int sound_get_##k(void)                                                                                  \
    {                                                                                                               \
        return sound_get(k);                                                                                        \
    }                                                                                                               \
    static void sound_set_##k(int v)                                                                                \
    {                                                                                                               \
        sound_set(k, v);                                                                                            \
    }
SOUND_FNS(SK_SND_BASS)
SOUND_FNS(SK_SND_TREBLE)
SOUND_FNS(SK_SND_LOUDNESS)
SOUND_FNS(SK_SND_NIGHT)
SOUND_FNS(SK_SND_DIALOG)
SOUND_FNS(SK_SND_SUB_ON)
SOUND_FNS(SK_SND_SUB_GAIN)
SOUND_FNS(SK_SND_SURROUND_ON)
SOUND_FNS(SK_SND_SURROUND_LEVEL)
#define SOUND_CB(k) .get = sound_get_##k, .set = sound_set_##k

static const ui_opt_t SOUND_DEFS[SK_SND_COUNT] = {
    {M_SOUND + SK_SND_BASS, N_("Bass"), OPT_RANGE, -10, 10, 1, NULL, NULL, 0, NULL, SOUND_CB(SK_SND_BASS)},
    {M_SOUND + SK_SND_TREBLE, N_("Höhen"), OPT_RANGE, -10, 10, 1, NULL, NULL, 0, NULL, SOUND_CB(SK_SND_TREBLE)},
    {M_SOUND + SK_SND_LOUDNESS, N_("Loudness"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL, SOUND_CB(SK_SND_LOUDNESS)},
    {M_SOUND + SK_SND_NIGHT, N_("Nachtmodus"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL, SOUND_CB(SK_SND_NIGHT)},
    {M_SOUND + SK_SND_DIALOG, N_("Sprachverbesserung"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL, SOUND_CB(SK_SND_DIALOG)},
    {M_SOUND + SK_SND_SUB_ON, N_("Subwoofer"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL, SOUND_CB(SK_SND_SUB_ON)},
    {M_SOUND + SK_SND_SUB_GAIN, N_("Subwoofer-Pegel"), OPT_RANGE, -15, 15, 1, NULL, NULL, 0, NULL,
     SOUND_CB(SK_SND_SUB_GAIN)},
    {M_SOUND + SK_SND_SURROUND_ON, N_("Surround"), OPT_BOOL, 0, 1, 1, NULL, NULL, 0, NULL, SOUND_CB(SK_SND_SURROUND_ON)},
    {M_SOUND + SK_SND_SURROUND_LEVEL, N_("Surround-Pegel"), OPT_RANGE, -15, 15, 1, NULL, NULL, 0, NULL,
     SOUND_CB(SK_SND_SURROUND_LEVEL)},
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
    snprintf(sub, sizeof sub, members > 1 ? "‹  %s  ›" : "%s", p ? p->name : ""); /* Pfeile: Raum wechseln */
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
