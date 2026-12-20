/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * ui_settings.c – Einstellungen laden und speichern (settings.py im Emulator).
 *
 * Format: eine Zeile pro Wert, „schlüssel=wert“. Unbekannte Schlüssel werden ignoriert, fehlende
 * behalten ihren Standardwert – so bleiben alte Dateien nach Updates lesbar.
 *
 *   brightness=70
 *   view=RINCON_…\t1                         Titelansicht je Raum
 *   recent=Titel\tUntertitel\tCover\tURI\tID\tArt\tMetadaten
 *
 * Tabulator, Zeilenumbruch und Backslash in Texten werden als \t, \n, \\ geschrieben.
 * Im Simulator liegt die Datei unter ~/.config/soknob/, auf dem Gerät steht derselbe Text im NVS
 * (ui_config_t.settings_read/settings_write, main/sk_settings.c). Gespeichert wird gebündelt erst
 * SAVE_DELAY_MS nach der letzten Änderung: Drehen an einem Wert schreibt so nicht bei jeder Raste.
 */
#include "ui_priv.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

ui_settings_t ui_cfg = {
    .brightness = 70, /* AMOLED: helle Flächen kosten Strom, 70 % ist gut lesbar */
    .brightness_battery = 50, /* im Akkubetrieb dunkler: hält länger */
    .rotation_mode = 1,
    .max_volume = 100,
    .dim_after = 30,
    .sleep_after = 300,
    .off_after = 900, /* Akku: nach 15 min Ruhe ganz aus */
    .standby = STANDBY_DIGITAL,
    .standby_battery = STANDBY_OFF, /* Akku: die Uhr kostet Strom, Display aus hält länger */
    .standby_brightness = 35,
    .transition = 0,
    .glass_level = 1,
    .design = 1, /* Glas-Design als Vorgabe (Emulator: classic) */
    .accent = 0,
    .lift_wake = 1,
    .room_art = 0,
    .sort = 0,
    .group_by_type = 0,
    .show_recent = 1,
    .show_favorites = 1,
    .track_style = 0,
    .debug = 0,
};

static char s_path[256];
static char *(*s_read)(void);
static void (*s_write)(const char *text, size_t len);
static lv_timer_t *s_save_timer;
#define SAVE_DELAY_MS 1500

/* wachsender Text im Speicher (statt FILE*, damit Datei und NVS denselben Weg nehmen) */
typedef struct {
    char *p;
    size_t n, cap;
} buf_t;

static void put(buf_t *b, const char *s, size_t n)
{
    if (!b->p && b->cap) return; /* früher schon kein Speicher */
    if (b->n + n + 1 > b->cap) {
        size_t cap = (b->n + n + 1) * 2 < 4096 ? 4096 : (b->n + n + 1) * 2;
        char *q = realloc(b->p, cap);
        if (!q) {
            free(b->p);
            b->p = NULL;
            b->cap = 1;
            return;
        }
        b->p = q, b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

static void puts_(buf_t *b, const char *s)
{
    put(b, s, strlen(s));
}

static void putf(buf_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void putf(buf_t *b, const char *fmt, ...)
{
    char tmp[300];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n > 0) put(b, tmp, (size_t)n < sizeof tmp ? (size_t)n : sizeof tmp - 1);
}

typedef struct {
    const char *key;
    int *val;
} int_field_t;

static const int_field_t FIELDS[] = {
    {"brightness", &ui_cfg.brightness},
    {"brightness_battery", &ui_cfg.brightness_battery},
    {"rotation_mode", &ui_cfg.rotation_mode},
    {"max_volume", &ui_cfg.max_volume},
    {"dim_after", &ui_cfg.dim_after},
    {"sleep_after", &ui_cfg.sleep_after},
    {"off_after", &ui_cfg.off_after},
    {"standby", &ui_cfg.standby},
    {"standby_battery", &ui_cfg.standby_battery},
    {"standby_brightness", &ui_cfg.standby_brightness},
    {"transition", &ui_cfg.transition},
    {"design", &ui_cfg.design},
    {"glass_level", &ui_cfg.glass_level},
    {"accent", &ui_cfg.accent},
    {"text_size", &ui_cfg.text_size},
    {"lift_wake", &ui_cfg.lift_wake},
    {"room_art", &ui_cfg.room_art},
    {"sort", &ui_cfg.sort},
    {"group_by_type", &ui_cfg.group_by_type},
    {"show_recent", &ui_cfg.show_recent},
    {"show_favorites", &ui_cfg.show_favorites},
    {"track_style", &ui_cfg.track_style},
    {"debug", &ui_cfg.debug},
};

/* ------------------------------------------------------------------ Texte maskieren */

static void put_escaped(buf_t *b, const char *s)
{
    for (; s && *s; s++) {
        if (*s == '\t') puts_(b, "\\t");
        else if (*s == '\n') puts_(b, "\\n");
        else if (*s == '\r') puts_(b, "\\r");
        else if (*s == '\\') puts_(b, "\\\\");
        else put(b, s, 1);
    }
}

/* Nächstes Feld bis Tabulator lesen und dabei entmaskieren; *p rückt hinter den Tabulator */
static char *next_field(char **p)
{
    char *start = *p, *w = *p, *r = *p;
    if (!start) return NULL;
    while (*r && *r != '\t') {
        if (*r == '\\' && r[1]) {
            r++;
            *w++ = *r == 't' ? '\t' : *r == 'n' ? '\n' : *r == 'r' ? '\r' : *r;
            r++;
        } else {
            *w++ = *r++;
        }
    }
    *p = *r ? r + 1 : NULL;
    *w = 0;
    return start;
}

/* ------------------------------------------------------------------ Laden, Speichern */

static void parse_line(char *line)
{
    char *eq = strchr(line, '=');
    if (!eq) return;
    *eq = 0;
    char *key = line, *val = eq + 1;
    for (size_t i = 0; i < sizeof FIELDS / sizeof FIELDS[0]; i++) {
        if (!strcmp(key, FIELDS[i].key)) {
            *FIELDS[i].val = atoi(val);
            return;
        }
    }
    if (!strcmp(key, "language")) { /* Kürzel der Sprachdatei, z. B. "en" (Nummern ändern sich mit neuen Sprachen) */
        sk_i18n_set_code(val);
    } else if (!strcmp(key, "last_room")) {
        snprintf(ui_cfg.last_room, sizeof ui_cfg.last_room, "%s", val);
    } else if (!strcmp(key, "view") && ui_cfg.n_views < (int)(sizeof ui_cfg.views / sizeof ui_cfg.views[0])) {
        char *p = val, *uuid = next_field(&p), *text = next_field(&p);
        if (uuid && text) {
            snprintf(ui_cfg.views[ui_cfg.n_views].uuid, SK_UUID_LEN, "%s", uuid);
            ui_cfg.views[ui_cfg.n_views++].text = atoi(text);
        }
    } else if (!strcmp(key, "recent") && ui_cfg.recent.n < UI_RECENT_MAX) {
        char *p = val;
        sk_item_t it = {0};
        char *f[7];
        for (int i = 0; i < 7; i++) f[i] = next_field(&p);
        if (!f[3] || !f[3][0]) return; /* ohne Adresse nicht abspielbar */
        snprintf(it.title, sizeof it.title, "%s", f[0] ? f[0] : "");
        snprintf(it.subtitle, sizeof it.subtitle, "%s", f[1] ? f[1] : "");
        snprintf(it.art_url, sizeof it.art_url, "%s", f[2] ? f[2] : "");
        snprintf(it.uri, sizeof it.uri, "%s", f[3]);
        snprintf(it.id, sizeof it.id, "%s", f[4] ? f[4] : "");
        it.kind = f[5] ? (uint8_t)atoi(f[5]) : SK_ITEM_FAVORITE;
        it.meta = f[6] && f[6][0] ? f[6] : NULL;
        sk_list_push(&ui_cfg.recent, &it); /* kopiert meta */
    }
}

/* ganze Datei als Text (Simulator) */
static char *read_file(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return NULL; /* erster Start: Standardwerte */
    buf_t b = {0};
    char chunk[1024];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0) put(&b, chunk, n);
    fclose(f);
    return b.p;
}

void ui_settings_load(const ui_config_t *cfg)
{
    snprintf(s_path, sizeof s_path, "%s", cfg->settings_path ? cfg->settings_path : "");
    s_read = cfg->settings_read;
    s_write = cfg->settings_write;
    char *text = s_read ? s_read() : s_path[0] ? read_file(s_path) : NULL;
    if (!text) return;
    for (char *line = text, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        size_t n = strlen(line);
        while (n && line[n - 1] == '\r') line[--n] = 0;
        parse_line(line);
    }
    free(text);
}

void ui_settings_set_language(int lang)
{
    sk_i18n_set(lang);
    ui_settings_save();
}

/* Text aller Einstellungen bauen (NULL ohne Speicher) */
static char *build(size_t *len)
{
    buf_t b = {0};
    puts_(&b, "# SoKnob-Einstellungen (wird vom Gerät geschrieben)\n");
    for (size_t i = 0; i < sizeof FIELDS / sizeof FIELDS[0]; i++) putf(&b, "%s=%d\n", FIELDS[i].key, *FIELDS[i].val);
    putf(&b, "language=%s\n", sk_i18n_code());
    putf(&b, "last_room=%s\n", ui_cfg.last_room);
    for (int i = 0; i < ui_cfg.n_views; i++) putf(&b, "view=%s\t%d\n", ui_cfg.views[i].uuid, ui_cfg.views[i].text);
    for (int i = 0; i < ui_cfg.recent.n; i++) {
        const sk_item_t *it = &ui_cfg.recent.items[i];
        puts_(&b, "recent=");
        const char *fields[] = {it->title, it->subtitle, it->art_url, it->uri, it->id};
        for (int k = 0; k < 5; k++) {
            put_escaped(&b, fields[k]);
            puts_(&b, "\t");
        }
        putf(&b, "%d\t", it->kind);
        put_escaped(&b, it->meta);
        puts_(&b, "\n");
    }
    *len = b.n;
    return b.p;
}

void ui_settings_flush(void)
{
    if (s_save_timer) {
        lv_timer_delete(s_save_timer);
        s_save_timer = NULL;
    }
    if (!s_write && !s_path[0]) return;
    size_t len = 0;
    char *text = build(&len);
    if (!text) return;
    if (s_write) {
        s_write(text, len);
    } else {
        char tmp[272];
        snprintf(tmp, sizeof tmp, "%s.neu", s_path);
        FILE *f = fopen(tmp, "w");
        if (f) {
            bool ok = fwrite(text, 1, len, f) == len;
            ok = fclose(f) == 0 && ok;
            if (ok) rename(tmp, s_path); /* erst vollständig schreiben, dann ersetzen */
        }
    }
    free(text);
}

const char *ui_last_room(void)
{
    return ui_cfg.last_room;
}

void ui_save_settings_now(void)
{
    if (s_save_timer) ui_settings_flush();
}

static void save_timer_cb(lv_timer_t *t)
{
    (void)t;
    s_save_timer = NULL; /* einmaliger Timer löscht sich selbst */
    ui_settings_flush();
}

void ui_settings_save(void)
{
    if (!s_write && !s_path[0]) return;
    if (s_save_timer) {
        lv_timer_reset(s_save_timer);
        return;
    }
    s_save_timer = lv_timer_create(save_timer_cb, SAVE_DELAY_MS, NULL);
    lv_timer_set_repeat_count(s_save_timer, 1);
}

void ui_settings_add_recent(const sk_item_t *it)
{
    sk_list_t *l = &ui_cfg.recent;
    for (int i = 0; i < l->n; i++) { /* schon vorhanden: entfernen, kommt gleich nach vorn */
        if (!strcmp(l->items[i].uri, it->uri)) {
            sk_item_clear(&l->items[i]);
            memmove(&l->items[i], &l->items[i + 1], (size_t)(l->n - i - 1) * sizeof *l->items);
            l->n--;
            break;
        }
    }
    while (l->n >= UI_RECENT_MAX) sk_item_clear(&l->items[--l->n]);
    if (!sk_list_push(l, it)) return;
    sk_item_t last = l->items[l->n - 1]; /* ans Ende gehängt: nach vorn holen */
    memmove(&l->items[1], &l->items[0], (size_t)(l->n - 1) * sizeof *l->items);
    l->items[0] = last;
    ui_settings_save();
}

bool ui_settings_text_view(const char *uuid)
{
    for (int i = 0; i < ui_cfg.n_views; i++) {
        if (!strcmp(ui_cfg.views[i].uuid, uuid)) return ui_cfg.views[i].text != 0;
    }
    return false;
}

void ui_settings_set_text_view(const char *uuid, bool text)
{
    for (int i = 0; i < ui_cfg.n_views; i++) {
        if (!strcmp(ui_cfg.views[i].uuid, uuid)) {
            ui_cfg.views[i].text = text;
            ui_settings_save();
            return;
        }
    }
    if (ui_cfg.n_views < (int)(sizeof ui_cfg.views / sizeof ui_cfg.views[0])) {
        snprintf(ui_cfg.views[ui_cfg.n_views].uuid, SK_UUID_LEN, "%s", uuid);
        ui_cfg.views[ui_cfg.n_views++].text = text;
        ui_settings_save();
    }
}

/* ------------------------------------------------------------------ Akzentfarbe */

/* Feste Akzentfarben (Einstellung „Akzentfarbe“ ab 1; 0 = aus dem Cover, dann Grün für Bedienelemente).
 * Hell genug für Schrift und Ringe auf Schwarz und auf Glas; die Reihenfolge ist gespeichert, also nur
 * hinten ergänzen. Bezeichnungen in scr_opts.c (ACCENT_L). */
static const lv_color_t ACCENTS[] = {
    LV_COLOR_MAKE(52, 211, 153),  /* Grün */
    LV_COLOR_MAKE(96, 165, 250),  /* Blau */
    LV_COLOR_MAKE(167, 139, 250), /* Violett */
    LV_COLOR_MAKE(244, 114, 182), /* Pink */
    LV_COLOR_MAKE(248, 113, 113), /* Rot */
    LV_COLOR_MAKE(251, 146, 60),  /* Orange */
    LV_COLOR_MAKE(250, 204, 21),  /* Gelb */
};
#define N_ACCENTS ((int)(sizeof ACCENTS / sizeof ACCENTS[0]))

int ui_text_px(int size)
{
    return ui_cfg.text_size ? (size * 115 + 50) / 100 : size;
}

lv_color_t ui_col_accent(void)
{
    int i = ui_cfg.accent - 1;
    return i >= 0 && i < N_ACCENTS ? ACCENTS[i] : ACCENTS[0];
}

lv_color_t ui_col_accent_dark(void)
{
    lv_color_t c = ui_col_accent(); /* gut ein Drittel der Helligkeit, wie das frühere Dunkelgrün */
    return lv_color_make((uint8_t)(c.red * 35 / 100), (uint8_t)(c.green * 35 / 100), (uint8_t)(c.blue * 35 / 100));
}
