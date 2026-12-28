/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_cover.h – Cover laden, dekodieren und für die Anzeige vorbereiten (ImageStore im Emulator).
 *
 * Ein eigener Thread lädt das Bild per HTTP, dekodiert es (JPEG/PNG), schneidet es quadratisch zu,
 * skaliert es auf 466×466 und bestimmt die Akzentfarbe. In einem zweiten Schritt entstehen daraus
 * die Hintergründe: weichgezeichnet für die Titelansicht, „Frost“ und Menühintergrund für das
 * Glas-Design und – im Glas-Design – die fertigen Glasknöpfe und die Glaskarte der Coveransicht.
 * Alles Teure passiert dort einmal pro Titel; die Oberfläche zeigt nur noch fertige Bilder an.
 *
 * Fertige Cover liegen in einem kleinen Zwischenspeicher im UI-Thread (aktueller Titel, vorheriger
 * zum Überblenden, Nachbartitel zum Wischen). Angefordert wird mit Vorrang (ui_cover_want) oder
 * nebenbei (ui_cover_get lädt fehlende vor).
 *
 * Auf dem ESP32-P4 übernehmen später der Hardware-JPEG-Decoder und die PPA (Skalieren) die Arbeit;
 * die Schnittstelle bleibt gleich (siehe ui_cover_decode()).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"
#include "sk_sonos.h"

typedef struct {
    char url[SK_URL_LEN];
    lv_image_dsc_t img; /* UI_D × UI_D, RGB565 */
    uint8_t *pixels;    /* gehört zu img */
    lv_color_t accent;  /* kräftigste Farbe des Covers (nur mit has_accent) */
    bool has_accent;    /* false bei grauen Covern: dann Standard-Akzent */
    lv_color_t halo;    /* Akzentfarbe, in die der Lichthof hinter dem Titel getönt ist … */
    bool has_halo;      /* … falls das Cover dort einen braucht (helle Cover) */
    uint8_t *rgb;       /* Cover als RGB888 (Quelle für spätere Glasflächen) */

    /* aus dem zweiten Schritt; erst gültig, wenn has_extras bzw. has_glass gesetzt ist */
    lv_image_dsc_t blur;     /* Titelansicht „Klassisch“: weich und dunkel */
    lv_image_dsc_t backdrop; /* Glas: Hintergrund der Menüs und der Titelansicht */
    lv_image_dsc_t glass;    /* Glas: Coveransicht mit Glasknöpfen und -karte (abgedunkelt) */
    uint8_t *frost;          /* Glas: weicher Hintergrund (RGB888) für Glasflächen in Menüs */
    bool has_extras, has_glass, glass_asked;

    uint32_t used; /* lv_tick_get() der letzten Verwendung (Zwischenspeicher) */
    bool failed;   /* Laden scheiterte: kein Bild, nicht weiter warten */
    uint32_t failed_at; /* lv_tick_get() des Scheiterns */
    uint32_t retry_ms;  /* so lange danach der nächste Versuch */
} ui_cover_t;

/** Startet den Lade-Thread. */
bool ui_cover_init(void);

/** Arbeitszeit des Cover-Threads in ms seit dem letzten Aufruf (Laden, Dekodieren, Glas; ohne Warten). */
uint32_t ui_cover_work_ms(void);

/** Glas-Design an/aus: Glasknöpfe der Coveransicht werden nur dann vorberechnet. */
void ui_cover_set_glass(bool on);

/** Cover mit Vorrang laden (der aktuelle Titel). */
void ui_cover_want(const char *url);

/**
 * Fertiges Cover aus dem Zwischenspeicher (UI-Thread). Fehlt es, wird es nebenbei vorgeladen und
 * NULL geliefert. Ein gescheitertes Cover kommt mit failed = true (ohne Bild) zurück.
 * Ein geliefertes Cover bleibt mindestens UI_COVER_KEEP_MS nach der letzten Abfrage erhalten.
 */
ui_cover_t *ui_cover_get(const char *url);
#define UI_COVER_KEEP_MS 3000

/** Ergebnisse des Lade-Threads übernehmen (einmal pro Takt). Liefert true, wenn sich etwas änderte. */
bool ui_cover_pump(void);

/**
 * Vorschaubild anfordern (Listen). Wird nach den großen Covern geladen, das zuletzt angeforderte
 * zuerst. Ergebnis: size × size RGB565 über ui_cover_poll_thumb().
 */
void ui_cover_request_thumb(const char *url, int size);

/** Offene Anfrage zurückziehen (Bild nicht mehr sichtbar). Läuft sie schon, kommt das Ergebnis trotzdem. */
void ui_cover_cancel_thumb(const char *url);

/** Fertiges Vorschaubild abholen. *pixels ist NULL, wenn Laden scheiterte; sonst mit free() freigeben. */
bool ui_cover_poll_thumb(char url[SK_URL_LEN], uint8_t **pixels);

/* ------------------------------------------------------------------ Bausteine (auch für Tests) */

/**
 * Bilddaten (JPEG oder PNG) zu RGB888 dekodieren. Ergebnis mit free() freigeben.
 * Software-Variante in ui_cover_decode_sw.c; auf dem Gerät durch den Hardware-Decoder ersetzbar.
 */
uint8_t *ui_cover_decode(const uint8_t *data, size_t len, int *w, int *h);

/**
 * Nur für Vorschaubilder: JPEG direkt zu RGB565 (Pixel als uint16_t, Zeilenlänge *stride Pixel). Halbiert
 * gegenüber RGB888 den Speicherverkehr beim Dekodieren und Verkleinern. Standard („weak“): NULL, dann
 * nimmt der Aufrufer ui_cover_decode(); das Gerät ersetzt es durch den Hardware-Dekoder. Mit free() freigeben.
 */
uint16_t *ui_cover_decode_565(const uint8_t *data, size_t len, int *w, int *h, int *stride);

/** Wird der Speicher für das nächste Cover knapp? Dann gibt ui_cover_pump() Bilder frei, die gerade niemand sieht.
 *  Standard (Simulator): nie; das Gerät sieht im PSRAM nach. */
bool ui_cover_mem_low(void);

/** Immer die Software-Variante (TJpgDec bzw. LodePNG); Rückfall für den Hardware-Dekoder. */
uint8_t *ui_cover_decode_sw(const uint8_t *data, size_t len, int *w, int *h);
