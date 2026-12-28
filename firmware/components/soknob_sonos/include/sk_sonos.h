/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_sonos.h – lokale Sonos-Steuerung über UPnP/SOAP (Port 1400). Entspricht sonos_local.py.
 *
 * Reine Protokollfunktionen ohne eigenen Zustand: Jede Funktion schickt eine Anfrage an einen
 * Lautsprecher und wertet die Antwort aus. Sie blockieren (Netzwerk) und gehören deshalb in den
 * Sonos-Task (sk_sonos_task.h), nie in die Oberfläche.
 *
 * Rückgabewerte: 0 = Erfolg, SK_ERR_NET = Gerät nicht erreichbar, SK_ERR_HTTP = ungültige Antwort,
 * > 0 = UPnP-Fehlercode von Sonos (z. B. 701 "Übergang nicht möglich", 800 "nicht Koordinator").
 *
 * Referenz der Dienste: https://sonos.svrooij.io/
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sk_http.h"
#include "sk_platform.h"

#define SK_SONOS_PORT 1400

#define SK_MAX_PLAYERS 32 /* sichtbare Räume im Haushalt */
#define SK_MAX_GROUPS  24
#define SK_MAX_MEMBERS 12 /* Räume pro Gruppe */
#define SK_UUID_LEN    40 /* "RINCON_" + 12 Hex + "01400" + Reserve */
#define SK_NAME_LEN    48
#define SK_TEXT_LEN    160
#define SK_URL_LEN     512

/* ------------------------------------------------------------------ Datentypen */

typedef enum {
    SK_TRANSPORT_UNKNOWN = 0,
    SK_TRANSPORT_STOPPED,
    SK_TRANSPORT_PLAYING,
    SK_TRANSPORT_PAUSED,
    SK_TRANSPORT_TRANSITIONING,
} sk_transport_t;

typedef enum {
    SK_SOURCE_NONE = 0, /* nichts geladen */
    SK_SOURCE_MUSIC,    /* Titel aus Warteschlange oder Dienst: Überspringen möglich */
    SK_SOURCE_RADIO,
    SK_SOURCE_TV,
    SK_SOURCE_LINEIN,
} sk_source_t;

typedef enum { SK_REPEAT_NONE = 0, SK_REPEAT_ALL, SK_REPEAT_ONE } sk_repeat_t;

#define SK_MAX_PARTS 5 /* Geräte pro Raum: Hauptgerät, Stereopartner, Sub, zwei Rears */

typedef enum {
    SK_ROLE_MAIN = 0,
    SK_ROLE_RIGHT,     /* Stereopartner */
    SK_ROLE_SUB,
    SK_ROLE_REAR_LEFT,
    SK_ROLE_REAR_RIGHT,
} sk_role_t;

/** Modell und Gehäusefarbe eines Geräts (aus http://<ip>:1400/info) */
typedef struct {
    char model[16]; /* z. B. "S31" */
    char name[32];  /* z. B. "Beam", leer = unbekannt */
    char color[16]; /* "White", "Black" oder leer */
} sk_device_t;

/** Ein physisches Gerät eines Raums. */
typedef struct {
    char uuid[SK_UUID_LEN];
    char ip[SK_IP_LEN];
    uint8_t role;    /* sk_role_t */
    sk_device_t dev; /* vom Sonos-Task nachgetragen, sonst leer */
} sk_part_t;

/** Ein Raum (sichtbarer Player). Sub, Rear-Lautsprecher und Stereopartner sind darin enthalten. */
typedef struct {
    char uuid[SK_UUID_LEN]; /* z. B. RINCON_XXXXXXXXXXXX01400 */
    char name[SK_NAME_LEN]; /* Raumname */
    char ip[SK_IP_LEN];
    bool has_sub;      /* Heimkino mit Sub */
    bool has_surround; /* Heimkino mit Rear-Lautsprechern */
    bool offline;      /* vom Sonos-Task gesetzt: zuletzt nicht erreichbar */
    uint8_t n_parts;
    sk_part_t parts[SK_MAX_PARTS]; /* parts[0] = Hauptgerät */
} sk_player_t;

/** Eine Gruppe von Räumen. members[0] ist immer der Koordinator. */
typedef struct {
    char id[64];
    uint8_t n_members;
    uint8_t members[SK_MAX_MEMBERS]; /* Indizes in sk_topology_t.players */
} sk_group_t;

/** Alle Räume und Gruppen des Haushalts (Ergebnis von GetZoneGroupState). */
typedef struct {
    int n_players;
    sk_player_t players[SK_MAX_PLAYERS];
    int n_groups;
    sk_group_t groups[SK_MAX_GROUPS]; /* sortiert nach Name des Koordinators */
} sk_topology_t;

/** Der laufende Titel einer Gruppe. */
typedef struct {
    char title[SK_TEXT_LEN];
    char artist[SK_TEXT_LEN];
    char album[SK_TEXT_LEN];
    char station[SK_TEXT_LEN]; /* Radiosender */
    char art_url[SK_URL_LEN];  /* absolute Cover-URL oder leer */
    char uri[SK_URL_LEN];
    sk_source_t source;
    int position; /* Sekunden */
    int duration; /* Sekunden, 0 = unbekannt (Radio) */
    int number;   /* Platz in der Warteschlange (1 = erster Titel), 0 = unbekannt */
} sk_track_t;

/** Startbarer Eintrag: Sonos-Favorit, Sonos-Playlist oder Titel der Warteschlange (Item im Emulator). */
typedef enum {
    SK_ITEM_FAVORITE = 0,
    SK_ITEM_PLAYLIST,
    SK_ITEM_QUEUE,
    SK_ITEM_SPOTIFY,     /* abspielbarer Spotify-Inhalt (sk_smapi.c), id = Spotify-URI "spotify:album:…" */
    SK_ITEM_SPOTIFY_DIR, /* Spotify-Ordner zum Blättern, id = SMAPI-Kennung */
} sk_item_kind_t;

typedef struct {
    char title[SK_TEXT_LEN];
    char subtitle[SK_TEXT_LEN]; /* Interpret, Beschreibung oder "Playlist" */
    char art_url[SK_URL_LEN];
    char uri[SK_URL_LEN];
    char id[128]; /* z. B. "FV:2/12", "Q:0/3", "spotify:playlist:…" */
    uint8_t kind; /* sk_item_kind_t */
    char *meta;   /* DIDL-Metadaten zum Abspielen (malloc, darf NULL sein) */
} sk_item_t;

/** Liste von Einträgen auf dem Heap (mit sk_list_free freigeben). */
typedef struct {
    int n, cap;
    sk_item_t *items;
} sk_list_t;

/* ------------------------------------------------------------------ SOAP */

typedef enum {
    SK_SVC_AV_TRANSPORT,
    SK_SVC_RENDERING_CONTROL,
    SK_SVC_GROUP_RENDERING_CONTROL,
    SK_SVC_ZONE_GROUP_TOPOLOGY,
    SK_SVC_CONTENT_DIRECTORY,
    SK_SVC_MUSIC_SERVICES,     /* nur für Spotify (sk_smapi.c) */
    SK_SVC_DEVICE_PROPERTIES,
    SK_SVC_SYSTEM_PROPERTIES,
} sk_service_t;

typedef struct {
    const char *name;
    const char *value; /* wird beim Senden escapt */
} sk_arg_t;

/**
 * Führt eine UPnP-Aktion aus. Bei Erfolg zeigt *response auf das Antwort-XML (mit free() freigeben).
 * response darf NULL sein, wenn die Antwort nicht gebraucht wird.
 * Die Ausgabeargumente liest man mit sk_xml_text(response, "CurrentVolume", …).
 */
int sk_soap(const char *ip, sk_service_t service, const char *action, const sk_arg_t *args, int n_args,
            char **response);

/* ------------------------------------------------------------------ Suche und Topologie */

/**
 * SSDP-Suche nach Sonos-Playern auf allen Netzwerkkarten. Schreibt die gefundenen IP-Adressen nach
 * ips und liefert ihre Anzahl. on_found(anzahl, ctx) meldet jeden neuen Fund (Fortschritt fürs Startbild).
 */
int sk_discover(char ips[][SK_IP_LEN], int max, int timeout_ms, void (*on_found)(int n, void *ctx),
                void *ctx);

/** Räume und Gruppen über einen beliebigen erreichbaren Player abfragen. */
int sk_get_topology(const char *ip, sk_topology_t *topo);

/** ZoneGroupState-XML auswerten (aus der SOAP-Antwort oder einem Event). Liefert 0 oder SK_ERR_HTTP. */
int sk_parse_zone_group_state(const char *xml, sk_topology_t *topo);

/** Beschriftung einer Gruppe wie im Emulator: "Diele", "Diele + Archiv", "Diele + 2". */
void sk_group_label(const sk_topology_t *topo, int group, char *out, size_t out_len);

/** Gruppe, die den Raum uuid enthält, oder -1. */
int sk_find_group(const sk_topology_t *topo, const char *uuid);

/** Koordinator der Gruppe (NULL bei ungültigem Index). */
const sk_player_t *sk_coordinator(const sk_topology_t *topo, int group);

/* ------------------------------------------------------------------ Lesen */

int sk_get_transport(const char *ip, sk_transport_t *out);
/** Laufender Titel inkl. Cover-URL; an den Gruppenkoordinator richten. */
int sk_get_track(const char *ip, sk_track_t *out);
/**
 * Titel aus Rohdaten bauen (GetPositionInfo oder AVTransport-Event). media_md: Metadaten der Quelle
 * (Radiosender); NULL = bei Radio per GetMediaInfo nachladen. ip wird für relative Cover-URLs gebraucht.
 */
int sk_build_track(const char *ip, const char *uri, const char *track_md, const char *duration,
                   const char *rel_time, const char *media_md, sk_track_t *out);
int sk_get_group_volume(const char *ip, int *volume);
int sk_get_volume(const char *ip, int *volume);
int sk_get_group_mute(const char *ip, bool *muted);
int sk_get_play_mode(const char *ip, bool *shuffle, sk_repeat_t *repeat);
/** Sonos-Texte auswerten (aus Abfragen und Events): "PAUSED_PLAYBACK", "SHUFFLE_REPEAT_ONE" … */
sk_transport_t sk_parse_transport(const char *s);
void sk_parse_play_mode(const char *mode, bool *shuffle, sk_repeat_t *repeat);

/** Zwei Titel gelten als gleich, wenn URI, Titel und Interpret übereinstimmen (Track.key im Emulator). */
bool sk_track_same(const sk_track_t *a, const sk_track_t *b);

/** "H:MM:SS" in Sekunden (0 bei ungültigem Format). */
int sk_parse_hms(const char *s);

/**
 * Relative Cover-Pfade (/getaa?…) auf den Player beziehen. Sonos' Bild-Proxy (/image?…) liefert sonst
 * nur kleine Vorschauen (w=60): dann die Breite width anfordern.
 */
void sk_absolute_art_url(const char *ip, const char *url, int width, char *out, size_t out_len);

/**
 * Kleine Fassung (rund 300 statt 640 Pixel) eines Bilds vom Bilderdienst i.scdn.co für Listenbilder: ein Drittel bis
 * ein Viertel der Daten. false = keine bekannt (andere Adresse oder schon klein), out bleibt dann leer.
 */
bool sk_small_art_url(const char *url, char *out, size_t out_len);

/** Radiosender-URI (x-sonosapi-stream: …)? Sender lassen sich weder überspringen noch einreihen. */
bool sk_uri_is_radio(const char *uri);

/** Aktuelle Quelle der Gruppe (GetMediaInfo); beginnt mit "x-rincon-queue:" bei der Warteschlange. */
int sk_get_media_uri(const char *ip, char *out, size_t out_len);

/** Modell und Farbe eines Geräts: /info (S2), sonst Gerätebeschreibung (ohne Farbe). */
int sk_get_device_info(const char *ip, sk_device_t *out);

/* ------------------------------------------------------------------ Einträge (sk_items.c) */

/** DIDL-Lite in Einträge wandeln (an list anhängen). ip macht relative Cover-URLs absolut. */
int sk_parse_didl(const char *didl, const char *ip, sk_item_kind_t kind, int art_width, sk_list_t *list);

/** Sonos-Favoriten (FV:2): Sender, Playlists, Alben, Titel aus Musikdiensten. */
int sk_get_favorites(const char *ip, sk_list_t *out);

/** In Sonos gespeicherte Playlists (SQ:). */
int sk_get_playlists(const char *ip, sk_list_t *out);

/** Warteschlange ab Titel start (0 = erster), höchstens count Einträge. */
int sk_get_queue(const char *ip, int start, int count, sk_list_t *out);

/* ------------------------------------------------------------------ Spotify-Einträge
 * Aufbau wie SoCo bzw. die Sonos-App (spotify_item in sonos_local.py). Gespielt wird über das in
 * Sonos verknüpfte Spotify-Konto; service_id ist die Dienst-ID von Spotify bei Sonos (meist 9). */

/** Spotify-Art aus "spotify:album:…" ("album"); leer, wenn es keine abspielbare Art ist. */
const char *sk_spotify_kind(const char *spotify_uri, char *out, size_t out_len);

/** Abspielbaren Eintrag (SK_ITEM_SPOTIFY) bauen. Liefert false bei unbekannter Art. */
bool sk_spotify_item(const char *spotify_uri, const char *service_id, const char *title, const char *art_url,
                     const char *subtitle, sk_item_t *out);

/** Ausweichschreibweisen, falls Sonos den Eintrag ablehnt: k = 0, 1 (SoCo-Schema, Region EU/USA). */
bool sk_spotify_variant(const sk_item_t *item, int k, sk_item_t *out);

void sk_list_free(sk_list_t *list);
/** Eintrag anhängen (tiefe Kopie inkl. meta). */
bool sk_list_push(sk_list_t *list, const sk_item_t *item);
/** Tiefe Kopie einer Liste (dst wird vorher nicht freigegeben). */
bool sk_list_copy(sk_list_t *dst, const sk_list_t *src);
void sk_item_copy(sk_item_t *dst, const sk_item_t *src); /* tiefe Kopie; dst->meta vorher frei */
void sk_item_clear(sk_item_t *item);

/* ------------------------------------------------------------------ Schreiben
 * Achtung: Diese Funktionen verändern die Wiedergabe. Der Sonos-Task ruft sie nur auf, wenn
 * Schreibzugriffe erlaubt sind (sk_sonos_config_t.allow_write). */

int sk_play(const char *ip);
int sk_pause(const char *ip); /* fällt bei Radiostreams ohne Pause auf Stop zurück */
int sk_next(const char *ip);
int sk_previous(const char *ip);
int sk_set_volume(const char *ip, int volume);
int sk_snapshot_group_volume(const char *ip);
int sk_set_relative_group_volume(const char *ip, int delta, int *new_volume);
int sk_set_relative_volume(const char *ip, int delta, int *new_volume);
int sk_set_group_mute(const char *ip, bool mute);
int sk_set_play_mode(const char *ip, bool shuffle, sk_repeat_t repeat);

/** Player (ip) tritt der Gruppe des Koordinators bei bzw. verlässt seine Gruppe. */
int sk_join_group(const char *ip, const char *coordinator_uuid);
int sk_leave_group(const char *ip);

/** Eintrag auf der Gruppe des Koordinators abspielen. start: bei Playlists/Alben ab diesem Titel. */
int sk_play_item(const char *ip, const char *coordinator_uuid, const sk_item_t *item, int start);
/**
 * Wie sk_play_item, sucht den gewünschten Titel aber über track_key (ein Stück seiner Adresse, z. B.
 * die Spotify-Kennung) in der frisch gefüllten Warteschlange. Nötig bei „Zufall“: Sonos mischt die
 * Warteschlange beim Füllen, dann steht der Titel nicht mehr an Platz start + 1.
 */
int sk_play_item_track(const char *ip, const char *coordinator_uuid, const sk_item_t *item, int start,
                       const char *track_key);
/** Platz (ab 1) des ersten Eintrags, dessen Adresse key enthält, gezählt ab first (ab 1); 0 = keiner. */
int sk_queue_find(const sk_list_t *queue, int first, const char *key);
/**
 * Titelliste ab Titel start spielen (z. B. Spotify „Meine Songs“, das keine Playlist ist): den
 * angetippten Titel sofort, die folgenden (höchstens limit - 1) danach anhängen.
 */
int sk_play_tracks(const char *ip, const char *coordinator_uuid, const sk_list_t *items, int start, int limit);
/** Viele Einträge ans Ende der Warteschlange: in Paketen zu 16, bei Ablehnung einzeln. */
int sk_add_many_to_queue(const char *ip, const sk_item_t *items, int n);
/** Einreihen; position = gewünschte Titelnummer (0 = ans Ende). first: erhaltene Nummer oder NULL. */
int sk_add_to_queue(const char *ip, const sk_item_t *item, int position, bool as_next, int *first);
int sk_remove_from_queue(const char *ip, int number); /* Titelnummer ab 1 */
int sk_seek_track(const char *ip, int number);        /* zu Titel number (ab 1) springen */

/* ------------------------------------------------------------------ Klang */

typedef enum {
    SK_SND_BASS = 0,   /* -10 … 10 */
    SK_SND_TREBLE,     /* -10 … 10 */
    SK_SND_LOUDNESS,   /* 0/1 */
    SK_SND_NIGHT,      /* Nachtmodus 0/1 (Soundbars) */
    SK_SND_DIALOG,     /* Sprachverbesserung 0/1 */
    SK_SND_SUB_ON,     /* 0/1 */
    SK_SND_SUB_GAIN,   /* -15 … 15 */
    SK_SND_SURROUND_ON,
    SK_SND_SURROUND_LEVEL,
    SK_SND_COUNT,
} sk_sound_key_t;

typedef struct {
    int value[SK_SND_COUNT];
    uint16_t present; /* Bit k gesetzt = Gerät unterstützt Wert k */
} sk_sound_t;

/** Alle vom Raum unterstützten Klangwerte lesen. */
int sk_get_sound(const sk_player_t *player, sk_sound_t *out);
int sk_set_sound(const char *ip, sk_sound_key_t key, int value);
