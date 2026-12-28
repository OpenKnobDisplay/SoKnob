/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_priv.h – interne Schnittstellen der App SoKnob, aufbauend auf dem Kern (ui_core.h).
 *
 * Aufbau wie im Emulator:
 *   sok_app.c       das Modul: Zustand vom Sonos-Task, Befehle, Haken für den Kern
 *   sok_settings.c  eigene Einstellungen (Abschnitt im Speichertext des Kerns)
 *   sok_opts.c      Einstellungsseite, Player, Klang
 *   ui_nav.c        Eingaben (Tippen, Wischen, Halten, Drehring), Navigation, Übergänge
 *   ui_thumbs.c     Vorschaubilder für Listen
 *   scr_XXX.c       je ein Screen, wie screens/XXX.py
 *
 * Die Listen-Screens arbeiten wie der Emulator „unmittelbar“: Jeder Takt rechnet aus Auswahl und
 * Federposition, wo welcher Eintrag steht, und setzt nur Position, Größe und Deckkraft vorhandener
 * LVGL-Objekte (Objekt-Pool). LVGL zeichnet danach nur, was sich geändert hat.
 */
#pragma once

#include "sk_sonos_task.h"
#include "sk_spotify.h"
#include "ui_core.h"
#include "ui_cover.h"
#include "sok_app.h"

_Static_assert(UI_LIST_KEY_LEN >= SK_SP_LEVEL_LEN + 16, "Listenschlüssel zu kurz für Spotify-Ebenen");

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
    HIT_NONE = UI_HIT_NONE,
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



/** Navigation (ui_nav.c) */
void ui_nav_create(lv_obj_t *scr);
void ui_nav_tick(uint32_t now, float dt);
void ui_nav_show(bool on); /* mehrere Apps: SoKnob vorn bzw. zurückgetreten (Touch-Fläche) */
void ui_nav_detent(int n, uint32_t dt_ms);
void ui_nav_key(int key);                  /* Tastatur im Simulator (ui_key_t) */
void ui_nav_tap(int x, int y);             /* Gesten aus Messabläufen */
void ui_nav_long_press(int x, int y);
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

/* ------------------------------------------------------------------ Einstellungen der App SoKnob (sok_settings.c) */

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
} sok_settings_t;

#define UI_RECENT_MAX 12

extern sok_settings_t sok_cfg;

/** Abschnitt der App SoKnob beim Einstellungsspeicher anmelden (vor ui_settings_load). */
void sok_settings_register(void);
const ui_opt_t *sok_settings_opts(int *n); /* Einträge für die App „Einstellungen“ (KnobOS) */
/** Eintrag oben in „Zuletzt“ einfügen (gleiche Adresse ersetzt den alten Eintrag). */
void sok_add_recent(const sk_item_t *it);
/** Titelansicht im Raum uuid? */
bool sok_text_view(const char *uuid);
void sok_set_text_view(const char *uuid, bool text);


/** App SoKnob: Wertelisten ausblenden, Spotify-Anmeldung beim Verlassen der Einstellungen beenden. */
void sok_opts_hide(void);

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


/* ------------------------------------------------------------------ Vorschaubilder (ui_thumbs.c) */

#define UI_THUMB_SIZE 172 /* größtes Listenbild; kleinere Größen skaliert LVGL beim Zeichnen */

/** Fertiges Vorschaubild zur URL oder NULL (lädt dann im Hintergrund). */
const lv_image_dsc_t *ui_thumb(const char *url);
/** Speicher knapp: die Hälfte der gerade nicht sichtbaren Vorschaubilder freigeben (die ältesten); liefert, wie viele. */
int ui_thumbs_trim(void);
/** Platzhalter-Verlauf zum Namen als Bild (UI_THUMB_SIZE, mit Raster gegen Farbstufen); NULL, wenn der
 *  Zwischenspeicher gerade voll belegt ist. */
const lv_image_dsc_t *ui_thumb_placeholder(const char *seed);
/** Adresse „devart:…“ der gezeichneten Raumkachel für ui_thumb(); NULL, solange /info zum Hauptgerät fehlt. */
const char *ui_devart_sig(const sk_player_t *p, char *buf, size_t n);
/** Fertige Vorschaubilder vom Lade-Thread übernehmen (aus dem Takt). Liefert true bei Neuem. */
bool ui_thumbs_poll(void);


/* ------------------------------------------------------------------ Screens */

void scr_status_create(lv_obj_t *parent);
void scr_status_on_state(void);
#define UI_TV_THUMB_CY   143 /* Titelansicht: Mitte des kleinen Covers */
#define UI_TV_THUMB_SIZE 118
float ui_nav_warm(void); /* ein Schritt Vorabrechnen, 1 = fertig (ui_module_t.warm) */
bool scr_status_showing(void); /* Startbild sichtbar: Eingaben gesperrt */
void scr_status_tick(uint32_t now);


void scr_playback_create(lv_obj_t *parent);
void scr_playback_on_state(void);
void scr_playback_tick(uint32_t now);
void scr_playback_prefetch(void); /* KnobOS: im Hintergrund Cover vorladen */
void scr_playback_snap(void);     /* KnobOS: beim Nachvorne-Kommen ohne Überblendung übernehmen */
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
bool scr_volume_tap(void);                   /* true = verbraucht (Raumwahl in der Gruppe, sonst stumm) */

/* Menü-Screens liegen alle in einem gemeinsamen Behälter (ui_nav.c) */
lv_obj_t *ui_menu_root(void);

void scr_list_create(lv_obj_t *parent); /* Karussell und Zeilen */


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
