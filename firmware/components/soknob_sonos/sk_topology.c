/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_topology.c – Räume und Gruppen (parse_zone_group_state() in sonos_local.py).
 *
 * Aufbau der Antwort (gekürzt):
 *
 *   <ZoneGroupState><ZoneGroups>
 *     <ZoneGroup Coordinator="RINCON_A" ID="RINCON_A:123">
 *       <ZoneGroupMember UUID="RINCON_A" Location="http://192.0.2.2:1400/xml/…" ZoneName="Diele"
 *                        HTSatChanMapSet="RINCON_A:LF,RF;RINCON_S:SW" …>
 *         <Satellite UUID="RINCON_S" Invisible="1" …/>
 *       </ZoneGroupMember>
 *       <ZoneGroupMember UUID="RINCON_B" … ZoneName="Archiv"/>
 *     </ZoneGroup>
 *   </ZoneGroups></ZoneGroupState>
 *
 * Unsichtbare Geräte (Sub, Rears, Stereopartner) und Bridges werden als Räume ausgeblendet. Ihre Rolle
 * steckt im HTSatChanMapSet (Heimkino) bzw. ChannelMapSet (Stereopaar) des sichtbaren Raums; sie
 * landen als parts im Raum (für Geräteanzeige und Gerätezählung).
 */
#include "sk_sonos.h"
#include "sk_xml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Host aus "http://192.0.2.2:1400/xml/device_description.xml" */
static void location_host(const char *loc, char *ip)
{
    ip[0] = 0;
    if (strncmp(loc, "http://", 7) != 0) return;
    loc += 7;
    size_t n = strcspn(loc, ":/");
    if (n < SK_IP_LEN) {
        memcpy(ip, loc, n);
        ip[n] = 0;
    }
}

/* UUID → IP aller Geräte einer Zonengruppe, auch unsichtbarer (Satelliten, Stereopartner) */
typedef struct {
    int n;
    char uuid[SK_MAX_PLAYERS][SK_UUID_LEN];
    char ip[SK_MAX_PLAYERS][SK_IP_LEN];
} ip_map_t;

static void collect_ips(const char *zg, const char *zg_end, const char *local, ip_map_t *map)
{
    for (const char *e = zg; (e = sk_xml_find(e + 1, local)) != NULL && e < zg_end && map->n < SK_MAX_PLAYERS;) {
        char loc[128] = "";
        if (!sk_xml_attr(e, "UUID", map->uuid[map->n], SK_UUID_LEN) || !sk_xml_attr(e, "Location", loc, sizeof loc)) {
            continue;
        }
        location_host(loc, map->ip[map->n]);
        map->n++;
    }
}

static const char *map_ip(const ip_map_t *map, const char *uuid)
{
    for (int i = 0; i < map->n; i++) {
        if (!strcmp(map->uuid[i], uuid)) return map->ip[i];
    }
    return "";
}

/* Geräte eines Raums aus "RINCON_A:LF,RF;RINCON_S:SW;RINCON_L:LR;RINCON_R:RR" (_parts im Emulator) */
static void parse_parts(sk_player_t *p, const char *maps, const ip_map_t *ips)
{
    p->n_parts = 1;
    memset(&p->parts[0], 0, sizeof p->parts[0]);
    sk_strlcpy_utf8(p->parts[0].uuid, p->uuid, sizeof p->parts[0].uuid);
    sk_strlcpy_utf8(p->parts[0].ip, p->ip, sizeof p->parts[0].ip);
    p->parts[0].role = SK_ROLE_MAIN;
    const char *e = maps;
    while (*e && p->n_parts < SK_MAX_PARTS) {
        size_t len = strcspn(e, ";");
        char entry[96];
        snprintf(entry, sizeof entry, "%.*s", (int)(len < sizeof entry ? len : sizeof entry - 1), e);
        e += len + (e[len] == ';');
        char *colon = strchr(entry, ':');
        if (!colon) continue;
        *colon = 0;
        const char *ch = colon + 1;
        bool known = false;
        for (int i = 0; i < p->n_parts; i++) known |= !strcmp(p->parts[i].uuid, entry);
        if (known) continue;
        int role = strstr(ch, "SW")         ? SK_ROLE_SUB
                   : strstr(ch, "LR")       ? SK_ROLE_REAR_LEFT
                   : strstr(ch, "RR")       ? SK_ROLE_REAR_RIGHT
                   : !strncmp(ch, "RF", 2)  ? SK_ROLE_RIGHT
                                            : -1;
        if (role < 0) continue;
        sk_part_t *part = &p->parts[p->n_parts++];
        memset(part, 0, sizeof *part);
        sk_strlcpy_utf8(part->uuid, entry, sizeof part->uuid);
        snprintf(part->ip, sizeof part->ip, "%s", map_ip(ips, entry));
        part->role = (uint8_t)role;
    }
}

static const sk_topology_t *s_sort_topo; /* für qsort-Vergleiche */
static const char *s_sort_coord;

/* Koordinator zuerst, dann alphabetisch (wie im Emulator) */
static int cmp_member(const void *a, const void *b)
{
    const sk_player_t *pa = &s_sort_topo->players[*(const uint8_t *)a];
    const sk_player_t *pb = &s_sort_topo->players[*(const uint8_t *)b];
    bool ca = strcmp(pa->uuid, s_sort_coord) == 0, cb = strcmp(pb->uuid, s_sort_coord) == 0;
    if (ca != cb) return ca ? -1 : 1;
    return strcasecmp(pa->name, pb->name);
}

static int cmp_group(const void *a, const void *b)
{
    const sk_group_t *ga = a, *gb = b;
    return strcasecmp(s_sort_topo->players[ga->members[0]].name, s_sort_topo->players[gb->members[0]].name);
}

int sk_parse_zone_group_state(const char *xml, sk_topology_t *topo)
{
    memset(topo, 0, sizeof *topo);
    if (!xml || !sk_xml_find(xml, "ZoneGroupState")) {
        return SK_ERR_HTTP;
    }
    const char *zg = xml;
    while ((zg = sk_xml_find(zg, "ZoneGroup")) != NULL && topo->n_groups < SK_MAX_GROUPS) {
        const char *zg_end = strstr(zg, "</ZoneGroup>");
        if (!zg_end) zg_end = zg + strlen(zg);
        char coord[SK_UUID_LEN] = "";
        sk_group_t g = {0};
        sk_xml_attr(zg, "Coordinator", coord, sizeof coord);
        sk_xml_attr(zg, "ID", g.id, sizeof g.id);
        static ip_map_t ips; /* statisch: zu groß für kleine Task-Stacks */
        ips.n = 0;
        collect_ips(zg, zg_end, "ZoneGroupMember", &ips);
        collect_ips(zg, zg_end, "Satellite", &ips);

        for (const char *m = zg; (m = sk_xml_find(m + 1, "ZoneGroupMember")) != NULL && m < zg_end;) {
            char invisible[4] = "", bridge[4] = "", chan[256] = "", pair[256] = "";
            sk_xml_attr(m, "Invisible", invisible, sizeof invisible);
            sk_xml_attr(m, "IsZoneBridge", bridge, sizeof bridge);
            if (strcmp(invisible, "1") == 0 || strcmp(bridge, "1") == 0) continue;
            if (topo->n_players >= SK_MAX_PLAYERS || g.n_members >= SK_MAX_MEMBERS) break;

            sk_player_t *p = &topo->players[topo->n_players];
            char loc[128] = "";
            sk_xml_attr(m, "UUID", p->uuid, sizeof p->uuid);
            sk_xml_attr(m, "ZoneName", p->name, sizeof p->name);
            sk_xml_attr(m, "Location", loc, sizeof loc);
            sk_xml_attr(m, "HTSatChanMapSet", chan, sizeof chan);
            sk_xml_attr(m, "ChannelMapSet", pair, sizeof pair);
            location_host(loc, p->ip);
            char maps[520];
            snprintf(maps, sizeof maps, "%s;%s", chan, pair);
            parse_parts(p, maps, &ips);
            p->has_sub = strstr(chan, ":SW") != NULL;
            p->has_surround = strstr(chan, ":LR") != NULL || strstr(chan, ":RR") != NULL;
            if (!p->uuid[0]) continue;
            g.members[g.n_members++] = (uint8_t)topo->n_players++;
        }
        zg = zg_end;

        /* Gruppe nur übernehmen, wenn ihr Koordinator ein sichtbarer Raum ist */
        bool has_coord = false;
        for (int i = 0; i < g.n_members; i++) {
            has_coord |= strcmp(topo->players[g.members[i]].uuid, coord) == 0;
        }
        if (g.n_members == 0 || !has_coord) continue;
        s_sort_topo = topo;
        s_sort_coord = coord;
        qsort(g.members, g.n_members, sizeof g.members[0], cmp_member);
        if (!g.id[0]) snprintf(g.id, sizeof g.id, "%s", coord);
        topo->groups[topo->n_groups++] = g;
    }
    s_sort_topo = topo;
    qsort(topo->groups, (size_t)topo->n_groups, sizeof topo->groups[0], cmp_group);
    return 0;
}

int sk_get_topology(const char *ip, sk_topology_t *topo)
{
    char *resp = NULL;
    int rc = sk_soap(ip, SK_SVC_ZONE_GROUP_TOPOLOGY, "GetZoneGroupState", NULL, 0, &resp);
    if (rc != 0) {
        return rc;
    }
    /* ZoneGroupState steckt escapt im Antwort-XML: erst auspacken, dann auswerten */
    char *state = sk_xml_text_dup(resp, "ZoneGroupState");
    free(resp);
    rc = sk_parse_zone_group_state(state, topo);
    free(state);
    return rc;
}

void sk_group_label(const sk_topology_t *topo, int group, char *out, size_t out_len)
{
    if (out_len) out[0] = 0;
    if (group < 0 || group >= topo->n_groups) return;
    const sk_group_t *g = &topo->groups[group];
    const char *first = topo->players[g->members[0]].name;
    if (g->n_members == 1) {
        snprintf(out, out_len, "%s", first);
    } else if (g->n_members == 2) {
        snprintf(out, out_len, "%s + %s", first, topo->players[g->members[1]].name);
    } else {
        snprintf(out, out_len, "%s + %d", first, g->n_members - 1);
    }
}

int sk_find_group(const sk_topology_t *topo, const char *uuid)
{
    for (int gi = 0; gi < topo->n_groups; gi++) {
        const sk_group_t *g = &topo->groups[gi];
        for (int i = 0; i < g->n_members; i++) {
            if (strcmp(topo->players[g->members[i]].uuid, uuid) == 0) return gi;
        }
    }
    return -1;
}

const sk_player_t *sk_coordinator(const sk_topology_t *topo, int group)
{
    if (group < 0 || group >= topo->n_groups) return NULL;
    return &topo->players[topo->groups[group].members[0]];
}
