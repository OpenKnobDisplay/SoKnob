/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * main.c – SoKnob-PC-Simulator.
 *
 * Fenster, Maus, Ring-Ersatz, Bildschirmfotos und Testabläufe liefert KnobCore (knob_sim.h). Hier steht
 * nur, was SoKnob dazu braucht: der Sonos-Task mit seinen Optionen, die Spotify-Anmeldung und die Demo.
 * Alles andere (components/soknob_*) ist derselbe Code wie auf dem Gerät.
 */
#include "knob_sim.h"
#include "sok_app.h"
#include "sk_http.h"
#include "sk_sonos_task.h"
#include "sim_demo.h"
#include "sim_tokens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static sk_sonos_config_t s_sonos;
static const char *s_tokens, *s_demo_extra;
static bool s_demo;

static int app_arg(int argc, char **argv, int i)
{
    const char *a = argv[i];
    bool val = i + 1 < argc;
    if (!strcmp(a, "--ip") && val) s_sonos.ip_hint = argv[i + 1];
    else if (!strcmp(a, "--room") && val) s_sonos.start_room = argv[i + 1];
    else if (!strcmp(a, "--max-volume") && val) s_sonos.max_volume = atoi(argv[i + 1]);
    else if (!strcmp(a, "--smapi-tokens") && val) s_tokens = argv[i + 1];
    else if (!strcmp(a, "--write")) return s_sonos.allow_write = true, 1;
    else if (!strcmp(a, "--no-events")) return s_sonos.no_events = true, 1;
    else if (!strcmp(a, "--demo")) return s_demo = true, 1;
    else if (!strcmp(a, "--settings") && val) return s_demo_extra = argv[i + 1], 0; /* auch für den Rahmen */
    else return 0;
    return 2;
}

static void app_usage(void)
{
    puts("Steuert das echte Sonos-System im Heimnetz.\n"
         "  --ip IP                        Lautsprecher-IP, falls die Suche nichts findet\n"
         "  --room NAME                    diesen Raum zuerst steuern\n"
         "  --write                        Befehle wirklich senden (Lautstärke, Wiedergabe …)\n"
         "  --no-events                    keine Sonos-Events, nur jede Sekunde abfragen\n"
         "                                 Ohne diese Option wird nur gelesen.\n"
         "  --max-volume N                 nie lauter als N stellen (Standard 100)\n"
         "  --demo                         erfundene Räume, Titel und Cover (Bildschirmfotos für die Doku);\n"
         "                                 kein Sonos, --settings DATEI ergänzt die Demo-Einstellungen\n"
         "  --smapi-tokens DATEI           Spotify-Anmeldung (Standard ~/.config/soknob/smapi_tokens.json;\n"
         "                                 dasselbe Format wie smapi_tokens.json des Emulators)");
}

static void app_start(const char *dir)
{
    /* --max-volume ist eine harte Obergrenze im Sonos-Kern; die Einstellung kann sie nur senken */
    printf("Schreibzugriff: %s\n", s_sonos.allow_write ? "AN – Befehle gehen an die Lautsprecher"
                                                       : "aus (nur lesen, Start mit --write zum Steuern)");
    if (s_demo) { /* erfundene Daten, kein Netz, keine echten Einstellungen (sim_demo.c) */
        printf("Demo-Modus: erfundene Räume und Titel, kein Sonos\n");
        sim_demo_settings_extra(s_demo_extra); /* Zustand erst nach ui_init (sonst übersieht ihn die Oberfläche) */
        return;
    }
    static char tokens_buf[512];
    if (!s_tokens) {
        snprintf(tokens_buf, sizeof tokens_buf, "%s/smapi_tokens.json", dir);
        s_tokens = tokens_buf;
    }
    sim_tokens_init(s_tokens); /* vor dem Start: der Spotify-Thread liest den Token */
    sk_sonos_start(&s_sonos);
    atexit(sk_sonos_stop); /* beim Schließen Event-Abos abmelden, statt sie auslaufen zu lassen */
}

static void app_config(ui_config_t *cfg)
{
    if (!s_demo) return;
    cfg->settings_path = NULL; /* nur lesen: Demo-Einstellungen, --settings DATEI ergänzt sie */
    cfg->settings_read = sim_demo_settings_read;
}

static void app_after_ui(void)
{
    if (s_demo) sim_demo_start();
}

int main(int argc, char **argv)
{
    sk_http_set_version(SOKNOB_VERSION); /* Kennung „SoKnob/<version>“ für alle Anfragen */
    const knob_sim_app_t app = {
        .product = "SoKnob",
        .config_dir = "soknob",
        .module = sok_module(),
        .arg = app_arg,
        .usage = app_usage,
        .start = app_start,
        .config = app_config,
        .after_ui = app_after_ui,
    };
    return knob_sim_run(argc, argv, &app);
}
