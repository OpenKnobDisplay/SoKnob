/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/* Restlaufzeit und Ladedauer (KnobCore, ui_estimate.h). Geprüft wird das Verhalten, nicht die Messwerte: Die ändern sich noch. */
#include "ui_estimate.h"

#include <stdio.h>

static int s_fail;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            printf("FEHLER %s:%d: %s\n", __FILE__, __LINE__, #c);   \
            s_fail++;                                               \
        }                                                           \
    } while (0)

static const ui_estimate_cfg_t DARK = {.brightness = 50, .clock_brightness = 35, .use_min = 30};

static void test_runtime(void)
{
    ui_estimate_cfg_t c = DARK;
    const int dark = ui_estimate_runtime(100, &c);
    CHECK(dark >= 24 * 60 && dark <= 10 * 24 * 60); /* Größenordnung Tage */
    CHECK(ui_estimate_runtime(0, &c) == 0 && ui_estimate_runtime(-5, &c) == 0);
    CHECK(ui_estimate_runtime(1, &c) > 0);
    int last = 0;
    for (int p = 0; p <= 100; p++) { /* mehr Ladung hält nie kürzer */
        const int m = ui_estimate_runtime(p, &c);
        CHECK(m >= last && (m < 48 * 60 || m % (24 * 60) == 0) && (m < 60 || m % 60 == 0));
        last = m;
    }
    /* Einstellungen: ohne Bedienung zählt nur der Schlaf; mit dauernder Uhr kürzer als dunkel */
    c.use_min = 0;
    const int off = ui_estimate_runtime(100, &c);
    CHECK(off > dark);
    c.clock = true, c.clock_brightness = 100;
    const int clock = ui_estimate_runtime(100, &c);
    CHECK(clock < off);
    c = DARK, c.use_min = 240;
    const int busy = ui_estimate_runtime(100, &c);
    CHECK(busy < dark);
    c.never_sleeps = true;
    const int awake = ui_estimate_runtime(100, &c);
    CHECK(awake < busy && awake < 12 * 60);
    c.brightness = 100;
    CHECK(ui_estimate_runtime(100, &c) <= awake);
}

static void test_charge(void)
{
    CHECK(ui_estimate_charge(100, 100) == 0 && ui_estimate_charge(120, 100) == 0);
    CHECK(ui_estimate_charge(0, 100) > 60 && ui_estimate_charge(-3, 100) == ui_estimate_charge(0, 100));
    for (int p = 1; p <= 100; p++) CHECK(ui_estimate_charge(p, 100) <= ui_estimate_charge(p - 1, 100) && ui_estimate_charge(p, 100) % 5 == 0);
}

static void test_use(void)
{
    ui_estimate_use_t u = {0};
    uint32_t now = 0xFFFFF000u; /* Überlauf der Uhr gleich am Anfang */
    int got = -1, old = 30;
    /* 23 h dunkel, 1 h wach; am USB zählt nichts */
    CHECK(ui_estimate_use(&u, now, false, true, old) == -1);
    now += 5 * 3600 * 1000u;
    CHECK(ui_estimate_use(&u, now, true, false, old) == -1 && u.total_s == 0);
    for (int i = 0; i < 23 * 60; i++) got = ui_estimate_use(&u, now += 60000, true, false, old);
    CHECK(got == -1 && u.awake_s == 0);
    CHECK(ui_estimate_use(&u, now, true, true, old) == -1);
    for (int i = 0; i < 3600 && got < 0; i++) got = ui_estimate_use(&u, now += 1000, true, true, old);
    CHECK(got == 45); /* Mittel aus 30 und 60 */
    CHECK(u.total_s == 0);
    /* Der Tag endet im Schlaf: erst beim nächsten Wecken melden */
    for (int i = 0; i < 25 * 60; i++) CHECK(ui_estimate_use(&u, now += 60000, true, i == 0, old) == -1);
    CHECK(ui_estimate_use(&u, now += 1000, true, true, old) >= 15);
    /* Bruchteile von Sekunden gehen nicht verloren */
    ui_estimate_use_t v = {0};
    for (int i = 0; i <= 40; i++) ui_estimate_use(&v, (uint32_t)i * 250, true, true, 30);
    CHECK(v.total_s == 10 && v.awake_s == 10);
}

/* Akku mit anderer Kapazität nachspielen: wach/Uhr/dunkel im Wechsel, Verbrauch in % je Stunde */
static void discharge(uint32_t *now, float awake, float clock, float dark, ui_estimate_scale_t *s)
{
    const ui_estimate_cfg_t c = {.brightness = 50, .clock_brightness = 20};
    ui_estimate_learn_t l = {0};
    float left = 100;
    for (int min = 0; left > 5; min++, *now += 60000) {
        const int m = min % 180; /* je 3 Stunden: 5 min wach, 1 h Uhr, dann dunkel */
        const ui_estimate_state_t st = m < 5 ? UI_EST_AWAKE : m < 65 ? UI_EST_CLOCK : UI_EST_DARK;
        ui_estimate_learn(&l, *now, (int)left, UI_EST_BATTERY, st, &c, s);
        left -= (st == UI_EST_AWAKE ? awake : st == UI_EST_CLOCK ? clock : dark) / 60;
    }
}

static bool near(int v, int want, int tol)
{
    return v >= want - tol && v <= want + tol;
}

static void test_learn(void)
{
    /* Verbrauch wie im Code: bleibt bei 100 % */
    ui_estimate_scale_t s = {100, 100, 100, 100};
    uint32_t now = 0xFFFFF000u;
    discharge(&now, 35, 1.04f, 0.9f, &s);
    CHECK(near(s.awake, 100, 8) && near(s.clock, 100, 8) && near(s.dark, 100, 8) && s.charge == 100);
    /* halb so großer Akku: doppelter Verbrauch, Restlaufzeit etwa halbiert */
    ui_estimate_cfg_t c = DARK;
    const int before = ui_estimate_runtime(100, &c);
    for (int i = 0; i < 3; i++) discharge(&now, 70, 2.08f, 1.8f, &s);
    c.scale = s;
    const int after = ui_estimate_runtime(100, &c);
    CHECK(near(after * 100 / before, 50, 12));
    CHECK(s.awake > 150 && s.dark > 130);
    /* fast nur dunkel, anderthalbfacher Verbrauch: „wach“ bleibt fast unberührt */
    s = (ui_estimate_scale_t){100, 100, 100, 100};
    c.scale = s;
    ui_estimate_learn_t l = {0};
    float left = 90;
    for (int min = 0; min < 60 * 50; min++, left -= 1.35f / 60)
        ui_estimate_learn(&l, now += 60000, (int)left, UI_EST_BATTERY, min % 600 == 599 ? UI_EST_AWAKE : UI_EST_DARK, &c, &s);
    CHECK(near(s.dark, 145, 15) && near(s.awake, 103, 6));
    /* Laden, doppelt so lange wie im Code (dort 90 s je Prozent) */
    l = (ui_estimate_learn_t){0};
    for (int i = 0; i < 65 * 18; i++) ui_estimate_learn(&l, now += 10000, 10 + i / 18, UI_EST_CHARGING, UI_EST_AWAKE, &c, &s);
    CHECK(near(s.charge, 200, 10) && ui_estimate_charge(50, s.charge) > ui_estimate_charge(50, 100));
    /* Laden im Standby, bis voll: auch das zählt */
    s.charge = 0;
    l = (ui_estimate_learn_t){0};
    for (int i = 0; i < 65 * 18; i++) ui_estimate_learn(&l, now += 10000, 10 + i / 18, UI_EST_CHARGING, UI_EST_CLOCK, &c, &s);
    CHECK(near(s.charge, 200, 10));
    /* Im Dunkeln entladen und schlafend angesteckt: beim Anstecken lernen, danach nicht noch einmal */
    s = (ui_estimate_scale_t){0};
    l = (ui_estimate_learn_t){0};
    for (int p = 90; p >= 70; p--) CHECK(!ui_estimate_learn(&l, now += 2000000, p, UI_EST_BATTERY, UI_EST_DARK, &c, &s));
    CHECK(ui_estimate_learn(&l, now += 1000, 70, UI_EST_CHARGING, UI_EST_DARK, &c, &s) && near(s.dark, 200, 5));
    CHECK(!ui_estimate_learn(&l, now += 1000, 70, UI_EST_BATTERY, UI_EST_AWAKE, &c, &s));
    /* Sprung des Ladestands, Schlaf (unter 10 %), USB ohne Laden: nichts lernen */
    const ui_estimate_scale_t t = s;
    l = (ui_estimate_learn_t){0};
    CHECK(!ui_estimate_learn(&l, now, 80, UI_EST_BATTERY, UI_EST_AWAKE, &c, &s));
    CHECK(!ui_estimate_learn(&l, now += 1000, 60, UI_EST_BATTERY, UI_EST_AWAKE, &c, &s));
    for (int p = 59; p > 51; p--) CHECK(!ui_estimate_learn(&l, now += 60000, p, UI_EST_BATTERY, UI_EST_DARK, &c, &s));
    for (int p = 52; p < 80; p++) CHECK(!ui_estimate_learn(&l, now += 60000, p, UI_EST_IDLE, UI_EST_AWAKE, &c, &s));
    CHECK(t.dark == s.dark && t.awake == s.awake && t.charge == s.charge);
}

int main(void)
{
    test_learn();
    test_runtime();
    test_charge();
    test_use();
    printf(s_fail ? "%d Fehler\n" : "ok\n", s_fail);
    return s_fail != 0;
}
