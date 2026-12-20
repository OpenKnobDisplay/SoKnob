/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/* sk_pm.c – Prozessortakt im Standby senken, siehe sk_pm.h.
 *
 * esp_pm_configure() legt Höchst- und Mindesttakt fest. Im Betrieb sind beide der volle Takt (wie ohne
 * Power-Management), im Standby mit schlafendem Panel beide SK_PM_LOW_MHZ (Quarztakt, 40 MHz).
 * Automatischer Light-Sleep bleibt aus: Der Bilddatenstrom liest weiter aus dem PSRAM. */
#include "sk_pm.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"

#if CONFIG_PM_ENABLE && CONFIG_SOKNOB_PM_STANDBY
#include "esp_pm.h"
#define SK_PM_ON 1
#else
#define SK_PM_ON 0
#endif

#define SK_PM_LOW_MHZ 40 /* Quarztakt: niedrigster Wert ohne Teiler */

static const char *TAG = "sk_pm";

#if SK_PM_ON
static SemaphoreHandle_t s_lock; /* Aufrufe kommen aus dem LVGL- und dem Helligkeits-Task */
static bool s_saving, s_panel_asleep, s_low;

static void configure(bool low)
{
    int mhz = low ? SK_PM_LOW_MHZ : CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    const esp_pm_config_t cfg = {.max_freq_mhz = mhz, .min_freq_mhz = mhz, .light_sleep_enable = false};
    esp_err_t err = esp_pm_configure(&cfg);
    if (err != ESP_OK) ESP_LOGW(TAG, "Takt %d MHz: %s", mhz, esp_err_to_name(err));
    else ESP_LOGW(TAG, "Takt %d MHz", mhz); /* selten, auch im Release-Log */
}

static void update(void)
{
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool low = s_saving && s_panel_asleep;
    if (low != s_low) {
        s_low = low;
        configure(low);
    }
    xSemaphoreGive(s_lock);
}
#endif

void sk_pm_init(void)
{
#if SK_PM_ON
    s_lock = xSemaphoreCreateMutex();
    configure(false); /* ohne Aufruf wäre das Power-Management aus (voller Takt) – so steht es fest */
#endif
}

void sk_pm_set_saving(bool on)
{
#if SK_PM_ON
    s_saving = on;
    update();
#else
    (void)on;
#endif
}

void sk_pm_panel_asleep(bool asleep)
{
#if SK_PM_ON
    s_panel_asleep = asleep;
    update();
#else
    (void)asleep;
#endif
}
