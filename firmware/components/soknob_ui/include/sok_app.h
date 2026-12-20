/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sok_app.h – die App SoKnob als Modul für den Kern (ui_module.h).
 *
 * Simulator und Firmware geben sie in ui_config_t.module an; ein Rahmenprogramm mit mehreren Apps
 * (HomeKnob) kann sie neben anderen Modulen einbinden.
 */
#pragma once

#include "ui_module.h"

/** Das Modul der App SoKnob. */
const ui_module_t *sok_module(void);

/** Zuletzt gewählter Raum (UUID) aus den Einstellungen, "" = keiner. Erst nach ui_init gültig. */
const char *ui_last_room(void);
