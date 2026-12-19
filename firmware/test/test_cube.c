/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für den Würfelübergang (ui_cube.c): Anfang, Ende, Drehachsen, Abschattung. */
#include "sk_test.h"
#include "ui_cube.h"

#include <stdlib.h>
#include <string.h>

#define N 64
#define RED   0xF800
#define BLUE  0x001F
#define WHITE 0xFFFF

static uint16_t *fill(uint16_t c)
{
    uint16_t *p = malloc(N * N * 2);
    for (int i = 0; i < N * N; i++) p[i] = c;
    return p;
}

/* Muster, das Zeile und Spalte erkennen lässt */
static uint16_t *pattern(int seed)
{
    uint16_t *p = malloc(N * N * 2);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) p[y * N + x] = (uint16_t)(((x * 7 + y * 13 + seed) & 31) << 11 | (y & 63) << 5 | (x & 31));
    return p;
}

static bool in_circle(int x, int y)
{
    float dx = x + 0.5f - N / 2.0f, dy = y + 0.5f - N / 2.0f;
    return dx * dx + dy * dy <= (N / 2.0f - 1) * (N / 2.0f - 1);
}

static bool far_outside(int x, int y)
{
    float dx = x + 0.5f - N / 2.0f, dy = y + 0.5f - N / 2.0f;
    return dx * dx + dy * dy >= (N / 2.0f + 1) * (N / 2.0f + 1);
}

TEST(start_shows_old_end_shows_new)
{
    uint16_t *a = pattern(1), *b = pattern(9), *out = malloc(N * N * 2);
    for (int vert = 0; vert < 2; vert++) {
        for (int dir = -1; dir <= 1; dir += 2) {
            ui_cube_frame(a, b, out, N, 0, dir, vert);
            int bad = 0;
            for (int y = 0; y < N; y++)
                for (int x = 0; x < N; x++) {
                    if (in_circle(x, y) && out[y * N + x] != a[y * N + x]) bad++;
                    if (far_outside(x, y) && out[y * N + x] != 0) bad++; /* Ecken bleiben schwarz */
                }
            CHECK_INT(bad, 0);
            ui_cube_frame(a, b, out, N, 1, dir, vert);
            bad = 0;
            for (int y = 0; y < N; y++)
                for (int x = 0; x < N; x++)
                    if (in_circle(x, y) && out[y * N + x] != b[y * N + x]) bad++;
            CHECK_INT(bad, 0);
        }
    }
    free(a), free(b), free(out);
}

TEST(halfway_sides_and_shading)
{
    /* Mitte der Drehung nach rechts: links die alte (rot), rechts die neue Seite (blau), beide dunkler */
    uint16_t *a = fill(RED), *b = fill(BLUE), *out = malloc(N * N * 2);
    ui_cube_frame(a, b, out, N, 0.5f, 1, false);
    uint16_t l = out[(N / 2) * N + N / 2 - 8], r = out[(N / 2) * N + N / 2 + 8];
    CHECK(l >> 11 > 0 && (l & 31) == 0);
    CHECK((r & 31) > 0 && r >> 11 == 0);
    CHECK(l >> 11 < 31); /* abgedunkelt */
    CHECK((r & 31) < 31);
    /* Würfel weicht zurück: oben und unten in der Mitte bleibt Rand frei */
    CHECK_INT(out[1 * N + N / 2], 0);
    CHECK_INT(out[(N - 2) * N + N / 2], 0);
    /* nach unten: oben die alte, unten die neue Seite */
    ui_cube_frame(a, b, out, N, 0.5f, 1, true);
    CHECK((out[(N / 2 - 8) * N + N / 2] & 31) == 0);
    CHECK(out[(N / 2 + 8) * N + N / 2] >> 11 == 0);
    free(a), free(b), free(out);
}

TEST(vertical_is_transposed_horizontal)
{
    uint16_t *a = pattern(3), *b = pattern(17), *at = malloc(N * N * 2), *bt = malloc(N * N * 2);
    uint16_t *h = malloc(N * N * 2), *v = malloc(N * N * 2);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) at[x * N + y] = a[y * N + x], bt[x * N + y] = b[y * N + x];
    for (float p = 0.1f; p < 1; p += 0.2f) {
        ui_cube_frame(at, bt, h, N, p, -1, false);
        ui_cube_frame(a, b, v, N, p, -1, true);
        int bad = 0;
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++)
                if (v[x * N + y] != h[y * N + x]) bad++;
        CHECK_INT(bad, 0);
    }
    free(a), free(b), free(at), free(bt), free(h), free(v);
}

TEST(turning_faces_are_darkened)
{
    /* Während der Drehung steht keine Seite frontal: kein Pixel bleibt voll hell, aber beide Seiten sind sichtbar */
    uint16_t *a = fill(WHITE), *b = fill(WHITE), *out = malloc(N * N * 2);
    for (float p = 0.1f; p < 0.91f; p += 0.1f) {
        ui_cube_frame(a, b, out, N, p, 1, false);
        int full = 0, lit = 0;
        for (int i = 0; i < N * N; i++) {
            if (out[i] == WHITE) full++;
            if (out[i]) lit++;
        }
        CHECK_INT(full, 0);
        CHECK(lit > N * N / 4);
    }
    free(a), free(b), free(out);
}

TEST(no_stale_pixels_without_clearing)
{
    /* ui_cube_frame löscht das Ausgabebild nicht vorab: jedes Pixel muss trotzdem neu geschrieben werden.
     * Ergebnis auf einem Puffer voller Altlasten = Ergebnis auf einem schwarzen Puffer. */
    uint16_t *a = pattern(5), *b = pattern(11), *ref = malloc(N * N * 2), *dirty = malloc(N * N * 2);
    for (int vert = 0; vert < 2; vert++) {
        for (int dir = -1; dir <= 1; dir += 2) {
            for (float p = 0; p <= 1.001f; p += 0.05f) {
                memset(ref, 0, N * N * 2);
                for (int i = 0; i < N * N; i++) dirty[i] = (uint16_t)(0xA5A5 ^ (i * 2654435761u >> 16));
                ui_cube_frame(a, b, ref, N, p, dir, vert);
                ui_cube_frame(a, b, dirty, N, p, dir, vert);
                CHECK_INT(memcmp(ref, dirty, N * N * 2) != 0, 0);
            }
        }
    }
    free(a), free(b), free(ref), free(dirty);
}

int main(void)
{
    printf("test_cube\n");
    RUN(start_shows_old_end_shows_new);
    RUN(halfway_sides_and_shading);
    RUN(vertical_is_transposed_horizontal);
    RUN(turning_faces_are_darkened);
    RUN(no_stale_pixels_without_clearing);
    return TEST_RESULT();
}
