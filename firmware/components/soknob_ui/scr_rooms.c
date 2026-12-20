/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_rooms.c – Räume und Gruppe bearbeiten (screens/rooms.py).
 *
 * Seite 1 „Räume“: alle Räume als Karussell; Antippen steuert den Raum, oben „Gruppe bearbeiten“.
 * Seite 2 „Einstellungen“ liegt in scr_opts.c.
 * Gruppe bearbeiten: Räume an- und abhaken, „Übernehmen“ schickt die neue Gruppe an Sonos.
 *
 * Raumdarstellung „Geräte“: gezeichnete Lautsprecher je Raum (ui_devart.c, über ui_thumb mit
 * „devart:…“), darunter die Gerätezeile („Beam + Sub Mini + 2× One“). „Kacheln“: Initialen.
 */
#include "ui_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

static int s_entries[SK_MAX_PLAYERS]; /* Spielerindizes, nach Name sortiert */
static int s_n;
static bool s_sel[SK_MAX_PLAYERS];    /* Gruppe bearbeiten: angehakt (nach Spielerindex) */

static int by_name(const void *a, const void *b)
{
    return strcasecmp(ui.st.topo.players[*(const int *)a].name, ui.st.topo.players[*(const int *)b].name);
}

/* alle Räume aller Gruppen, nach Name sortiert (room_entries im Emulator) */
static void entries(void)
{
    s_n = 0;
    for (int g = 0; g < ui.st.topo.n_groups; g++) {
        for (int m = 0; m < ui.st.topo.groups[g].n_members; m++) s_entries[s_n++] = ui.st.topo.groups[g].members[m];
    }
    qsort(s_entries, (size_t)s_n, sizeof s_entries[0], by_name);
}

static const sk_player_t *P(int i)
{
    return &ui.st.topo.players[s_entries[i]];
}

static int index_of_room(const char *uuid)
{
    for (int i = 0; i < s_n; i++) {
        if (!strcmp(P(i)->uuid, uuid)) return i;
    }
    return 0;
}

static const sk_group_t *group_of(const char *uuid)
{
    int g = sk_find_group(&ui.st.topo, uuid);
    return g >= 0 ? &ui.st.topo.groups[g] : NULL;
}

static bool in_group(const sk_group_t *g, const char *uuid)
{
    for (int i = 0; g && i < g->n_members; i++) {
        if (!strcmp(ui.st.topo.players[g->members[i]].uuid, uuid)) return true;
    }
    return false;
}

/* ------------------------------------------------------------------ Texte */

static char s_art[SK_MAX_PLAYERS][8 + 3 * SK_MAX_PARTS]; /* „devart:…“ je Eintrag */

static void tile_of(int i, const char **url, const char **name)
{
    *url = mus_cfg.room_art == 0 ? ui_devart_sig(P(i), s_art[i], sizeof s_art[i]) : NULL;
    *name = P(i)->name;
}

static const char *title_of(int i)
{
    return P(i)->name;
}

static const char *role_name(const sk_player_t *p, int role)
{
    for (int k = 0; k < p->n_parts; k++) {
        if (p->parts[k].role == role && p->parts[k].dev.name[0]) return p->parts[k].dev.name;
    }
    return NULL;
}

/* „Beam + Sub Mini + 2× One“ (device_art.describe im Emulator) */
static const char *devices_of(int i, char *buf, size_t n)
{
    const sk_player_t *p = P(i);
    const char *main = role_name(p, SK_ROLE_MAIN), *right = role_name(p, SK_ROLE_RIGHT);
    const char *sub = role_name(p, SK_ROLE_SUB), *rl = role_name(p, SK_ROLE_REAR_LEFT),
               *rr = role_name(p, SK_ROLE_REAR_RIGHT);
    buf[0] = 0;
    if (mus_cfg.room_art != 0 || !main) return buf;
    if (right && !strcmp(right, main)) snprintf(buf, n, TR("Stereopaar %s"), main);
    else if (right) snprintf(buf, n, "%s + %s", main, right);
    else snprintf(buf, n, "%s", main);
    size_t len = strlen(buf);
    if (sub) len += (size_t)snprintf(buf + len, n > len ? n - len : 0, " + %s", sub);
    if (rl && rr && !strcmp(rl, rr)) snprintf(buf + len, n > len ? n - len : 0, " + 2× %s", rl);
    else if (rl || rr) snprintf(buf + len, n > len ? n - len : 0, " + %s%s%s", rl ? rl : "", rl && rr ? " + " : "", rr ? rr : "");
    return buf;
}

static const char *room_sub(int i, char *buf, size_t n)
{
    const sk_player_t *p = P(i);
    const sk_group_t *g = group_of(p->uuid);
    const sk_player_t *coord = g ? &ui.st.topo.players[g->members[0]] : NULL;
    if (coord && coord->offline) return TR("Gruppe nicht erreichbar");
    if (p->offline) return TR("Nicht erreichbar");
    char others[96] = "";
    size_t len = 0;
    for (int m = 0; g && m < g->n_members; m++) {
        const sk_player_t *o = &ui.st.topo.players[g->members[m]];
        if (o == p) continue;
        len += (size_t)snprintf(others + len, sizeof others > len ? sizeof others - len : 0, "%s%s", len ? ", " : "",
                                o->name);
    }
    bool active = !strcmp(p->uuid, ui.st.room_uuid);
    snprintf(buf, n, "%s%s%s", active ? TR("● Aktiv · ") : "", others[0] ? TR("Gruppe mit ") : TR("Einzelraum"), others);
    return buf;
}

static bool active_of(int i)
{
    return in_group(ui_group(), P(i)->uuid);
}

/* ------------------------------------------------------------------ Räume */

void scr_rooms_enter(void)
{
    entries();
    ui_list_jump(ui_list("rooms", 0), index_of_room(ui.st.room_uuid));
}

void scr_rooms_render(uint32_t now, float dt)
{
    entries();
    const sk_group_t *g = ui_group();
    ui_listview_t v = {
        .key = "rooms", .count = s_n, .title = TR("Räume"), .hint = TR("Antippen · ↓ Klang"), .empty = TR("Keine Räume gefunden"),
        .tile = tile_of, .title_of = title_of, .sub_of = room_sub, .detail_of = devices_of,
        .active = active_of, .top_button = g && g->n_members > 1 ? TR("Gruppe bearbeiten") : TR("+ Gruppe"),
        .top_hit = HIT_GROUP,
    };
    scr_list_carousel(&v, now, dt);
}

static void select_room(const char *uuid)
{
    ui_send(SK_CMD_SET_ROOM, 0, 0, uuid);
    /* sofort umschalten, ohne auf Sonos zu warten (Titel und Lautstärke kommen gleich) */
    snprintf(ui.st.room_uuid, sizeof ui.st.room_uuid, "%s", uuid);
    int g = sk_find_group(&ui.st.topo, uuid);
    if (g >= 0) ui.st.group = g;
    memset(&ui.st.track, 0, sizeof ui.st.track);
    ui.st.volume = -1;
    ui.volume_ui = -1;
    snprintf(mus_cfg.last_room, sizeof mus_cfg.last_room, "%s", uuid);
    ui_settings_save();
    scr_playback_on_state();
}

void scr_rooms_tap(int hit, int32_t y)
{
    if (hit == HIT_GROUP) {
        ui_nav_go(SCR_GROUPEDIT, 1);
        return;
    }
    entries();
    if (!s_n) return;
    ui_list_t *l = ui_list("rooms", s_n);
    if (hit == HIT_LEFT && l->sel > 0) l->sel--;
    else if (hit == HIT_RIGHT && l->sel < s_n - 1) l->sel++;
    else if (hit == HIT_SELECT) {
        select_room(P(l->sel)->uuid);
        ui_nav_go(SCR_NOW, 0);
    }
}

const char *scr_rooms_selected_uuid(void)
{
    entries();
    if (!s_n) return ui.st.room_uuid;
    ui_list_t *l = ui_list("rooms", s_n);
    return P(l->sel < 0 ? 0 : l->sel >= s_n ? s_n - 1 : l->sel)->uuid;
}

void scr_rooms_turn(int n)
{
    entries();
    if (s_n) ui_list_move(ui_list("rooms", s_n), s_n, n);
}

/* ------------------------------------------------------------------ Gruppe bearbeiten */

static const sk_player_t *coordinator(void)
{
    const sk_group_t *g = ui_group();
    return g ? &ui.st.topo.players[g->members[0]] : NULL;
}

static int badge_of(int i)
{
    return s_sel[s_entries[i]];
}

static const char *edit_sub(int i, char *buf, size_t n)
{
    const sk_player_t *p = P(i), *coord = coordinator();
    bool current = in_group(ui_group(), p->uuid);
    if (coord && p == coord) return TR("Steuert die Gruppe");
    if (s_sel[s_entries[i]]) return current ? TR("In der Gruppe") : TR("Wird hinzugefügt");
    if (current) return TR("Wird entfernt");
    const sk_group_t *g = group_of(p->uuid);
    if (g && g->n_members > 1) {
        char label[64];
        sk_group_label(&ui.st.topo, (int)(g - ui.st.topo.groups), label, sizeof label);
        snprintf(buf, n, TR("Spielt mit %s"), label);
        return buf;
    }
    return TR("Einzelraum");
}

void scr_groupedit_enter(void)
{
    entries();
    memset(s_sel, 0, sizeof s_sel);
    const sk_group_t *g = ui_group();
    for (int m = 0; g && m < g->n_members; m++) s_sel[g->members[m]] = true;
    ui_list_jump(ui_list("groupedit", 0), index_of_room(ui.st.room_uuid));
}

void scr_groupedit_render(uint32_t now, float dt)
{
    entries();
    const sk_player_t *coord = coordinator();
    int n = 0;
    for (int i = 0; i < ui.st.topo.n_players; i++) n += s_sel[i];
    char sub[96], btn[48];
    snprintf(sub, sizeof sub, TR("gesteuert von %s"), coord ? coord->name : "");
    snprintf(btn, sizeof btn, n > 1 ? TR("Übernehmen (%d Räume)") : TR("Übernehmen (%d Raum)"), n);
    ui_listview_t v = {
        .key = "groupedit", .count = s_n, .title = TR("Gruppe bearbeiten"), .subtitle = coord ? sub : NULL,
        .empty = TR("Keine Räume gefunden"), .tile = tile_of, .title_of = title_of, .sub_of = edit_sub,
        .detail_of = devices_of, .badge = badge_of, .bottom_button = btn, .bottom_hit = HIT_APPLY,
    };
    scr_list_carousel(&v, now, dt);
}

void scr_groupedit_tap(int hit)
{
    entries();
    if (hit == HIT_APPLY) {
        int n = 0;
        char (*uuids)[SK_UUID_LEN] = malloc(sizeof(*uuids) * (size_t)(ui.st.topo.n_players + 1));
        for (int i = 0; uuids && i < ui.st.topo.n_players; i++) {
            if (s_sel[i]) snprintf(uuids[n++], SK_UUID_LEN, "%s", ui.st.topo.players[i].uuid);
        }
        sk_cmd_t c = {.type = SK_CMD_SET_GROUP, .value = n, .uuids = uuids};
        if (!uuids || !sk_sonos_send(&c)) free(uuids);
        ui_nav_go(SCR_ROOMS, -1);
        return;
    }
    if (!s_n) return;
    ui_list_t *l = ui_list("groupedit", s_n);
    if (hit == HIT_LEFT && l->sel > 0) l->sel--;
    else if (hit == HIT_RIGHT && l->sel < s_n - 1) l->sel++;
    else if (hit == HIT_SELECT) {
        const sk_player_t *p = P(l->sel), *coord = coordinator();
        if (coord && p == coord) {
            char t[96];
            snprintf(t, sizeof t, TR("%s steuert die Gruppe"), coord->name);
            ui_toast(t);
        } else {
            s_sel[s_entries[l->sel]] = !s_sel[s_entries[l->sel]];
        }
    }
}

void scr_groupedit_turn(int n)
{
    entries();
    if (s_n) ui_list_move(ui_list("groupedit", s_n), s_n, n);
}
