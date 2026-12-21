/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * main.c – SoKnob-PC-Simulator.
 *
 * Fenster, Maus, Ring-Ersatz, Bildschirmfotos und Testabläufe liefert KnobCore (knob_sim.h). Was SoKnob
 * dazu braucht (Sonos-Task, Optionen, Spotify-Anmeldung, Demo), steht in sok_sim.c, auch für KnobOS.
 * Alles andere (components/soknob_*) ist derselbe Code wie auf dem Gerät.
 */
#include "knob_sim.h"
#include "sk_http.h"
#include "sok_app.h"
#include "sok_sim.h"

int main(int argc, char **argv)
{
    sk_http_set_version(SOKNOB_VERSION); /* Kennung „SoKnob/<version>“ für alle Anfragen */
    knob_sim_app_t app = {
        .product = "SoKnob",
        .config_dir = "soknob",
        .module = sok_module(),
    };
    sok_sim_hooks(&app);
    return knob_sim_run(argc, argv, &app);
}
