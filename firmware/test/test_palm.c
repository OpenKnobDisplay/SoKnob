/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** test_palm.c – aufgelegte Hand erkennen (KnobCore, sk_palm.h) */
#include <stdio.h>

#include "sk_palm.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) s_fail++, printf("Fehler Zeile %d: %s\n", __LINE__, #c); } while (0)

static sk_palm_t p;
static uint32_t t;

/* n Meldungen im Abstand von 16 ms; alle Ereignisse zusammen */
static int feed(int n, bool touched, bool bit)
{
    int ev = 0;
    for (int i = 0; i < n; i++, t += 16) ev |= sk_palm_update(&p, touched, bit, t);
    return ev;
}

int main(void)
{
    t = 0xFFFFFF00u; /* Uhr läuft im Test über */
    /* Finger, auch lange: nichts; das Bit ohne Berührung (steht nach dem Abheben) zählt nicht */
    CHECK(feed(200, true, false) == SK_PALM_NONE);
    CHECK(!sk_palm_blocks(&p));
    CHECK(feed(30, false, true) == SK_PALM_END);
    CHECK(p.n == 200 && p.n_bit == 0);

    /* Hand: erste Meldung oft ohne Bit, dann Abbruch des Tipps, nach der Haltezeit genau einmal gemeldet */
    CHECK(feed(1, true, false) == SK_PALM_NONE);
    CHECK(feed(1, true, true) == SK_PALM_NONE);
    CHECK(feed(1, true, true) == SK_PALM_CANCEL);
    CHECK(sk_palm_blocks(&p));
    CHECK(feed(6, true, true) == SK_PALM_NONE);
    CHECK(feed(4, true, true) == SK_PALM_HELD);
    CHECK(feed(300, true, true) == SK_PALM_NONE);
    /* kurze Lücke (Hand wackelt): dieselbe Berührung, weiter gesperrt */
    CHECK(feed(5, false, false) == SK_PALM_NONE && sk_palm_blocks(&p));
    CHECK(feed(5, true, false) == SK_PALM_NONE && sk_palm_blocks(&p));
    /* abgehoben: wieder frei */
    CHECK(feed(30, false, false) == SK_PALM_END && !sk_palm_blocks(&p));

    /* Ärmel streift nur: Tipp abgebrochen, aber kein Standby */
    CHECK(feed(10, true, true) == SK_PALM_CANCEL);
    CHECK(feed(30, false, false) == SK_PALM_END);

    /* einzelnes Bit beim flachen Daumen: bleibt ein Finger */
    CHECK(feed(1, true, true) == SK_PALM_NONE);
    CHECK(feed(100, true, false) == SK_PALM_NONE && !sk_palm_blocks(&p));
    /* seltenes Bit über lange Zeit ebenso */
    int ev = 0;
    for (int i = 0; i < 60; i++) ev |= feed(1, true, true) | feed(3, true, false);
    CHECK(ev == SK_PALM_NONE);

    /* Chip meldet das Abheben nicht, nächste Berührung viel später: neue Berührung */
    t += 5000;
    CHECK(feed(1, true, false) == SK_PALM_END);
    CHECK(feed(1, true, false) == SK_PALM_NONE && p.n == 1);

    printf(s_fail ? "%d Fehler\n" : "test_palm: alles in Ordnung\n", s_fail);
    return s_fail != 0;
}
