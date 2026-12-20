/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für den Glas-Rechenkern (ui_glassproc.c): Form, Deckkraft und Abdunkelung. */
#include "sk_test.h"
#include "ui_glassproc.h"

#include <math.h>
#include <stdlib.h>

#define D 120

static uint8_t *solid(uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t *p = malloc((size_t)D * D * 3);
    for (int i = 0; i < D * D; i++) {
        p[i * 3] = r;
        p[i * 3 + 1] = g;
        p[i * 3 + 2] = b;
    }
    return p;
}

static float luma(const uint8_t *bgra) /* ARGB8888 im Speicher: B, G, R, A */
{
    return (0.299f * bgra[2] + 0.587f * bgra[1] + 0.114f * bgra[0]) / 255;
}

TEST(argb_outside_transparent_inside_opaque)
{
    uint8_t *bg = solid(90, 90, 90);
    int w = 80, h = 50;
    uint8_t *out = malloc((size_t)w * h * 4);
    ui_glass_style_t st = {UI_GLASS_DARK, {0, 0, 0}, 0, false, 0, 1};
    ui_glass_argb(out, bg, 1, D, D, 20, 30, w, h, 20, &st);
    CHECK_INT(out[3], 0);                                    /* Ecke oben links: außerhalb der Rundung */
    CHECK_INT(out[((h - 1) * w + w - 1) * 4 + 3], 0);        /* Ecke unten rechts */
    CHECK_INT(out[((h / 2) * w + w / 2) * 4 + 3], 255);      /* Mitte */
    CHECK_INT(out[((h / 2) * w + 0) * 4 + 3] > 100, 1);      /* gerade Kante links: fast deckend */
    free(out);
    free(bg);
}

TEST(bright_background_is_darkened)
{
    /* Weißer Hintergrund: Die flache Mitte bleibt unter MAX_LUMA, damit weißer Text lesbar ist */
    uint8_t *bg = solid(255, 255, 255);
    int w = 90, h = 70;
    uint8_t *out = malloc((size_t)w * h * 4);
    ui_glass_style_t st = {0.0f, {0, 0, 0}, 0, false, 0, 1};
    ui_glass_argb(out, bg, 1, D, D, 10, 10, w, h, 16, &st);
    float l = luma(out + ((h / 2) * w + w / 2) * 4);
    CHECK(l <= UI_GLASS_MAX_LUMA + 0.01f);
    CHECK(l >= UI_GLASS_MAX_LUMA - 0.05f);
    free(out);
    free(bg);
}

TEST(dark_background_uses_dark_factor)
{
    /* Dunkler Hintergrund: abgedunkelt um genau dark (MAX_LUMA greift nicht) */
    uint8_t *bg = solid(60, 60, 60);
    int w = 90, h = 70;
    uint8_t *out = malloc((size_t)w * h * 4);
    ui_glass_style_t st = {0.4f, {0, 0, 0}, 0, false, 0, 1};
    ui_glass_argb(out, bg, 1, D, D, 10, 10, w, h, 16, &st);
    /* Mittel über einen 4×4-Block: Das Dithering hebt jeden Pixel um 0…7,5 (Mittel 3,75) an */
    float sum = 0;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) sum += out[((h / 2 + y) * w + w / 2 + x) * 4 + 2];
    }
    CHECK(fabsf(sum / 16 - 3.75f - 36) <= 2); /* 60 × 0,6 */
    free(out);
    free(bg);
}

TEST(composite_leaves_background_and_far_pixels)
{
    uint8_t *bg = solid(200, 100, 50), *dst = solid(10, 20, 30);
    ui_glass_style_t st = {UI_GLASS_DARK, {255, 255, 255}, 0.3f, true, 0, 1};
    ui_glass_composite(dst, bg, D, D, 40, 40, 80, 80, 12, &st);
    CHECK(bg[0] == 200 && bg[1] == 100 && bg[2] == 50); /* bg bleibt unverändert */
    CHECK(dst[0] == 10 && dst[1] == 20 && dst[2] == 30); /* Ecke weit weg unberührt */
    const uint8_t *mid = dst + (60 * D + 60) * 3;
    CHECK(mid[0] > 10); /* Mitte zeigt Glas statt dst */
    free(bg);
    free(dst);
}

TEST(gradient_follows_color)
{
    uint8_t col[3] = {0, 200, 0};
    uint8_t *f = malloc((size_t)D * D * 3);
    ui_glass_make_gradient(col, D, f);
    for (int i = 0; i < D * D; i++) CHECK(f[i * 3] == 0 && f[i * 3 + 2] == 0 && f[i * 3 + 1] <= 200);
    CHECK(f[1] > f[((D - 1) * D + D - 1) * 3 + 1]); /* oben links heller als unten rechts */
    free(f);
}

int main(void)
{
    printf("test_glassproc\n");
    RUN(argb_outside_transparent_inside_opaque);
    RUN(bright_background_is_darkened);
    RUN(dark_background_uses_dark_factor);
    RUN(composite_leaves_background_and_far_pixels);
    RUN(gradient_follows_color);
    return TEST_RESULT();
}
