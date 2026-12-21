/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sok_start.h – App SoKnob auf dem Gerät starten (nur ESP-IDF).
 *
 * Die Firmware SoKnob (main/main.c) und KnobOS nutzen dasselbe: sok_knob_app() beschreibt die App für
 * knob_start() (Modul, Start, Haken für WLAN-Wechsel). KnobOS ruft das für jede App seiner App-Liste auf
 * und verteilt die Haken an alle. Die Cover dekodiert hier der JPEG-Baustein des Chips (sk_jpeg.c ersetzt
 * den Software-Dekoder).
 */
#pragma once

#include "knob_main.h"

/** Die App SoKnob für knob_start(): Name, Modul, sok_before_ui, sok_start und die WLAN-Haken des
 *  Sonos-Tasks. hostname bleibt leer, den legt die Firmware fest. */
const knob_app_t *sok_knob_app(void);

/** Vor ui_init: Thread-Einstellungen für den Cover-Thread. */
void sok_before_ui(void);
/** Nach dem Aufbau: Sonos-Task starten (sucht die Lautsprecher, auch ohne WLAN weiter). */
void sok_start(void);
