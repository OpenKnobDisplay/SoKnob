/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sonos_cli.c – Kommandozeilen-Werkzeug für den Sonos-Kern (wie `python sonos_local.py`).
 *
 * Liest nur: Räume, Gruppen, Wiedergabe und Lautstärke aller Gruppen; mit --details auch Geräte,
 * Klangwerte, Favoriten, Playlists und Warteschlange. Sendet nie Befehle,
 * die die Wiedergabe verändern. Gut zum Prüfen, ob der C-Kern dasselbe sieht wie der Emulator.
 *
 *   sonos_cli              Lautsprecher per SSDP suchen
 *   sonos_cli --ip 192.0.2.2
 *   sonos_cli --details    Geräte je Raum, Klang, Favoriten, Playlists, Warteschlange
 *   sonos_cli --watch      zusätzlich den Sonos-Task starten und Zustandsänderungen ausgeben
 */
#include "sk_sonos.h"
#include "sk_sonos_task.h"

#include <stdio.h>
#include <string.h>

static void print_track(const sk_track_t *t)
{
    printf("    %-9s %s", sk_source_name(t->source), t->title);
    if (t->artist[0]) printf(" – %s", t->artist);
    if (t->duration) printf("  (%d:%02d / %d:%02d)", t->position / 60, t->position % 60, t->duration / 60,
                            t->duration % 60);
    printf("\n");
    if (t->art_url[0]) printf("    Cover     %s\n", t->art_url);
}

static const char *const ROLE[] = {"Haupt", "rechts", "Sub", "Rear L", "Rear R"};
static const char *const SOUND[] = {"Bass", "Höhen", "Loudness", "Nacht", "Sprache", "Sub an", "Sub-Pegel",
                                    "Surround an", "Surround-Pegel"};

static void print_list(const char *name, const sk_list_t *l, int rc)
{
    printf("  %s: %d%s\n", name, l->n, rc ? " (Fehler)" : "");
    for (int i = 0; i < l->n && i < 5; i++) {
        printf("    %-6s %s%s%s%s\n", l->items[i].id, l->items[i].title, l->items[i].subtitle[0] ? " – " : "",
               l->items[i].subtitle, l->items[i].meta ? "" : "  (ohne Metadaten)");
    }
}

static void show_details(const sk_topology_t *topo, int g)
{
    const sk_group_t *grp = &topo->groups[g];
    for (int i = 0; i < grp->n_members; i++) {
        const sk_player_t *p = &topo->players[grp->members[i]];
        for (int k = 0; k < p->n_parts; k++) {
            sk_device_t d = {0};
            if (p->parts[k].ip[0]) sk_get_device_info(p->parts[k].ip, &d);
            printf("    %-14s %-7s %-22s %s\n", k == 0 ? p->name : "", ROLE[p->parts[k].role],
                   d.name[0] ? d.name : "?", d.color);
        }
        sk_sound_t snd;
        if (sk_get_sound(p, &snd) == 0) {
            printf("    Klang:");
            for (int k = 0; k < SK_SND_COUNT; k++) {
                if (snd.present & (1u << k)) printf(" %s %d", SOUND[k], snd.value[k]);
            }
            printf("\n");
        }
    }
}

static int show_all(const char *ip_hint, bool details)
{
    char ips[SK_MAX_PLAYERS][SK_IP_LEN];
    int n = 0;
    if (ip_hint) {
        strcpy(ips[n++], ip_hint);
    } else {
        printf("Suche Lautsprecher …\n");
        n = sk_discover(ips, SK_MAX_PLAYERS, 2500, NULL, NULL);
        printf("%d gefunden\n", n);
    }
    static sk_topology_t topo;
    int rc = SK_ERR_NET;
    for (int i = 0; i < n && rc != 0; i++) rc = sk_get_topology(ips[i], &topo);
    if (rc != 0) {
        fprintf(stderr, "Keine Topologie abrufbar (Fehler %d)\n", rc);
        return 1;
    }
    for (int g = 0; g < topo.n_groups; g++) {
        char label[128];
        sk_group_label(&topo, g, label, sizeof label);
        const sk_player_t *c = sk_coordinator(&topo, g);
        sk_transport_t tr = SK_TRANSPORT_UNKNOWN;
        int vol = -1;
        sk_track_t track;
        sk_get_transport(c->ip, &tr);
        sk_get_group_volume(c->ip, &vol);
        printf("\n%s  [%s, Lautstärke %d]\n", label, sk_transport_name(tr), vol);
        for (int i = 0; i < topo.groups[g].n_members; i++) {
            const sk_player_t *p = &topo.players[topo.groups[g].members[i]];
            printf("  %s %-20s %s%s%s\n", i == 0 ? "*" : " ", p->name, p->ip, p->has_sub ? "  +Sub" : "",
                   p->has_surround ? "  +Surround" : "");
        }
        if (sk_get_track(c->ip, &track) == 0) print_track(&track);
        if (details) {
            show_details(&topo, g);
            char media[SK_URL_LEN];
            if (sk_get_media_uri(c->ip, media, sizeof media) == 0 && !strncmp(media, "x-rincon-queue:", 15)) {
                sk_list_t q;
                int qrc = sk_get_queue(c->ip, 0, 500, &q);
                print_list("Warteschlange", &q, qrc);
                sk_list_free(&q);
            }
        }
    }
    if (details) {
        sk_list_t l;
        const char *ip = sk_coordinator(&topo, 0)->ip;
        printf("\n");
        int lrc = sk_get_favorites(ip, &l);
        print_list("Favoriten", &l, lrc);
        sk_list_free(&l);
        lrc = sk_get_playlists(ip, &l);
        print_list("Playlists", &l, lrc);
        sk_list_free(&l);
    }
    return 0;
}

static void watch(const char *ip_hint, const char *room)
{
    sk_sonos_config_t cfg = {.ip_hint = ip_hint, .start_room = room, .allow_write = false};
    sk_sonos_start(&cfg);
    static sk_sonos_state_t st;
    uint32_t seq = 0;
    sk_track_t last = {0};
    for (;;) {
        if (sk_sonos_get_state(&st, seq)) {
            seq = st.seq;
            if (st.status == SK_STATUS_READY && st.group >= 0 && !sk_track_same(&last, &st.track)) {
                char label[128];
                sk_group_label(&st.topo, st.group, label, sizeof label);
                printf("%s [%s, Lautstärke %d]\n", label, sk_transport_name(st.transport), st.volume);
                print_track(&st.track);
                last = st.track;
            }
        }
        sk_sleep_ms(100);
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0); /* zeilenweise ausgeben, auch wenn in eine Datei umgeleitet */
    const char *ip = NULL, *room = NULL;
    bool do_watch = false, details = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--ip") && i + 1 < argc) ip = argv[++i];
        else if (!strcmp(argv[i], "--room") && i + 1 < argc) room = argv[++i];
        else if (!strcmp(argv[i], "--watch")) do_watch = true;
        else if (!strcmp(argv[i], "--details")) details = true;
        else {
            puts("sonos_cli [--ip IP] [--details] [--watch [--room NAME]]  – zeigt Räume und Wiedergabe (nur lesen)");
            return 2;
        }
    }
    if (do_watch) {
        watch(ip, room);
        return 0;
    }
    return show_all(ip, details);
}
