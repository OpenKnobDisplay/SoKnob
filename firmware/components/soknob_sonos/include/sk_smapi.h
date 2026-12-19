/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_smapi.h – Spotify über die Musikdienst-Schnittstelle von Sonos (SMAPI). Entspricht smapi.py.
 *
 * Dieselbe Schnittstelle nutzt die Sonos-App, um in Spotify zu blättern. Es wird KEINE
 * Spotify-Web-API verwendet, sondern das in Sonos verknüpfte Konto: SOAP per HTTPS an den Server,
 * den der Lautsprecher für Spotify nennt (ListAvailableServices).
 *
 * Inoffiziell: Sonos dokumentiert SMAPI nur für Anbieter von Musikdiensten, nicht für
 * Fernbedienungen. Die Schnittstelle kann sich ändern oder gesperrt werden.
 *
 * Anmeldung (einmalig): getAppLink liefert einen Link; der Nutzer meldet sich damit im Browser bei
 * Spotify an, während getDeviceAuthToken alle 5 s nachfragt. Das Ergebnis (Token und privater
 * Schlüssel) speichert die Plattform über sk_smapi_set_store(): im Simulator eine Datei, auf dem
 * Gerät der NVS. Läuft der Token ab, liefert der Server einen neuen mit (TokenRefreshRequired).
 *
 * Alle Funktionen außer den Auswertungen blockieren (Netzwerk) und laufen im Spotify-Thread
 * (sk_spotify.h).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "sk_sonos.h"

#define SK_SMAPI_NOT_LINKED (-10) /* kein Token gespeichert */
#define SK_SMAPI_NO_SERVICE (-11) /* Spotify ist in diesem System nicht verfügbar */
#define SK_SMAPI_FAULT      (-12) /* SOAP-Fehler des Servers, Text in sk_smapi_t.error */
#define SK_SMAPI_WAIT       1     /* Anmeldung noch nicht abgeschlossen */

#define SK_SMAPI_TOKEN_LEN 2048

/** Token-Speicher der Plattform. key: "<Dienst-ID>#<Haushalt>" wie in smapi_tokens.json. */
typedef bool (*sk_token_load_fn)(const char *key, char *token, size_t token_len, char *pkey, size_t pkey_len);
typedef void (*sk_token_save_fn)(const char *key, const char *token, const char *pkey);

/** Speicherfunktionen setzen (einmal beim Start, vor sk_sonos_start). Ohne sie gibt es kein Spotify. */
void sk_smapi_set_store(sk_token_load_fn load, sk_token_save_fn save);

typedef struct {
    char id[12];   /* Spotify: "9" */
    char name[32];
    char uri[192]; /* SecureUri des SMAPI-Servers */
    char auth[24]; /* "AppLink", "DeviceLink" … */
} sk_smapi_service_t;

typedef struct {
    char ip[SK_IP_LEN];
    sk_smapi_service_t svc;
    char household[80];
    char device[80];
    char key[100]; /* Schlüssel im Token-Speicher */
    char token[SK_SMAPI_TOKEN_LEN];
    char pkey[SK_SMAPI_TOKEN_LEN];
    char error[96]; /* letzter Serverfehler, z. B. "Client.NOT_LINKED_RETRY" */
} sk_smapi_t;

typedef struct {
    char reg_url[512]; /* im Browser öffnen bzw. als QR-Code zeigen */
    char link_code[64];
    char link_device[128];
} sk_smapi_link_t;

/** Dienst suchen (über den Lautsprecher ip), Haushalt und Gerätekennung lesen, Token laden. */
int sk_smapi_init(sk_smapi_t *s, const char *ip, const char *name);

bool sk_smapi_linked(const sk_smapi_t *s);

/** Anmeldelink anfordern. */
int sk_smapi_begin_link(sk_smapi_t *s, sk_smapi_link_t *link);

/** Einmal nachfragen: 0 = angemeldet (Token gespeichert), SK_SMAPI_WAIT = noch nicht, sonst Fehler. */
int sk_smapi_poll_link(sk_smapi_t *s, const sk_smapi_link_t *link);

/**
 * Inhalt einer Ebene (getMetadata) an out anhängen. Abspielbare Spotify-Inhalte werden zu
 * SK_ITEM_SPOTIFY, Ordner zu SK_ITEM_SPOTIFY_DIR. *total: Gesamtzahl laut Server.
 */
int sk_smapi_browse(sk_smapi_t *s, const char *id, int index, int count, sk_list_t *out, int *total);

/* ------------------------------------------------------------------ Auswertung (ohne Netz, getestet) */

/** Dienst name (ohne Groß-/Kleinschreibung) aus der AvailableServiceDescriptorList suchen. */
bool sk_smapi_parse_service(const char *descriptors, const char *name, sk_smapi_service_t *out);

/** Einträge aus einer getMetadata-/search-Antwort; service_id für abspielbare Spotify-Einträge. */
int sk_smapi_parse_entries(const char *xml, const char *service_id, sk_list_t *out, int *total);

/** faultcode und faultstring einer SOAP-Fehlerantwort (leer, wenn keiner). */
void sk_smapi_fault(const char *xml, char *code, size_t code_len, char *msg, size_t msg_len);

/**
 * SOAP-Umschlag für eine SMAPI-Methode (malloc). token NULL = ohne Anmeldung (getAppLink,
 * getDeviceAuthToken). args: Name/Wert-Paare, werden escapt.
 */
char *sk_smapi_envelope(const char *method, const sk_arg_t *args, int n_args, const char *device,
                        const char *household, const char *token, const char *pkey);
