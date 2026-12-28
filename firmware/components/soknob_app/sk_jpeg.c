/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_jpeg.c – Cover mit dem JPEG-Dekoder des ESP32-P4 statt in Software.
 *
 * Ersetzt ui_cover_decode() der Oberfläche (dort „weak“). Ein 640×640-Cover braucht in Software
 * (TJpgDec) auf dem Gerät ~250 ms und bremst dabei über den Speicherbus die Animationen; die Hardware
 * schafft es in wenigen Millisekunden. Was sie nicht kann (PNG, progressive JPEGs, Graustufen),
 * übernimmt weiter die Software (ui_cover_decode_sw).
 *
 * Der Dekoder schreibt per DMA und braucht dafür ausgerichtete Puffer (jpeg_alloc_decoder_mem). Bei
 * JPEGs mit Farbunterabtastung (4:2:0, 4:2:2) füllt er Breite und Höhe auf Vielfache von 16 auf; das
 * Ergebnis wird dann auf die echte Größe zugeschnitten.
 *
 * Vorschaubilder holt ui_cover_decode_565() direkt als RGB565: 2 statt 3 Byte je Pixel beim Schreiben
 * und beim Verkleinern lesen, weniger Last auf dem PSRAM, aus dem auch das Display liest. Die
 * Byte-Reihenfolge prüft das erste Bild gegen die Software; passt sie nicht, bleibt es bei RGB888.
 */
#include <stdlib.h>
#include <string.h>

#include "driver/jpeg_decode.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "ui_cover.h"

static const char *TAG = "sk_jpeg";
static jpeg_decoder_handle_t s_dec;
static bool s_failed;  /* Hardware nicht verfügbar: nur noch Software */
static int s_checked;  /* erste Bilder mit der Software vergleichen (Farbreihenfolge prüfen) */
/* RGB565-Weg: 0 ungeprüft, 1 passt, -1 abgeschaltet. Am Gerät geprüft (18.12., Abweichung 10,3 < 12),
 * daher ohne Fehlersuche gleich „passt“: Die Prüfung dekodiert jedes Mal in Software (teuer beim Start). */
#if CONFIG_SOKNOB_JPEG_CHECK
static int s_565;
#else
static int s_565 = 1;
#endif

#if CONFIG_SOKNOB_JPEG_CHECK
/* Mittlere Abweichung je Kanal zwischen Hardware und Software loggen */
static void compare_with_sw(const uint8_t *data, size_t len, const uint8_t *hw, int w, int h)
{
    int sw_w = 0, sw_h = 0;
    uint8_t *sw = ui_cover_decode_sw(data, len, &sw_w, &sw_h);
    if (!sw) return;
    if (sw_w == w && sw_h == h) {
        uint64_t d[3] = {0}, swap = 0;
        size_t n = (size_t)w * h;
        for (size_t i = 0; i < n; i++) {
            for (int c = 0; c < 3; c++) d[c] += (uint64_t)abs(hw[i * 3 + c] - sw[i * 3 + c]);
            swap += (uint64_t)abs(hw[i * 3] - sw[i * 3 + 2]); /* R der Hardware gegen B der Software */
        }
        ESP_LOGI(TAG, "Prüfung gegen Software (%dx%d): Abweichung R %.1f G %.1f B %.1f, R↔B %.1f", w, h,
                 (double)d[0] / n, (double)d[1] / n, (double)d[2] / n, (double)swap / n);
    }
    free(sw);
}
#endif

/* Dekodiert in den DMA-Puffer des Dekoders und gibt ihn zurück (mit free() freigeben); Zeilenlänge in
 * *stride Pixeln (aufgefüllt oder genau). bpp: 3 = RGB888, 2 = RGB565. */
static uint8_t *decode_raw(const uint8_t *data, size_t len, int bpp, int *w, int *h, int *stride)
{
    jpeg_decode_picture_info_t info;
    if (jpeg_decoder_get_info(data, (uint32_t)len, &info) != ESP_OK || !info.width || !info.height) return NULL;
    if (info.sample_method == JPEG_DOWN_SAMPLING_GRAY) return NULL; /* Graustufen: Software */
    if (!s_dec) {
        const jpeg_decode_engine_cfg_t cfg = {.timeout_ms = 200};
        if (jpeg_new_decoder_engine(&cfg, &s_dec) != ESP_OK) {
            ESP_LOGW(TAG, "Hardware-Dekoder nicht verfügbar – Software");
            s_failed = true;
            return NULL;
        }
    }
    /* aufgefüllte Maße je nach Unterabtastung: 4:2:0 auf 16×16, 4:2:2 auf 16×8, 4:4:4 auf 8×8 */
    uint32_t ax = info.sample_method == JPEG_DOWN_SAMPLING_YUV444 ? 8 : 16;
    uint32_t ay = info.sample_method == JPEG_DOWN_SAMPLING_YUV420 ? 16 : 8;
    uint32_t pw = (info.width + ax - 1) / ax * ax, ph = (info.height + ay - 1) / ay * ay;
    size_t in_cap = 0, out_cap = 0;
    const jpeg_decode_memory_alloc_cfg_t in_cfg = {.buffer_direction = JPEG_DEC_ALLOC_INPUT_BUFFER};
    const jpeg_decode_memory_alloc_cfg_t out_cfg = {.buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER};
    uint8_t *in = jpeg_alloc_decoder_mem(len, &in_cfg, &in_cap);
    uint8_t *out = jpeg_alloc_decoder_mem((size_t)pw * ph * bpp, &out_cfg, &out_cap);
    uint32_t stride_px = 0;
    if (in && out) {
        memcpy(in, data, len);
        /* RGB565 ohne Umsortieren (BGR) = Pixel als uint16_t wie in LVGL; geprüft in check_565() */
        const jpeg_decode_cfg_t dcfg = {
            .output_format = bpp == 2 ? JPEG_DECODE_OUT_FORMAT_RGB565 : JPEG_DECODE_OUT_FORMAT_RGB888,
            .rgb_order = bpp == 2 ? JPEG_DEC_RGB_ELEMENT_ORDER_BGR : JPEG_DEC_RGB_ELEMENT_ORDER_RGB,
            .conv_std = JPEG_YUV_RGB_CONV_STD_BT601,
        };
        uint32_t out_len = 0;
        if (jpeg_decoder_process(s_dec, &dcfg, in, (uint32_t)len, out, (uint32_t)out_cap, &out_len) == ESP_OK) {
            /* Zeilenlänge: aufgefüllt (pw) oder genau (Breite), je nachdem, was geliefert wurde */
            stride_px = out_len == (size_t)pw * ph * bpp ? pw : out_len == (size_t)info.width * info.height * bpp
                            ? info.width : 0;
            if (!stride_px) ESP_LOGW(TAG, "unerwartete Größe %lu für %lux%lu", (unsigned long)out_len,
                                     (unsigned long)info.width, (unsigned long)info.height);
        }
    }
    free(in);
    if (!stride_px) {
        free(out);
        return NULL;
    }
    *w = (int)info.width;
    *h = (int)info.height;
    *stride = (int)stride_px;
    return out;
}

/* RGB888 auf die echte Breite zugeschnitten (ohne Auffüllung), wie ui_cover_decode_sw */
static uint8_t *decode_hw(const uint8_t *data, size_t len, int *w, int *h)
{
    int stride = 0;
    uint8_t *out = decode_raw(data, len, 3, w, h, &stride);
    if (!out) return NULL;
    if (stride == *w) return out; /* Normalfall 640×640: nichts zuzuschneiden, spart 1,2 MB und das Kopieren */
    uint8_t *rgb = malloc((size_t)*w * *h * 3);
    for (int y = 0; rgb && y < *h; y++) {
        memcpy(rgb + (size_t)y * *w * 3, out + (size_t)y * stride * 3, (size_t)*w * 3);
    }
    free(out);
    return rgb;
}

#if CONFIG_SOKNOB_JPEG_CHECK
/* Erstes RGB565-Bild gegen die Software prüfen: Passt die Reihenfolge (Pixel als uint16_t, Rot oben)?
 * Verglichen werden auch vertauschte Bytes und vertauschtes Rot/Blau, damit das Log zeigt, was passt. */
static bool check_565(const uint8_t *data, size_t len, const uint16_t *px, int w, int h, int stride)
{
    int sw_w = 0, sw_h = 0;
    uint8_t *sw = ui_cover_decode_sw(data, len, &sw_w, &sw_h);
    /* nicht prüfbar: dieses Bild über RGB888, beim nächsten noch einmal prüfen */
    if (!sw) return false;
    if (sw_w != w || sw_h != h) {
        free(sw);
        return false;
    }
    uint64_t d[4] = {0}; /* so wie geliefert, Bytes getauscht, Rot/Blau getauscht, beides */
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint8_t *q = sw + ((size_t)y * w + x) * 3;
            uint16_t v = px[(size_t)y * stride + x];
            for (int k = 0; k < 4; k++) {
                uint16_t u = (k & 1) ? (uint16_t)(v << 8 | v >> 8) : v;
                int r = (u >> 11) << 3, g = ((u >> 5) & 0x3F) << 2, b = (u & 0x1F) << 3;
                if (k & 2) {
                    int t = r;
                    r = b;
                    b = t;
                }
                d[k] += (uint64_t)(abs(r - q[0]) + abs(g - q[1]) + abs(b - q[2]));
            }
        }
    }
    free(sw);
    double n = 3.0 * w * h, m[4];
    int best = 0;
    for (int k = 0; k < 4; k++) {
        m[k] = d[k] / n;
        if (m[k] < m[best]) best = k;
    }
    ESP_LOGI(TAG, "RGB565-Prüfung (%dx%d): Abweichung %.1f, Bytes getauscht %.1f, R↔B %.1f, beides %.1f", w, h,
             m[0], m[1], m[2], m[3]);
    if (best == 0 && m[0] < 12.0) {
        s_565 = 1;
    } else {
        s_565 = -1;
        ESP_LOGW(TAG, "RGB565 vom Hardware-Dekoder passt nicht (beste Variante %d) – Vorschaubilder über RGB888",
                 best);
    }
    return s_565 == 1;
}
#endif

/* Ein Cover braucht beim Entpacken und für die Glas- und Unschärfe-Varianten rund 3 MB, dazu Reserve für zerstückelten
 * Speicher. Nur der gespeicherte Zähler (wenige µs), nie heap_caps_get_largest_free_block(): Das läuft bei gesperrten
 * Interrupts über alle Blöcke (1–3 ms), das Display flackert. */
#define MEM_LOW_FREE (5 * 1024 * 1024)

bool ui_cover_mem_low(void)
{
    return heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < MEM_LOW_FREE;
}

uint16_t *ui_cover_decode_565(const uint8_t *data, size_t len, int *w, int *h, int *stride)
{
    if (s_failed || s_565 < 0 || len <= 3 || data[0] != 0xFF || data[1] != 0xD8) return NULL;
    uint8_t *px = decode_raw(data, len, 2, w, h, stride);
#if CONFIG_SOKNOB_JPEG_CHECK
    if (px && !s_565 && !check_565(data, len, (const uint16_t *)px, *w, *h, *stride)) {
        free(px);
        return NULL; /* Aufrufer nimmt ui_cover_decode (RGB888) */
    }
#endif
    return (uint16_t *)px; /* decode_raw liefert Bytes; bei 2 Bytes je Pixel sind es RGB565-Werte */
}

uint8_t *ui_cover_decode(const uint8_t *data, size_t len, int *w, int *h)
{
    if (!s_failed && len > 3 && data[0] == 0xFF && data[1] == 0xD8) {
        int64_t t0 = esp_timer_get_time();
        uint8_t *rgb = decode_hw(data, len, w, h);
        if (rgb) {
            if (s_checked < 2) { /* Dauer der ersten Bilder loggen; Software-Vergleich nur zur Fehlersuche */
                s_checked++;
                ESP_LOGI(TAG, "Hardware: %dx%d in %.1f ms", *w, *h, (esp_timer_get_time() - t0) / 1000.0);
#if CONFIG_SOKNOB_JPEG_CHECK
                compare_with_sw(data, len, rgb, *w, *h);
#endif
            }
            return rgb;
        }
    }
    return ui_cover_decode_sw(data, len, w, h);
}
