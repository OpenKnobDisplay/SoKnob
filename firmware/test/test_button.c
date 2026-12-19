/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/* Knopf am Gehäuse: kurz, halten (ui_button.c). Zeiten wie am Gerät gemessen (19.12.). */
#include "ui_button.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_fail;
#define CHECK(c) do { if (!(c)) { printf("FEHLER %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail++; } } while (0)

/* Pegelfolge abspielen: Abschnitte {gedrückt?, Dauer ms}; alle 10 ms abfragen, Ereignisse sammeln */
typedef struct { bool down; int ms; } seg_t;

static int play(const seg_t *s, int n, ui_btn_event_t *ev, int max)
{
    ui_btn_t b;
    memset(&b, 0, sizeof b);
    uint32_t t = 1000;
    int k = 0;
    for (int i = 0; i < n; i++) {
        for (int ms = 0; ms < s[i].ms; ms += 10, t += 10) {
            ui_btn_event_t e = ui_btn_update(&b, s[i].down, t);
            if (e != UI_BTN_NONE && k < max) ev[k++] = e;
        }
    }
    return k;
}

static void test_click(void)
{
    const seg_t s[] = {{false, 100}, {true, 190}, {false, 1000}};
    ui_btn_event_t ev[4];
    int n = play(s, 3, ev, 4);
    CHECK(n == 1 && ev[0] == UI_BTN_CLICK);
}

static void test_two_clicks(void)
{
    /* schnell zweimal (wie am Gerät gemessen: 110 ms, 150 ms Pause, 140 ms): zwei einzelne */
    const seg_t s[] = {{false, 100}, {true, 110}, {false, 150}, {true, 140}, {false, 1000}};
    ui_btn_event_t ev[4];
    int n = play(s, 5, ev, 4);
    CHECK(n == 2 && ev[0] == UI_BTN_CLICK && ev[1] == UI_BTN_CLICK);
}

static void test_hold(void)
{
    /* 2980 ms gehalten: einmal halten, beim Loslassen nichts */
    const seg_t s[] = {{false, 100}, {true, 2980}, {false, 1000}};
    ui_btn_event_t ev[4];
    int n = play(s, 3, ev, 4);
    CHECK(n == 1 && ev[0] == UI_BTN_HOLD);
}

static void test_glitch(void)
{
    const seg_t s[] = {{false, 100}, {true, 10}, {false, 1000}};
    ui_btn_event_t ev[4];
    CHECK(play(s, 3, ev, 4) == 0);
}

static void test_medium(void)
{
    /* 1,5 s: zu lang für kurz, zu kurz für halten → nichts */
    const seg_t s[] = {{false, 100}, {true, 1500}, {false, 1000}};
    ui_btn_event_t ev[4];
    CHECK(play(s, 3, ev, 4) == 0);
}

static void test_click_then_hold(void)
{
    /* kurz, dann gleich halten: erst kurz, dann halten */
    const seg_t s[] = {{false, 100}, {true, 120}, {false, 150}, {true, 2500}, {false, 1000}};
    ui_btn_event_t ev[4];
    int n = play(s, 5, ev, 4);
    CHECK(n == 2 && ev[0] == UI_BTN_CLICK && ev[1] == UI_BTN_HOLD);
}

int main(void)
{
    test_click();
    test_two_clicks();
    test_hold();
    test_glitch();
    test_medium();
    test_click_then_hold();
    if (s_fail) return EXIT_FAILURE;
    printf("test_button: alles ok\n");
    return EXIT_SUCCESS;
}
