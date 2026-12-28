/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_thumbs.c – Vorschaubilder für Listen (images.get(url, "thumb", size) im Emulator).
 *
 * Jedes Bild wird einmal in UI_THUMB_SIZE geladen und als RGB565 gehalten; kleinere Größen
 * (Nachbarn im Karussell, Zeilen) skaliert LVGL beim Zeichnen – auf dem ESP32-P4 erledigt das die PPA.
 *
 * Adressen „devart:…“ sind keine Bilder aus dem Netz, sondern gezeichnete Lautsprecher einer
 * Raumkachel (ui_devart.c): Der Cover-Thread rechnet sie statt zu laden, danach liegen sie im selben
 * Zwischenspeicher.
 *
 * Adressen „ph:<Name>“ sind Platzhalter (Farbverlauf ohne Cover, ui_thumb_placeholder): einmal mit Raster
 * gerechnet, damit der dunkle Verlauf in RGB565 keine Stufen zeigt. Pro Bild nur Kopieren wie bei Covern.
 *
 * Der Zwischenspeicher fasst THUMB_CACHE Bilder. Ist er voll, fliegt das am längsten nicht mehr
 * angezeigte Bild heraus – aber nie eines, das in den letzten Sekunden noch zu sehen war (sonst
 * zeigte ein LVGL-Bildobjekt auf freigegebenen Speicher).
 */
#include "ui_priv.h"
#include "ui_devart.h"
#include "ui_imgproc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define THUMB_CACHE   96
#define KEEP_MS       4000 /* so lange nach der letzten Anzeige bleibt ein Bild sicher erhalten */
#define RETRY_MS      15000 /* Anfrage erneut stellen (sie kann aus der vollen Warteschlange gefallen sein) */
#define FAILED_MS     1500  /* Laden gescheitert: so bald erneut, meist steht nur das WLAN noch nicht (Start, Wecken) … */
#define FAILED_N      8     /* … aber nur so oft, danach alle RETRY_MS */
#define CANCEL_MS     1500  /* offene Anfrage zurückziehen, wenn das Bild so lange nicht mehr zu sehen war */
#define SWEEP_MS      500   /* so oft nach solchen Anfragen suchen */

typedef struct {
    char url[SK_URL_LEN];
    lv_image_dsc_t img;
    uint8_t *pixels; /* NULL = lädt noch oder fehlgeschlagen */
    bool failed;
    uint8_t fails;   /* so oft hintereinander gescheitert */
    uint32_t used;   /* lv_tick_get() der letzten Anzeige */
    uint32_t asked;  /* lv_tick_get() der letzten Ladeanfrage */
    bool queued;     /* Anfrage liegt beim Cover-Thread (offen oder in Arbeit) */
} thumb_t;

static thumb_t s_cache[THUMB_CACHE];
static int s_n;

static thumb_t *find(const char *url)
{
    for (int i = 0; i < s_n; i++) {
        if (!strcmp(s_cache[i].url, url)) return &s_cache[i];
    }
    return NULL;
}

/* Platz schaffen: freien Eintrag oder den am längsten ungenutzten (nicht gerade sichtbaren) */
static thumb_t *slot(void)
{
    if (s_n < THUMB_CACHE) return &s_cache[s_n++];
    uint32_t now = lv_tick_get();
    thumb_t *oldest = NULL;
    for (int i = 0; i < s_n; i++) {
        thumb_t *t = &s_cache[i];
        if (lv_tick_diff(now, t->used) < KEEP_MS) continue;
        if (!oldest || lv_tick_diff(now, t->used) > lv_tick_diff(now, oldest->used)) oldest = t;
    }
    if (!oldest) return NULL;
    if (oldest->queued) ui_cover_cancel_thumb(oldest->url); /* nicht mehr für einen verdrängten Eintrag laden */
    if (oldest->pixels) {
        lv_image_cache_drop(&oldest->img);
        free(oldest->pixels);
    }
    memset(oldest, 0, sizeof *oldest);
    return oldest;
}

int ui_thumbs_trim(void)
{
    const uint32_t now = lv_tick_get();
    int idle = 0, freed = 0;
    for (int i = 0; i < s_n; i++) idle += s_cache[i].pixels && lv_tick_diff(now, s_cache[i].used) >= KEEP_MS;
    for (int want = (idle + 1) / 2; freed < want; freed++) {
        thumb_t *t = NULL;
        for (int i = 0; i < s_n; i++) {
            thumb_t *c = &s_cache[i];
            if (!c->pixels || lv_tick_diff(now, c->used) < KEEP_MS) continue;
            if (!t || lv_tick_diff(now, c->used) > lv_tick_diff(now, t->used)) t = c;
        }
        lv_image_cache_drop(&t->img);
        free(t->pixels);
        /* Lücke schließen geht nicht (LVGL zeigt auf img): Der Eintrag bleibt leer und wird bei Bedarf neu geladen */
        t->pixels = NULL;
        t->failed = t->queued = false;
        t->fails = 0;
    }
    return freed;
}

static void set_image(thumb_t *t, uint8_t *px)
{
    t->pixels = px;
    t->img.header.magic = LV_IMAGE_HEADER_MAGIC;
    t->img.header.cf = LV_COLOR_FORMAT_RGB565;
    t->img.header.w = UI_THUMB_SIZE;
    t->img.header.h = UI_THUMB_SIZE;
    t->img.header.stride = UI_THUMB_SIZE * 2;
    t->img.data_size = UI_THUMB_SIZE * UI_THUMB_SIZE * 2;
    t->img.data = px;
}

const char *ui_devart_sig(const sk_player_t *p, char *buf, size_t n)
{
    size_t len = 0;
    bool main = false;
    buf[0] = 0;
    for (int k = 0; k < p->n_parts && len + 4 < n; k++) {
        const sk_part_t *part = &p->parts[k];
        if (!part->dev.name[0] || part->role > SK_ROLE_REAR_RIGHT) continue; /* /info noch nicht geladen */
        main |= part->role == SK_ROLE_MAIN;
        if (!len) len = (size_t)snprintf(buf, n, "devart:");
        buf[len++] = (char)('0' + part->role);
        buf[len++] = (char)('a' + ui_dev_family(part->dev.name));
        buf[len++] = (char)('0' + ui_dev_color(part->dev.color));
        buf[len] = 0;
    }
    return main ? buf : NULL; /* ohne Hauptgerät: Kachel mit Initialen (wie im Emulator) */
}

const lv_image_dsc_t *ui_thumb(const char *url)
{
    if (!url || !url[0]) return NULL;
    uint32_t now = lv_tick_get();
    thumb_t *t = find(url);
    if (t) {
        t->used = now;
        if (t->pixels) return &t->img;
        /* zurückgezogen und wieder sichtbar: sofort; fehlgeschlagen: nach FAILED_MS; verloren: nach RETRY_MS */
        const uint32_t wait = t->failed && t->fails <= FAILED_N ? FAILED_MS : RETRY_MS;
        if ((!t->queued && !t->failed) || lv_tick_diff(now, t->asked) > wait) {
            t->failed = false;
            t->asked = now;
            t->queued = true;
            ui_cover_request_thumb(url, UI_THUMB_SIZE);
        }
        return NULL;
    }
    t = slot();
    if (!t) return NULL;
    snprintf(t->url, sizeof t->url, "%s", url);
    t->used = t->asked = now;
    t->queued = true;
    ui_cover_request_thumb(url, UI_THUMB_SIZE);
    return NULL;
}

const lv_image_dsc_t *ui_thumb_placeholder(const char *seed)
{
    char key[SK_URL_LEN];
    snprintf(key, sizeof key, "ph:%s", seed);
    uint32_t now = lv_tick_get();
    thumb_t *t = find(key);
    if (t) {
        t->used = now;
        if (t->pixels) return &t->img; /* sonst freigegeben (ui_thumbs_trim): neu rechnen */
    }
    uint16_t *px = malloc((size_t)UI_THUMB_SIZE * UI_THUMB_SIZE * 2);
    if (!px) return NULL;
    if (!t) t = slot();
    if (!t) { /* alles gerade sichtbar: Kachel zeichnet den Verlauf selbst */
        free(px);
        return NULL;
    }
    lv_color_t c1, c2;
    ui_seed_colors(seed, &c1, &c2);
    const uint8_t top[3] = {c1.red, c1.green, c1.blue}, bottom[3] = {c2.red, c2.green, c2.blue};
    ui_img_vgrad_rgb565(top, bottom, UI_THUMB_SIZE, UI_THUMB_SIZE, px);
    snprintf(t->url, sizeof t->url, "%s", key);
    t->used = t->asked = now;
    set_image(t, (uint8_t *)px);
    return &t->img;
}

/* Anfragen für Bilder, die nicht mehr zu sehen sind (Liste verlassen, weitergedreht), beim Cover-Thread
 * zurückziehen. Sonst lädt er nach dem Verlassen einer langen Liste (Warteschlange) noch bis zu 48
 * Bilder nacheinander – HTTP, JPEG-Dekoder und Verkleinern belasten dabei Sekunden lang den Speicherbus,
 * gerade wenn schon wieder Animationen laufen. Taucht ein Bild wieder auf, fragt ui_thumb() sofort neu. */
static void sweep(uint32_t now)
{
    static uint32_t last;
    if (lv_tick_diff(now, last) < SWEEP_MS) return;
    last = now;
    for (int i = 0; i < s_n; i++) {
        thumb_t *t = &s_cache[i];
        if (t->queued && !t->pixels && lv_tick_diff(now, t->used) > CANCEL_MS) {
            ui_cover_cancel_thumb(t->url);
            t->queued = false;
        }
    }
}

bool ui_thumbs_poll(void)
{
    bool any = false;
    char url[SK_URL_LEN];
    uint8_t *px;
    while (ui_cover_poll_thumb(url, &px)) {
        thumb_t *t = find(url);
        if (!t || t->pixels) { /* inzwischen verdrängt oder doppelt geladen */
            free(px);
            continue;
        }
        any = true;
        t->queued = false;
        if (!px) {
            t->failed = true;
            t->asked = lv_tick_get(); /* ab jetzt warten, nicht ab der Anfrage */
            if (t->fails < UINT8_MAX) t->fails++;
            continue;
        }
        set_image(t, px);
    }
    sweep(lv_tick_get());
    return any;
}
