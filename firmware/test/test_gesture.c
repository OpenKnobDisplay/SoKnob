/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/* Wischgesten: Geschwindigkeit am Ende und Entscheidung beim Loslassen (ui_gesture.c) */
#include "sk_test.h"
#include "ui_gesture.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static bool near(float a, float b)
{
    return fabsf(a - b) < 1e-3f;
}

int main(void)
{
    /* gleichmäßig 1 px/ms, dann am Ende gebremst: Fenster 120 ms reicht von t = 80 bis 200 */
    ui_gesture_sample_t s[] = {{0, 0}, {40, 40}, {80, 80}, {120, 120}, {160, 130}, {200, 135}};
    CHECK(near(ui_gesture_speed(s, 6, 120), (135 - 80) / 120.0f));
    CHECK(near(ui_gesture_speed(s, 6, 1000), 135 / 200.0f));
    /* mindestens die letzten beiden Punkte, auch wenn sie weiter auseinander liegen */
    ui_gesture_sample_t far[] = {{0, 0}, {500, 100}};
    CHECK(near(ui_gesture_speed(far, 2, 120), 0.2f));
    CHECK(near(ui_gesture_speed(far, 1, 120), 0));
    ui_gesture_sample_t same[] = {{10, 0}, {10, 50}};
    CHECK(near(ui_gesture_speed(same, 2, 120), 0)); /* keine messbare Zeit */
    /* rückwärts: negatives Vorzeichen */
    ui_gesture_sample_t back[] = {{0, 100}, {50, 80}, {100, 60}};
    CHECK(ui_gesture_speed(back, 3, 120) < 0);

    /* Strecke reicht */
    CHECK(ui_gesture_commit(0.25f, 0, 100, 800));
    /* Strecke reicht, aber am Ende deutlich zurückgezogen */
    CHECK(!ui_gesture_commit(0.5f, -0.4f, 200, 600));
    /* kurz, aber mit Schwung am Ende */
    CHECK(ui_gesture_commit(0.1f, 0.35f, 40, 400));
    /* kurz und langsam am Ende, aber schnelle kurze Geste insgesamt (60 px in 150 ms) */
    CHECK(ui_gesture_commit(0.15f, 0.1f, 60, 150));
    /* dieselbe Strecke langsam (60 px in 600 ms): zurück */
    CHECK(!ui_gesture_commit(0.15f, 0.1f, 60, 600));
    /* winzige Bewegung zählt nie als Schwung */
    CHECK(!ui_gesture_commit(0.03f, 1.0f, 12, 50));
    if (sk_test_failures) {
        fprintf(stderr, "test_gesture: %d von %d Prüfungen fehlgeschlagen\n", sk_test_failures, sk_test_checks);
        return EXIT_FAILURE;
    }
    printf("test_gesture: alles ok\n");
    return EXIT_SUCCESS;
}
