/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_cover_decode_sw.c – Software-Dekodierung mit den in LVGL enthaltenen Bibliotheken:
 * TJpgDec (JPEG, nur Baseline, kein Progressive) und LodePNG.
 *
 * Wird im Simulator verwendet. Auf dem ESP32-P4 kommt eine Variante mit dem Hardware-JPEG-Decoder
 * (esp_driver_jpeg) dazu; diese Datei bleibt als Rückfallebene für PNG.
 */
#include "ui_cover.h"

#include "src/libs/lodepng/lodepng.h"
#include "src/libs/tjpgd/tjpgd.h"

#include <stdlib.h>
#include <string.h>

#define JPEG_POOL_SIZE (32 * 1024) /* Arbeitsspeicher für TJpgDec */
#define MAX_PIXELS (4096 * 4096)

typedef struct {
    const uint8_t *data;
    size_t len, pos;
    uint8_t *out; /* RGB888, width × height */
    int width;
} jpeg_io_t;

/* TJpgDec fragt Eingabedaten in Stücken an (buf == NULL: überspringen) */
static size_t jpeg_in(JDEC *jd, uint8_t *buf, size_t n)
{
    jpeg_io_t *io = jd->device;
    if (n > io->len - io->pos) n = io->len - io->pos;
    if (buf) memcpy(buf, io->data + io->pos, n);
    io->pos += n;
    return n;
}

/* … und liefert fertige Blöcke (MCUs). Achtung: Die TJpgDec-Kopie in LVGL ist so geändert, dass sie
 * B, G, R liefert (LVGLs eigene Reihenfolge), nicht R, G, B wie das Original. Hier zurücktauschen. */
static int jpeg_out(JDEC *jd, void *bitmap, JRECT *r)
{
    jpeg_io_t *io = jd->device;
    const uint8_t *src = bitmap;
    int n = r->right - r->left + 1;
    for (int y = r->top; y <= r->bottom; y++) {
        uint8_t *dst = io->out + ((size_t)y * io->width + r->left) * 3;
        for (int x = 0; x < n; x++, src += 3, dst += 3) {
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
        }
    }
    return 1;
}

static uint8_t *decode_jpeg(const uint8_t *data, size_t len, int *w, int *h)
{
    void *pool = malloc(JPEG_POOL_SIZE);
    JDEC jd;
    jpeg_io_t io = {.data = data, .len = len};
    uint8_t *out = NULL;
    if (pool && jd_prepare(&jd, jpeg_in, pool, JPEG_POOL_SIZE, &io) == JDR_OK &&
        (size_t)jd.width * jd.height <= MAX_PIXELS) {
        io.width = jd.width;
        io.out = out = calloc((size_t)jd.width * jd.height, 3);
        if (out && jd_decomp(&jd, jpeg_out, 0) == JDR_OK) {
            *w = jd.width;
            *h = jd.height;
        } else {
            free(out);
            out = NULL;
        }
    }
    free(pool);
    return out;
}

/* Standard: Software. Das Gerät ersetzt ui_cover_decode durch den Hardware-Dekoder (main/sk_jpeg.c);
 * „weak“ heißt: Gibt es eine zweite Definition, nimmt der Linker die andere. */
__attribute__((weak)) uint8_t *ui_cover_decode(const uint8_t *data, size_t len, int *w, int *h)
{
    return ui_cover_decode_sw(data, len, w, h);
}

/* Standard: Speicher ist nie knapp (PC) */
__attribute__((weak)) bool ui_cover_mem_low(void)
{
    return false;
}

/* Standard: kein direkter RGB565-Weg (Software und Simulator dekodieren zu RGB888) */
__attribute__((weak)) uint16_t *ui_cover_decode_565(const uint8_t *data, size_t len, int *w, int *h, int *stride)
{
    (void)data, (void)len, (void)w, (void)h, (void)stride;
    return NULL;
}

uint8_t *ui_cover_decode_sw(const uint8_t *data, size_t len, int *w, int *h)
{
    if (len > 3 && data[0] == 0xFF && data[1] == 0xD8) {
        return decode_jpeg(data, len, w, h);
    }
    if (len > 8 && memcmp(data, "\x89PNG", 4) == 0) {
        /* Achtung: Die LodePNG-Kopie in LVGL liefert kein rohes Pixelfeld, sondern einen
         * lv_draw_buf_t (Zeilenabstand 4 × Breite). Mit decode32 liegen darin RGBA-Pixel ohne Lücken.
         * Der Puffer kommt aus lv_malloc (clib malloc) und ist damit auch im Lade-Thread sicher. */
        unsigned char *out = NULL;
        unsigned pw = 0, ph = 0;
        if (lodepng_decode32(&out, &pw, &ph, data, len) != 0 || !out) {
            if (out) lv_draw_buf_destroy((lv_draw_buf_t *)out);
            return NULL;
        }
        lv_draw_buf_t *buf = (lv_draw_buf_t *)out;
        uint8_t *rgb = (size_t)pw * ph <= MAX_PIXELS ? malloc((size_t)pw * ph * 3) : NULL;
        for (size_t y = 0; rgb && y < ph; y++) {
            const uint8_t *src = buf->data + y * buf->header.stride;
            uint8_t *dst = rgb + y * pw * 3;
            for (size_t x = 0; x < pw; x++, src += 4, dst += 3) { /* Transparenz auf Schwarz */
                dst[0] = (uint8_t)(src[0] * src[3] / 255);
                dst[1] = (uint8_t)(src[1] * src[3] / 255);
                dst[2] = (uint8_t)(src[2] * src[3] / 255);
            }
        }
        lv_draw_buf_destroy(buf);
        if (rgb) {
            *w = (int)pw;
            *h = (int)ph;
        }
        return rgb;
    }
    return NULL; /* WebP, GIF … werden nicht unterstützt */
}
