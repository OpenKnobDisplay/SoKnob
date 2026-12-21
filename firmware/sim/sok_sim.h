/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sok_sim.h – App SoKnob im PC-Simulator (knob_sim.h aus KnobCore).
 *
 * sok_sim_hooks() trägt Optionen (--ip, --room, --write, --demo …), Start (Sonos-Task, Spotify-Anmeldung)
 * und Demo in app ein. Produkt, Ordner und Modul setzt der Aufrufer: SoKnob allein (main.c) oder KnobOS
 * mit dem Umschalter.
 */
#pragma once

#include "knob_sim.h"

void sok_sim_hooks(knob_sim_app_t *app);
