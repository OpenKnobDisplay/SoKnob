/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sok_start.h – App SoKnob auf dem Gerät starten (nur ESP-IDF).
 *
 * Die Firmware SoKnob (main/main.c) und KnobOS rufen dasselbe auf: sok_before_ui() vor dem Aufbau der
 * Oberfläche, sok_start() danach (Sonos-Task). Die Haken für WLAN-Wechsel kommen aus sk_sonos_task.h
 * (sk_sonos_set_online, sk_sonos_net_grace). Die Cover dekodiert hier der JPEG-Baustein des Chips
 * (sk_jpeg.c ersetzt den Software-Dekoder).
 */
#pragma once

/** Vor ui_init: Thread-Einstellungen für den Cover-Thread. */
void sok_before_ui(void);
/** Nach dem Aufbau: Sonos-Task starten (sucht die Lautsprecher, auch ohne WLAN weiter). */
void sok_start(void);
