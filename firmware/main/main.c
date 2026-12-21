/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * main.c – Einstieg der Firmware SoKnob auf dem ESP32-P4.
 *
 * ESP-IDF ruft app_main() auf, sobald FreeRTOS läuft (wie if __name__ == "__main__" in Python). Den
 * allgemeinen Ablauf (Display, Oberfläche, Drehring, WLAN, Update …) übernimmt KnobCore (knob_start im
 * Board). Hier steht nur, was die App SoKnob braucht: ihr Modul und ihr Start (sok_start.h, auch für KnobOS).
 */
#include "esp_app_desc.h"
#include "knob_main.h"
#include "sk_http.h"
#include "sk_ota.h"
#include "sk_sonos_task.h"
#include "sok_app.h"
#include "sok_start.h"

void app_main(void)
{
    sk_http_set_version(esp_app_get_description()->version); /* Kennung „SoKnob/<version>“ für alle Anfragen */
    sk_ota_set_user_agent(sk_http_user_agent());               /* auch für Updates */
    const knob_app_t app = {
        .product = "SoKnob",
        .hostname = "soknob",               /* soknob-<MAC> im Router */
        .module = sok_module(),             /* Inhalt: die App SoKnob */
        .before_ui = sok_before_ui,
        .start = sok_start,
        .net_online = sk_sonos_set_online,  /* ohne IP wartet die Lautsprechersuche */
        .roam_grace = sk_sonos_net_grace,   /* Wechsel des Access Points: kurz keine Fehlermeldung */
    };
    knob_start(&app);
}
