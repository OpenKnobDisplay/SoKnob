/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** sim_tokens.h – Token-Speicher für Spotify im Simulator (JSON-Datei wie smapi_tokens.json). */
#pragma once

/** Datei festlegen und als Speicher für sk_smapi anmelden (vor sk_sonos_start). */
void sim_tokens_init(const char *path);
