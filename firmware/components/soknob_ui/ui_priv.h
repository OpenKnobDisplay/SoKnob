/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_priv.h – interne Schnittstellen der Oberfläche (nicht für Simulator/Firmware gedacht).
 *
 * Aufbau wie im Emulator:
 *   ui_app.c       Rahmen: Takt, Zustand vom Sonos-Task, Cover, Hinweise, Helligkeit
 *   ui_nav.c       Eingaben (Tippen, Wischen, Halten, Drehring), Navigation, Übergänge
 *   ui_settings.c  Einstellungen (settings.py)
 *   ui_widgets.c   Bausteine: Kopfzeile, Knopf, Schalter, Regler, Platzhalter …
 *   ui_thumbs.c    Vorschaubilder für Listen
 *   scr_XXX.c      je ein Screen, wie screens/XXX.py
 *
 * Die Listen-Screens arbeiten wie der Emulator „unmittelbar“: Jeder Takt rechnet aus Auswahl und
 * Federposition, wo welcher Eintrag steht, und setzt nur Position, Größe und Deckkraft vorhandener
 * LVGL-Objekte (Objekt-Pool). LVGL zeichnet danach nur, was sich geändert hat.
 */
#pragma once

#include "sk_sonos_task.h"
#include "sk_spotify.h"
#include "ui.h"
#include "ui_cover.h"
#include "ui_glassproc.h"
#include "sk_i18n.h"
#include "ui_theme.h"

#include <string.h>

/* Setzer, die nur bei Änderung etwas tun: Die Screens bauen sich in jedem Takt neu auf; unveränderte
 * Werte dürfen dabei nichts neu zeichnen lassen (Positionen und hidden prüft LVGL selbst). */
bool ui_label_text_is(lv_obj_t *l, const char *t); /* Vergleich auch bei gekürztem Text („…“) */
static inline void ui_text(lv_obj_t *l, const char *t)
{
    if (!ui_label_text_is(l, t)) lv_label_set_text(l, t);
}
static inline void ui_opa(lv_obj_t *o, float a)
{
    lv_opa_t v = (lv_opa_t)(a <= 0 ? 0 : a >= 1 ? 255 : a * 255);
    if (lv_obj_get_style_opa(o, 0) != v) lv_obj_set_style_opa(o, v, 0);
}
static inline void ui_color(lv_obj_t *l, lv_color_t c)
{
    if (!lv_color_eq(lv_obj_get_style_text_color(l, 0), c)) lv_obj_set_style_text_color(l, c, 0);
}
static inline void ui_bg(lv_obj_t *o, lv_color_t c)
{
    if (!lv_color_eq(lv_obj_get_style_bg_color(o, 0), c)) lv_obj_set_style_bg_color(o, c, 0);
}
/* Beliebige Stil-Eigenschaft nur bei Änderung setzen (Zahl, Zeiger bzw. Farbe), z. B.
 * ui_style_num(o, LV_STYLE_RADIUS, 12, 0) statt lv_obj_set_style_radius(o, 12, 0) */
/* Zentrieren nur, wenn noch nicht zentriert (lv_obj_center setzt sonst jedes Mal Stile neu) */
static inline void ui_center(lv_obj_t *o)
{
    if (lv_obj_get_style_align(o, 0) != LV_ALIGN_CENTER || lv_obj_get_style_x(o, 0) != 0 ||
        lv_obj_get_style_y(o, 0) != 0)
        lv_obj_center(o);
}

/* Verzögertes Ausblenden für Screens, die pro Takt „alles aus, Benötigtes an“ machen: Sonst wird
 * jedes sichtbare Objekt zweimal umgeschaltet und damit in jedem Bild neu gezeichnet.
 * ui_hide_later() merkt das Objekt nur vor; ui_vis(o, false) bzw. ui_show() nimmt es wieder heraus;
 * ui_vis_commit() (nach jedem Takt, ui_nav.c) blendet die übrigen wirklich aus. */
void ui_hide_later(lv_obj_t *o);
void ui_show(lv_obj_t *o);
void ui_vis_commit(void);
static inline void ui_vis(lv_obj_t *o, bool hidden)
{
    if (hidden) ui_hide_later(o);
    else ui_show(o);
}

static inline void ui_style_num(lv_obj_t *o, lv_style_prop_t prop, int32_t num, lv_style_selector_t sel)
{
    lv_style_value_t v;
    if (lv_obj_get_local_style_prop(o, prop, &v, sel) == LV_STYLE_RES_FOUND && v.num == num) return;
    v.num = num;
    lv_obj_set_local_style_prop(o, prop, v, sel);
}
static inline void ui_style_ptr(lv_obj_t *o, lv_style_prop_t prop, const void *ptr, lv_style_selector_t sel)
{
    lv_style_value_t v;
    if (lv_obj_get_local_style_prop(o, prop, &v, sel) == LV_STYLE_RES_FOUND && v.ptr == ptr) return;
    v.ptr = ptr;
    lv_obj_set_local_style_prop(o, prop, v, sel);
}
static inline void ui_style_color(lv_obj_t *o, lv_style_prop_t prop, lv_color_t c, lv_style_selector_t sel)
{
    lv_style_value_t v;
    if (lv_obj_get_local_style_prop(o, prop, &v, sel) == LV_STYLE_RES_FOUND && lv_color_eq(v.color, c)) return;
    v.color = c;
    lv_obj_set_local_style_prop(o, prop, v, sel);
}

/* ------------------------------------------------------------------ Screens und Navigation */

typedef enum {
    SCR_NOW = 0,   /* Wiedergabe */
    SCR_MUSIC,     /* Musikauswahl: Zuletzt, Favoriten, Playlists … */
    SCR_SETTINGS,  /* Einstellungen (unter der Musikauswahl) */
    SCR_QUEUE,     /* Warteschlange (Seite 1 nach langem Drücken auf die Wiedergabe) */
    SCR_ROOMS,     /* Räume */
    SCR_GROUPEDIT, /* Gruppe bearbeiten */
    SCR_SOUND,     /* Klang je Raum */
    SCR_PLAYER,    /* Player: Zufall, Wiederholen (Seite 2 nach langem Drücken) */
    SCR_COUNT
} ui_screen_t;

/* Ereignisse, die Screens ans Tippen binden (Trefferkreise wie hits im Emulator) */
typedef enum {
    HIT_NONE = 0,
    HIT_PLAY,
    HIT_NEXT,
    HIT_PREV,
    HIT_SELECT, /* gewählter Listeneintrag */
    HIT_LEFT,   /* Nachbar davor (links bzw. oben) */
    HIT_RIGHT,  /* Nachbar danach */
    HIT_GROUP,  /* Räume: Gruppe bearbeiten */
    HIT_APPLY,  /* Gruppe übernehmen */
    HIT_SP_BACK, /* Spotify: eine Ebene zurück */
    HIT_SP_ALL,  /* Spotify: ganze Playlist bzw. ganzes Album spielen */
    HIT_ACT0,   /* Mehr-Menü: HIT_ACT0 + i */
} ui_hit_t;

/** Trefferkreise: vor jedem Aufbau eines Screens leeren, dann Kreise eintragen. */
void ui_hits_clear(void);
void ui_hit_add(int id, int32_t x, int32_t y, int32_t r);
int ui_hit_test(int32_t x, int32_t y);

/** Liste mit Auswahl und Federposition (sel / list_pos / list_vel im Emulator). */
#define UI_LIST_KEY_LEN (SK_SP_LEVEL_LEN + 16) /* Spotify-Ebenen: „music:sp:“ + Kennung der Ebene */
typedef struct {
    char key[UI_LIST_KEY_LEN];
    uint32_t used; /* letzter Zugriff; volle Tabelle: die am längsten unbenutzte Liste weicht */
    int sel;
    float pos, vel;
    uint32_t appear_t; /* Beginn des gestaffelten Einblendens, 0 = fertig, UI_APPEAR_NEXT = beim nächsten Bild */
    bool held;         /* der Finger zieht die Liste: keine Feder, pos folgt dem Finger */
} ui_list_t;
#define UI_APPEAR_NEXT 0xFFFFFFFFu
void ui_lists_appear_again(void);

/** Liste zu einem Schlüssel (legt sie bei Bedarf an; sel wird auf count begrenzt). */
ui_list_t *ui_list(const char *key, int count);
/** Auswahl um n verschieben; am Ende federt die Liste kurz über (Gummiband). */
void ui_list_move(ui_list_t *l, int count, int n);
/** Position sofort auf die Auswahl setzen (ohne Feder), z. B. beim Öffnen. */
void ui_list_jump(ui_list_t *l, int sel);
/** Einblenden: Deckkraft (0–1) und Versatz eines Eintrags im Abstand dist zur Auswahl. */
float ui_list_appear(ui_list_t *l, int dist, float *dy);

/** Feder in Teilschritten (spring_step im Emulator). omega rad/s, zeta Dämpfung. */
void ui_spring_step(float *pos, float *vel, float target, float dt, float omega, float zeta);
#define UI_SPRING_LIST 24.0f, 0.7f
#define UI_SPRING_DIAL 30.0f, 0.78f
#define UI_RUBBER_KICK 5.0f

float ui_ease_out(float t);    /* 1 - (1 - t)^4 */
float ui_ease_in_out(float t); /* kubisch */

/** Navigation (ui_nav.c) */
void ui_nav_create(lv_obj_t *scr);
void ui_nav_tick(uint32_t now, float dt);
void ui_nav_detent(int n, uint32_t dt_ms);
void ui_nav_home_silently(void);
ui_screen_t ui_nav_screen(void);
void ui_nav_go(ui_screen_t screen, int direction); /* direction 0: aus der Lage im Stapel */
bool ui_nav_stage_frozen(void); /* Würfel läuft: Screens nicht aufbauen (verborgen) */
bool ui_nav_busy(void);                            /* Übergang läuft */
/** Seitlicher Wechsel innerhalb eines Screens: Bild jetzt merken, dann Zustand ändern lassen. */
void ui_nav_slide(int direction);
/** Gemeinsame Kopfzeile der Menü-Screens. */
struct ui_header_s;
struct ui_header_s *ui_menu_header(void);
/** Zustand für das Zurückfedern beim Live-Wischen (Musikseite, Klangraum). */
int scr_music_get_page(void);
void scr_music_set_page(int page);
const char *scr_sound_get_uuid(void);
void scr_sound_set_uuid(const char *uuid);
/** Antippen eines Werts in einer Werteliste: Schlüssel des grün markierten Werts (oder NULL). */
extern const char *ui_editing;
/** Ein Screen will in jedem Takt neu aufgebaut werden (Animation, Laden …). */
void ui_dirty(void);

/* ------------------------------------------------------------------ Einstellungen (ui_settings.c) */

typedef enum { STANDBY_OFF = 0, STANDBY_ANALOG, STANDBY_DIGITAL } ui_standby_t;

/* Geräte-Einstellungen (Rahmen: Display, Standby, Energie, Darstellung). Die Musik-App hat ihre eigenen
 * (mus_cfg); beide stehen im selben Speichertext, jede Seite mit ihren Schlüsseln (ui_settings_register). */
typedef struct {
    int brightness;    /* 10–100 %, am USB (und ohne Akku) */
    int brightness_battery; /* 10–100 %, im Akkubetrieb */
    int rotation_mode; /* Drehring-Beschleunigung: 0 Normal, 1 Dynamisch, 2 Boost */
    int dim_after;     /* Sekunden, 0 = aus */
    int sleep_after;   /* Sekunden, 0 = aus */
    int off_after;     /* Akkubetrieb: ausschalten nach Sekunden ohne Musik im Raum und Bedienung, 0 = nie */
    int standby;       /* ui_standby_t, am USB (und ohne Akku) */
    int standby_battery; /* ui_standby_t im Akkubetrieb (Uhr hält Panel und Prozessor wach) */
    int standby_brightness;
    int transition;    /* 0 Würfel, 1 Schieben (vertikale Wechsel) */
    int design;        /* 0 Klassisch, 1 Glas */
    int glass_level;   /* Glaseffekt: 0 Dezent, 1 Normal, 2 Kräftig (ui_glass_set_level) */
    int accent;        /* 0 aus Cover, sonst feste Farbe (ui_col_accent: 1 Grün, 2 Blau …) */
    int text_size;     /* 0 Normal, 1 Groß (Titel und Listen, ui_text_px) */
    int lift_wake;     /* Anheben weckt (Lagesensor, nur wenn vorhanden) */
    int debug;         /* Fehlersuche: Bildrate/CPU-Anzeige, auf dem Gerät Logs und Messungen */
} ui_settings_t;

extern ui_settings_t ui_cfg;

/* Einstellungsspeicher (ui_settings.c): ein Text „schlüssel=wert“ je Zeile für alle Module. Jedes Modul
 * meldet vor ui_settings_load einen Abschnitt an: Zahlenwerte als Tabelle, alles andere über parse/build. */
typedef struct {
    const char *key;
    int *val;
} ui_settings_int_t;
typedef struct ui_settings_buf_s ui_settings_buf_t; /* wachsender Text beim Speichern */
typedef struct {
    const ui_settings_int_t *ints;
    int n_ints;
    /* weitere Schlüssel lesen: true = erkannt (val darf verändert werden, Tabulatorfelder: ui_settings_field) */
    bool (*parse)(const char *key, char *val);
    /* weitere Zeilen schreiben (ui_settings_put, ui_settings_put_escaped) */
    void (*build)(ui_settings_buf_t *b);
} ui_settings_section_t;
void ui_settings_register(const ui_settings_section_t *s); /* s muss dauerhaft gültig bleiben */
void ui_settings_put(ui_settings_buf_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void ui_settings_put_escaped(ui_settings_buf_t *b, const char *s); /* \t, \n, \r, \\ maskiert */
char *ui_settings_field(char **p); /* nächstes Tabulatorfeld lesen und entmaskieren (NULL am Ende) */

void ui_settings_load(const ui_config_t *cfg);
void ui_settings_set_language(int lang); /* umschalten (sofort) und speichern */
void ui_settings_save(void);  /* gebündelt: schreibt kurz nach der letzten Änderung */
void ui_settings_flush(void); /* sofort schreiben (z. B. vor einem Neustart) */

/* Fehlersuche (ui_debug.c): Anzeige von Bildrate und CPU, Schalter an die Plattform */
void ui_debug_init(const ui_config_t *cfg);
void ui_debug_apply(void); /* nach Änderung von ui_cfg.debug */

/* ------------------------------------------------------------------ Einstellungen der Musik-App (mus_settings.c) */

typedef struct {
    int max_volume;    /* 20–100 */
    int room_art;      /* 0 Geräte, 1 Kacheln */
    int sort;          /* 0 wie Sonos, 1 A–Z */
    int group_by_type; /* Favoriten nach Typ gruppieren */
    int show_recent;   /* Ebene „Zuletzt“ */
    int show_favorites; /* Ebene „Favoriten“ (samt Sonos-Playlists) */
    int track_style;   /* 0 Zeilen, 1 Karussell */
    char last_room[SK_UUID_LEN];
    struct {
        char uuid[SK_UUID_LEN];
        int text; /* 1 = Titelansicht statt Cover */
    } views[16];
    int n_views;
    sk_list_t recent; /* zuletzt gespielt, neueste zuerst, höchstens UI_RECENT_MAX */
} mus_settings_t;

#define UI_RECENT_MAX 12

extern mus_settings_t mus_cfg;

/** Abschnitt der Musik-App beim Einstellungsspeicher anmelden (vor ui_settings_load). */
void mus_settings_register(void);
/** Eintrag oben in „Zuletzt“ einfügen (gleiche Adresse ersetzt den alten Eintrag). */
void mus_add_recent(const sk_item_t *it);
/** Titelansicht im Raum uuid? */
bool mus_text_view(const char *uuid);
void mus_set_text_view(const char *uuid, bool text);

/* ------------------------------------------------------------------ Wertelisten (scr_opts.c) */

typedef enum {
    OPT_RANGE,
    OPT_BOOL,
    OPT_CHOICE,
    OPT_INFO,   /* nur Anzeige, wie Auswahl ohne Ändern */
    OPT_ACTION, /* Anzeige wie Auswahl, Antippen löst etwas aus (Spotify verbinden) */
} ui_opt_kind_t;

typedef struct {
    int id; /* Kennung: Geräte-Einstellungen O_…, Module eigene ab 200 */
    const char *label;
    ui_opt_kind_t kind;
    int vmin, vmax, step;
    const int *values; /* OPT_CHOICE: mögliche Werte … */
    const char *const *labels; /* … und ihre Anzeigetexte */
    int n_values;
    const char *unit; /* z. B. " %" hinter Zahlen */
    /* Einträge der Module bringen ihren Wert selbst mit (Geräte-Einstellungen: id): */
    int *val;              /* Zahl lesen; ohne set auch schreiben und speichern (ui_settings_save) */
    int (*get)(void);      /* statt val: Wert berechnen */
    void (*set)(int v);    /* statt val: Wert setzen (selbst speichern bzw. senden) */
    void (*tap)(void);     /* OPT_ACTION: Antippen */
    const char *(*hint)(void); /* Hinweiszeile statt der üblichen („Antippen, dann drehen“ …) */
} ui_opt_t;

/* Kennungen der Geräte-Einstellungen (scr_opts.c); Module ordnen ihre Einträge davor ein */
enum {
    O_BRIGHTNESS = 1, O_ROTATION, O_DIM, O_SLEEP, O_STANDBY, O_STANDBY_BRIGHT, O_OFF, O_TRANSITION, O_DESIGN,
    O_GLASS, O_ACCENT, O_ORIENT, O_LANGUAGE, O_WIFI, O_DEBUG, O_RESET, O_VERSION, O_UPDATE, O_BATTERY, O_TEXT_SIZE,
    O_LIFT,
};
/** Geräte-Einstellungen in Anzeigereihenfolge (ohne nicht vorhandene wie Akku oder Lagesensor). open: die
 *  Seite ist gerade offen (dann springt „Update“ nicht nach oben). Die Liste bleibt bis zum nächsten Aufruf gültig. */
const ui_opt_t *ui_device_opts(int *n, bool open);
/** Andere Ansichten im selben Behälter, die vor einer Werteliste verschwinden müssen (Modul). */
void scr_opts_set_hide_others(void (*fn)(void));
/** Musik-App: Wertelisten ausblenden, Spotify-Anmeldung beim Verlassen der Einstellungen beenden. */
void mus_opts_hide(void);

/* ------------------------------------------------------------------ gemeinsamer Zustand */

typedef struct {
    sk_sonos_state_t st;   /* letzter Zustand vom Sonos-Task */
    lv_color_t accent;       /* angezeigte Akzentfarbe (gleitet zur Farbe des Covers) */
    lv_color_t accent_cover; /* Farbe des angezeigten Covers */
    int volume_ui;         /* optimistisch angezeigte Lautstärke beim Drehen */
    uint32_t last_turn_ms; /* letzte Raste */
    const char *shown_art; /* URL des angezeigten Covers ("" = keines) */

    /* Listen vom Sonos-Task (tiefe Kopien, nur im UI-Thread) */
    sk_list_t lists[SK_LIST_COUNT];
    uint32_t list_seq[SK_LIST_COUNT];
    bool list_loaded[SK_LIST_COUNT];

    sk_spotify_state_t sp; /* letzter Zustand vom Spotify-Thread */
} ui_ctx_t;

extern ui_ctx_t ui;

/** Lautstärke für die Anzeige: beim Drehen der lokale Wert, sonst der gemeldete (-1 = unbekannt). */
int ui_display_volume(void);

/** Angezeigte Akzentfarbe (gleitet zur Farbe des Inhalts, Rahmen). */
lv_color_t ui_accent(void);
/** Das Modul, das den Inhalt liefert (ui_module.h). */
const struct ui_module_s *ui_module(void);

/** Kurzer Hinweis am unteren Rand (wie show_toast im Emulator). y: Mitte, 0 = Standard (D - 50). */
void ui_toast(const char *text);
void ui_toast_y(int32_t y);

/** Aktuelle Wiedergabeposition in Sekunden (läuft zwischen den Abfragen weiter). */
int ui_track_position(const sk_track_t *t);

/** Kommando an den Sonos-Task (ohne Anhänge). */
void ui_send(sk_cmd_type_t type, int value, int value2, const char *uuid);
/** Eintrag abspielen (Kopie geht an den Task), in „Zuletzt“ merken, Hinweis, zur Wiedergabe. */
void ui_play_item(const sk_item_t *it); /* abspielen, Toast, zur Wiedergabe */
/* Playlist/Album ab Titel start; track: der angetippte Titel (wird bei „Zufall“ in der Warteschlange gesucht) */
void ui_play_item_track(const sk_item_t *it, int start, const sk_item_t *track);
/** Eintrag einreihen (als Nächstes oder ans Ende). */
void ui_enqueue(const sk_item_t *it, bool as_next);

/** Gruppe des gesteuerten Raums (NULL, solange keine). */
const sk_group_t *ui_group(void);
const sk_player_t *ui_player(const char *uuid);

/** Aktivität: setzt die Zeit bis zum Abdunkeln zurück. Liefert false, wenn die Eingabe nur weckt. */
bool ui_wake(void);
/** Schlafmodus (Standby): Uhr bzw. Display aus. */
void ui_standby_enter(bool by_hold);
bool ui_sleeping(void);

/** Rückmeldung (Vibrationsmotor; im Simulator nichts). kind: 0 tick, 1 bump, 2 confirm, 3 long */
void ui_haptic(int kind);

/** Drehbeschleunigung nach Abstand zur letzten Raste (accel im Emulator). */
int ui_accel(uint32_t dt_ms);

/* ------------------------------------------------------------------ Vorschaubilder (ui_thumbs.c) */

#define UI_THUMB_SIZE 172 /* größtes Listenbild; kleinere Größen skaliert LVGL beim Zeichnen */

/** Fertiges Vorschaubild zur URL oder NULL (lädt dann im Hintergrund). */
const lv_image_dsc_t *ui_thumb(const char *url);
/** Platzhalter-Verlauf zum Namen als Bild (UI_THUMB_SIZE, mit Raster gegen Farbstufen); NULL, wenn der
 *  Zwischenspeicher gerade voll belegt ist. */
const lv_image_dsc_t *ui_thumb_placeholder(const char *seed);
/** Adresse „devart:…“ der gezeichneten Raumkachel für ui_thumb(); NULL, solange /info zum Hauptgerät fehlt. */
const char *ui_devart_sig(const sk_player_t *p, char *buf, size_t n);
/** Fertige Vorschaubilder vom Lade-Thread übernehmen (aus dem Takt). Liefert true bei Neuem. */
bool ui_thumbs_poll(void);

/* ------------------------------------------------------------------ Bausteine (ui_widgets.c) */

lv_obj_t *ui_plain(lv_obj_t *parent);                                      /* leeres Objekt ohne Stil */
lv_obj_t *ui_label(lv_obj_t *parent, int size, ui_font_weight_t w, lv_color_t c);
void ui_label_center(lv_obj_t *l, int32_t cy, int32_t margin, bool scroll); /* Zeile mittig im Kreis */
void ui_marquee_fade(lv_obj_t *l); /* Lauftext: Ränder weich ausblenden, solange er läuft (jedes Bild aufrufen) */

/** Kopfzeile: Titel (y 38), Unterzeile (y 64), Seitenpunkte (y 72 bzw. 90). */
typedef struct ui_header_s {
    lv_obj_t *title, *subtitle, *dots[8];
} ui_header_t;
void ui_header_create(ui_header_t *h, lv_obj_t *parent);
void ui_header_set(ui_header_t *h, const char *title, const char *subtitle, int pages, int page);

/** Pillenknopf (grün, schwarze Schrift). */
lv_obj_t *ui_pill_create(lv_obj_t *parent, int size, int32_t h);
void ui_pill_set(lv_obj_t *pill, const char *text, int32_t cx, int32_t cy);

/** Vorschau-Kachel: Cover oder Platzhalter (Farbverlauf mit Initialen), abgerundet. */
typedef struct {
    lv_obj_t *box, *img, *initials;
    const void *src; /* zuletzt gesetztes Bild (Cover oder Platzhalter-Verlauf) */
    bool ph;         /* src ist der Platzhalter-Verlauf, kein Cover */
    char seed[48];
} ui_tile_t;
void ui_tile_create(ui_tile_t *t, lv_obj_t *parent);
/** Inhalt setzen: url (Cover) oder, solange keines da ist, Platzhalter aus name. */
void ui_tile_set(ui_tile_t *t, const char *url, const char *name);
/** Lage, Größe, Helligkeit (0–1, Nachbarn dunkler) und Deckkraft (0–1). */
void ui_tile_place(ui_tile_t *t, int32_t cx, int32_t cy, int32_t size, float dim, float opa);

/** Initialen wie im Emulator: zwei Buchstaben aus den ersten Wörtern. */
void ui_initials(const char *name, char out[8]);
/** Platzhalterfarben aus dem Namen (gleich für gleiche Namen). */
void ui_seed_colors(const char *seed, lv_color_t *c1, lv_color_t *c2);

/** Ladeanzeige (drehender Bogen). */
lv_obj_t *ui_spinner_create(lv_obj_t *parent, int32_t cx, int32_t cy, int32_t r);

/** Farbe mit Deckkraft a über bg mischen (mix im Emulator). */
lv_color_t ui_mix(lv_color_t c, lv_color_t bg, float a);

/* ------------------------------------------------------------------ Glas-Design (ui_glass.c) */

/** Glasfläche: fertiges ARGB-Bild, neu gerechnet nur bei anderem Hintergrund, Größe oder Stil. */
typedef struct {
    lv_obj_t *img;
    lv_image_dsc_t dsc;
    uint8_t *px;            /* w × h ARGB8888, gehört zu dsc */
    int32_t x0, y0, w, h, r; /* Lage beim letzten Rechnen (Displaykoordinaten) */
    int32_t ox, oy;         /* Lage des Elternobjekts: das Bild liegt relativ dazu (sonst 0) */
    ui_glass_style_t st;
    uint32_t seq;           /* Nummer des Hintergrunds beim letzten Rechnen */
} ui_glass_t;

/** Design „Glas“ gewählt? */
bool ui_glass_on(void);
void ui_glass_create(ui_glass_t *g, lv_obj_t *parent);
void ui_glass_hide(ui_glass_t *g);
/** Fläche mit Eckradius zeigen (Displaykoordinaten); opa 0–1. */
void ui_glass_place(ui_glass_t *g, int32_t x0, int32_t y0, int32_t w, int32_t h, int32_t radius,
                    const ui_glass_style_t *st, float opa);
/** Wie ui_glass_place, aber über einem eigenen Hintergrund bg (UI_D × UI_D RGB888); bg_seq ändern, wenn bg sich ändert. */
void ui_glass_place_on(ui_glass_t *g, const uint8_t *bg, uint32_t bg_seq, int32_t x0, int32_t y0, int32_t w,
                       int32_t h, int32_t radius, const ui_glass_style_t *st, float opa);
void ui_glass_style(ui_glass_style_t *st, float dark, lv_color_t tint, float tint_a);
/** Menühintergrund aus dem angezeigten Cover (NULL, solange keiner da ist). */
const lv_image_dsc_t *ui_glass_backdrop(void);
/** Mittlere Farbe hinter dem Glas, zum Mischen von Textfarben (Klassisch: UI_COL_PANEL). */
lv_color_t ui_glass_tone(void);
/** Vollbild-Hintergrund img: im Glas-Design der Menühintergrund, sonst ausgeblendet. Liefert true, wenn sichtbar. */
bool ui_glass_backdrop_img(lv_obj_t *img);
/** Farbe für Hinweise und Zähler (dim im Emulator): im Glas-Design etwas heller. */
lv_color_t ui_dim(void);

/* ------------------------------------------------------------------ Symbole (ui_icons.c) */

typedef enum { UI_ICON_PLAY, UI_ICON_PAUSE, UI_ICON_PREV, UI_ICON_NEXT } ui_icon_t;

/** Gezeichnetes Symbol (Vektor, keine Schrift) in einem Kasten der Größe size, mittig. */
lv_obj_t *ui_icon_create(lv_obj_t *parent, ui_icon_t icon, int32_t size, lv_color_t color);
void ui_icon_set(lv_obj_t *obj, ui_icon_t icon, lv_color_t color);

/* ------------------------------------------------------------------ Screens */

void scr_status_create(lv_obj_t *parent);
void scr_status_on_state(void);
#define UI_TV_THUMB_CY   143 /* Titelansicht: Mitte des kleinen Covers */
#define UI_TV_THUMB_SIZE 118
bool scr_status_showing(void); /* Startbild sichtbar: Eingaben gesperrt */
void scr_status_tick(uint32_t now);

/* WLAN-Einrichtung (scr_wifi.c): liegt über allem, solange eingerichtet wird */
void scr_wifi_create(lv_obj_t *parent);
bool scr_wifi_tick(uint32_t now); /* true = Anzeige geändert: Display wecken */
bool scr_wifi_showing(void);
void scr_wifi_tap(int32_t x, int32_t y);

void scr_playback_create(lv_obj_t *parent);
void scr_playback_on_state(void);
void scr_playback_tick(uint32_t now);
void scr_playback_tap(int32_t x, int32_t y);
void scr_playback_skip(int dir); /* ⏮/⏭ bzw. Tastatur */
/** Waagerechtes Ziehen: Cover (und Nachbar-Cover) folgen dem Finger; dx seit Beginn. */
void scr_playback_drag(int32_t dx);
/** Loslassen: weit genug oder schnell genug (speed in px/ms) → Titel wechseln, sonst zurückfedern. */
void scr_playback_drag_end(int32_t dx, float speed);
bool scr_playback_dragging(void);
/** URL des angezeigten Covers ("" = keines) und ob gerade die Titelansicht gilt. */
const char *scr_playback_shown_art(void);
bool scr_playback_text_view(void);
void scr_playback_show_controls(void);
void scr_playback_toggle_view(void);
lv_obj_t *scr_playback_root(void);
void scr_playback_set_accent(lv_color_t c);

void scr_volume_create(lv_obj_t *parent);
void scr_volume_turned(int step, bool changed); /* nach einer Raste; changed = false: Anschlag */
void scr_volume_tick(uint32_t now, float dt);
void scr_volume_set_accent(lv_color_t c);
bool scr_volume_visible(void);
void scr_volume_turn(int n, uint32_t dt_ms); /* Drehring auf der Wiedergabe: Gruppe oder gewählter Raum */
bool scr_volume_tap(void);                   /* true = verbraucht (Raumwahl in der Gruppe) */

/* Menü-Screens liegen alle in einem gemeinsamen Behälter (ui_nav.c) */
lv_obj_t *ui_menu_root(void);

void scr_list_create(lv_obj_t *parent); /* Karussell und Zeilen */
void scr_opts_create(lv_obj_t *parent);
void scr_opts_rotation_init(int degrees, void (*set)(int degrees)); /* Einstellung „Ausrichtung“ */
/* Version, Werkseinstellungen, Update über WLAN */
void scr_opts_system_init(const char *version, void (*factory_reset)(void), void (*ota_status)(ui_ota_t *out),
                          void (*ota_start)(bool install));
void scr_opts_ota_poll(void); /* Update-Zustand abholen (UI-Takt) */
bool scr_opts_ota_running(void); /* Update lädt oder startet gleich neu */
bool ui_motion_present(void); /* Lagesensor läuft (Einstellung „Anheben weckt“ sichtbar) */
bool scr_opts_update_ready(void); /* neuere Version gefunden, noch nicht installiert */
/** Schriftgröße für Titel und Listen nach der Einstellung „Textgröße“ (Groß: +15 %). */
int ui_text_px(int size);
const char *scr_opts_version(void); /* Version der Firmware, NULL = Simulator */
#define UI_HOME_AFTER_MS 30000 /* ohne Bedienung zurück zur Wiedergabe (HOME_AFTER_SEC im Emulator) */
#define UI_UPDATE_MIN_BATTERY 30 /* % Akku, ab denen ohne USB ein Update startet */
bool ui_power_ok_for_update(void);
/** Akkubetrieb (Akku da, kein USB-Strom) laut letzter Messung. */
bool ui_on_battery(void);
/** Die gerade gültige Helligkeit: ui_cfg.brightness_battery im Akkubetrieb, sonst ui_cfg.brightness. */
int *ui_brightness_cfg(void);
/** Schlafmodus der aktuellen Stromquelle (ui_cfg.standby oder standby_battery), wie ui_brightness_cfg. */
int *ui_standby_cfg(void);
/** Letzte Akkumessung (alle BATT_POLL_MS); false = kein Akku-Chip oder noch keine gültige Messung. */
bool ui_battery_last(ui_battery_t *out);
void scr_actions_create(lv_obj_t *parent);

/** Karussell: Einträge über Rückruf, damit Räume und Musik dieselbe Ansicht nutzen. */
typedef struct {
    const char *key;
    int count; /* -1 = lädt */
    const char *title, *subtitle, *hint, *empty;
    int pages, page;
    const char *top_button, *bottom_button; /* Text oder NULL */
    int top_hit, bottom_hit;
    void (*tile)(int i, const char **url, const char **name);
    const char *(*title_of)(int i);
    const char *(*sub_of)(int i, char *buf, size_t n);
    const char *(*detail_of)(int i, char *buf, size_t n); /* optional */
    bool (*active)(int i);                                /* optional: grüner Rahmen */
    int (*badge)(int i);                                  /* optional: -1 keins, 0 leer, 1 Haken */
    bool (*playing)(int i);                               /* Zeilen: läuft gerade */
    const char *footer;                                   /* Zeilen: Zusatz zum Zähler */
} ui_listview_t;

void scr_list_carousel(const ui_listview_t *v, uint32_t now, float dt);
void scr_list_rows(const ui_listview_t *v, uint32_t now, float dt);
void scr_list_hide(void);
/** Zuletzt gezeigtes Karussell mit Einträgen (zum Ziehen mit dem Finger): Liste, Anzahl, Abstand in px. */
bool scr_list_carousel_shown(ui_list_t **l, int *count, int32_t *pitch);
/** Mitte und Größe des gewählten Covers in der zuletzt gezeigten Liste (Start des fliegenden Covers). */
void scr_list_sel_rect(int32_t *x, int32_t *y, int32_t *size);

/* ------------------------------------------------------------------ fliegendes Cover (ui_fly.c) */

/** Beim Abspielen aus einer Liste: Cover der Auswahl merken (nur, wenn sein Vorschaubild da ist). */
void ui_fly_prepare(const char *url);
/* Angetippter Titel (nach ui_fly_prepare): Die Wiedergabe zeigt ihn beim Landen gleich als Vorschau,
 * das Cover blendet direkt aus, statt auf die Meldung von Sonos zu warten. */
void ui_fly_expect(const sk_item_t *track);
/* Wiedergabe zeigt it sofort als laufenden Titel (Vorschau bis Sonos umschaltet); false = Cover fehlt */
bool scr_playback_expect(const sk_item_t *it);
/** Beim Wechsel zur Wiedergabe: Flug starten, wenn einer vorgemerkt ist. Liefert true, dann blendet der Rest über. */
bool ui_fly_begin(void);
void ui_fly_create(lv_obj_t *parent);
void ui_fly_tick(uint32_t now);

void scr_opts_render(const char *title, const char *subtitle, const char *key, const ui_opt_t *opts, int n,
                     int pages, int page, const char *empty, uint32_t now, float dt);
void scr_opts_hide(void);
void scr_opts_tap(const char *key, const ui_opt_t *opts, int n, int32_t y);
void scr_opts_turn(const char *key, const ui_opt_t *opts, int n, int step);
int ui_opt_get(const ui_opt_t *o);
void ui_opt_set(const ui_opt_t *o, int v);

/* einzelne Menü-Screens: Aufbau je Takt, Tippen, Drehen, Wischen */
void scr_music_render(uint32_t now, float dt);
void scr_music_tap(int hit);
void scr_music_turn(int n);
int scr_music_pages(void);           /* Anzahl der Ebenen (Zuletzt, Favoriten, Spotify …) */
void scr_music_level(int page);      /* Ebene von Hand wechseln (ohne Übergang, den macht ui_nav.c) */
void scr_music_enter(void);
bool scr_music_long_press(int hit);

void scr_queue_render(uint32_t now, float dt);
void scr_queue_tap(int hit);
void scr_queue_turn(int n);
void scr_queue_enter(void);
bool scr_queue_long_press(int hit);
void scr_queue_open(void); /* „Als Nächstes“: nur, wenn aus der Warteschlange gespielt wird */

void scr_rooms_render(uint32_t now, float dt);
void scr_rooms_tap(int hit, int32_t y);
void scr_rooms_turn(int n);
void scr_rooms_enter(void);
const char *scr_rooms_selected_uuid(void); /* Raum in der Mitte des Karussells (für den Klang darüber) */
void scr_groupedit_render(uint32_t now, float dt);
void scr_groupedit_tap(int hit);
void scr_groupedit_turn(int n);
void scr_groupedit_enter(void);

void scr_settings_render(uint32_t now, float dt);
void scr_settings_tap(int32_t y);
void scr_settings_turn(int n);
bool scr_settings_swipe(void); /* true = verbraucht (bricht die Spotify-Anmeldung ab) */

/* Spotify verbinden (scr_splink.c): QR-Code des Anmeldelinks, liegt über den Einstellungen */
void scr_splink_create(lv_obj_t *parent);
void scr_splink_hide(void);
bool scr_splink_active(void);
void scr_spotify_link_open(void);
void scr_splink_cancel(void);
bool scr_splink_render(void); /* false = nicht (mehr) aktiv */
void scr_player_render(uint32_t now, float dt);
void scr_player_tap(int32_t y);
void scr_player_turn(int n);

void scr_sound_render(uint32_t now, float dt);
void scr_sound_tap(int32_t y);
void scr_sound_turn(int n);
void scr_sound_enter(void);
bool scr_sound_page(int side);

/** Mehr-Menü nach langem Drücken (actions.py). */
typedef void (*ui_action_fn)(int arg);
void scr_actions_open(const sk_item_t *it, const char *const *labels, const ui_action_fn *fns, const int *args,
                      int n);
bool scr_actions_open_now(void);
void scr_actions_confirm(void);
/** Menü des Gehäuseknopfs: Ausschalten, Neu starten (ui_app.c). */
void ui_power_menu(void);
void scr_actions_close(void);
void scr_actions_tap(int32_t x, int32_t y);
void scr_actions_turn(int n);
void scr_actions_tick(uint32_t now);

/** Standby (standby.py): Uhr analog/digital oder Display aus, mit Pixelversatz. */
void scr_standby_create(lv_obj_t *parent);
void scr_standby_show(int view, bool fade); /* view: ui_standby_t; -1 = ausblenden */
void scr_standby_tick(uint32_t now);
void scr_standby_preview(const char *line); /* Einstellungen: Zeile unter der Uhr-Vorschau, NULL = keine */
bool ui_opt_clock_preview(char *line, size_t n); /* wird gerade eine Uhr-Einstellung bearbeitet? Zeile dazu */
