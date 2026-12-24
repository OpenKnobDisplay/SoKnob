/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** test_night.c – Nachtzeit der Standby-Uhr (KnobCore, sk_night.h) */
#include <stdio.h>

#include "sk_night.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) s_fail++, printf("Fehler Zeile %d: %s\n", __LINE__, #c); } while (0)

int main(void)
{
    for (int h = 0; h < 24; h++) CHECK(!sk_night(0, h)); /* aus */
    /* über Mitternacht: Beginn zählt dazu, Ende nicht mehr */
    CHECK(!sk_night(2306, 22));
    CHECK(sk_night(2306, 23));
    CHECK(sk_night(2306, 0));
    CHECK(sk_night(2306, 5));
    CHECK(!sk_night(2306, 6));
    CHECK(!sk_night(2306, 12));
    /* ab Mitternacht */
    CHECK(!sk_night(7, 23));
    CHECK(sk_night(7, 0));
    CHECK(sk_night(7, 6));
    CHECK(!sk_night(7, 7));
    printf(s_fail ? "%d Fehler\n" : "ok\n", s_fail);
    return s_fail != 0;
}
