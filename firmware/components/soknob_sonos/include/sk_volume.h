/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_volume.h – Rechnung für die Gruppenlautstärke, gemeinsam für Sonos-Task und Anzeige.
 *
 * Gesamtwert = Mittelwert der Räume. Beim Drehen am Gesamtwert wird jeder Raum im Verhältnis zu seiner Lautstärke beim
 * Drehbeginn skaliert (nicht schrittweise, sonst sammeln sich Rundungsfehler); ein Raum auf 0 bleibt auf 0, außer
 * alle stehen auf 0. Anzeige und Task rechnen dasselbe, deshalb passen Raumwerte und Gesamtwert immer zusammen.
 */
#pragma once

#include <stdbool.h>

#include "sk_sonos.h"

typedef struct {
    int n;
    int start[SK_MAX_MEMBERS]; /* Räume beim Drehbeginn, -1 = unbekannt/nicht erreichbar */
    int want[SK_MAX_MEMBERS];  /* Räume nach dem letzten Drehen, -1 = unbekannt */
    float target;              /* Gesamtwert, ungerundet */
} sk_volume_turn_t;

/** Mittelwert der bekannten Räume (gerundet), -1 = keiner bekannt. */
int sk_volume_average(const int *rooms, int n);

/** Drehung beginnen: rooms = aktuelle Lautstärken (-1 = unbekannt). false = keine bekannt. */
bool sk_volume_begin(sk_volume_turn_t *t, const int *rooms, int n);

/** Um delta weiterdrehen; t->want neu rechnen. Kein Raum wird lauter als max. Rückgabe: angezeigter Gesamtwert. */
int sk_volume_turn(sk_volume_turn_t *t, int delta, int max);
