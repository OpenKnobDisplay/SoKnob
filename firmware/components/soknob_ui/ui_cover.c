/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_cover.c – Lade-Thread, Zuschnitt/Skalierung und Akzentfarbe (siehe ui_cover.h).
 *
 * Threading: Der Lade-Thread ruft keine LVGL-Funktionen auf (LVGL ist nicht threadsicher). Er
 * liefert nur Pixel und fertig ausgefüllte lv_image_dsc_t-Strukturen; der Zwischenspeicher und die
 * Anzeige gehören dem UI-Thread.
 *
 * Reihenfolge im Lade-Thread: Cover mit Vorrang → Hintergründe (zweiter Schritt) → vorgeladene
 * Cover (Nachbartitel) → Vorschaubilder der Listen.
 */
#include "ui_cover.h"
#include "ui_devart.h"
#include "ui_glassproc.h"
#include "ui_imgproc.h"
#include "ui_priv.h"
#include "ui_theme.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FETCH_TIMEOUT_MS 6000
#define FETCH_LOCAL_MS   2500 /* vom Lautsprecher (http): antwortet sonst in unter 0,5 s; hängt eine Verbindung, lieber neu */
#define HOLD_MS          5000 /* nach einem gescheiterten Cover so lange nichts vorladen: Das sichtbare geht vor */
#define FETCH_MAX_BYTES  (4 * 1024 * 1024)

#define PREFETCH   4  /* offene Vorlade-Anfragen */
#define DONE_MAX   4  /* fertige, noch nicht abgeholte Ergebnisse je Art */
#define CACHE_MAX  4  /* Cover im Zwischenspeicher (je Cover mit Glas- und Unschärfe-Varianten rund 3 MB PSRAM) */

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cond = PTHREAD_COND_INITIALIZER;
static pthread_t s_thread;
static volatile bool s_glass; /* Glas-Design: Glasknöpfe mitrechnen */

/* Anfragen */
static char s_wanted[SK_URL_LEN];
static bool s_has_wanted;
static char s_prefetch[PREFETCH][SK_URL_LEN];
static int s_n_prefetch;
static char s_again[SK_URL_LEN];   /* Cover neu tönen (retint), nach allem anderen */
static bool s_has_again;
static volatile bool s_mem_fail; /* Cover ließ sich nicht entpacken (Lade-Thread) → step_memory räumt auf */
static bool s_hold; /* Vorladen angehalten (HOLD_MS), siehe ui_cover_pump */
static uint32_t s_hold_t;
static char s_loading[SK_URL_LEN]; /* lädt gerade (zählt als angefragt, sonst lädt es doppelt) */
typedef struct {
    char url[SK_URL_LEN];
    uint8_t *rgb; /* eigene Kopie (466×466 RGB888) */
    bool glass;
} extras_job_t;
static extras_job_t s_jobs[DONE_MAX];
static int s_n_jobs;

/* Ergebnisse */
typedef struct {
    char url[SK_URL_LEN];
    ui_cover_t *cover; /* NULL = gescheitert */
    bool again;        /* nur neu getönt (retint) */
} cover_done_t;
static cover_done_t s_covers_done[DONE_MAX];
static int s_n_covers_done;
typedef struct {
    char url[SK_URL_LEN];
    uint16_t *blur, *backdrop, *glass;
    uint8_t *frost;
} extras_done_t;
static extras_done_t s_extras_done[DONE_MAX];
static int s_n_extras_done;

/* Vorschaubilder: Stapel offener Anfragen (neueste zuerst) und fertige Ergebnisse */
#define THUMB_PENDING 48
#define THUMB_DONE    16
static char s_thumb_want[THUMB_PENDING][SK_URL_LEN];
static int s_n_thumb_want, s_thumb_size = 172;
static struct {
    char url[SK_URL_LEN];
    uint8_t *pixels;
} s_thumb_done[THUMB_DONE];
static int s_n_thumb_done;

/* Zwischenspeicher (nur UI-Thread) */
static ui_cover_t *s_cache[CACHE_MAX];
static int s_n_cache;

/* ------------------------------------------------------------------ Vorrang für Animationen */

/* Cover dekodieren und Glas berechnen schiebt viele Bytes durch den Speicher. Auf dem Gerät teilen
 * sich das CPU-Zeichnen und dieser Thread dieselbe PSRAM-Bandbreite; läuft beides zugleich, fällt eine
 * Animation von ~25 auf ~8 Bilder/s. Deshalb wartet der Thread vor jedem schweren Schritt, bis eine
 * Weile kein großer Bildbereich mehr neu gezeichnet wurde (Lauftext und Fortschritt zählen nicht).
 * Covers erscheinen so etwas später, Animationen bleiben flüssig. */
#define QUIET_MS     200               /* so lange nach dem letzten großen Bild gilt die UI als ruhig */
#define QUIET_MAX_MS 500               /* länger wartet ein Schritt nie (sonst verhungert er; 1,5 s wirkte träge) */
#define QUIET_URGENT_MS 250            /* Cover des laufenden Titels: darauf wartet der Nutzer (Start, Wechsel) */
#define BUSY_PX      (UI_D * UI_D / 8) /* ab dieser neu gezeichneten Fläche zählt ein Bild als Animation */

static volatile uint32_t s_busy_until; /* lv_tick, bis zu dem die UI als beschäftigt gilt */
static volatile uint32_t s_work_ms;    /* Arbeitszeit des Cover-Threads (für die Bildzeit-Messung) */
static int32_t s_frame_px;             /* im laufenden Bild ungültig gemeldete Fläche (UI-Thread) */

static void invalidated_cb(lv_event_t *e)
{
    const lv_area_t *a = lv_event_get_param(e);
    if (a) s_frame_px += (int32_t)lv_area_get_size(a);
}

static void rendered_cb(lv_event_t *e)
{
    (void)e;
    if (s_frame_px >= BUSY_PX) s_busy_until = lv_tick_get() + QUIET_MS;
    s_frame_px = 0;
}

/* Cover-Thread: warten, bis die Oberfläche ruhig ist */
static uint32_t s_waited_ms; /* Cover-Thread: davon in wait_quiet verbracht */
static bool s_urgent;        /* Cover-Thread: lädt gerade das Cover des laufenden Titels */

static void wait_quiet(void)
{
    /* Beim Start läuft das Startbild ununterbrochen: mit 1,5 s je Schritt kam das erste Cover erst
     * Sekunden später. Das gewünschte Cover wartet daher nur kurz. */
    int max = s_urgent ? QUIET_URGENT_MS : QUIET_MAX_MS;
    for (int waited = 0; waited < max; waited += 20) {
        if ((int32_t)(s_busy_until - lv_tick_get()) <= 0) return;
        usleep(20 * 1000);
        s_waited_ms += 20;
    }
}

/* ------------------------------------------------------------------ Laden */

/* Bild laden und zu RGB888 dekodieren (NULL bei Fehlern) */
static bool fetch(const char *url, sk_http_resp_t *resp)
{
#ifndef ESP_PLATFORM
    /* Nur Simulator: SOKNOB_COVER=bild.jpg ersetzt jedes Cover (Lesbarkeit auf hellen Covern prüfen,
     * ohne dass am System etwas anderes laufen muss) */
    const char *fake = getenv("SOKNOB_COVER");
    if (fake && *fake && strncmp(url, "devart:", 7) != 0) {
        FILE *f = fopen(fake, "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            resp->body = n > 0 ? malloc((size_t)n + 1) : NULL;
            resp->len = resp->body ? fread(resp->body, 1, (size_t)n, f) : 0;
            fclose(f);
            if (resp->body) {
                resp->body[resp->len] = 0;
                resp->status = 200;
                return true;
            }
        }
    }
#endif
    if (sk_http_request("GET", url, NULL, NULL, 0, strncmp(url, "http://", 7) ? FETCH_TIMEOUT_MS : FETCH_LOCAL_MS,
                        FETCH_MAX_BYTES, resp) != 0) {
        printf("[cover] nicht ladbar: %.80s\n", url);
        resp->status = 0;
        return false;
    }
    if (resp->status != 200) {
        const int status = resp->status;
        printf("[cover] HTTP %d: %.80s\n", status, url);
        sk_http_free(resp);
        resp->status = status; /* der Aufrufer unterscheidet „gibt es nicht“ von „keine Verbindung“ */
        return false;
    }
    return true;
}

static uint8_t *fetch_rgb(const char *url, int *w, int *h)
{
    sk_http_resp_t resp;
    if (!fetch(url, &resp)) return NULL;
    wait_quiet();
    uint8_t *rgb = ui_cover_decode((const uint8_t *)resp.body, resp.len, w, h);
    sk_http_free(&resp);
    if (!rgb) {
        printf("[cover] Format nicht unterstützt: %.80s\n", url);
        s_mem_fail = true; /* vielleicht fehlte nur ein großer Block am Stück: vor dem nächsten Versuch aufräumen */
    }
    return rgb;
}

/* „devart:“ + je Gerät drei Zeichen: Rolle '0'…'4', Familie 'a'+n, Farbe '0'…'2' (ui_devart_sig) */
static uint8_t *render_devart(const char *sig, int size)
{
    ui_dev_part_t parts[SK_MAX_PARTS];
    int n = 0;
    for (const char *p = sig; p[0] && p[1] && p[2] && n < SK_MAX_PARTS; p += 3) {
        parts[n++] = (ui_dev_part_t){(uint8_t)(p[0] - '0'), (uint8_t)(p[1] - 'a'), (uint8_t)(p[2] - '0')};
    }
    uint8_t *rgb = malloc((size_t)size * size * 3), *px = malloc((size_t)size * size * 2);
    if (!rgb || !px || ui_devart_render(parts, n, size, rgb) != 0) {
        free(rgb);
        free(px);
        return NULL;
    }
    ui_img_fill_rgb565(rgb, size, size, (uint16_t *)px, size);
    free(rgb);
    return px;
}

static uint8_t *load_thumb(const char *url, int size)
{
    if (!strncmp(url, "devart:", 7)) return render_devart(url + 7, size); /* gezeichnet statt geladen */
    sk_http_resp_t resp;
    char small[SK_URL_LEN];
    bool ok = false, big = true;
    if (sk_small_art_url(url, small, sizeof small)) {
        ok = fetch(small, &resp);
        big = !ok && resp.status > 0; /* Server antwortet, hat die kleine Fassung aber nicht: großes Bild nehmen */
    }
    if (!ok && (!big || !fetch(url, &resp))) return NULL;
    int w = 0, h = 0, stride = 0;
    wait_quiet();
    /* Gerät: JPEG direkt zu RGB565 (640×640: 0,8 statt 1,2 MB schreiben und wieder lesen) */
    uint16_t *src565 = ui_cover_decode_565((const uint8_t *)resp.body, resp.len, &w, &h, &stride);
    uint8_t *rgb = src565 ? NULL : ui_cover_decode((const uint8_t *)resp.body, resp.len, &w, &h);
    sk_http_free(&resp);
    if (!src565 && !rgb) {
        printf("[cover] Format nicht unterstützt: %.80s\n", url);
        return NULL;
    }
    uint8_t *px = malloc((size_t)size * size * 2);
    wait_quiet(); /* Verkleinern liest das ganze dekodierte Bild aus dem PSRAM */
    if (px && src565) ui_img_fill_rgb565_from565(src565, w, h, stride, (uint16_t *)px, size);
    else if (px) ui_img_fill_rgb565(rgb, w, h, (uint16_t *)px, size);
    free(src565);
    free(rgb);
    return px;
}

static void set_dsc(lv_image_dsc_t *d, const uint16_t *px)
{
    memset(d, 0, sizeof *d);
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_RGB565;
    d->header.w = UI_D;
    d->header.h = UI_D;
    d->header.stride = UI_D * 2;
    d->data_size = UI_D * UI_D * 2;
    d->data = (const uint8_t *)px;
}

/* Akzentfarbe, in die der Lichthof getönt wird (Einstellung „Akzentfarbe“: aus dem Cover oder fest) */
static lv_color_t halo_color(const ui_cover_t *c)
{
    return ui_cfg.accent == 0 && c->has_accent ? c->accent : UI_COL_ACCENT;
}

static ui_cover_t *load(const char *url)
{
    int w = 0, h = 0;
    uint8_t *src = fetch_rgb(url, &w, &h);
    if (!src) return NULL;
    ui_cover_t *c = calloc(1, sizeof *c);
    size_t n = (size_t)UI_D * UI_D;
    if (c) {
        c->pixels = malloc(n * 2);
        c->rgb = malloc(n * 3);
    }
    if (!c || !c->pixels || !c->rgb) {
        if (c) free(c->pixels), free(c->rgb);
        free(c);
        free(src);
        return NULL;
    }
    snprintf(c->url, sizeof c->url, "%s", url);
    wait_quiet();
    ui_img_fill_rgb888(src, w, h, c->rgb, UI_D);
    /* Lichthof hinter Titel und Interpret: nur so stark, wie die Helligkeit dort verlangt (dunkle Cover
     * bleiben unverändert). Nur im angezeigten Bild; c->rgb (Glas, Hintergründe) bleibt das Original. */
    uint8_t a[3];
    c->has_accent = ui_img_vivid_color(src, w, h, a);
    if (c->has_accent) c->accent = lv_color_make(a[0], a[1], a[2]);
    free(src);
    /* Getönt in die Akzentfarbe, die beim Laden gilt (ändert sie sich, siehe retint), abgedunkelt auf
     * UI_HALO_TINT_LUMA statt Schwarz (wirkte grau) */
    lv_color_t ac = c->halo = halo_color(c);
    float la = (0.2126f * ac.red + 0.7152f * ac.green + 0.0722f * ac.blue) / 255.0f;
    float s = la > UI_HALO_TINT_LUMA ? UI_HALO_TINT_LUMA / la : 1.0f, lt = la * s;
    float l = ui_img_luma_bright_rect(c->rgb, UI_D, UI_R - 160, UI_HALO_CY - 40,
                                      UI_R + 160, UI_HALO_CY + 40, 3); /* Fläche unter dem Text */
    ui_halo_t halo = {(float)UI_R, (float)UI_HALO_CY, (float)UI_HALO_RX, (float)UI_HALO_RY,
                      l > UI_HALO_MAX_LUMA ? (UI_HALO_MAX_LUMA - lt) / (l - lt) : 1.0f,
                      {(uint8_t)(ac.red * s), (uint8_t)(ac.green * s), (uint8_t)(ac.blue * s)}};
    c->has_halo = halo.k < 1.0f;
    ui_img_to_rgb565_halo(c->rgb, UI_D, UI_D, (uint16_t *)c->pixels, &halo);
    set_dsc(&c->img, (const uint16_t *)c->pixels);
    return c;
}

/* Zweiter Schritt: Hintergründe aus dem Cover (einmal pro Titel) */
static void make_extras(const extras_job_t *job, extras_done_t *out)
{
    size_t n = (size_t)UI_D * UI_D;
    memset(out, 0, sizeof *out);
    snprintf(out->url, sizeof out->url, "%s", job->url);
    int fs = UI_GLASS_FROST_SIZE(UI_D);
    uint8_t *tmp = malloc(n * 3);
    out->frost = malloc((size_t)fs * fs * 3); /* klein, siehe UI_GLASS_FROST_SIZE */
    out->backdrop = malloc(n * 2);
    if (!tmp || !out->frost || !out->backdrop) goto fail;

    /* Titelansicht „Klassisch“ (nur in diesem Design nötig): auf ein Viertel verkleinert
     * weichzeichnen, abdunkeln (Kind „blur“) */
    if (!job->glass) {
        out->blur = malloc(n * 2);
        if (!out->blur) goto fail;
        int small = UI_D / 4;
        uint8_t *sm = malloc((size_t)small * small * 3);
        if (!sm) goto fail;
        ui_img_resize(job->rgb, UI_D, UI_D, sm, small, small);
        ui_img_blur(sm, small, small, 5.0f);
        ui_img_resize(sm, small, small, tmp, UI_D, UI_D);
        free(sm);
        float lb = ui_img_luma_bright(job->rgb, n, 7); /* helle Cover stärker abdunkeln (Lesbarkeit) */
        ui_img_color(tmp, n, 1.0f, fminf(0.4f, lb > 0 ? UI_GLASS_BACKDROP_MAX_LUMA / lb : 1));
        ui_img_to_rgb565(tmp, UI_D, UI_D, out->blur, true);
    }

    /* Glas: Frost (klein) und Menühintergrund (volle Größe, aus dem Frost vergrößert) */
    wait_quiet();
    ui_glass_make_frost(job->rgb, UI_D, out->frost);
    wait_quiet();
    ui_img_resize(out->frost, fs, fs, tmp, UI_D, UI_D);
    float lf = ui_img_luma_bright(out->frost, (size_t)fs * fs, 1); /* helle Cover stärker abdunkeln */
    ui_img_color(tmp, n, 1.0f, fminf(UI_GLASS_BACKDROP, lf > 0 ? UI_GLASS_BACKDROP_MAX_LUMA / lf : 1));
    ui_img_to_rgb565(tmp, UI_D, UI_D, out->backdrop, true);

    if (job->glass) { /* Coveransicht: Glasknöpfe und Karte auf dem fast scharfen Cover */
        uint8_t *clear = malloc(n * 3);
        out->glass = malloc(n * 2);
        if (clear && out->glass) {
            wait_quiet();
            ui_glass_make_clear(job->rgb, UI_D, clear);
            wait_quiet();
            ui_glass_playback(job->rgb, clear, UI_D, tmp);
            ui_img_to_rgb565(tmp, UI_D, UI_D, out->glass, true);
        } else {
            free(out->glass);
            out->glass = NULL;
        }
        free(clear);
    }
    free(tmp);
    return;
fail:
    free(tmp);
    free(out->frost);
    free(out->blur);
    free(out->backdrop);
    out->frost = NULL;
    out->blur = out->backdrop = NULL;
}

static void free_cover(ui_cover_t *c)
{
    if (!c) return;
    free(c->pixels);
    free(c->rgb);
    free((void *)c->blur.data);
    free((void *)c->backdrop.data);
    free((void *)c->glass.data);
    free(c->frost);
    free(c);
}

static bool queue_job(const char *url, const uint8_t *rgb, bool glass) /* Sperre muss gehalten sein */
{
    if (s_n_jobs >= DONE_MAX || !rgb) return false;
    uint8_t *copy = malloc((size_t)UI_D * UI_D * 3);
    if (!copy) return false;
    memcpy(copy, rgb, (size_t)UI_D * UI_D * 3);
    extras_job_t *j = &s_jobs[s_n_jobs++];
    snprintf(j->url, sizeof j->url, "%s", url);
    j->rgb = copy;
    j->glass = glass;
    pthread_cond_signal(&s_cond);
    return true;
}

static void *loader_main(void *arg)
{
    (void)arg;
    for (;;) {
        char url[SK_URL_LEN];
        pthread_mutex_lock(&s_lock);
        for (;;) {
            bool cover_room = s_n_covers_done < DONE_MAX;
            if (cover_room && s_has_wanted) break;
            if (s_n_jobs && s_n_extras_done < DONE_MAX) break;
            if (cover_room && ((s_n_prefetch && !s_hold) || s_has_again)) break;
            if (s_n_thumb_want && s_n_thumb_done < THUMB_DONE) break;
            pthread_cond_wait(&s_cond, &s_lock);
        }
        uint32_t t_work = lv_tick_get();
        s_waited_ms = 0;
        if (s_n_covers_done < DONE_MAX && (s_has_wanted || ((!s_n_jobs || s_n_extras_done >= DONE_MAX) &&
                                                              ((s_n_prefetch && !s_hold) || s_has_again)))) {
            /* großes Cover: Vorrang vor Vorladen */
            s_urgent = s_has_wanted;
            bool again = false;
            if (s_has_wanted) {
                snprintf(url, sizeof url, "%s", s_wanted);
                s_has_wanted = false;
            } else if (s_n_prefetch && !s_hold) {
                snprintf(url, sizeof url, "%s", s_prefetch[--s_n_prefetch]);
            } else {
                snprintf(url, sizeof url, "%s", s_again);
                s_has_again = false;
                again = true;
            }
            snprintf(s_loading, sizeof s_loading, "%s", url);
            pthread_mutex_unlock(&s_lock);
            ui_cover_t *c = load(url);
            pthread_mutex_lock(&s_lock);
            s_loading[0] = 0;
            s_urgent = false;
            if (!again) {
                s_hold = !c;
                s_hold_t = lv_tick_get();
            }
            cover_done_t *d = &s_covers_done[s_n_covers_done++];
            snprintf(d->url, sizeof d->url, "%s", url);
            d->cover = c;
            d->again = again;
            if (c && !again) queue_job(url, c->rgb, s_glass);
            pthread_mutex_unlock(&s_lock);
            s_work_ms += lv_tick_elaps(t_work) - s_waited_ms; /* ohne Warten, mit Laden übers Netz */
            continue;
        }
        if (s_n_jobs && s_n_extras_done < DONE_MAX) { /* Hintergründe (ältester Auftrag zuerst) */
            extras_job_t job = s_jobs[0];
            memmove(s_jobs, s_jobs + 1, (size_t)(--s_n_jobs) * sizeof s_jobs[0]);
            pthread_mutex_unlock(&s_lock);
            extras_done_t out;
            make_extras(&job, &out);
            free(job.rgb);
            pthread_mutex_lock(&s_lock);
            s_extras_done[s_n_extras_done++] = out;
            pthread_mutex_unlock(&s_lock);
            s_work_ms += lv_tick_elaps(t_work) - s_waited_ms; /* ohne Warten, mit Laden übers Netz */
            continue;
        }
        /* sonst ein Vorschaubild */
        snprintf(url, sizeof url, "%s", s_thumb_want[--s_n_thumb_want]);
        int size = s_thumb_size;
        pthread_mutex_unlock(&s_lock);
        uint8_t *px = load_thumb(url, size);
        pthread_mutex_lock(&s_lock);
        snprintf(s_thumb_done[s_n_thumb_done].url, SK_URL_LEN, "%s", url);
        s_thumb_done[s_n_thumb_done++].pixels = px;
        pthread_mutex_unlock(&s_lock);
        s_work_ms += lv_tick_elaps(t_work) - s_waited_ms; /* ohne Warten, mit Laden übers Netz */
    }
    return NULL;
}

uint32_t ui_cover_work_ms(void)
{
    uint32_t v = s_work_ms;
    s_work_ms = 0;
    return v;
}

bool ui_cover_init(void)
{
    lv_display_t *disp = lv_display_get_default();
    if (disp) {
        lv_display_add_event_cb(disp, invalidated_cb, LV_EVENT_INVALIDATE_AREA, NULL);
        lv_display_add_event_cb(disp, rendered_cb, LV_EVENT_RENDER_READY, NULL);
    }
    return pthread_create(&s_thread, NULL, loader_main, NULL) == 0;
}

/* ------------------------------------------------------------------ Zwischenspeicher (UI-Thread) */

static void drop(int i);

/* Gescheiterte Cover (Netz noch nicht bereit, Lautsprecher kurz weg) nach dieser Zeit erneut laden;
 * sonst blieb das Cover bis zum nächsten Titel leer. Die ersten Male schnell: Meist war nur das WLAN kurz weg. */
#define FAILED_RETRY_MS 8000
#define FAILED_QUICK_MS 1500
#define FAILED_QUICK_N  8

static int s_fail_n; /* so viele Cover scheiterten hintereinander */

static ui_cover_t *find(const char *url)
{
    for (int i = 0; i < s_n_cache; i++) {
        if (strcmp(s_cache[i]->url, url) != 0) continue;
        if (s_cache[i]->failed && lv_tick_diff(lv_tick_get(), s_cache[i]->failed_at) > s_cache[i]->retry_ms) {
            drop(i);
            return NULL;
        }
        return s_cache[i];
    }
    return NULL;
}

static bool requested(const char *url) /* Sperre muss gehalten sein */
{
    if (s_has_wanted && !strcmp(s_wanted, url)) return true;
    if (!strcmp(s_loading, url)) return true;
    for (int i = 0; i < s_n_prefetch; i++) {
        if (!strcmp(s_prefetch[i], url)) return true;
    }
    for (int i = 0; i < s_n_covers_done; i++) {
        if (!strcmp(s_covers_done[i].url, url)) return true;
    }
    return false;
}

static void drop(int i)
{
    ui_cover_t *c = s_cache[i];
    lv_image_cache_drop(&c->img);
    if (c->has_extras) {
        lv_image_cache_drop(&c->blur);
        lv_image_cache_drop(&c->backdrop);
    }
    if (c->has_glass) lv_image_cache_drop(&c->glass);
    free_cover(c);
    s_cache[i] = s_cache[--s_n_cache];
}

static void insert(ui_cover_t *c)
{
    uint32_t now = lv_tick_get();
    c->used = now;
    while (s_n_cache >= CACHE_MAX) { /* am längsten ungenutztes verdrängen, nichts gerade Sichtbares */
        int oldest = -1;
        for (int i = 0; i < s_n_cache; i++) {
            if (lv_tick_diff(now, s_cache[i]->used) < UI_COVER_KEEP_MS) continue;
            if (oldest < 0 || lv_tick_diff(now, s_cache[i]->used) > lv_tick_diff(now, s_cache[oldest]->used)) oldest = i;
        }
        if (oldest < 0) {
            free_cover(c); /* alles in Gebrauch: neues verwerfen (wird bei Bedarf neu geladen) */
            return;
        }
        drop(oldest);
    }
    s_cache[s_n_cache++] = c;
}

void ui_cover_set_glass(bool on)
{
    s_glass = on;
}

void ui_cover_want(const char *url)
{
    if (!url || !url[0] || find(url)) return;
    pthread_mutex_lock(&s_lock);
    /* Vorrang geben, solange es nicht schon Vorrang hat oder gerade lädt. Früher zählte „steht im
     * Vorladen“ als erledigt: ui_cover_get() (in jedem Takt) stellte das Cover des laufenden Titels dort
     * ein, und es kam erst nach den Nachbartiteln an die Reihe – nach dem Start dauerte es lange. */
    if (!(s_has_wanted && !strcmp(s_wanted, url)) && strcmp(s_loading, url) != 0) {
        /* aus dem Vorladen nach vorn holen */
        for (int i = 0; i < s_n_prefetch; i++) {
            if (!strcmp(s_prefetch[i], url)) {
                memmove(s_prefetch[i], s_prefetch[i + 1], (size_t)(s_n_prefetch - i - 1) * SK_URL_LEN);
                s_n_prefetch--;
                break;
            }
        }
        bool done = false;
        for (int i = 0; i < s_n_covers_done; i++) done |= !strcmp(s_covers_done[i].url, url);
        if (!done) {
            snprintf(s_wanted, sizeof s_wanted, "%s", url);
            s_has_wanted = true;
            pthread_cond_signal(&s_cond);
        }
    }
    pthread_mutex_unlock(&s_lock);
}

ui_cover_t *ui_cover_get(const char *url)
{
    if (!url || !url[0]) return NULL;
    ui_cover_t *c = find(url);
    if (c) {
        c->used = lv_tick_get();
        if (s_glass && !c->failed && c->has_extras && !c->has_glass && !c->glass_asked) {
            /* Glas wurde eingeschaltet: Glasknöpfe für dieses Cover nachrechnen */
            pthread_mutex_lock(&s_lock);
            c->glass_asked = queue_job(c->url, c->rgb, true);
            pthread_mutex_unlock(&s_lock);
        }
        return c;
    }
    pthread_mutex_lock(&s_lock);
    if (!requested(url)) {
        if (s_n_prefetch == PREFETCH) { /* voll: älteste Anfrage verwerfen */
            memmove(s_prefetch[0], s_prefetch[1], (size_t)(PREFETCH - 1) * SK_URL_LEN);
            s_n_prefetch--;
        }
        snprintf(s_prefetch[s_n_prefetch++], SK_URL_LEN, "%s", url);
        pthread_cond_signal(&s_cond);
    }
    pthread_mutex_unlock(&s_lock);
    return NULL;
}

/* Neue Akzentfarbe: Der Lichthof steckt im fertigen Bild, und die Quelle (rgb) ist dann schon freigegeben.
 * Deshalb lädt der Cover-Thread das Bild nebenbei noch einmal; bis es da ist, bleibt das alte stehen.
 * Eins nach dem anderen, zuerst das zuletzt benutzte, und erst wenn die Farbe fertig ausgewählt ist. */
static bool s_retinting;            /* Auftrag läuft */
static uint32_t s_retint_failed_at; /* nach einem Fehler FAILED_RETRY_MS warten (0 = keiner) */

static void retint_request(void)
{
    if (s_retinting || ui_editing) return;
    if (s_retint_failed_at && lv_tick_elaps(s_retint_failed_at) < FAILED_RETRY_MS) return;
    s_retint_failed_at = 0;
    ui_cover_t *best = NULL;
    for (int i = 0; i < s_n_cache; i++) {
        ui_cover_t *c = s_cache[i];
        if (c->failed || !c->has_halo || lv_color_eq(c->halo, halo_color(c))) continue;
        if (!best || (int32_t)(c->used - best->used) > 0) best = c;
    }
    if (!best) return;
    s_retinting = true;
    pthread_mutex_lock(&s_lock);
    snprintf(s_again, sizeof s_again, "%s", best->url);
    s_has_again = true;
    pthread_cond_signal(&s_cond);
    pthread_mutex_unlock(&s_lock);
}

/* Nur die Bildpunkte tauschen: Die Oberfläche hält Zeiger auf das Cover, die Hintergründe bleiben gültig */
static void retint_done(const char *url, ui_cover_t *neu)
{
    s_retinting = false;
    if (!neu) {
        s_retint_failed_at = lv_tick_get() | 1;
        return;
    }
    ui_cover_t *c = find(url);
    if (c && !c->failed) { /* sonst inzwischen verdrängt */
        uint8_t *px = c->pixels;
        c->pixels = neu->pixels;
        neu->pixels = px;
        c->halo = neu->halo;
        lv_image_cache_drop(&c->img);
        set_dsc(&c->img, (const uint16_t *)c->pixels);
        lv_obj_invalidate(lv_screen_active());
    }
    free_cover(neu);
}

/* Wird der Speicher knapp, erst Vorschaubilder freigeben (schnell wieder da), dann große Cover, die niemand zeigt.
 * Ohne das scheiterte das Entpacken: Nach langem Blättern belegen Vorschaubilder bis zu 5,7 MB. */
#define MEM_CHECK_MS 300
static void step_memory(void)
{
    static uint32_t last;
    const uint32_t now = lv_tick_get();
    if (lv_tick_diff(now, last) < MEM_CHECK_MS) return;
    last = now;
    if (!s_mem_fail && !ui_cover_mem_low()) return;
    s_mem_fail = false;
    const int thumbs = ui_thumbs_trim();
    int covers = 0;
    for (int i = s_n_cache - 1; !thumbs && i >= 0; i--) {
        if (s_cache[i]->failed || lv_tick_diff(now, s_cache[i]->used) < UI_COVER_KEEP_MS) continue;
        drop(i);
        covers++;
    }
    if (thumbs || covers) printf("[cover] Speicher knapp: %d Vorschaubilder und %d Cover freigegeben\n", thumbs, covers);
}

bool ui_cover_pump(void)
{
    step_memory();
    retint_request();
    bool any = false;
    pthread_mutex_lock(&s_lock);
    cover_done_t covers[DONE_MAX];
    extras_done_t extras[DONE_MAX];
    int nc = s_n_covers_done, ne = s_n_extras_done;
    memcpy(covers, s_covers_done, sizeof covers);
    memcpy(extras, s_extras_done, sizeof extras);
    s_n_covers_done = s_n_extras_done = 0;
    bool go = s_hold && lv_tick_elaps(s_hold_t) > HOLD_MS;
    if (go) s_hold = false;
    if (nc || ne || go) pthread_cond_signal(&s_cond); /* Platz frei bzw. Vorladen wieder erlaubt: weiterladen */
    pthread_mutex_unlock(&s_lock);

    for (int i = 0; i < nc; i++) {
        any = true;
        if (covers[i].again) {
            retint_done(covers[i].url, covers[i].cover);
            continue;
        }
        ui_cover_t *old = find(covers[i].url);
        if (old) { /* doppelt geladen */
            free_cover(covers[i].cover);
            continue;
        }
        ui_cover_t *c = covers[i].cover;
        if (!c) { /* gescheitert: als solches merken, damit niemand weiter wartet */
            c = calloc(1, sizeof *c);
            if (!c) continue;
            memcpy(c->url, covers[i].url, sizeof c->url); /* beide SK_URL_LEN groß */
            c->failed = true;
            c->failed_at = lv_tick_get();
            c->retry_ms = ++s_fail_n <= FAILED_QUICK_N ? FAILED_QUICK_MS : FAILED_RETRY_MS;
        } else {
            s_fail_n = 0;
        }
        insert(c);
    }
    for (int i = 0; i < ne; i++) {
        extras_done_t *e = &extras[i];
        ui_cover_t *c = find(e->url);
        any = true;
        if (!c || c->failed || !e->frost) {
            free(e->blur), free(e->backdrop), free(e->glass), free(e->frost);
            continue;
        }
        if (!c->has_extras) {
            if (e->blur) set_dsc(&c->blur, e->blur); /* nur im Design „Klassisch“ berechnet */
            set_dsc(&c->backdrop, e->backdrop);
            c->frost = e->frost;
            c->has_extras = true;
        } else { /* nur nachgerechnete Glasknöpfe übernehmen */
            free(e->blur), free(e->backdrop), free(e->frost);
        }
        if (e->glass && !c->has_glass) {
            set_dsc(&c->glass, e->glass);
            c->has_glass = true;
        } else {
            free(e->glass);
        }
        if (c->has_glass && c->rgb) { /* alles berechnet: die RGB888-Quelle (651 KB) wird nicht mehr gebraucht */
            free(c->rgb);
            c->rgb = NULL;
        }
    }
    return any;
}

void ui_cover_request_thumb(const char *url, int size)
{
    if (!url || !url[0]) return;
    pthread_mutex_lock(&s_lock);
    s_thumb_size = size;
    for (int i = 0; i < s_n_thumb_want; i++) { /* schon offen: nach oben holen */
        if (!strcmp(s_thumb_want[i], url)) {
            memmove(s_thumb_want[i], s_thumb_want[i + 1], (size_t)(s_n_thumb_want - i - 1) * SK_URL_LEN);
            s_n_thumb_want--;
            break;
        }
    }
    if (s_n_thumb_want == THUMB_PENDING) { /* voll: älteste Anfrage verwerfen */
        memmove(s_thumb_want[0], s_thumb_want[1], (size_t)(THUMB_PENDING - 1) * SK_URL_LEN);
        s_n_thumb_want--;
    }
    snprintf(s_thumb_want[s_n_thumb_want++], SK_URL_LEN, "%s", url);
    pthread_cond_signal(&s_cond);
    pthread_mutex_unlock(&s_lock);
}

void ui_cover_cancel_thumb(const char *url)
{
    if (!url || !url[0]) return;
    pthread_mutex_lock(&s_lock);
    for (int i = 0; i < s_n_thumb_want; i++) {
        if (!strcmp(s_thumb_want[i], url)) {
            memmove(s_thumb_want[i], s_thumb_want[i + 1], (size_t)(s_n_thumb_want - i - 1) * SK_URL_LEN);
            s_n_thumb_want--;
            break;
        }
    }
    pthread_mutex_unlock(&s_lock);
}

bool ui_cover_poll_thumb(char url[SK_URL_LEN], uint8_t **pixels)
{
    bool has = false;
    pthread_mutex_lock(&s_lock);
    if (s_n_thumb_done > 0) {
        s_n_thumb_done--;
        snprintf(url, SK_URL_LEN, "%s", s_thumb_done[s_n_thumb_done].url);
        *pixels = s_thumb_done[s_n_thumb_done].pixels;
        has = true;
        pthread_cond_signal(&s_cond); /* Platz frei: weiterladen */
    }
    pthread_mutex_unlock(&s_lock);
    return has;
}

