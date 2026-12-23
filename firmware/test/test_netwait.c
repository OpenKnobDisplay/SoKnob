/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** test_netwait.c – Warten auf die Verbindung nach dem Wecken (KnobCore, sk_netwait.h) */
#include <stdio.h>

#include "sk_netwait.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) s_fail++, printf("Fehler Zeile %d: %s\n", __LINE__, #c); } while (0)

int main(void)
{
    sk_netwait_t w = {0};
    CHECK(sk_netwait_poll(&w, 5, true) == SK_NETWAIT_IDLE); /* nie geweckt: nichts zu tun */

    sk_netwait_start(&w, 1000);
    CHECK(sk_netwait_poll(&w, 1000, false) == SK_NETWAIT_WAITING);
    CHECK(sk_netwait_poll(&w, 4000, true) == SK_NETWAIT_UP);
    CHECK(sk_netwait_poll(&w, 4001, true) == SK_NETWAIT_IDLE); /* nur einmal */

    /* zu spät: verfallen, danach löst die Verbindung nichts mehr aus; Uhr läuft dabei über */
    uint32_t t = 0xFFFFFF00u;
    sk_netwait_start(&w, t);
    CHECK(sk_netwait_poll(&w, t + SK_NETWAIT_MS - 1, false) == SK_NETWAIT_WAITING);
    CHECK(sk_netwait_poll(&w, t + SK_NETWAIT_MS, false) == SK_NETWAIT_FAILED);
    CHECK(sk_netwait_poll(&w, t + SK_NETWAIT_MS + 1, true) == SK_NETWAIT_IDLE);

    sk_netwait_start(&w, 1);
    sk_netwait_cancel(&w);
    CHECK(sk_netwait_poll(&w, 2, true) == SK_NETWAIT_IDLE);
    printf(s_fail ? "%d Fehler\n" : "alles in Ordnung\n", s_fail);
    return s_fail != 0;
}
