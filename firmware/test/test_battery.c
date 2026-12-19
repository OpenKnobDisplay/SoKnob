/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * test_battery.c – Akkuanzeige: wann sichtbar, Füllstand, einmalige Warnung.
 */
#include "ui_battery.h"

#include <stdio.h>
#include <stdlib.h>

static int s_fail;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            printf("FEHLER %s:%d: %s\n", __FILE__, __LINE__, #c); \
            s_fail++;                                               \
        }                                                           \
    } while (0)

static ui_battery_t bat(bool present, bool usb, int percent)
{
    return (ui_battery_t){.present = present, .usb = usb, .charging = usb, .percent = percent};
}

static void test_visibility(void)
{
    ui_battery_t b = bat(true, false, 80);
    CHECK(ui_battery_view(&b, true).show);
    CHECK(!ui_battery_view(&b, false).show); /* Messung fehlgeschlagen */
    b = bat(true, true, 80);
    CHECK(!ui_battery_view(&b, true).show); /* USB: kein Symbol */
    b = bat(false, false, 0);
    CHECK(!ui_battery_view(&b, true).show); /* kein Akku */
}

static void test_mode(void)
{
    ui_battery_t b = bat(true, false, 80);
    CHECK(ui_battery_mode(&b, true) == UI_BATT_DISCHARGING);
    CHECK(ui_battery_mode(&b, false) == UI_BATT_NONE); /* Messung fehlgeschlagen */
    b = bat(true, true, 80);
    CHECK(ui_battery_mode(&b, true) == UI_BATT_CHARGING);
    b.charging = false;
    CHECK(ui_battery_mode(&b, true) == UI_BATT_USB); /* voll am USB */
    b = bat(false, true, 0);
    CHECK(ui_battery_mode(&b, true) == UI_BATT_NONE); /* kein Akku */
    b = bat(true, false, 130);
    CHECK(ui_battery_percent(&b) == 100);
    b = bat(true, false, -5);
    CHECK(ui_battery_percent(&b) == 0);
}

static void test_fill_and_low(void)
{
    ui_battery_t b = bat(true, false, 1);
    CHECK(ui_battery_view(&b, true).fill == 5);
    b.percent = 0;
    CHECK(ui_battery_view(&b, true).fill == 0);
    b.percent = 42;
    CHECK(ui_battery_view(&b, true).fill == 45);
    CHECK(!ui_battery_view(&b, true).low);
    b.percent = 120; /* Chip meldet Unsinn: begrenzen */
    CHECK(ui_battery_view(&b, true).fill == 100);
    b.percent = 15;
    CHECK(ui_battery_view(&b, true).low);
    b.percent = 16;
    CHECK(!ui_battery_view(&b, true).low);
}

static void test_warn_once(void)
{
    bool armed = true;
    ui_battery_t b = bat(true, false, 30);
    CHECK(!ui_battery_warn(&b, true, &armed));
    b.percent = 10;
    CHECK(ui_battery_warn(&b, true, &armed));
    CHECK(!ui_battery_warn(&b, true, &armed)); /* nur einmal */
    b.percent = 12;                             /* leichtes Schwanken: keine zweite Meldung */
    CHECK(!ui_battery_warn(&b, true, &armed));
    b.percent = 9;
    CHECK(!ui_battery_warn(&b, true, &armed));
    b = bat(true, true, 9); /* USB dran: wieder scharf */
    CHECK(!ui_battery_warn(&b, true, &armed));
    b = bat(true, false, 9);
    CHECK(ui_battery_warn(&b, true, &armed));
    b.percent = 20; /* geladen */
    CHECK(!ui_battery_warn(&b, true, &armed));
    b.percent = 8;
    CHECK(ui_battery_warn(&b, true, &armed));
    CHECK(!ui_battery_warn(&b, false, &armed));
}

int main(void)
{
    test_visibility();
    test_mode();
    test_fill_and_low();
    test_warn_once();
    if (s_fail) {
        printf("%d Fehler\n", s_fail);
        return EXIT_FAILURE;
    }
    printf("test_battery: alles ok\n");
    return EXIT_SUCCESS;
}
