/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_spotify.h – Spotify-Thread (SpotifyBrowser in smapi.py).
 *
 * Ein eigener Thread lädt Spotify-Ebenen über SMAPI (sk_smapi.h) und führt die Anmeldung durch.
 * Die Anfragen gehen ins Internet und dauern spürbar; im Sonos-Task würden sie Lautstärke und
 * Anzeige aufhalten.
 *
 *   Oberfläche ──sk_spotify_browse(Ebene)──▶ Spotify-Thread ──HTTPS──▶ SMAPI-Server
 *   Oberfläche ◀──sk_spotify_get_level(Kopie)── Zwischenspeicher der letzten Ebenen
 *
 * Abgespielt wird nicht hier, sondern wie jeder Eintrag über den Sonos-Task (SK_CMD_PLAY_ITEM).
 * Der Sonos-Task startet den Thread und nennt ihm den Lautsprecher (sk_spotify_set_ip).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sk_sonos.h"

#define SK_SP_ROOT "__root__" /* Startebene (feste Liste, ohne Netz) */
#define SK_SP_LEVEL_LEN 160

typedef enum {
    SK_SP_UNKNOWN = 0, /* noch nicht geprüft */
    SK_SP_UNAVAILABLE, /* kein Spotify im Sonos-System oder kein Token-Speicher */
    SK_SP_UNLINKED,    /* Spotify da, aber nicht angemeldet */
    SK_SP_LINKED,
} sk_sp_status_t;

typedef struct {
    uint32_t seq;          /* steigt bei jeder Änderung */
    uint8_t status;        /* sk_sp_status_t */
    bool linking;          /* Anmeldung läuft: link_url zeigen */
    char link_url[512];
    char link_code[64];
    uint32_t level_seq;    /* steigt, wenn eine Ebene fertig geladen ist */
    uint32_t error_seq;    /* steigt bei jedem Fehler */
    char error[96];
} sk_spotify_state_t;

bool sk_spotify_start(void);
void sk_spotify_stop(void);

/** Lautsprecher, über den Dienst und Haushalt gelesen werden; beim ersten Mal wird geprüft. */
void sk_spotify_set_ip(const char *ip);

/** Ebene laden (falls nicht schon im Zwischenspeicher). force: neu laden. */
void sk_spotify_browse(const char *level, bool force);

/** Anmeldung beginnen (start) bzw. abbrechen. */
void sk_spotify_link(bool start);

bool sk_spotify_get_state(sk_spotify_state_t *out, uint32_t last_seq);

/**
 * Kopie der Ebene aus dem Zwischenspeicher nach out (out wird vorher freigegeben).
 * Liefert true, wenn sie geladen ist; *failed = true, wenn das Laden scheiterte.
 */
bool sk_spotify_get_level(const char *level, sk_list_t *out, bool *failed);

/** Startebene: eigene Musik, dann Entdecken (ROOT_LEVELS in smapi.py). */
int sk_spotify_root(sk_list_t *out);
