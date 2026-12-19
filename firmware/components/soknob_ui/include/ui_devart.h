/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_devart.h – gezeichnete Lautsprecher für die Raumkacheln (device_art.py im Emulator).
 *
 * Eigene, vereinfachte Illustrationen statt Produktfotos. Farbe (weiß/schwarz) kommt vom Gerät
 * (/info), die Aufstellung (Heimkino, Stereopaar, Sub) aus der Topologie. Eine Kachel wird einmal je
 * Zusammenstellung gerechnet (dreifach überabgetastet, dann verkleinert) und von der Oberfläche
 * zwischengespeichert; pro Frame wird nichts neu gezeichnet. Reine Rechnung ohne LVGL.
 */
#pragma once

#include <stdint.h>

typedef enum {
    UI_DEV_SPEAKER = 0, /* One, One SL, Play:1, Regal-Lautsprecher */
    UI_DEV_ERA,
    UI_DEV_LARGE, /* Five, Play:5, Play:3, Era 300 */
    UI_DEV_SOUNDBAR,
    UI_DEV_ARC,
    UI_DEV_BASE,
    UI_DEV_SUB,
    UI_DEV_SUBMINI,
    UI_DEV_MOVE,
    UI_DEV_ROAM,
    UI_DEV_AMP,
    UI_DEV_LAMP,
    UI_DEV_FRAME,
    UI_DEV_COUNT,
} ui_dev_family_t;

typedef enum { UI_DEV_GREY = 0, UI_DEV_WHITE, UI_DEV_BLACK } ui_dev_color_t;

typedef struct {
    uint8_t role;   /* sk_role_t: 0 Haupt, 1 rechts, 2 Sub, 3 hinten links, 4 hinten rechts */
    uint8_t family; /* ui_dev_family_t */
    uint8_t color;  /* ui_dev_color_t */
} ui_dev_part_t;

/** Familie aus dem Modellnamen ("Sub Mini", "Beam", "Era 100" …); unbekannt = Lautsprecher. */
ui_dev_family_t ui_dev_family(const char *model_name);

/** Farbe aus /info ("White", "Black"); sonst grau. */
ui_dev_color_t ui_dev_color(const char *color);

/**
 * Kachel size × size als RGB888 nach out rechnen. Ecken bleiben eckig (die Kachel schneidet sie ab).
 * Liefert 0, oder -1, wenn der Arbeitsspeicher fehlt.
 */
int ui_devart_render(const ui_dev_part_t *parts, int n, int size, uint8_t *out);
