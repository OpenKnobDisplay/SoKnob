/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sok_settings.c – Einstellungen der App SoKnob (Teil von settings.py im Emulator).
 *
 * Stehen im gemeinsamen Speichertext des Rahmens (ui_settings.c) als eigener Abschnitt:
 *
 *   max_volume=100
 *   last_room=RINCON_…
 *   view=RINCON_…\t1                         Titelansicht je Raum
 *   recent=Titel\tUntertitel\tCover\tURI\tID\tArt\tMetadaten
 */
#include "ui_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

sok_settings_t sok_cfg = {
    .max_volume = 100,
    .room_art = 0,
    .sort = 0,
    .group_by_type = 0,
    .show_recent = 1,
    .show_favorites = 1,
    .track_style = 0,
};

static const ui_settings_int_t FIELDS[] = {
    {"max_volume", &sok_cfg.max_volume},
    {"room_art", &sok_cfg.room_art},
    {"sort", &sok_cfg.sort},
    {"group_by_type", &sok_cfg.group_by_type},
    {"show_recent", &sok_cfg.show_recent},
    {"show_favorites", &sok_cfg.show_favorites},
    {"track_style", &sok_cfg.track_style},
};

static bool parse(const char *key, char *val)
{
    if (!strcmp(key, "last_room")) {
        snprintf(sok_cfg.last_room, sizeof sok_cfg.last_room, "%s", val);
    } else if (!strcmp(key, "view")) {
        if (sok_cfg.n_views >= (int)(sizeof sok_cfg.views / sizeof sok_cfg.views[0])) return true;
        char *p = val, *uuid = ui_settings_field(&p), *text = ui_settings_field(&p);
        if (uuid && text) {
            snprintf(sok_cfg.views[sok_cfg.n_views].uuid, SK_UUID_LEN, "%s", uuid);
            sok_cfg.views[sok_cfg.n_views++].text = atoi(text);
        }
    } else if (!strcmp(key, "recent")) {
        if (sok_cfg.recent.n >= UI_RECENT_MAX) return true;
        char *p = val;
        sk_item_t it = {0};
        char *f[7];
        for (int i = 0; i < 7; i++) f[i] = ui_settings_field(&p);
        if (!f[3] || !f[3][0]) return true; /* ohne Adresse nicht abspielbar */
        snprintf(it.title, sizeof it.title, "%s", f[0] ? f[0] : "");
        snprintf(it.subtitle, sizeof it.subtitle, "%s", f[1] ? f[1] : "");
        snprintf(it.art_url, sizeof it.art_url, "%s", f[2] ? f[2] : "");
        snprintf(it.uri, sizeof it.uri, "%s", f[3]);
        snprintf(it.id, sizeof it.id, "%s", f[4] ? f[4] : "");
        it.kind = f[5] ? (uint8_t)atoi(f[5]) : SK_ITEM_FAVORITE;
        it.meta = f[6] && f[6][0] ? f[6] : NULL;
        sk_list_push(&sok_cfg.recent, &it); /* kopiert meta */
    } else {
        return false;
    }
    return true;
}

static void build(ui_settings_buf_t *b)
{
    ui_settings_put(b, "last_room=%s\n", sok_cfg.last_room);
    for (int i = 0; i < sok_cfg.n_views; i++) ui_settings_put(b, "view=%s\t%d\n", sok_cfg.views[i].uuid, sok_cfg.views[i].text);
    for (int i = 0; i < sok_cfg.recent.n; i++) {
        const sk_item_t *it = &sok_cfg.recent.items[i];
        ui_settings_put(b, "recent=");
        const char *fields[] = {it->title, it->subtitle, it->art_url, it->uri, it->id};
        for (int k = 0; k < 5; k++) {
            ui_settings_put_escaped(b, fields[k]);
            ui_settings_put(b, "\t");
        }
        ui_settings_put(b, "%d\t", it->kind);
        ui_settings_put_escaped(b, it->meta);
        ui_settings_put(b, "\n");
    }
}

static const ui_settings_section_t SECTION = {
    .ints = FIELDS,
    .n_ints = (int)(sizeof FIELDS / sizeof FIELDS[0]),
    .parse = parse,
    .build = build,
};

void sok_settings_register(void)
{
    ui_settings_register(&SECTION);
}

const char *ui_last_room(void)
{
    return sok_cfg.last_room;
}

void sok_add_recent(const sk_item_t *it)
{
    sk_list_t *l = &sok_cfg.recent;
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

bool sok_text_view(const char *uuid)
{
    for (int i = 0; i < sok_cfg.n_views; i++) {
        if (!strcmp(sok_cfg.views[i].uuid, uuid)) return sok_cfg.views[i].text != 0;
    }
    return false;
}

void sok_set_text_view(const char *uuid, bool text)
{
    for (int i = 0; i < sok_cfg.n_views; i++) {
        if (!strcmp(sok_cfg.views[i].uuid, uuid)) {
            sok_cfg.views[i].text = text;
            ui_settings_save();
            return;
        }
    }
    if (sok_cfg.n_views < (int)(sizeof sok_cfg.views / sizeof sok_cfg.views[0])) {
        snprintf(sok_cfg.views[sok_cfg.n_views].uuid, SK_UUID_LEN, "%s", uuid);
        sok_cfg.views[sok_cfg.n_views++].text = text;
        ui_settings_save();
    }
}
