/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_board.h – Hardware des Waveshare ESP32-P4 Knob für SoKnob.
 *
 * Kapselt den Board Manager: Display (CO5300, 466×466) und Touch (CST9217) einrichten und an LVGL
 * hängen. LVGL läuft danach in einem eigenen Task des esp_lvgl_adapter; wer von einem anderen Task
 * aus LVGL-Funktionen aufruft, muss vorher sk_board_lock() nehmen (wie ein threading.Lock in Python).
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "lvgl.h"

#define SK_BOARD_LCD_RES 466

/** Board-Tabellen vorbereiten (ohne schon Geräte zu starten). */
esp_err_t sk_board_init(void);

/** Display und Touch einrichten und den LVGL-Task starten. NULL bei Fehler. */
lv_display_t *sk_board_display_start(void);

/** LVGL-Sperre: timeout_ms < 0 wartet unbegrenzt. */
bool sk_board_lock(int timeout_ms);
void sk_board_unlock(void);

/** Helligkeit des AMOLED in Prozent (0–100). */
esp_err_t sk_board_brightness(int percent);

/** Helligkeit als Stufe 0.0–1.0 (Rückruf für ui_config_t.set_brightness). */
void sk_board_set_level(float level);

/** Tiefschlaf: Panel schlafen legen (Display aus, Sleep In) bzw. wecken (Sleep Out, Display an).
 *  Wecken blockiert ~120 ms (Vorgabe des Panels). Helligkeit danach wie gewohnt setzen. */
void sk_board_panel_sleep(bool sleep);

/** Füllwert bei Unterlauf der DSI-Brücke: rot (Fehlersuche, jeder Unterlauf sichtbar) oder schwarz. */
void sk_board_underrun_red(bool on);

/** Bild-Drehung in Grad (0, 90, 180, 270), wie beim Start eingestellt (NVS, sonst menuconfig). */
int sk_board_rotation(void);
/** Neue Drehung speichern und das Gerät neu starten (kehrt nicht zurück). */
void sk_board_set_rotation_and_restart(int degrees);

/** Fehlerregister der DSI-Strecke lesen und Auffälliges loggen (Suche nach dem türkisen Aufblitzen).
 *  Einmal pro Sekunde aufrufen; die Register werden dabei zurückgesetzt. */
void sk_board_check_display(void);
