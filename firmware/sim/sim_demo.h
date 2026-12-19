/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sim_demo.h – Demo-Modus des Simulators (--demo): erfundene Räume, Titel und Cover für Bildschirmfotos
 * der Dokumentation. Kein Netz, kein Sonos; der Sonos-Task läuft nicht.
 */
#pragma once

/** Ordner mit den Demo-Covern (firmware/sim/demo, beim Bauen eingetragen). */
#ifndef SOKNOB_DEMO_DIR
#define SOKNOB_DEMO_DIR "."
#endif

/** Zustand und Listen veröffentlichen (nach ui_init). */
void sim_demo_start(void);

/** Einstellungen für ui_config_t.settings_read: Demo-Werte (u. a. „Zuletzt“), danach der Inhalt von
 *  extra_path, falls angegeben (spätere Zeilen gewinnen, z. B. design=0 für Klassisch). */
void sim_demo_settings_extra(const char *extra_path);
char *sim_demo_settings_read(void);
