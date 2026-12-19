/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_events.h – Empfänger für Sonos-Events (events.py im Emulator).
 *
 * Ein kleiner HTTP-Server in eigenem Thread nimmt die NOTIFY-Meldungen der Lautsprecher an,
 * antwortet sofort mit 200 und reiht den Rohinhalt in eine Warteschlange. Ausgewertet wird im
 * Sonos-Task (sk_events_pop), damit der Zustand nur von einem Thread geändert wird.
 *
 * Nur BSD-Sockets und pthread: läuft gleich auf dem PC und auf dem ESP32-P4 (lwIP), ohne
 * esp_http_server.
 */
#pragma once

#include "sk_gena.h"
#include "sk_platform.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char sid[SK_SID_LEN];
    uint32_t seq;
    char *body; /* nullterminiert, mit sk_event_free freigeben; NULL, wenn zu groß */
    size_t len;
} sk_event_t;

/** Server starten (freier Port). Liefert false, wenn kein Socket geöffnet werden kann. */
bool sk_events_start(void);

/** Server anhalten, Warteschlange leeren. */
void sk_events_stop(void);

/** Port des laufenden Servers, 0 = läuft nicht. */
int sk_events_port(void);

/** Nächste empfangene Meldung holen. Liefert false, wenn keine wartet. */
bool sk_events_pop(sk_event_t *out);

void sk_event_free(sk_event_t *ev);

/** Eigene IP auf dem Weg zu remote_ip (für die Rückruf-Adresse). Liefert false ohne Route. */
bool sk_route_ip(const char *remote_ip, char out[SK_IP_LEN]);
