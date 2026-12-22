/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_http.h – kleiner HTTP/1.1-Client auf Sockets, dazu HTTPS-GET über die Plattform.
 *
 * Im Heimnetz (SOAP an Port 1400, /info, Cover über /getaa) genügt unverschlüsseltes HTTP; das
 * erledigt der eigene, schlanke Client. Spotify-Connect-Cover gibt es aber nur per HTTPS
 * (i.scdn.co). Dafür nutzt sk_http_request() bei https://-Adressen sk_https_get(): auf dem PC
 * libcurl, auf dem ESP32-P4 esp_http_client mit dem Zertifikatspaket von ESP-IDF.
 */
#pragma once

#include <stddef.h>

#define SK_ERR_NET  (-1) /* Verbindung/Netzwerk gescheitert (Gerät aus, falsche IP, Zeitüberschreitung) */
#define SK_ERR_HTTP (-2) /* Antwort kam, aber mit HTTP-Fehler oder kaputt */

typedef struct {
    int status;  /* HTTP-Status, z. B. 200 */
    char *body;  /* Inhalt, mit Nullbyte abgeschlossen; mit sk_http_free freigeben */
    size_t len;  /* Länge ohne Nullbyte */
} sk_http_resp_t;

/**
 * Führt eine Anfrage aus. headers: zusätzliche Kopfzeilen, jede mit "\r\n" abgeschlossen (oder NULL).
 * Liefert 0, wenn eine Antwort kam (Status in resp->status), sonst SK_ERR_NET / SK_ERR_HTTP.
 * Folgt bei GET bis zu drei Weiterleitungen.
 */
int sk_http_request(const char *method, const char *url, const char *headers, const char *body,
                    size_t body_len, int timeout_ms, size_t max_len, sk_http_resp_t *resp);

void sk_http_free(sk_http_resp_t *resp);

/**
 * Kennung (User-Agent) aller Anfragen: „SoKnob/<version> (+https://github.com/OpenKnobDisplay/SoKnob)“, ohne
 * Vorgabe nur „SoKnob (+…)“. Einmal beim Start setzen, bevor Tasks Anfragen stellen.
 */
void sk_http_set_version(const char *version);
const char *sk_http_user_agent(void);

/**
 * Anfrage ohne Inhalt, bei der nur Status und Kopfzeilen zählen (UPnP-Abos: SUBSCRIBE liefert die
 * SID im Kopf). head bekommt die Kopfzeilen der Antwort, Zeilen mit "\r\n" getrennt.
 */
int sk_http_head_request(const char *method, const char *url, const char *headers, int timeout_ms,
                         int *status, char *head, size_t head_len);

/** Wert der Kopfzeile name (Groß-/Kleinschreibung egal) aus head nach out; NULL, wenn sie fehlt. */
const char *sk_http_header(const char *head, const char *name, char *out, size_t out_len);

/**
 * HTTPS-GET mit Zertifikatsprüfung (plattformabhängig: sk_https_curl.c / sk_https_esp.c).
 * Folgt Weiterleitungen. Rückgabe wie sk_http_request(); ohne TLS-Unterstützung SK_ERR_HTTP.
 */
int sk_https_get(const char *url, int timeout_ms, size_t max_len, sk_http_resp_t *resp);

/**
 * Beliebige HTTPS-Anfrage (z. B. POST mit SOAP an die Musikdienst-Server von Sonos, sk_smapi.c).
 * headers wie bei sk_http_request ("Name: Wert\r\n" je Zeile). Auch bei HTTP-Fehlern wie 500 kommt
 * der Inhalt zurück (SOAP-Fehler stehen darin); Rückgabe 0, sobald eine Antwort kam.
 */
int sk_https_request(const char *method, const char *url, const char *headers, const char *body,
                     size_t body_len, int timeout_ms, size_t max_len, sk_http_resp_t *resp);
