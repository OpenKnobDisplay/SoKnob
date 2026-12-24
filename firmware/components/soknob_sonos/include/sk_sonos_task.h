/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_sonos_task.h – der Sonos-Task (entspricht backend.py).
 *
 * Ein eigener Thread spricht mit dem Sonos-System. Die Oberfläche greift nie selbst aufs Netz zu:
 *
 *   Oberfläche ──sk_sonos_send(Kommando)──▶ Sonos-Task ──SOAP──▶ Lautsprecher
 *   Oberfläche ◀──sk_sonos_get_state(Kopie)── Sonos-Task
 *   Oberfläche ◀──sk_sonos_get_list(Kopie)─── Favoriten, Playlists, Warteschlange
 *
 * So blockiert ein langsamer oder ausgeschalteter Lautsprecher nie die Anzeige.
 *
 * Schutz vor ungewollten Änderungen: Ohne allow_write führt der Task keine schreibenden Befehle aus
 * (Lautstärke, Wiedergabe, Warteschlange, Gruppen, Klang) und meldet das stattdessen als Hinweis.
 */
#pragma once

#include "sk_sonos.h"

#define SK_MSG_LEN 96

typedef enum {
    SK_STATUS_DISCOVERING = 0, /* Suche läuft */
    SK_STATUS_READY,           /* verbunden, Zustand wird laufend aktualisiert */
    SK_STATUS_ERROR,           /* nichts gefunden / Verbindung verloren; neuer Versuch alle 5 s */
} sk_status_t;

typedef enum {
    SK_LINK_NONE = 0,
    SK_LINK_EVENTS, /* Sonos meldet Änderungen (UPnP-Events), selten abfragen */
    SK_LINK_POLL,   /* jede Sekunde abfragen */
} sk_link_t;

/** Kompletter Zustand, wie ihn die Oberfläche sieht (SonosState im Emulator). */
#define SK_ACTIVITY_MS 60000 /* Standby: so oft prüfen, ob im eigenen Raum Musik läuft */

typedef struct {
    uint32_t seq; /* steigt bei jeder Änderung */
    sk_status_t status;
    char message[SK_MSG_LEN]; /* deutscher Quelltext, z. B. "Suche Lautsprecher …"; Anzeige mit TR() */
    int found;                /* beim Start: gefundene Lautsprecher; danach alle Geräte inkl. Sub/Rears */

    sk_topology_t topo;          /* players[].offline und parts[].dev trägt der Task nach */
    int group;                   /* gesteuerte Gruppe (Index in topo.groups), -1 = keine */
    char room_uuid[SK_UUID_LEN]; /* gewählter Raum */

    sk_transport_t transport;
    sk_track_t track;
    uint32_t track_time_ms; /* sk_now_ms(), zu dem track.position galt */
    int volume;             /* Gruppenlautstärke, -1 = unbekannt */
    int member_volumes[SK_MAX_MEMBERS]; /* je Raum der Gruppe (Reihenfolge wie members), -1 = unbekannt */
    bool muted;
    bool shuffle;
    sk_repeat_t repeat;

    bool from_queue;                /* spielt die Gruppe aus der Warteschlange? */
    bool has_next, has_prev;
    sk_item_t next_item, prev_item; /* Nachbartitel der Warteschlange (ohne meta) */

    char sound_uuid[SK_UUID_LEN]; /* Raum, dessen Klangwerte geladen sind */
    bool sound_loaded;            /* false = lädt noch */
    sk_sound_t sound;

    bool sleeping;
    bool room_playing; /* im Standby: spielt der gewählte Raum (geprüft jede SK_ACTIVITY_MS) */
    uint32_t activity_seq; /* steigt nach jeder Prüfung */
    sk_link_t link;
    bool write_enabled;
    int max_volume;
    uint32_t toast_seq; /* steigt bei jedem neuen Hinweis */
    uint32_t unsent_seq; /* ändert sich, wenn Eingaben nach dem Wecken mangels Netz verfallen sind */
    char toast[SK_MSG_LEN];
} sk_sonos_state_t;

typedef enum {
    SK_LIST_FAVORITES = 0,
    SK_LIST_PLAYLISTS,
    SK_LIST_QUEUE,
    SK_LIST_COUNT,
} sk_list_id_t;

typedef enum {
    SK_CMD_VOLUME,        /* value: Änderung der Gruppenlautstärke (relativ) */
    SK_CMD_MEMBER_VOLUME, /* uuid, value: Änderung eines Raums der Gruppe */
    SK_CMD_PLAY_PAUSE,    /* umschalten */
    SK_CMD_NEXT,
    SK_CMD_PREVIOUS,
    SK_CMD_MUTE,          /* value: 0 umschalten, 1 stumm, -1 Ton an */
    SK_CMD_PLAY_MODE,     /* value: Zufall 0/1, value2: sk_repeat_t */
    SK_CMD_SET_ROOM,      /* uuid: anderen Raum steuern (nur lesend, immer erlaubt) */
    SK_CMD_LOAD_MUSIC,    /* Favoriten und Playlists laden */
    SK_CMD_PLAY_ITEM,     /* item (übernommen), value: ab Titel (0 = erster), track: gesuchter Titel */
    SK_CMD_PLAY_TRACKS,   /* list (übernommen), value: ab Titel – Titelliste ohne Playlist (Spotify „Meine Songs“) */
    SK_CMD_LOAD_QUEUE,
    SK_CMD_QUEUE_JUMP,    /* value: Titelnummer ab 1 */
    SK_CMD_ENQUEUE,       /* item (übernommen), value: 1 = als Nächstes */
    SK_CMD_QUEUE_REMOVE,  /* value: Titelnummer ab 1 */
    SK_CMD_SET_GROUP,     /* uuids (übernommen), value: Anzahl – genau diese Räume in die Gruppe */
    SK_CMD_LOAD_SOUND,    /* uuid */
    SK_CMD_SET_SOUND,     /* uuid, value: sk_sound_key_t, value2: Wert */
    SK_CMD_SLEEP,         /* Schlafmodus: keine Abfragen mehr */
    SK_CMD_WAKE,
} sk_cmd_type_t;

typedef struct {
    sk_cmd_type_t type;
    int value, value2;
    char uuid[SK_UUID_LEN];
    sk_item_t *item;            /* malloc; der Task gibt ihn frei (sk_item_clear + free) */
    char (*uuids)[SK_UUID_LEN]; /* malloc; der Task gibt ihn frei */
    sk_list_t *list;            /* malloc; der Task gibt sie frei (sk_list_free + free) */
    char track[48];             /* PLAY_ITEM: Stück der Adresse des Titels (Spotify-Kennung), leer = nach Platz */
} sk_cmd_t;

typedef struct {
    const char *ip_hint;    /* optional: bekannte IP; wird vor der SSDP-Suche direkt gefragt (schneller Start) */
    /* optional: Lautsprecher, der gerade geantwortet hat – zum Merken als ip_hint fürs nächste Mal.
     * Aus dem Sonos-Task, nur bei Änderung. */
    void (*save_hint)(const char *ip);
    const char *start_room; /* optional: Raumname oder UUID, der zuerst gesteuert wird */
    bool allow_write;       /* false = nur lesen (Standard für Tests) */
    int max_volume;         /* harte Obergrenze 1–100 (0 = 100): kein Raum wird lauter gestellt, auch
                               nicht über die Einstellung „Maximallautstärke“ */
    bool no_events;         /* true = keine UPnP-Events, nur jede Sekunde abfragen */
} sk_sonos_config_t;

/** Startet den Task. Liefert false, wenn der Thread nicht startet. */
bool sk_sonos_start(const sk_sonos_config_t *cfg);

/** Hält den Task an und wartet auf sein Ende. */
void sk_sonos_stop(void);

/** Kommando einreihen (nicht blockierend). Liefert false, wenn die Warteschlange voll ist; dann
 *  gibt der Aufrufer item/uuids selbst frei. */
bool sk_sonos_send(const sk_cmd_t *cmd);

/** Kopiert den Zustand nach out, wenn er neuer als last_seq ist. Liefert dann true. */
bool sk_sonos_get_state(sk_sonos_state_t *out, uint32_t last_seq);

/**
 * Kopiert eine Liste (tief), wenn sie neuer als *seq ist: out wird vorher freigegeben, *seq aktualisiert.
 * *loaded = false heißt „lädt noch“ (out ist dann leer). Liefert true bei Änderung.
 */
bool sk_sonos_get_list(sk_list_id_t id, sk_list_t *out, uint32_t *seq, bool *loaded);

/** Höchstlautstärke zur Laufzeit ändern (Einstellung); höchstens bis zur Obergrenze aus
 *  sk_sonos_config_t.max_volume. Wirkt auch im laufenden Task. */
void sk_sonos_set_max_volume(int max_volume);
/** Gültige Höchstlautstärke: Einstellung, begrenzt durch die Obergrenze der Konfiguration. */
int sk_sonos_max_volume(void);

/** Netz ist für ms absichtlich kurz weg (WLAN wechselt den Access Point): Netzfehler wechseln in dieser
 *  Zeit nicht den Raum, es wird gleich erneut gefragt. Aus beliebigem Thread. */
void sk_sonos_net_grace(uint32_t ms);

/** WLAN verbunden (true) oder weg (false). Ohne Netz sucht der Task nicht, sondern zeigt „Verbinde mit
 *  WLAN …“ und sucht sofort, sobald es wieder da ist. Vorgabe: verbunden (Simulator). Aus beliebigem Thread. */
void sk_sonos_set_online(bool up);

/**
 * Nur Demo-Modus des Simulators (Bildschirmfotos für die Doku): Zustand bzw. Liste veröffentlichen, ohne
 * dass der Task läuft. Spricht kein Netz an; Befehle der Oberfläche bleiben unbearbeitet liegen.
 * sk_sonos_demo_list übernimmt die Liste (sie ist danach leer).
 */
void sk_sonos_demo_state(const sk_sonos_state_t *st);
void sk_sonos_demo_list(sk_list_id_t id, sk_list_t *list);

/** Texte für Protokoll und Anzeige */
const char *sk_transport_name(sk_transport_t t);
const char *sk_source_name(sk_source_t s);
