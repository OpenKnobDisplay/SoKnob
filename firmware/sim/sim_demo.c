/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sim_demo.c – Demo-Modus des Simulators, siehe sim_demo.h.
 *
 * Alle Namen sind erfunden, Adressen stammen aus dem Dokumentationsbereich 192.0.2.x, die Cover sind
 * selbst erzeugte abstrakte Bilder (firmware/sim/demo). So zeigen Bildschirmfotos nichts aus einem
 * echten Haushalt. Befehle der Oberfläche (Lautstärke, Wiedergabe …) bleiben ohne Wirkung.
 */
#include "sim_demo.h"

#include "sk_platform.h"
#include "sk_sonos_task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ Hilfen */

static void art(char *out, size_t n, const char *name)
{
    snprintf(out, n, "file://%s/%s.jpg", SOKNOB_DEMO_DIR, name);
}

static void add_player(sk_topology_t *t, const char *uuid, const char *name, const char *ip, const char *dev,
                       const char *color)
{
    sk_player_t *p = &t->players[t->n_players++];
    memset(p, 0, sizeof *p);
    snprintf(p->uuid, sizeof p->uuid, "%s", uuid);
    snprintf(p->name, sizeof p->name, "%s", name);
    snprintf(p->ip, sizeof p->ip, "%s", ip);
    p->n_parts = 1;
    snprintf(p->parts[0].uuid, sizeof p->parts[0].uuid, "%s", uuid);
    snprintf(p->parts[0].ip, sizeof p->parts[0].ip, "%s", ip);
    p->parts[0].role = SK_ROLE_MAIN;
    snprintf(p->parts[0].dev.name, sizeof p->parts[0].dev.name, "%s", dev);
    snprintf(p->parts[0].dev.color, sizeof p->parts[0].dev.color, "%s", color);
}

static void add_part(sk_player_t *p, sk_role_t role, const char *dev, const char *color)
{
    sk_part_t *q = &p->parts[p->n_parts];
    snprintf(q->uuid, sizeof q->uuid, "%s_P%d", p->uuid, p->n_parts);
    snprintf(q->ip, sizeof q->ip, "%s", p->ip);
    q->role = (uint8_t)role;
    snprintf(q->dev.name, sizeof q->dev.name, "%s", dev);
    snprintf(q->dev.color, sizeof q->dev.color, "%s", color);
    p->n_parts++;
}

static void add_group(sk_topology_t *t, const int *members, int n)
{
    sk_group_t *g = &t->groups[t->n_groups];
    snprintf(g->id, sizeof g->id, "DEMO_GROUP_%d", t->n_groups);
    g->n_members = (uint8_t)n;
    for (int i = 0; i < n; i++) g->members[i] = (uint8_t)members[i];
    t->n_groups++;
}

static void item(sk_item_t *it, const char *title, const char *sub, const char *cover, const char *uri,
                 const char *id, sk_item_kind_t kind)
{
    memset(it, 0, sizeof *it);
    snprintf(it->title, sizeof it->title, "%s", title);
    snprintf(it->subtitle, sizeof it->subtitle, "%s", sub);
    if (cover) art(it->art_url, sizeof it->art_url, cover);
    snprintf(it->uri, sizeof it->uri, "%s", uri);
    snprintf(it->id, sizeof it->id, "%s", id);
    it->kind = (uint8_t)kind;
}

/* ------------------------------------------------------------------ Daten */

/* Warteschlange: der laufende Titel ist Nr. 3 */
static const struct {
    const char *title, *artist, *cover;
} QUEUE[] = {
    {"Erste Schicht", "Die Fiktiven", "nachtfahrt"},
    {"Kreidezeit", "Mira Beispiel", "sand"},
    {"Morgenlicht", "Die Fiktiven", "morgenlicht"},
    {"Salzwasser", "Hafenkapelle", "salzwasser"},
    {"Kupferdraht", "Mira Beispiel", "kupfer"},
    {"Unterholz", "Waldlauf", "wald"},
    {"Neonregen", "Die Fiktiven", "neon"},
    {"Dünen", "Hafenkapelle", "sand"},
};
#define N_QUEUE   ((int)(sizeof QUEUE / sizeof QUEUE[0]))
#define NOW_INDEX 2

void sim_demo_start(void)
{
    sk_sonos_state_t *st = calloc(1, sizeof *st);
    if (!st) return;
    sk_topology_t *t = &st->topo;
    add_player(t, "RINCON_DEMO_LOUNGE", "Lounge", "192.0.2.10", "Beam", "White");
    add_part(&t->players[0], SK_ROLE_SUB, "Sub Mini", "White");
    add_part(&t->players[0], SK_ROLE_REAR_LEFT, "One SL", "White");
    add_part(&t->players[0], SK_ROLE_REAR_RIGHT, "One SL", "White");
    t->players[0].has_sub = t->players[0].has_surround = true;
    add_player(t, "RINCON_DEMO_ATELIER", "Atelier", "192.0.2.11", "Era 100", "Black");
    add_player(t, "RINCON_DEMO_TESTRAUM", "Testraum", "192.0.2.12", "One", "White");
    add_player(t, "RINCON_DEMO_VERANDA", "Veranda", "192.0.2.13", "Move", "Black");
    static const int G0[] = {0, 1}, G1[] = {2}, G2[] = {3};
    add_group(t, G0, 2); /* Lounge + Atelier spielen zusammen */
    add_group(t, G1, 1);
    add_group(t, G2, 1);

    st->status = SK_STATUS_READY;
    st->found = 7;
    st->group = 0;
    snprintf(st->room_uuid, sizeof st->room_uuid, "%s", t->players[0].uuid);
    st->transport = SK_TRANSPORT_PLAYING;
    sk_track_t *tr = &st->track;
    snprintf(tr->title, sizeof tr->title, "%s", QUEUE[NOW_INDEX].title);
    snprintf(tr->artist, sizeof tr->artist, "%s", QUEUE[NOW_INDEX].artist);
    snprintf(tr->album, sizeof tr->album, "Lichtjahre");
    art(tr->art_url, sizeof tr->art_url, QUEUE[NOW_INDEX].cover);
    snprintf(tr->uri, sizeof tr->uri, "x-file-cifs://demo/morgenlicht.flac");
    tr->source = SK_SOURCE_MUSIC;
    tr->position = 97;
    tr->duration = 241;
    tr->number = NOW_INDEX + 1;
    st->track_time_ms = sk_now_ms();
    st->volume = 34;
    st->member_volumes[0] = 38;
    st->member_volumes[1] = 30;
    st->repeat = SK_REPEAT_NONE;
    st->from_queue = st->has_next = st->has_prev = true;
    item(&st->next_item, QUEUE[NOW_INDEX + 1].title, QUEUE[NOW_INDEX + 1].artist, QUEUE[NOW_INDEX + 1].cover,
         "x-file-cifs://demo/4.flac", "Q:0/4", SK_ITEM_QUEUE);
    item(&st->prev_item, QUEUE[NOW_INDEX - 1].title, QUEUE[NOW_INDEX - 1].artist, QUEUE[NOW_INDEX - 1].cover,
         "x-file-cifs://demo/2.flac", "Q:0/2", SK_ITEM_QUEUE);
    snprintf(st->sound_uuid, sizeof st->sound_uuid, "%s", t->players[0].uuid);
    st->sound_loaded = true;
    st->sound.value[SK_SND_BASS] = 2;
    st->sound.value[SK_SND_TREBLE] = -1;
    st->sound.value[SK_SND_LOUDNESS] = 1;
    st->sound.value[SK_SND_NIGHT] = 0;
    st->sound.value[SK_SND_DIALOG] = 1;
    st->sound.value[SK_SND_SUB_ON] = 1;
    st->sound.value[SK_SND_SUB_GAIN] = 3;
    st->sound.value[SK_SND_SURROUND_ON] = 1;
    st->sound.value[SK_SND_SURROUND_LEVEL] = 2;
    st->sound.present = (uint16_t)((1u << SK_SND_COUNT) - 1);
    st->link = SK_LINK_EVENTS;
    st->write_enabled = true;
    st->max_volume = 100;
    sk_sonos_demo_state(st);
    free(st);

    sk_item_t it;
    sk_list_t favs = {0}, lists = {0}, queue = {0};
    item(&it, "Radio Beispielwelle", "Sender", "radio", "x-sonosapi-stream:demo1", "FV:2/1", SK_ITEM_FAVORITE);
    sk_list_push(&favs, &it);
    item(&it, "Lichtjahre", "Die Fiktiven", "morgenlicht", "x-rincon-cpcontainer:demo-album", "FV:2/2",
         SK_ITEM_FAVORITE);
    sk_list_push(&favs, &it);
    item(&it, "Abendrunde", "Playlist", "kupfer", "x-rincon-cpcontainer:demo-pl1", "FV:2/3", SK_ITEM_FAVORITE);
    sk_list_push(&favs, &it);
    item(&it, "Küstenfunk", "Sender", "salzwasser", "x-sonosapi-stream:demo2", "FV:2/4", SK_ITEM_FAVORITE);
    sk_list_push(&favs, &it);
    item(&it, "Waldlauf", "Waldlauf", "wald", "x-rincon-cpcontainer:demo-album2", "FV:2/5", SK_ITEM_FAVORITE);
    sk_list_push(&favs, &it);
    item(&it, "Neonregen", "Playlist", "neon", "x-rincon-cpcontainer:demo-pl2", "FV:2/6", SK_ITEM_FAVORITE);
    sk_list_push(&favs, &it);
    item(&it, "Sonntagmorgen", "Playlist", "sand", "file:///demo/sonntag", "SQ:1", SK_ITEM_PLAYLIST);
    sk_list_push(&lists, &it);
    for (int i = 0; i < N_QUEUE; i++) {
        char uri[64], id[16];
        snprintf(uri, sizeof uri, "x-file-cifs://demo/%d.flac", i + 1);
        snprintf(id, sizeof id, "Q:0/%d", i + 1);
        item(&it, QUEUE[i].title, QUEUE[i].artist, QUEUE[i].cover, uri, id, SK_ITEM_QUEUE);
        sk_list_push(&queue, &it);
    }
    sk_sonos_demo_list(SK_LIST_FAVORITES, &favs);
    sk_sonos_demo_list(SK_LIST_PLAYLISTS, &lists);
    sk_sonos_demo_list(SK_LIST_QUEUE, &queue);
}

/* ------------------------------------------------------------------ Einstellungen */

static const char *s_extra;

void sim_demo_settings_extra(const char *extra_path)
{
    s_extra = extra_path;
}

char *sim_demo_settings_read(void)
{
    char a[4][SK_URL_LEN];
    art(a[0], sizeof a[0], "neon");
    art(a[1], sizeof a[1], "radio");
    art(a[2], sizeof a[2], "kupfer");
    art(a[3], sizeof a[3], "nachtfahrt");
    size_t cap = 8192, len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    len += (size_t)snprintf(buf + len, cap - len,
                            "brightness=100\nstandby_brightness=100\n" /* Fotos in voller Helligkeit */
                            "dim_after=3600\nsleep_after=3600\nsleep_battery=3600\n" /* kein Abdunkeln während der Fotos */
                            "last_room=RINCON_DEMO_LOUNGE\n"
                            "recent=Neonregen\tDie Fiktiven\t%s\tx-file-cifs://demo/7.flac\tR:1\t0\t\n"
                            "recent=Radio Beispielwelle\tSender\t%s\tx-sonosapi-stream:demo1\tR:2\t0\t\n"
                            "recent=Abendrunde\tPlaylist\t%s\tx-rincon-cpcontainer:demo-pl1\tR:3\t0\t\n"
                            "recent=Erste Schicht\tDie Fiktiven\t%s\tx-file-cifs://demo/1.flac\tR:4\t0\t\n",
                            a[0], a[1], a[2], a[3]);
    FILE *f = s_extra ? fopen(s_extra, "rb") : NULL;
    if (f) {
        size_t n = fread(buf + len, 1, cap - len - 1, f);
        len += n;
        fclose(f);
    }
    buf[len] = 0;
    return buf;
}
