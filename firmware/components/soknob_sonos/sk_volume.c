/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** sk_volume.c – Rechnung für die Gruppenlautstärke (siehe sk_volume.h). */
#include "sk_volume.h"

static bool stats(const int *rooms, int n, float *avg, int *top)
{
    int sum = 0, cnt = 0;
    *top = 0;
    for (int i = 0; i < n; i++) {
        if (rooms[i] < 0) continue;
        sum += rooms[i];
        cnt++;
        if (rooms[i] > *top) *top = rooms[i];
    }
    *avg = cnt ? (float)sum / (float)cnt : 0;
    return cnt > 0;
}

int sk_volume_average(const int *rooms, int n)
{
    float avg;
    int top;
    return stats(rooms, n, &avg, &top) ? (int)(avg + 0.5f) : -1;
}

bool sk_volume_begin(sk_volume_turn_t *t, const int *rooms, int n)
{
    int top;
    t->n = n < SK_MAX_MEMBERS ? n : SK_MAX_MEMBERS;
    for (int i = 0; i < t->n; i++) t->start[i] = t->want[i] = rooms[i];
    return stats(t->start, t->n, &t->target, &top);
}

int sk_volume_turn(sk_volume_turn_t *t, int delta, int max)
{
    float base;
    int top;
    if (!stats(t->start, t->n, &base, &top)) return -1;
    float limit = top ? (float)max * base / (float)top : (float)max; /* der lauteste Raum erreicht max */
    t->target += (float)delta;
    if (t->target < 0) t->target = 0;
    if (t->target > limit) t->target = limit;
    for (int i = 0; i < t->n; i++) {
        if (t->start[i] < 0) continue;
        int v = (int)((base > 0 ? (float)t->start[i] * t->target / base : t->target) + 0.5f);
        t->want[i] = v < 0 ? 0 : v > max ? max : v;
    }
    return (int)(t->target + 0.5f);
}
