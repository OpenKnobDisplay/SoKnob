/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_gena.h – UPnP-Events (GENA): Abos bei den Lautsprechern und Auswerten der Meldungen.
 *
 * Statt jede Sekunde nachzufragen, abonniert der Sonos-Task Dienste der Lautsprecher
 * (SUBSCRIBE mit einer Rückruf-Adresse). Sonos schickt dann sofort den Ausgangszustand und danach
 * jede Änderung als HTTP-NOTIFY an den kleinen Empfänger in sk_events.c. Hier liegt alles, was
 * ohne eigenen Server geht: Abo anlegen, verlängern, abmelden und die Meldungen zerlegen.
 * Gegenstück im Emulator: subscribe/renew/parse_notify/parse_last_change in sonos_local.py.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SK_SID_LEN 96 /* "uuid:RINCON_…_sub0000000123" */

typedef enum {
    SK_GENA_AV_TRANSPORT = 0,  /* Status, Titel, Wiedergabemodus (Koordinator) */
    SK_GENA_RENDERING,         /* Lautstärke und Klang eines Raums */
    SK_GENA_GROUP_RENDERING,   /* Gruppenlautstärke, Stumm (Koordinator) */
    SK_GENA_TOPOLOGY,          /* Gruppierung (gilt im ganzen Haushalt) */
    SK_GENA_CONTENT,           /* Favoriten geändert */
    SK_GENA_COUNT,
} sk_gena_service_t;

/** Name des Dienstes für Protokolle, z. B. "AVTransport". */
const char *sk_gena_name(sk_gena_service_t svc);

/**
 * Abo anlegen. callback: "http://<eigene IP>:<Port>/notify". Liefert 0 und die SID sowie die von
 * Sonos gewährte Laufzeit (Sekunden), sonst SK_ERR_NET/SK_ERR_HTTP.
 */
int sk_gena_subscribe(const char *ip, sk_gena_service_t svc, const char *callback, int timeout_s,
                      char sid[SK_SID_LEN], int *granted_s);

/** Abo verlängern; liefert die neue Laufzeit in *granted_s. */
int sk_gena_renew(const char *ip, sk_gena_service_t svc, const char *sid, int timeout_s, int *granted_s);

/** Abo abmelden (Fehler sind egal: Sonos lässt es sonst von selbst auslaufen). */
int sk_gena_unsubscribe(const char *ip, sk_gena_service_t svc, const char *sid);

/** "Second-600" → 600; sonst def. */
int sk_gena_timeout(const char *value, int def);

/* ------------------------------------------------------------------ Meldungen zerlegen (ohne Netz) */

typedef struct {
    bool notify;           /* Methode NOTIFY */
    char sid[SK_SID_LEN];  /* Kopfzeile SID */
    uint32_t seq;          /* Kopfzeile SEQ: 0 = Ausgangszustand direkt nach dem Abo */
    size_t content_length; /* Länge des Inhalts */
    size_t head_len;       /* Länge der Kopfzeilen inklusive Leerzeile */
} sk_gena_request_t;

/**
 * HTTP-Anfrage des Lautsprechers zerlegen. buf muss nullterminiert sein.
 * Liefert 1, wenn die Kopfzeilen vollständig sind, 0, wenn noch Daten fehlen, -1 bei Unsinn.
 */
int sk_gena_parse_request(const char *buf, size_t len, sk_gena_request_t *out);

/**
 * Eigenschaft aus einem NOTIFY-Inhalt (<e:propertyset><e:property><Name>Wert</Name>…).
 * Entities werden aufgelöst. Für LastChange (selbst XML) besser sk_gena_last_change() nehmen.
 */
bool sk_gena_prop(const char *body, const char *name, char *out, size_t out_len);

/** Inhalt von LastChange als eigenes, entpacktes XML (mit free() freigeben) oder NULL. */
char *sk_gena_last_change(const char *body);

/**
 * Variable aus LastChange (<Event><InstanceID val="0"><TransportState val="PLAYING"/>…): Wert des
 * Attributs val. Kanalabhängige Werte (Volume, Mute, Loudness) zählen nur für channel="Master".
 */
bool sk_gena_lc_val(const char *last_change, const char *name, char *out, size_t out_len);
