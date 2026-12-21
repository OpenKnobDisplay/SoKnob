/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sok_start.c – App SoKnob auf dem Gerät starten (sok_start.h).
 */
#include "esp_app_desc.h"
#include "esp_log.h"
#include "knob_main.h"
#include "sk_http.h"
#include "sk_settings.h"
#include "sk_smapi.h"
#include "sk_sonos_task.h"
#include "sok_app.h"
#include "sok_start.h"

#include <stdbool.h>

static const char *TAG = "soknob";

/* Prioritäten (FreeRTOS, höher = wichtiger): LVGL-Task 6, LVGL-Zeichenthreads 3 (LV_DRAW_THREAD_PRIO).
 * Die Cover-Verarbeitung (Dekodieren, Glas rechnen) liegt darunter, sonst verdrängt sie beim
 * Titelwechsel genau dann das Zeichnen, wenn die Animation läuft. Der Sonos-Kern bleibt darüber
 * (wenig Rechenzeit, soll schnell auf Netz und Events reagieren). */
#define PRIO_COVER 2
#define PRIO_SONOS 5

/* Vor dem Aufbau der Oberfläche: ui_init startet über das Modul den Cover-Thread */
void sok_before_ui(void)
{
    sk_http_set_version(esp_app_get_description()->version); /* Kennung „SoKnob/<Version der Firmware>“ */
    knob_threads_in_psram("cover", PRIO_COVER);
}

/* Sonos-Task: sucht die Lautsprecher (SSDP), abonniert Events und hält den Zustand, den die
 * Oberfläche im Takt abholt. Ohne WLAN sucht er einfach weiter. */
void sok_start(void)
{
#ifdef CONFIG_SOKNOB_SONOS_WRITE /* ausgeschaltete bool-Optionen fehlen in sdkconfig.h ganz */
    const bool allow_write = true;
#else
    const bool allow_write = false;
#endif
    /* Zuletzt antwortender Lautsprecher: direkt fragen statt 2,5 s SSDP-Suche (schneller Start) */
    static char spk_hint[16];
    if (!sk_hint_speaker_load(spk_hint, sizeof spk_hint)) spk_hint[0] = 0;
    const sk_sonos_config_t sonos = {
        .ip_hint = spk_hint[0] ? spk_hint : NULL,
        .save_hint = sk_hint_speaker_save,
        .allow_write = allow_write,
        .max_volume = CONFIG_SOKNOB_MAX_VOLUME,
        /* zuletzt gewählter Raum (Einstellungen); sonst der aus menuconfig, sonst der erste */
        .start_room = ui_last_room()[0]           ? ui_last_room()
                      : CONFIG_SOKNOB_START_ROOM[0] ? CONFIG_SOKNOB_START_ROOM
                                                     : NULL,
    };
    ESP_LOGI(TAG, "Schreibzugriff: %s, Höchstlautstärke %d", sonos.allow_write ? "AN" : "aus (nur lesen)",
             sonos.max_volume);
    sk_smapi_set_store(sk_tokens_load, sk_tokens_save); /* Spotify-Anmeldung im NVS (sk_settings.c im Board) */
    knob_threads_in_psram("sonos", PRIO_SONOS);       /* Sonos-Task samt Events und Spotify */
    if (!sk_sonos_start(&sonos)) {
        ESP_LOGE(TAG, "Sonos-Task startet nicht");
    }
}

const knob_app_t *sok_knob_app(void)
{
    static knob_app_t app = {
        .product = "SoKnob",
        .before_ui = sok_before_ui,
        .start = sok_start,
        .net_online = sk_sonos_set_online, /* ohne IP wartet die Lautsprechersuche */
        .roam_grace = sk_sonos_net_grace,  /* Wechsel des Access Points: kurz keine Fehlermeldung */
    };
    app.module = sok_module();
    return &app;
}
