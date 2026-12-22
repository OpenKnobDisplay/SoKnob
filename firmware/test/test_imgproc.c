/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für Zuschnitt, Skalierung, Akzentfarbe, Weichzeichnen und Raster der Cover (ui_imgproc.c). */
#include "sk_test.h"
#include "ui_imgproc.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *solid(int w, int h, uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t *p = malloc((size_t)w * h * 3);
    for (int i = 0; i < w * h; i++) {
        p[i * 3] = r;
        p[i * 3 + 1] = g;
        p[i * 3 + 2] = b;
    }
    return p;
}

TEST(fill_solid_color)
{
    uint8_t *src = solid(10, 6, 255, 0, 0);
    uint16_t dst[4 * 4];
    ui_img_fill_rgb565(src, 10, 6, dst, 4);
    for (int i = 0; i < 16; i++) CHECK_INT(dst[i], 0xF800); /* reines Rot in RGB565 */
    free(src);
}

TEST(fill_crops_center_square)
{
    /* 30×10: links schwarz, Mitte (10..19) weiß, rechts schwarz → Ergebnis nur weiß */
    uint8_t *src = solid(30, 10, 0, 0, 0);
    for (int y = 0; y < 10; y++) {
        for (int x = 10; x < 20; x++) {
            uint8_t *p = src + (y * 30 + x) * 3;
            p[0] = p[1] = p[2] = 255;
        }
    }
    uint16_t dst[5 * 5];
    ui_img_fill_rgb565(src, 30, 10, dst, 5);
    for (int i = 0; i < 25; i++) CHECK_INT(dst[i], 0xFFFF);
    free(src);
}

TEST(fill_averages_when_shrinking)
{
    /* 2×2 Schachbrett schwarz/weiß auf 1×1 → mittleres Grau */
    uint8_t src[] = {0, 0, 0, 255, 255, 255, 255, 255, 255, 0, 0, 0};
    uint16_t dst[1];
    ui_img_fill_rgb565(src, 2, 2, dst, 1);
    unsigned r = (dst[0] >> 11) << 3;
    CHECK(r >= 120 && r <= 128);
}

TEST(fill_enlarges_small_images)
{
    uint8_t *src = solid(3, 3, 0, 0, 255);
    uint16_t dst[8 * 8];
    ui_img_fill_rgb565(src, 3, 3, dst, 8);
    CHECK_INT(dst[0], 0x001F);
    CHECK_INT(dst[63], 0x001F);
    free(src);
}

TEST(fill_from565_matches_rgb888)
{
    /* 37×23 mit Muster, Zeilen auf 48 Pixel aufgefüllt (wie der Hardware-Dekoder). Die RGB888-Fassung
     * enthält genau die auf 8 Bit gestreckten RGB565-Werte → beide Wege müssen gleich rechnen. */
    enum { W = 37, H = 23, STRIDE = 48 };
    uint16_t *s565 = malloc((size_t)STRIDE * H * 2);
    uint8_t *s888 = malloc((size_t)W * H * 3);
    for (int i = 0; i < STRIDE * H; i++) s565[i] = 0xA5A5; /* Füllung darf nicht mitgerechnet werden */
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            unsigned r = (unsigned)(x * 7 + y) & 31, g = (unsigned)(x * 3 + y * 5) & 63, b = (unsigned)(y * 11 + x) & 31;
            s565[y * STRIDE + x] = (uint16_t)(r << 11 | g << 5 | b);
            uint8_t *p = s888 + (y * W + x) * 3;
            p[0] = (uint8_t)(r << 3 | r >> 2);
            p[1] = (uint8_t)(g << 2 | g >> 4);
            p[2] = (uint8_t)(b << 3 | b >> 2);
        }
    }
    static const int SIZES[] = {1, 5, 16, 23, 40};
    for (size_t k = 0; k < sizeof SIZES / sizeof SIZES[0]; k++) {
        int n = SIZES[k];
        uint16_t *a = malloc((size_t)n * n * 2), *b = malloc((size_t)n * n * 2);
        ui_img_fill_rgb565(s888, W, H, a, n);
        ui_img_fill_rgb565_from565(s565, W, H, STRIDE, b, n);
        CHECK(memcmp(a, b, (size_t)n * n * 2) == 0);
        free(a);
        free(b);
    }
    free(s565);
    free(s888);
}

TEST(vivid_color_of_colored_cover)
{
    uint8_t *src = solid(48, 48, 200, 30, 30); /* kräftiges Rot */
    uint8_t rgb[3];
    CHECK(ui_img_vivid_color(src, 48, 48, rgb));
    CHECK(rgb[0] > 200 && rgb[1] < 120 && rgb[2] < 120); /* rot, aufgehellt */
    free(src);
}

TEST(vivid_color_none_for_grey)
{
    uint8_t *src = solid(48, 48, 128, 128, 128);
    uint8_t rgb[3];
    CHECK(!ui_img_vivid_color(src, 48, 48, rgb));
    free(src);
}

TEST(vivid_color_prefers_dominant_hue)
{
    /* drei Viertel Blau, ein Viertel Grün → Blau gewinnt */
    uint8_t *src = solid(48, 48, 20, 40, 220);
    for (int y = 0; y < 24; y++) {
        for (int x = 0; x < 24; x++) {
            uint8_t *p = src + (y * 48 + x) * 3;
            p[0] = 20;
            p[1] = 200;
            p[2] = 40;
        }
    }
    uint8_t rgb[3];
    CHECK(ui_img_vivid_color(src, 48, 48, rgb));
    CHECK(rgb[2] > rgb[1] && rgb[2] > rgb[0]);
    free(src);
}

static double mean(const uint8_t *p, size_t n)
{
    double s = 0;
    for (size_t i = 0; i < n; i++) s += p[i];
    return s / (double)n;
}

TEST(blur_keeps_mean_and_smooths)
{
    /* Schachbrett 32×32: Weichzeichnen erhält den Mittelwert und gleicht die Pixel an */
    int w = 32, h = 32;
    uint8_t *p = malloc((size_t)w * h * 3);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            for (int c = 0; c < 3; c++) p[(y * w + x) * 3 + c] = ((x + y) & 1) ? 255 : 0;
    double before = mean(p, (size_t)w * h * 3);
    ui_img_blur(p, w, h, 3.0f);
    double after = mean(p, (size_t)w * h * 3);
    CHECK(after > before - 3 && after < before + 3);
    uint8_t *mid = p + (16 * w + 16) * 3;
    CHECK(mid[0] > 100 && mid[0] < 155);
    free(p);
}

TEST(blur_solid_stays_solid)
{
    uint8_t *p = solid(20, 12, 40, 120, 200);
    ui_img_blur(p, 20, 12, 2.5f);
    for (int i = 0; i < 20 * 12; i++) {
        CHECK(abs(p[i * 3] - 40) <= 1 && abs(p[i * 3 + 1] - 120) <= 1 && abs(p[i * 3 + 2] - 200) <= 1);
    }
    free(p);
}

TEST(color_saturation_and_brightness)
{
    uint8_t px[3] = {200, 40, 40};
    ui_img_color(px, 1, 0.0f, 1.0f); /* Sättigung 0 → Grau */
    CHECK(abs(px[0] - px[1]) <= 1 && abs(px[1] - px[2]) <= 1);
    uint8_t q[3] = {200, 100, 50};
    ui_img_color(q, 1, 1.0f, 0.5f); /* nur halb so hell */
    CHECK(abs(q[0] - 100) <= 1 && abs(q[1] - 50) <= 1 && abs(q[2] - 25) <= 1);
}

TEST(resize_solid_and_size)
{
    uint8_t *src = solid(40, 40, 10, 200, 90);
    uint8_t *dst = malloc(13 * 7 * 3);
    ui_img_resize(src, 40, 40, dst, 13, 7);
    for (int i = 0; i < 13 * 7; i++) CHECK(dst[i * 3] == 10 && dst[i * 3 + 1] == 200 && dst[i * 3 + 2] == 90);
    free(src);
    free(dst);
}

TEST(resize_keeps_left_right)
{
    /* links schwarz, rechts weiß bleibt beim Verkleinern links dunkel, rechts hell */
    uint8_t *src = solid(64, 8, 0, 0, 0);
    for (int y = 0; y < 8; y++)
        for (int x = 32; x < 64; x++) memset(src + (y * 64 + x) * 3, 255, 3);
    uint8_t dst[16 * 2 * 3];
    ui_img_resize(src, 64, 8, dst, 16, 2);
    CHECK(dst[0] < 30);
    CHECK(dst[15 * 3] > 225);
    free(src);
}

TEST(luma_bright_weights_highlights)
{
    /* einfarbig: Durchschnitt = 90-%-Wert = Farbe */
    uint8_t *grey = solid(10, 10, 128, 128, 128);
    float l = ui_img_luma_bright(grey, 100, 1);
    CHECK(l > 0.49f && l < 0.51f);
    free(grey);
    /* 70 % schwarz, 30 % weiß: Durchschnitt 0,3, aber der helle Teil zählt mit (→ 0,65) */
    uint8_t *mix = solid(10, 10, 0, 0, 0);
    for (int i = 0; i < 30; i++) mix[i * 3] = mix[i * 3 + 1] = mix[i * 3 + 2] = 255;
    l = ui_img_luma_bright(mix, 100, 1);
    CHECK(l > 0.6f && l < 0.7f);
    free(mix);
}

TEST(halo_darkens_center_only)
{
    int n = 64;
    uint8_t *white = solid(n, n, 255, 255, 255);
    uint16_t *o = malloc((size_t)n * n * 2);
    ui_halo_t h = {32, 32, 12, 6, 0.4f, {0, 0, 0}}; /* Tönung Schwarz */
    ui_img_to_rgb565_halo(white, n, n, o, &h);
    unsigned mid = o[32 * n + 32] >> 11, corner = o[0] >> 11;
    CHECK(mid >= 11 && mid <= 13); /* 0,4 × 31 */
    CHECK_INT(corner, 31);         /* außerhalb unverändert */
    h.k = 1.0f;                    /* kein Lichthof = wie ui_img_to_rgb565 */
    ui_img_to_rgb565_halo(white, n, n, o, &h);
    CHECK_INT(o[32 * n + 32] >> 11, 31);
    free(white);
    free(o);
}

TEST(halo_tints_towards_color)
{
    int n = 64;
    uint8_t *black = solid(n, n, 0, 0, 0);
    uint16_t *o = malloc((size_t)n * n * 2);
    ui_halo_t h = {32, 32, 12, 6, 0.0f, {0, 0, 248}}; /* Mitte ganz Tönung (Blau) */
    ui_img_to_rgb565_halo(black, n, n, o, &h);
    CHECK((o[32 * n + 32] & 0x1F) >= 30);        /* Blau in der Mitte */
    CHECK((o[32 * n + 32] >> 11) <= 1);          /* kein Rot */
    CHECK((o[0] & 0x1F) <= 1);                   /* außen unverändert schwarz */
    free(black);
    free(o);
}

TEST(vgrad_dithered)
{
    /* dunkler Verlauf wie ein Platzhalter: Rot 115 → 56 sind in RGB565 nur 8 Stufen */
    const uint8_t top[3] = {115, 80, 60}, bottom[3] = {56, 30, 40};
    int w = 64, h = 128;
    uint16_t *o = malloc((size_t)w * h * 2);
    ui_img_vgrad_rgb565(top, bottom, w, h, o);
    double prev = 1e9;
    int steps = 0;
    for (int y = 0; y < h; y += 4) {
        /* Mittel über 4×4-Blöcke einer Zeilengruppe (ein Rasterfeld) */
        double r = 0;
        for (int yy = y; yy < y + 4; yy++)
            for (int x = 0; x < w; x++) r += (o[yy * w + x] >> 11) * 255.0 / 31.0;
        r /= 4.0 * w;
        if (y == 0) CHECK(r > 105 && r < 122);
        if (y == h - 4) CHECK(r > 50 && r < 64);
        if (prev < 1e9) {
            CHECK(r <= prev + 0.5);      /* fällt gleichmäßig */
            CHECK(prev - r < 4.0);       /* keine Sprünge um eine ganze Stufe (8,2) */
            if (r < prev - 0.1) steps++;
        }
        prev = r;
    }
    CHECK(steps > 20); /* viel feiner als die 8 Stufen ohne Raster */
    free(o);
}

TEST(rgb565_plain_and_dither)
{
    uint8_t *red = solid(4, 4, 255, 0, 0);
    uint16_t out[16];
    ui_img_to_rgb565(red, 4, 4, out, false);
    for (int i = 0; i < 16; i++) CHECK_INT(out[i], 0xF800);
    free(red);

    /* Grau zwischen zwei Stufen: mit Raster liegt der Mittelwert nah am Original */
    int n = 32;
    uint8_t *grey = solid(n, n, 100, 100, 100);
    uint16_t *o = malloc((size_t)n * n * 2);
    ui_img_to_rgb565(grey, n, n, o, true);
    double r = 0;
    int levels = 0;
    uint16_t first = o[0];
    for (int i = 0; i < n * n; i++) {
        unsigned v = o[i] >> 11;
        r += v * 255.0 / 31.0;
        if (o[i] != first) levels = 1;
    }
    r /= n * n;
    CHECK(r > 96 && r < 104);
    CHECK(levels); /* Raster mischt benachbarte Stufen */
    free(grey);
    free(o);
}

/* Fehlerverteilung: darstellbare Farben bleiben exakt, dunkles Grau trifft im Mittel den Ausgangswert */
TEST(rgb565_fine_keeps_mean)
{
    uint8_t *src = solid(32, 32, 255, 0, 0);
    uint16_t *dst = malloc(32 * 32 * 2);
    ui_img_to_rgb565_fine(src, 32, 32, dst);
    for (int i = 0; i < 32 * 32; i++) CHECK_INT(dst[i], 0xF800);
    free(src);
    src = solid(32, 32, 21, 21, 21); /* liegt zwischen zwei RGB565-Stufen */
    ui_img_to_rgb565_fine(src, 32, 32, dst);
    long sr = 0, sg = 0;
    int levels = 0, first = dst[0];
    for (int i = 0; i < 32 * 32; i++) {
        int r5 = dst[i] >> 11, g6 = (dst[i] >> 5) & 63;
        sr += (r5 << 3) | (r5 >> 2);
        sg += (g6 << 2) | (g6 >> 4);
        if (dst[i] != first) levels = 1;
    }
    CHECK(labs(sr - 21L * 1024) < 1024 / 2); /* Mittel auf ±0,5 genau */
    CHECK(labs(sg - 21L * 1024) < 1024 / 2);
    CHECK(levels); /* gemischt, nicht eine einzige Stufe */
    free(src);
    free(dst);
}

/* Vergrößern in einem Zug: gleiches Bild wie die einzelnen Schritte (im Mittel über 8 × 8 Pixel), Flächen exakt */
TEST(upscale_fine_matches_steps)
{
    enum { S = 29, D = 116 };
    uint8_t *src = malloc(S * S * 3), *big = malloc(D * D * 3);
    uint16_t *dst = malloc(D * D * 2);
    for (int i = 0; i < S * S; i++) src[i * 3] = (uint8_t)(i % S * 8), src[i * 3 + 1] = (uint8_t)(i / S * 8), src[i * 3 + 2] = 90;
    ui_img_resize(src, S, S, big, D, D);
    ui_img_color(big, D * D, 1.0f, 0.34f);
    ui_img_upscale_rgb565_fine(src, S, S, 0.34f, dst, D, D);
    for (int by = 0; by + 8 <= D; by += 8) {
        for (int bx = 0; bx + 8 <= D; bx += 8) {
            float want[3] = {0}, got[3] = {0};
            for (int y = by; y < by + 8; y++) {
                for (int x = bx; x < bx + 8; x++) {
                    int v = dst[y * D + x], r = v >> 11, g = (v >> 5) & 63, b = v & 31;
                    got[0] += (float)((r << 3) | (r >> 2)), got[1] += (float)((g << 2) | (g >> 4)), got[2] += (float)((b << 3) | (b >> 2));
                    for (int c = 0; c < 3; c++) want[c] += big[(y * D + x) * 3 + c];
                }
            }
            for (int c = 0; c < 3; c++) CHECK(fabsf(got[c] - want[c]) / 64 < 1.6f);
        }
    }
    free(src);
    src = solid(4, 4, 255, 0, 255);
    ui_img_upscale_rgb565_fine(src, 4, 4, 1.0f, dst, 32, 32);
    for (int i = 0; i < 32 * 32; i++) CHECK_INT(dst[i], 0xF81F);
    free(src);
    free(big);
    free(dst);
}

int main(void)
{
    printf("test_imgproc\n");
    RUN(fill_solid_color);
    RUN(rgb565_fine_keeps_mean);
    RUN(upscale_fine_matches_steps);
    RUN(fill_crops_center_square);
    RUN(fill_averages_when_shrinking);
    RUN(fill_enlarges_small_images);
    RUN(fill_from565_matches_rgb888);
    RUN(vivid_color_of_colored_cover);
    RUN(vivid_color_none_for_grey);
    RUN(vivid_color_prefers_dominant_hue);
    RUN(blur_keeps_mean_and_smooths);
    RUN(blur_solid_stays_solid);
    RUN(color_saturation_and_brightness);
    RUN(resize_solid_and_size);
    RUN(resize_keeps_left_right);
    RUN(rgb565_plain_and_dither);
    RUN(vgrad_dithered);
    RUN(halo_darkens_center_only);
    RUN(halo_tints_towards_color);
    RUN(luma_bright_weights_highlights);
    return TEST_RESULT();
}
