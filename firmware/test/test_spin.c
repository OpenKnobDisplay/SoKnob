/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** test_spin.c – Karussell mit Schwung (KnobCore, ui_spin.h) */
#include <stdio.h>

#include "ui_spin.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) s_fail++, printf("Fehler Zeile %d: %s\n", __LINE__, #c); } while (0)

static int s_n = 3;
static uint32_t t = 0xFFFFFE00u; /* Uhr läuft im Test über */

/* Ausrollen lassen; Dauer in ms. Prüft: nie rückwärts, nie schneller als am Anfang */
static int roll(ui_spin_t *s, float *pos, int dir)
{
    int ms = 0;
    float v = s->v + 0.01f;
    while (s->on && ms < 10000) {
        const float p = ui_spin_step(s, *pos, 0.033f, s_n, t);
        const float d = (p - *pos) * (float)dir;
        CHECK(d >= 0 && d / 0.033f <= v * 1.15f);
        *pos = p;
        t += 33, ms += 33;
    }
    return ms;
}

/* Zug aus count Rasten im Abstand ms ab Platz at, wie ui_apps.c: bis zum Anwerfen schaltet jede Raste weiter.
 * Danach ausrollen; liefert den Platz, auf dem das Rad steht. */
static int pull(int at, int dir, int count, int ms, int *time)
{
    ui_spin_t s = {0};
    int to = at;
    float pos = (float)at;
    for (int i = 0; i < count; i++) {
        if (!ui_spin_detent(&s, dir, i ? (uint32_t)ms : 5000, to, t)) to += dir;
        for (int k = 0; k < ms; k += 10, t += 10) {
            if (s.on) pos = ui_spin_step(&s, pos, 0.01f, s_n, t);
            else pos += ((float)to - pos) * 0.12f;
        }
    }
    if (!s.on) return to;
    *time = roll(&s, &pos, dir);
    CHECK(pos == roundf(pos));
    return (int)pos;
}

int main(void)
{
    ui_spin_t s = {0};
    int ms = 0;
    /* langsam: nie Schwung, je Raste ein Platz */
    CHECK(pull(0, 1, 20, 150, &ms) == 20 && ms == 0);
    /* kurzer schneller Zug: noch kein Schwung */
    CHECK(pull(0, 1, 3, 40, &ms) == 3 && ms == 0);

    /* schnell: landet immer auf dem nächsten Platz, egal wie weit, woher und wie viele Apps es gibt */
    for (s_n = 3; s_n <= 8; s_n++) {
        for (int at = 0; at < s_n; at++) {
            for (int dir = -1; dir <= 1; dir += 2) {
                for (int count = 4; count < 40; count++) {
                    int end = pull(at, dir, count, 30, &ms);
                    CHECK((((end - at - dir) % s_n) + s_n) % s_n == 0);
                    CHECK((end - at) * dir > 0 && ms > 300 && ms < 4500);
                }
            }
        }
    }
    s_n = 3;

    /* gebündelte Rasten (Oberfläche war beschäftigt), Höchsttempo */
    CHECK(ui_spin_detent(&s, -4, 20, 0, t) && s.on);
    for (int i = 0; i < 10; i++) CHECK(ui_spin_detent(&s, -2, 20, 0, t));
    CHECK(s.v == UI_SPIN_VMAX);
    /* gegengedreht: hält an */
    CHECK(ui_spin_detent(&s, 1, 100, 0, t) && !s.on);
    CHECK(ui_spin_step(&s, 2.4f, 0.033f, s_n, t) == 2.4f);

    /* neuer Schwung beim Ausrollen, das Ziel bleibt */
    CHECK(ui_spin_detent(&s, 4, 20, 1, t));
    t += UI_SPIN_COAST;
    float pos = ui_spin_step(&s, 1, 0.033f, s_n, t);
    CHECK(s.landing);
    ui_spin_detent(&s, 1, 20, 7, t);
    CHECK(!s.landing && s.from == 1);
    roll(&s, &pos, 1);
    CHECK(((int)pos - 2) % s_n == 0);

    printf(s_fail ? "%d Fehler\n" : "test_spin: alles in Ordnung\n", s_fail);
    return s_fail != 0;
}
