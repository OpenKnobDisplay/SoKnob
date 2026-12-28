/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_sonos_task.c – Sonos-Task: Verbinden, Abfragen, Kommandos (backend.py im Emulator).
 *
 * Ablauf:
 *   1. Verbinden: SSDP-Suche → Topologie → Gruppe wählen (gewünschter Raum, sonst die spielende,
 *      sonst die erste erreichbare).
 *   2. Schleife: Kommandos abarbeiten, gesammelte Lautstärke- und Klangänderungen gedrosselt senden
 *      (100 bzw. 150 ms), jede Sekunde den Zustand abfragen, alle 15 s die Topologie. Nebenbei werden
 *      Modell und Farbe der Geräte nachgeladen, eins pro Durchlauf.
 *   Events: Der Task abonniert die Dienste des gesteuerten Raums (sk_gena.c); Sonos meldet Änderungen
 *      dann selbst an den Empfänger (sk_events.c). Sobald die erste Meldung ankommt, wird nur noch alle
 *      30 s (Topologie 60 s) zur Sicherheit abgefragt. Bleibt sie 5 s aus (Firewall), bleibt es beim
 *      Abfragen.
 *   3. Fällt der Raum aus, wechselt der Task zu einem erreichbaren Raum. Nach drei Fehlern in Folge:
 *      Fehlerzustand, alle 5 s neu verbinden.
 *
 * Listen (Favoriten, Playlists, Warteschlange) liegen getrennt vom Zustand, damit nicht jede
 * Zustandskopie Hunderte Einträge mitschleppt; die Oberfläche holt sie mit sk_sonos_get_list().
 *
 * Threads: pthread – auf dem PC direkt, auf dem ESP32-P4 über die pthread-Komponente von ESP-IDF
 * (dort ein FreeRTOS-Task). Zustand, Listen und Kommandos sind durch einen Mutex geschützt.
 */
#include "sk_sonos_task.h"
#include "sk_volume.h"
#include "sk_events.h"
#include "sk_gena.h"
#include "sk_i18n.h"
#include "sk_netwait.h"
#include "sk_spotify.h"
#include "sk_xml.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define POLL_MS            1000
#define TOPOLOGY_MS        15000
#define EVENT_POLL_MS      30000 /* mit Events nur noch selten zur Sicherheit abfragen */
#define EVENT_TOPOLOGY_MS  60000
#define EVENT_GRACE_MS     5000  /* so lange auf die erste Meldung warten, sonst Firewall vermuten */
#define SUB_TIMEOUT_S      600   /* gewünschte Laufzeit eines Abos */
#define SUB_RENEW_MS       60000 /* so lange vor Ablauf verlängern */
#define MAX_SUBS           (4 + SK_MAX_MEMBERS + 1)
#define RETRY_MS           5000
#define RETRY_SLEEP_MS     60000 /* im Standby seltener suchen (SSDP kostet Funkzeit); Wecken sucht sofort */
#define DISCOVER_MS        2500
#define VOLUME_THROTTLE_MS 100  /* Lautstärke höchstens so oft senden */
#define SOUND_THROTTLE_MS  150  /* Klangwerte höchstens so oft senden */
#define VOLUME_SETTLE_MS   1000 /* so lange nach dem Senden keine gemeldeten Werte übernehmen */
#define SNAPSHOT_MS        2000 /* Drehpause, nach der das Lautstärkeverhältnis neu gemerkt wird */
#define QUEUE_MAX          500  /* Titel der Warteschlange, die angezeigt werden */
#define QUEUE_LEN          32
#define MAX_PENDING        16

/* ------------------------------------------------------------------ geteilte Daten (Mutex) */

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cmd_cond = PTHREAD_COND_INITIALIZER; /* neuer Befehl in der Warteschlange */
static sk_sonos_state_t s_shared; /* letzter veröffentlichter Zustand */
static sk_cmd_t s_queue[QUEUE_LEN];
static int s_q_head, s_q_len;
static volatile bool s_running;
static pthread_t s_thread;
static volatile int s_max_volume = 100;
static volatile int s_hard_max = 100; /* Obergrenze aus der Konfiguration (Start), Einstellungen nur darunter */

static sk_list_t s_lists[SK_LIST_COUNT]; /* gehören nach dem Veröffentlichen dem Mutex */
static uint32_t s_list_seq[SK_LIST_COUNT];
static bool s_list_loaded[SK_LIST_COUNT];

/* ------------------------------------------------------------------ nur im Task */

static sk_sonos_state_t s_st; /* Arbeitskopie */
static sk_sonos_config_t s_cfg;
static char s_ip_hint[SK_IP_LEN], s_start_room[SK_NAME_LEN];
static char s_seed_ips[SK_MAX_PLAYERS][SK_IP_LEN];
static int s_n_seed;

static uint32_t s_next_poll, s_next_topo, s_last_try;
static int s_fails;

static int s_pending_vol; /* gesammelte, noch nicht gesendete Lautstärkeänderung */
static uint32_t s_pending_vol_t; /* Eingang der ersten noch nicht gesendeten Änderung */

/* Langsames im Log melden (Fehlersuche Verzögerung, dauerhaft; schreibt nur bei Ausreißern) */
#define SLOW_VOL_MS  200 /* Lautstärke: Warten + Senden */
#define SLOW_STEP_MS 300 /* ein Schritt der Hauptschleife */
#define TIMED(name, call)                                                                     \
    do {                                                                                      \
        uint32_t t0_ = sk_now_ms();                                                           \
        call;                                                                                 \
        uint32_t d_ = sk_now_ms() - t0_;                                                      \
        if (d_ > SLOW_STEP_MS) printf("[sonos] langsam: %s %u ms%s\n", name, (unsigned)d_,     \
                                      s_pending_vol ? " (Lautstärke wartet)" : "");          \
    } while (0)
static uint32_t s_last_vol_send;
static uint32_t s_next_activity; /* Standby: nächste Prüfung, ob im Raum Musik läuft */
/* Netz steht gerade erst wieder (WLAN-Wechsel). Bis hierhin wechselt ein Netzfehler nicht den Raum,
 * sondern es wird gleich erneut gefragt (sonst sprang die Steuerung auf einen anderen Raum). */
static volatile uint32_t s_wake_grace_until;
static void pump_volume(void);
/* Nach dem Wecken steht das WLAN erst nach einigen Sekunden (Funkchip war aus). So lange bleibt der letzte Stand
 * sichtbar und bedienbar: Lautstärke, Wiedergabe und Stumm ändern die Anzeige sofort und gehen hinaus, sobald
 * das Netz da ist; andere Befehle warten in der Warteschlange. Kommt es nicht, verfallen die Eingaben, und das
 * Verbinden holt den echten Stand. */
static sk_netwait_t s_wait; /* Ablauf im Kern (sk_netwait.h) */
static int s_want_play = -1, s_want_mute = -1; /* gewünschter Zustand, -1 = nichts gedrückt */
static sk_volume_turn_t s_vol_turn;    /* Gruppe: laufende Drehung (sk_volume.h) */
static int s_vol_now[SK_MAX_MEMBERS];  /* Gruppe: zuletzt gesetzte Raumlautstärken */
static int s_vol_single = -1;          /* Einzelraum: zuletzt gesetzter Wert (-1 = frisch lesen) */
static bool s_vol_snap_valid;

typedef struct {
    char uuid[SK_UUID_LEN];
    int key, value;
} pending_t;
static pending_t s_pending_member[MAX_PENDING], s_pending_sound[MAX_PENDING];
static int s_n_member, s_n_sound;
static uint32_t s_last_member_send, s_last_sound_send;

/* Gerade wird gedreht (Gruppe oder einzelner Raum): Meldungen zeigen Zwischenstände, Raumwerte und Gesamtwert passten
 * dann nicht zusammen */
static bool volume_turning(uint32_t now)
{
    return s_pending_vol || s_n_member || now - s_last_vol_send < VOLUME_SETTLE_MS || now - s_last_member_send < VOLUME_SETTLE_MS;
}

/* Räume, die zuletzt nicht erreichbar waren */
static char s_offline[SK_MAX_PLAYERS][SK_UUID_LEN];
static int s_n_offline;

/* Gerätedaten (Modell, Farbe) je Geräte-UUID – einmal geladen, gilt für die ganze Laufzeit */
typedef struct {
    char uuid[SK_UUID_LEN];
    sk_device_t dev;
    bool failed;
} dev_cache_t;
static dev_cache_t s_devs[SK_MAX_PLAYERS * 2];
static int s_n_devs;

static sk_track_t s_next_for; /* Titel, für den „Als Nächstes“ zuletzt geholt wurde */
static char *s_next_md;       /* NextTrackMetaData aus dem letzten AVTransport-Event (malloc) */
static bool s_next_for_valid;
static bool s_queue_wanted; /* Warteschlange wird angezeigt: nach Änderungen neu laden */

/* ------------------------------------------------------------------ Hilfen */

static void apply_extras(void);

/* Laufende Event-Abos (Sub im Emulator) */
typedef struct {
    char uuid[SK_UUID_LEN];
    char ip[SK_IP_LEN];
    sk_gena_service_t svc;
    char sid[SK_SID_LEN];
    uint32_t expires; /* sk_now_ms() */
} sub_t;
static sub_t s_subs[MAX_SUBS];
static int s_n_subs;
static bool s_events_ok;        /* Empfänger läuft */
static bool s_event_seen;       /* mindestens eine Meldung kam an */
static uint32_t s_sub_wait;     /* seit wann auf die erste Meldung gewartet wird, 0 = nicht */
static bool s_subs_dirty;       /* Raum, Gruppe oder Klangraum geändert: Abos abgleichen */

static uint32_t poll_ms(void)
{
    return s_st.link == SK_LINK_EVENTS ? EVENT_POLL_MS : POLL_MS;
}

static uint32_t topo_ms(void)
{
    return s_st.link == SK_LINK_EVENTS ? EVENT_TOPOLOGY_MS : TOPOLOGY_MS;
}

static void post(void)
{
    apply_extras();
    s_st.seq++;
    s_st.max_volume = s_max_volume;
    pthread_mutex_lock(&s_lock);
    s_shared = s_st;
    pthread_mutex_unlock(&s_lock);
}

static void toast(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_st.toast, sizeof s_st.toast, fmt, ap);
    va_end(ap);
    s_st.toast_seq++;
    printf("[sonos] %s\n", s_st.toast);
    post();
}

/* Fehlertext wie short_error() im Emulator */
static void toast_error(int rc)
{
    if (rc == SK_ERR_NET) toast(TR("Lautsprecher nicht erreichbar"));
    else if (rc == 701 || rc == 711 || rc == 712) toast(TR("Von dieser Quelle nicht unterstützt"));
    else if (rc == 800 || rc == 1023) toast(TR("Raum ist gerade nicht verfügbar"));
    else toast(TR("Lautsprecher-Fehler %d"), rc);
}

/* WLAN verbunden (sk_sonos_set_online); ohne Netz wartet die Suche, statt „nichts gefunden“ zu melden */
static volatile bool s_online = true;
static bool s_wait_net; /* Suche wartet aufs WLAN */

static void set_status(sk_status_t status, const char *message)
{
    /* Ohne WLAN ist jeder Fehler die Folge davon („Kein erreichbarer Raum“ nach dem Wecken):
     * stattdessen auf das Netz warten und dann sofort suchen */
    if (status == SK_STATUS_ERROR && !s_online) {
        status = SK_STATUS_DISCOVERING;
        message = N_("Verbinde mit WLAN …");
        s_wait_net = true;
    }
    s_st.status = status;
    snprintf(s_st.message, sizeof s_st.message, "%s", message);
    printf("[sonos] %s\n", message[0] ? message : "bereit");
}

static void publish_list(sk_list_id_t id, sk_list_t *list, bool loaded)
{
    pthread_mutex_lock(&s_lock);
    sk_list_free(&s_lists[id]);
    if (list) {
        s_lists[id] = *list; /* Besitz geht über */
        memset(list, 0, sizeof *list);
    }
    s_list_loaded[id] = loaded;
    s_list_seq[id]++;
    pthread_mutex_unlock(&s_lock);
}

static const char *coord_ip(void)
{
    const sk_player_t *c = sk_coordinator(&s_st.topo, s_st.group);
    return c ? c->ip : NULL;
}

static const sk_group_t *cur_group(void)
{
    return s_st.group >= 0 ? &s_st.topo.groups[s_st.group] : NULL;
}

static sk_player_t *find_player(const char *uuid)
{
    for (int i = 0; i < s_st.topo.n_players; i++) {
        if (!strcmp(s_st.topo.players[i].uuid, uuid)) return &s_st.topo.players[i];
    }
    return NULL;
}

/* ------------------------------------------------------------------ erreichbar / nicht erreichbar */

static bool is_offline(const char *uuid)
{
    for (int i = 0; i < s_n_offline; i++) {
        if (!strcmp(s_offline[i], uuid)) return true;
    }
    return false;
}

/* Liefert true, wenn der Raum neu als nicht erreichbar gilt */
static bool mark_offline(const char *uuid, const char *name, int rc)
{
    if (rc != SK_ERR_NET || is_offline(uuid) || s_n_offline >= SK_MAX_PLAYERS) return false;
    snprintf(s_offline[s_n_offline++], SK_UUID_LEN, "%s", uuid);
    printf("[sonos] Raum %s nicht erreichbar\n", name);
    return true;
}

static void mark_online(const char *uuid)
{
    for (int i = 0; i < s_n_offline; i++) {
        if (!strcmp(s_offline[i], uuid)) {
            memmove(s_offline[i], s_offline[i + 1], (size_t)(s_n_offline - i - 1) * SK_UUID_LEN);
            s_n_offline--;
            return;
        }
    }
}

static const dev_cache_t *dev_lookup(const char *uuid)
{
    for (int i = 0; i < s_n_devs; i++) {
        if (!strcmp(s_devs[i].uuid, uuid)) return &s_devs[i];
    }
    return NULL;
}

/* Offline-Markierung und Gerätedaten in die Topologie übernehmen (vor jedem Veröffentlichen) */
static void apply_extras(void)
{
    for (int i = 0; i < s_st.topo.n_players; i++) {
        sk_player_t *p = &s_st.topo.players[i];
        p->offline = is_offline(p->uuid);
        for (int k = 0; k < p->n_parts; k++) {
            const dev_cache_t *d = dev_lookup(p->parts[k].uuid);
            if (d && !d->failed) p->parts[k].dev = d->dev;
        }
    }
}

/* Ein noch unbekanntes Gerät abfragen (eins pro Aufruf, damit die Schleife flüssig bleibt) */
static void load_one_device(void)
{
    if (s_n_devs >= (int)(sizeof s_devs / sizeof s_devs[0])) return;
    for (int i = 0; i < s_st.topo.n_players; i++) {
        const sk_player_t *p = &s_st.topo.players[i];
        if (p->offline) continue;
        for (int k = 0; k < p->n_parts; k++) {
            const sk_part_t *part = &p->parts[k];
            if (!part->ip[0] || dev_lookup(part->uuid)) continue;
            dev_cache_t *d = &s_devs[s_n_devs++];
            memset(d, 0, sizeof *d);
            snprintf(d->uuid, sizeof d->uuid, "%s", part->uuid);
            d->failed = sk_get_device_info(part->ip, &d->dev) != 0;
            post();
            return;
        }
    }
}

/* ------------------------------------------------------------------ Raum */

static void reset_room_state(void)
{
    memset(&s_st.track, 0, sizeof s_st.track);
    s_st.transport = SK_TRANSPORT_UNKNOWN;
    s_st.volume = -1;
    for (int i = 0; i < SK_MAX_MEMBERS; i++) s_st.member_volumes[i] = -1;
    s_st.from_queue = s_st.has_next = s_st.has_prev = false;
    s_st.sound_uuid[0] = 0;
    s_st.sound_loaded = false;
    s_next_for_valid = false;
    free(s_next_md); /* gehört zur alten Gruppe; das erste Event der neuen bringt ihn neu */
    s_next_md = NULL;
    s_pending_vol = 0;
    s_n_member = s_n_sound = 0;
    s_want_play = s_want_mute = -1;
    s_vol_snap_valid = false;
    s_vol_single = -1;
    if (s_queue_wanted) publish_list(SK_LIST_QUEUE, NULL, false);
}

static void set_room(const char *uuid)
{
    int g = sk_find_group(&s_st.topo, uuid);
    s_st.group = g >= 0 ? g : 0;
    s_subs_dirty = true;
    const sk_player_t *c = sk_coordinator(&s_st.topo, s_st.group);
    snprintf(s_st.room_uuid, sizeof s_st.room_uuid, "%s", g >= 0 ? uuid : c->uuid);
}

/** Darf geschrieben werden? Sonst Hinweis statt Befehl. */
static bool writes_ok(const char *what)
{
    if (s_cfg.allow_write) return true;
    toast(TR("Nur lesen: %s nicht gesendet"), TR(what));
    return false;
}

/* Alle Geräte inklusive Sub, Rears und Stereopartner (Startbild: „7 Lautsprecher in 5 Räumen“) */
static int count_devices(void)
{
    int n = 0;
    for (int i = 0; i < s_st.topo.n_players; i++) {
        n += s_st.topo.players[i].n_parts ? s_st.topo.players[i].n_parts : 1;
    }
    return n;
}

/* ------------------------------------------------------------------ Verbinden */

static void on_found(int n, void *ctx)
{
    (void)ctx;
    s_st.found = n;
    post();
}

/* Raum aus der Konfiguration: Name (ohne Groß-/Kleinschreibung) oder UUID */
static const char *start_room_uuid(void)
{
    if (!s_start_room[0]) return NULL;
    for (int i = 0; i < s_st.topo.n_players; i++) {
        const sk_player_t *p = &s_st.topo.players[i];
        if (!strcasecmp(p->name, s_start_room) || !strcmp(p->uuid, s_start_room)) return p->uuid;
    }
    return NULL;
}

/**
 * Erreichbare Gruppe wählen: bevorzugt die mit dem Raum wanted, sonst die spielende, sonst die
 * erste erreichbare. Koordinatoren werden dabei abgefragt (und als (un)erreichbar markiert).
 * exclude: diesen Koordinator überspringen. Liefert den Gruppenindex oder -1.
 */
static int choose_group(const char *wanted, const char *exclude)
{
    int wanted_group = wanted ? sk_find_group(&s_st.topo, wanted) : -1;
    int chosen = -1, playing = -1, reachable = -1;
    for (int g = 0; g < s_st.topo.n_groups; g++) {
        const sk_player_t *c = sk_coordinator(&s_st.topo, g);
        if (exclude && !strcmp(c->uuid, exclude)) continue;
        sk_transport_t t;
        int rc = sk_get_transport(c->ip, &t);
        if (rc != 0) {
            mark_offline(c->uuid, c->name, rc);
            if (rc == SK_ERR_NET) continue;
            t = SK_TRANSPORT_UNKNOWN;
        } else {
            mark_online(c->uuid);
        }
        if (g == wanted_group) chosen = g;
        if (t == SK_TRANSPORT_PLAYING && playing < 0) playing = g;
        if (reachable < 0) reachable = g;
    }
    return chosen >= 0 ? chosen : playing >= 0 ? playing : reachable;
}

static void poll_state(void);
static void update_next(void);

static void connect_sonos(void)
{
    s_last_try = sk_now_ms();
    s_st.found = 0;
    if (!s_online) {
        s_wait_net = true;
        set_status(SK_STATUS_DISCOVERING, N_("Verbinde mit WLAN …"));
        post();
        return;
    }
    s_wait_net = false;
    set_status(SK_STATUS_DISCOVERING, N_("Suche Lautsprecher …"));
    post();

    char ips[SK_MAX_PLAYERS + 1][SK_IP_LEN];
    int n = 0;
    int rc = SK_ERR_NET;
    /* Schon einmal verbunden (nach dem Wecken) oder gemerkter Lautsprecher (ip_hint, nach dem Start): erst
     * direkt fragen, das spart die SSDP-Suche (DISCOVER_MS). Höchstens zwei, ein toter kostet eine
     * Zeitüberschreitung. */
    if (s_n_seed == 0 && s_ip_hint[0]) {
        strcpy(s_seed_ips[0], s_ip_hint);
        s_n_seed = 1;
    }
    for (int i = 0; i < s_n_seed && i < 2 && rc != 0; i++) {
        rc = sk_get_topology(s_seed_ips[i], &s_st.topo);
        if (rc == 0 && i > 0) { /* der antwortende zuerst (wird gemerkt) */
            char t[SK_IP_LEN];
            memcpy(t, s_seed_ips[0], SK_IP_LEN);
            memcpy(s_seed_ips[0], s_seed_ips[i], SK_IP_LEN);
            memcpy(s_seed_ips[i], t, SK_IP_LEN);
        }
    }
    if (rc == 0) {
        n = s_n_seed;
        memcpy(ips, s_seed_ips, (size_t)n * SK_IP_LEN);
    } else {
        if (s_ip_hint[0]) strcpy(ips[n++], s_ip_hint);
        n += sk_discover(ips + n, SK_MAX_PLAYERS, DISCOVER_MS, on_found, NULL);
        if (n > 0) {
            set_status(SK_STATUS_DISCOVERING, N_("Lade Räume …"));
            post();
        }
        for (int i = 0; i < n && rc != 0; i++) {
            rc = sk_get_topology(ips[i], &s_st.topo);
            if (rc == 0 && i > 0) { /* der antwortende zuerst (wird gemerkt) */
                char t[SK_IP_LEN];
                memcpy(t, ips[0], SK_IP_LEN);
                memcpy(ips[0], ips[i], SK_IP_LEN);
                memcpy(ips[i], t, SK_IP_LEN);
            }
        }
    }
    if (rc != 0 || s_st.topo.n_groups == 0) {
        set_status(SK_STATUS_ERROR, n == 0 ? N_("Keine Lautsprecher gefunden") : N_("Lautsprecher nicht erreichbar"));
        s_last_try = sk_now_ms();
        post();
        return;
    }
    s_n_seed = n < SK_MAX_PLAYERS ? n : SK_MAX_PLAYERS;
    memcpy(s_seed_ips, ips, (size_t)s_n_seed * SK_IP_LEN);
    if (s_cfg.save_hint && strcmp(s_ip_hint, ips[0]) != 0) {
        snprintf(s_ip_hint, sizeof s_ip_hint, "%s", ips[0]);
        s_cfg.save_hint(s_ip_hint);
    }
    s_st.found = count_devices();

    const char *wanted = s_st.room_uuid[0] ? s_st.room_uuid : start_room_uuid();
    int chosen = choose_group(wanted, NULL);
    if (chosen < 0) {
        set_status(SK_STATUS_ERROR, N_("Kein erreichbarer Raum"));
        s_last_try = sk_now_ms();
        post();
        return;
    }
    int wanted_group = wanted ? sk_find_group(&s_st.topo, wanted) : -1;
    char room[SK_UUID_LEN];
    snprintf(room, sizeof room, "%s", chosen == wanted_group ? wanted : sk_coordinator(&s_st.topo, chosen)->uuid);
    set_room(room);
    reset_room_state();
    set_status(SK_STATUS_READY, "");
    sk_spotify_set_ip(coord_ip()); /* Spotify prüfen (eigener Thread, blockiert hier nicht) */
    if (!s_events_ok) s_st.link = SK_LINK_POLL; /* sonst „Wird geprüft“, bis Meldungen kommen oder nicht */
    s_fails = 0;
    s_next_topo = sk_now_ms() + topo_ms();
    poll_state();
}

static int refresh_topology(void)
{
    s_next_topo = sk_now_ms() + topo_ms();
    sk_topology_t *topo = malloc(sizeof *topo);
    if (!topo) return SK_ERR_NET;
    /* erst den aktuellen Koordinator fragen, dann die übrigen, dann die gefundenen Adressen */
    int rc = SK_ERR_NET;
    const char *first = coord_ip();
    if (first) rc = sk_get_topology(first, topo);
    for (int g = 0; rc != 0 && g < s_st.topo.n_groups; g++) {
        rc = sk_get_topology(sk_coordinator(&s_st.topo, g)->ip, topo);
    }
    for (int i = 0; rc != 0 && i < s_n_seed; i++) rc = sk_get_topology(s_seed_ips[i], topo);
    if (rc != 0 || topo->n_groups == 0) {
        free(topo);
        return rc ? rc : SK_ERR_HTTP;
    }
    char old_coord[SK_UUID_LEN];
    snprintf(old_coord, sizeof old_coord, "%s", sk_coordinator(&s_st.topo, s_st.group)->uuid);
    s_st.topo = *topo;
    free(topo);
    s_st.found = count_devices();

    /* ausgefallene Koordinatoren erneut prüfen */
    for (int g = 0; g < s_st.topo.n_groups; g++) {
        const sk_player_t *c = sk_coordinator(&s_st.topo, g);
        if (!is_offline(c->uuid)) continue;
        sk_transport_t t;
        if (sk_get_transport(c->ip, &t) == 0) mark_online(c->uuid);
    }
    int g = sk_find_group(&s_st.topo, s_st.room_uuid);
    if (g < 0 || is_offline(sk_coordinator(&s_st.topo, g)->uuid)) {
        for (int i = 0; i < s_st.topo.n_groups; i++) { /* Raum weg oder aus: einen erreichbaren nehmen */
            if (!is_offline(sk_coordinator(&s_st.topo, i)->uuid)) {
                g = i;
                break;
            }
        }
        snprintf(s_st.room_uuid, sizeof s_st.room_uuid, "%s", sk_coordinator(&s_st.topo, g < 0 ? 0 : g)->uuid);
    }
    set_room(s_st.room_uuid);
    if (strcmp(old_coord, sk_coordinator(&s_st.topo, s_st.group)->uuid) != 0) {
        reset_room_state(); /* Gruppe hat sich geändert: alte Werte gelten nicht mehr */
    }
    post();
    return 0;
}

/* ------------------------------------------------------------------ Abfragen */

/* Fehler zählen; nach drei in Folge gilt die Verbindung als verloren */
static void note_failure(int rc)
{
    s_fails++;
    printf("[sonos] Abfrage fehlgeschlagen (%d), Versuch %d\n", rc, s_fails);
    if (s_fails >= 3) {
        set_status(SK_STATUS_ERROR, N_("Verbindung zu den Lautsprechern verloren"));
        s_last_try = sk_now_ms();
        post();
    }
}

/* Koordinator fällt aus: zu einem erreichbaren Raum wechseln. Liefert false, wenn keiner bleibt. */
static bool switch_away(void)
{
    const sk_player_t *c = sk_coordinator(&s_st.topo, s_st.group);
    char old_name[SK_NAME_LEN], old_uuid[SK_UUID_LEN];
    snprintf(old_name, sizeof old_name, "%s", c->name);
    snprintf(old_uuid, sizeof old_uuid, "%s", c->uuid);
    mark_offline(old_uuid, old_name, SK_ERR_NET);
    int g = choose_group(s_st.room_uuid, old_uuid);
    if (g < 0) {
        set_status(SK_STATUS_ERROR, N_("Kein erreichbarer Raum"));
        s_last_try = sk_now_ms();
        post();
        return false;
    }
    set_room(sk_coordinator(&s_st.topo, g)->uuid);
    reset_room_state();
    toast(TR("%s nicht erreichbar – steuere jetzt %s"), old_name, sk_coordinator(&s_st.topo, g)->name);
    return true;
}

static void poll_state(void)
{
    uint32_t now = sk_now_ms();
    s_next_poll = now + poll_ms();
    const char *ip = coord_ip();
    int rc = sk_get_transport(ip, &s_st.transport);
    if (rc == SK_ERR_NET && (int32_t)(s_wake_grace_until - now) > 0) {
        printf("[sonos] Netz kurz weg (WLAN-Wechsel) – frage gleich erneut\n");
        s_next_poll = now + 1000;
        return;
    }
    if (rc == SK_ERR_NET) {
        if (!switch_away()) return;
        ip = coord_ip();
        rc = sk_get_transport(ip, &s_st.transport);
    }
    pump_volume();
    sk_track_t track;
    if (rc == 0) rc = sk_get_track(ip, &track);
    pump_volume();
    if (rc != 0) {
        note_failure(rc);
        return;
    }
    mark_online(sk_coordinator(&s_st.topo, s_st.group)->uuid);
    s_st.track = track;
    s_st.track_time_ms = sk_now_ms();
    if (!s_next_for_valid || !sk_track_same(&track, &s_next_for) || track.number != s_next_for.number) {
        update_next(); /* nur bei Titelwechsel nachfragen */
        pump_volume();
    }
    now = sk_now_ms(); /* Anfragen dauern: frische Zeit für die Sperrfristen */
    if (!volume_turning(now)) {
        int v;
        if (sk_get_group_volume(ip, &v) == 0) s_st.volume = v;
    }
    const sk_group_t *g = cur_group();
    if (g->n_members > 1) {
        if (!volume_turning(now)) {
            for (int i = 0; i < g->n_members; i++) {
                const sk_player_t *m = &s_st.topo.players[g->members[i]];
                int v;
                int r = sk_get_volume(m->ip, &v);
                pump_volume();
                if (r == 0) {
                    s_st.member_volumes[i] = v;
                    mark_online(m->uuid);
                } else {
                    s_st.member_volumes[i] = -1;
                    if (mark_offline(m->uuid, m->name, r)) toast(TR("%s ist nicht erreichbar"), m->name);
                }
            }
        }
    } else {
        for (int i = 0; i < SK_MAX_MEMBERS; i++) s_st.member_volumes[i] = -1;
    }
    pump_volume();
    sk_get_group_mute(ip, &s_st.muted);
    pump_volume();
    sk_get_play_mode(ip, &s_st.shuffle, &s_st.repeat);
    s_fails = 0;
    post();
}

/* ------------------------------------------------------------------ Warteschlange */

/* Quelle prüfen und die Nachbartitel der Warteschlange holen (für „Als Nächstes“ und Wischen) */
/*
 * Nächster Titel ohne Warteschlange (Spotify Connect, Dienste): Sonos nennt ihn nur im
 * AVTransport-Event (NextTrackMetaData), bei Spotify Connect meist ohne Cover. Gehört er zum
 * selben Album, ist es dasselbe Cover – dann kann es schon beim Wischen danebenstehen.
 */
static void next_from_event(void)
{
    if (s_st.from_queue || !s_next_md || !s_next_md[0]) return;
    sk_list_t l = {0};
    sk_parse_didl(s_next_md, coord_ip(), SK_ITEM_QUEUE, 600, &l);
    /* veraltet, wenn er schon läuft (die neue Meldung kommt manchmal erst nach dem Titelwechsel) */
    bool stale = l.n > 0 && !strcmp(l.items[0].title, s_st.track.title) && !strcmp(l.items[0].subtitle, s_st.track.artist);
    if (l.n > 0 && l.items[0].title[0] && !stale) {
        s_st.next_item = l.items[0];
        s_st.next_item.meta = NULL;
        s_st.next_item.id[0] = 0;
        char album[SK_TEXT_LEN] = "";
        sk_xml_text(s_next_md, "album", album, sizeof album);
        if (!s_st.next_item.art_url[0] && album[0] && !strcmp(album, s_st.track.album)) {
            snprintf(s_st.next_item.art_url, sizeof s_st.next_item.art_url, "%s", s_st.track.art_url);
        }
        s_st.has_next = true;
    }
    sk_list_free(&l);
}

static void update_next(void)
{
    const char *ip = coord_ip();
    s_next_for = s_st.track;
    s_next_for_valid = true;
    char media[SK_URL_LEN];
    s_st.has_next = s_st.has_prev = false;
    if (sk_get_media_uri(ip, media, sizeof media) != 0) return;
    s_st.from_queue = !strncmp(media, "x-rincon-queue:", 15);
    int n = s_st.track.number;
    if (!s_st.from_queue) next_from_event();
    if (!s_st.from_queue || n <= 0) return;
    sk_list_t l;
    if (sk_get_queue(ip, n, 1, &l) == 0 && l.n > 0) {
        s_st.next_item = l.items[0];
        s_st.next_item.meta = NULL;
        s_st.has_next = true;
    }
    sk_list_free(&l);
    if (n >= 2 && sk_get_queue(ip, n - 2, 1, &l) == 0 && l.n > 0) {
        s_st.prev_item = l.items[0];
        s_st.prev_item.meta = NULL;
        s_st.has_prev = true;
    }
    sk_list_free(&l);
}

static void load_queue(void)
{
    sk_list_t q = {0};
    if (s_st.from_queue) {
        int rc = sk_get_queue(coord_ip(), 0, QUEUE_MAX, &q);
        if (rc != 0) toast_error(rc);
    }
    publish_list(SK_LIST_QUEUE, &q, true);
}

/* Nach Änderungen: „Als Nächstes“ und eine angezeigte Warteschlange neu laden */
static void queue_changed(void)
{
    update_next();
    if (s_queue_wanted) load_queue();
    post();
}

/* ------------------------------------------------------------------ Lautstärke */

/**
 * Gruppenlautstärke ändern. Sonos' eigenes SetRelativeGroupVolume zieht Räume auf 0 mit hoch.
 * Deshalb wie im Emulator selbst: Jeder Raum wird im Verhältnis zu seiner Lautstärke beim
 * Drehbeginn skaliert, ein Raum auf 0 bleibt auf 0. Gruppenwert = Mittelwert der Räume.
 */
static void send_group_volume(int delta, uint32_t now)
{
    const sk_group_t *g = cur_group();
    int max = s_max_volume;
    if (g->n_members <= 1) {
        /* Zu Beginn einer Drehung den aktuellen Wert frisch lesen (jemand könnte am Handy gedreht haben),
         * während der Drehung mit dem zuletzt gesetzten Wert weiterrechnen: eine Anfrage statt zwei je
         * Änderung (am Gerät gemessen: jede Anfrage 20–50 ms, Ausreißer über 1 s). Begrenzt und fest
         * gesetzt wird immer, die Höchstlautstärke bleibt also eingehalten. */
        int cur, v, rc;
        if (s_vol_single >= 0 && now - s_last_vol_send <= SNAPSHOT_MS) {
            cur = s_vol_single;
        } else if ((rc = sk_get_volume(coord_ip(), &cur)) != 0) {
            toast_error(rc);
            return;
        }
        v = cur + delta;
        v = v < 0 ? 0 : v > max ? max : v;
        if (v != cur && (rc = sk_set_volume(coord_ip(), v)) != 0) {
            s_vol_single = -1; /* beim nächsten Mal wieder frisch lesen */
            toast_error(rc);
            return;
        }
        s_vol_single = v;
        s_st.volume = v;
        if (v == max && delta > 0) toast(TR("Höchstlautstärke %d erreicht"), max);
        return;
    }
    if (!s_vol_snap_valid || now - s_last_vol_send > SNAPSHOT_MS) {
        for (int i = 0; i < g->n_members; i++) {
            const sk_player_t *m = &s_st.topo.players[g->members[i]];
            s_vol_now[i] = -1;
            if (is_offline(m->uuid)) continue;
            int rc = sk_get_volume(m->ip, &s_vol_now[i]);
            if (rc == 0) {
                mark_online(m->uuid);
            } else {
                s_vol_now[i] = -1;
                if (mark_offline(m->uuid, m->name, rc)) toast(TR("%s ist nicht erreichbar"), m->name);
            }
        }
        if (!sk_volume_begin(&s_vol_turn, s_vol_now, g->n_members)) {
            toast(TR("Keine erreichbaren Räume für die Lautstärke"));
            return;
        }
        s_vol_snap_valid = true;
    }
    sk_volume_turn(&s_vol_turn, delta, max);
    for (int i = 0; i < g->n_members; i++) {
        const int v = s_vol_turn.want[i];
        if (v < 0) continue;
        const sk_player_t *m = &s_st.topo.players[g->members[i]];
        if (v != s_vol_now[i]) {
            int rc = sk_set_volume(m->ip, v);
            if (rc == 0) {
                s_vol_now[i] = v;
            } else if (mark_offline(m->uuid, m->name, rc)) {
                toast(TR("%s ist nicht erreichbar"), m->name);
            }
        }
        s_st.member_volumes[i] = s_vol_now[i];
    }
    s_st.volume = sk_volume_average(s_vol_now, g->n_members);
}

/* Ein Raum der Gruppe wurde geändert: Gesamtwert gleich mitziehen, nicht erst mit der nächsten Meldung */
static void member_volume_changed(void)
{
    const sk_group_t *g = cur_group();
    if (g->n_members <= 1) return;
    const int avg = sk_volume_average(s_st.member_volumes, g->n_members);
    if (avg >= 0) s_st.volume = avg;
}

/* Gesammelte Änderungen gedrosselt senden (_flush im Emulator) */
static void flush(uint32_t now)
{
    if (s_pending_vol && now - s_last_vol_send >= VOLUME_THROTTLE_MS) {
        int delta = s_pending_vol;
        uint32_t age = now - s_pending_vol_t;
        s_pending_vol = 0;
        if (writes_ok(N_("Lautstärke"))) send_group_volume(delta, now);
        uint32_t sent = sk_now_ms() - now;
        if (age + sent > SLOW_VOL_MS) {
            printf("[sonos] Lautstärke %+d langsam: %u ms gewartet, %u ms gesendet\n", delta, (unsigned)age,
                   (unsigned)sent);
        }
        s_last_vol_send = now;
        post();
    }
    if (s_n_member && now - s_last_member_send >= VOLUME_THROTTLE_MS) {
        int n = s_n_member;
        s_n_member = 0;
        if (writes_ok(N_("Lautstärke"))) {
            for (int i = 0; i < n; i++) {
                sk_player_t *p = find_player(s_pending_member[i].uuid);
                if (!p || !s_pending_member[i].value) continue;
                if (is_offline(p->uuid)) {
                    toast(TR("%s ist nicht erreichbar"), p->name);
                    continue;
                }
                int cur, rc = sk_get_volume(p->ip, &cur);
                if (rc == 0) {
                    int v = cur + s_pending_member[i].value;
                    v = v < 0 ? 0 : v > s_max_volume ? s_max_volume : v;
                    rc = v == cur ? 0 : sk_set_volume(p->ip, v);
                    const sk_group_t *g = cur_group();
                    for (int k = 0; rc == 0 && k < g->n_members; k++) {
                        if (!strcmp(s_st.topo.players[g->members[k]].uuid, p->uuid)) s_st.member_volumes[k] = v;
                    }
                }
                if (rc != 0 && mark_offline(p->uuid, p->name, rc)) toast(TR("%s ist nicht erreichbar"), p->name);
                else if (rc != 0) toast_error(rc);
            }
        }
        s_last_member_send = now;
        s_vol_snap_valid = false; /* Verhältnis der Räume hat sich geändert */
        member_volume_changed();
        post();
    }
    if (s_n_sound && now - s_last_sound_send >= SOUND_THROTTLE_MS) {
        int n = s_n_sound;
        s_n_sound = 0;
        if (writes_ok(N_("Klang"))) {
            for (int i = 0; i < n; i++) {
                sk_player_t *p = find_player(s_pending_sound[i].uuid);
                if (!p) continue;
                int rc = sk_set_sound(p->ip, (sk_sound_key_t)s_pending_sound[i].key, s_pending_sound[i].value);
                if (rc != 0 && mark_offline(p->uuid, p->name, rc)) toast(TR("%s ist nicht erreichbar"), p->name);
                else if (rc != 0) toast_error(rc);
            }
        }
        s_last_sound_send = now;
        post();
    }
}

/* Lange Abläufe (Abfrage, Meldungen) schicken viele Anfragen nacheinander, jede bis über 1 s bei
 * schwachem WLAN. Dazwischen neue Drehungen abholen und gleich senden, sonst wartet die Lautstärke
 * hinter allem (am Gerät bis 2,4 s). Nur Lautstärke vorn in der Warteschlange: die Reihenfolge der
 * übrigen Befehle bleibt, und nichts ändert mitten in der Abfrage den Raum. */
static void pump_volume(void)
{
    pthread_mutex_lock(&s_lock);
    while (s_q_len > 0 && s_queue[s_q_head].type == SK_CMD_VOLUME) {
        if (!s_pending_vol) s_pending_vol_t = sk_now_ms();
        s_pending_vol += s_queue[s_q_head].value;
        s_q_head = (s_q_head + 1) % QUEUE_LEN;
        s_q_len--;
    }
    pthread_mutex_unlock(&s_lock);
    if (s_pending_vol && s_st.status == SK_STATUS_READY && !s_st.sleeping && !s_wait.on) flush(sk_now_ms());
}

/* Änderung sammeln (gleicher Raum/Schlüssel: zusammenfassen bzw. überschreiben) */
static void add_pending(pending_t *list, int *n, const char *uuid, int key, int value, bool sum)
{
    for (int i = 0; i < *n; i++) {
        if (!strcmp(list[i].uuid, uuid) && list[i].key == key) {
            list[i].value = sum ? list[i].value + value : value;
            return;
        }
    }
    if (*n >= MAX_PENDING) return;
    snprintf(list[*n].uuid, SK_UUID_LEN, "%s", uuid);
    list[*n].key = key;
    list[*n].value = value;
    (*n)++;
}

/* ------------------------------------------------------------------ Gruppen */

/* Gruppe des aktuellen Raums auf genau die Räume uuids bringen (Koordinator bleibt) */
static void set_group(char (*uuids)[SK_UUID_LEN], int n)
{
    const sk_group_t *g = cur_group();
    const sk_player_t *coord = sk_coordinator(&s_st.topo, s_st.group);
    char coord_uuid[SK_UUID_LEN];
    snprintf(coord_uuid, sizeof coord_uuid, "%s", coord->uuid);
    bool in_target[SK_MAX_PLAYERS] = {0}, in_group[SK_MAX_PLAYERS] = {0};
    for (int i = 0; i < s_st.topo.n_players; i++) {
        const char *u = s_st.topo.players[i].uuid;
        in_target[i] = !strcmp(u, coord_uuid);
        for (int k = 0; k < n; k++) in_target[i] |= !strcmp(u, uuids[k]);
    }
    for (int k = 0; k < g->n_members; k++) in_group[g->members[k]] = true;
    for (int i = 0; i < s_st.topo.n_players; i++) {
        if (in_target[i] != in_group[i] && is_offline(s_st.topo.players[i].uuid)) {
            toast(TR("Nicht erreichbare Räume können nicht gruppiert werden"));
            return;
        }
    }
    /* IPs vorher sichern: die Topologie ändert sich unterwegs nicht, aber sicher ist sicher */
    char leave[SK_MAX_PLAYERS][SK_IP_LEN], join[SK_MAX_PLAYERS][SK_IP_LEN];
    int n_leave = 0, n_join = 0, members = 0;
    for (int i = 0; i < s_st.topo.n_players; i++) {
        members += in_target[i];
        if (in_group[i] && !in_target[i]) snprintf(leave[n_leave++], SK_IP_LEN, "%s", s_st.topo.players[i].ip);
        if (in_target[i] && !in_group[i]) snprintf(join[n_join++], SK_IP_LEN, "%s", s_st.topo.players[i].ip);
    }
    int rc = 0;
    for (int i = 0; i < n_leave; i++) rc |= sk_leave_group(leave[i]);
    for (int i = 0; i < n_join; i++) rc |= sk_join_group(join[i], coord_uuid);
    sk_sleep_ms(400); /* Sonos braucht einen Moment, bis die Topologie aktualisiert ist */
    refresh_topology();
    poll_state();
    if (rc) toast(TR("Gruppe nicht vollständig geändert"));
    else toast(members > 1 ? TR("Gruppe aktualisiert") : TR("Gruppe aufgelöst"));
}

/* ------------------------------------------------------------------ Events */

typedef struct {
    const char *uuid, *ip;
    sk_gena_service_t svc;
} want_t;

/* Abos, die für den gesteuerten Raum gebraucht werden (_desired_subscriptions im Emulator) */
static int desired(want_t *w)
{
    if (!s_events_ok || s_st.status != SK_STATUS_READY || s_st.sleeping || s_st.group < 0) return 0;
    const sk_player_t *c = sk_coordinator(&s_st.topo, s_st.group);
    if (!c || is_offline(c->uuid)) return 0;
    int n = 0;
    static const sk_gena_service_t COORD[] = {SK_GENA_AV_TRANSPORT, SK_GENA_GROUP_RENDERING, SK_GENA_TOPOLOGY,
                                              SK_GENA_CONTENT};
    for (int i = 0; i < 4; i++) w[n++] = (want_t){c->uuid, c->ip, COORD[i]};
    const sk_group_t *g = cur_group();
    if (g->n_members > 1) { /* Einzellautstärken */
        for (int i = 0; i < g->n_members && n < MAX_SUBS; i++) {
            const sk_player_t *m = &s_st.topo.players[g->members[i]];
            if (!is_offline(m->uuid)) w[n++] = (want_t){m->uuid, m->ip, SK_GENA_RENDERING};
        }
    }
    const sk_player_t *p = s_st.sound_uuid[0] ? find_player(s_st.sound_uuid) : NULL;
    if (p && !is_offline(p->uuid) && n < MAX_SUBS) {
        bool have = false;
        for (int i = 0; i < n; i++) have |= w[i].svc == SK_GENA_RENDERING && !strcmp(w[i].uuid, p->uuid);
        if (!have) w[n++] = (want_t){p->uuid, p->ip, SK_GENA_RENDERING};
    }
    return n;
}

static void drop_sub(int i)
{
    sk_gena_unsubscribe(s_subs[i].ip, s_subs[i].svc, s_subs[i].sid); /* Fehler egal: läuft sonst aus */
    s_subs[i] = s_subs[--s_n_subs];
}

static void unsubscribe_all(void)
{
    if (!s_online) s_n_subs = 0; /* ohne Netz geht kein Abmelden: Die Abos laufen bei den Lautsprechern von selbst ab */
    while (s_n_subs > 0) drop_sub(s_n_subs - 1);
    s_sub_wait = 0;
}

static void set_link(sk_link_t link)
{
    s_st.link = link;
    /* Abfragetakt sofort an den neuen Modus anpassen (Events: selten, Abfragen: jede Sekunde) */
    uint32_t now = sk_now_ms();
    s_next_poll = now + poll_ms();
    s_next_topo = now + topo_ms();
    post();
}

/* Abos an den aktuellen Raum anpassen: überflüssige abmelden, fehlende anlegen */
static void sync_subs(void)
{
    want_t w[MAX_SUBS];
    int n = desired(w);
    for (int i = s_n_subs - 1; i >= 0; i--) {
        bool keep = false;
        for (int k = 0; k < n && !keep; k++) {
            keep = w[k].svc == s_subs[i].svc && !strcmp(w[k].uuid, s_subs[i].uuid) && !strcmp(w[k].ip, s_subs[i].ip);
        }
        if (!keep) drop_sub(i);
    }
    for (int k = 0; k < n && s_n_subs < MAX_SUBS; k++) {
        bool have = false;
        for (int i = 0; i < s_n_subs && !have; i++) {
            have = s_subs[i].svc == w[k].svc && !strcmp(s_subs[i].uuid, w[k].uuid);
        }
        if (have) continue;
        char local[SK_IP_LEN], cb[64];
        if (!sk_route_ip(w[k].ip, local)) continue;
        snprintf(cb, sizeof cb, "http://%s:%d/notify", local, sk_events_port());
        sub_t *s = &s_subs[s_n_subs];
        int secs = SUB_TIMEOUT_S;
        if (sk_gena_subscribe(w[k].ip, w[k].svc, cb, SUB_TIMEOUT_S, s->sid, &secs) != 0) {
            printf("[events] Abo %s bei %s fehlgeschlagen\n", sk_gena_name(w[k].svc), w[k].ip);
            continue;
        }
        snprintf(s->uuid, sizeof s->uuid, "%s", w[k].uuid);
        snprintf(s->ip, sizeof s->ip, "%s", w[k].ip);
        s->svc = w[k].svc;
        s->expires = sk_now_ms() + (uint32_t)secs * 1000u;
        s_n_subs++;
        if (!s_event_seen && !s_sub_wait) s_sub_wait = sk_now_ms() | 1;
    }
    if (!s_n_subs && s_st.link != SK_LINK_POLL && s_st.status == SK_STATUS_READY && !s_st.sleeping) {
        set_link(SK_LINK_POLL);
    }
}

static void check_subs(uint32_t now)
{
    /* Erste Meldung bleibt aus: vermutlich blockiert eine Firewall eingehende Verbindungen */
    if (s_sub_wait && !s_event_seen && (int32_t)(now - s_sub_wait) > EVENT_GRACE_MS) { /* now kann älter sein */
        s_sub_wait = 0;
        if (s_st.link != SK_LINK_POLL) {
            set_link(SK_LINK_POLL);
            toast(TR("Keine Events der Lautsprecher – Firewall? Nutze Abfragen"));
        }
    }
    /* Abos vor Ablauf verlängern; misslingt das, neu abonnieren */
    for (int i = s_n_subs - 1; i >= 0; i--) {
        if ((int32_t)(s_subs[i].expires - now) > SUB_RENEW_MS) continue;
        int secs = SUB_TIMEOUT_S;
        if (sk_gena_renew(s_subs[i].ip, s_subs[i].svc, s_subs[i].sid, SUB_TIMEOUT_S, &secs) == 0) {
            s_subs[i].expires = now + (uint32_t)secs * 1000u;
        } else {
            printf("[events] Verlängern von %s fehlgeschlagen, neu abonnieren\n", sk_gena_name(s_subs[i].svc));
            s_subs[i] = s_subs[--s_n_subs];
            s_subs_dirty = true;
        }
    }
}

/* Laufenden Titel nach einer Meldung frisch holen (die Position steht nicht im Event) */
static bool refresh_track(void)
{
    sk_track_t t;
    if (sk_get_track(coord_ip(), &t) != 0) return false;
    s_st.track = t;
    s_st.track_time_ms = sk_now_ms();
    if (!s_next_for_valid || !sk_track_same(&t, &s_next_for) || t.number != s_next_for.number) update_next();
    return true;
}

/* Klangwerte in der Reihenfolge von sk_sound_key_t, wie sie in RenderingControl-Meldungen heißen */
static const char *const SOUND_VARS[SK_SND_COUNT] = {
    "Bass", "Treble", "Loudness", "NightMode", "DialogLevel", "SubEnabled", "SubGain", "SurroundEnabled",
    "SurroundLevel",
};

static void on_event(const sk_event_t *ev)
{
    const sub_t *sub = NULL;
    for (int i = 0; i < s_n_subs && !sub; i++) {
        if (!strcmp(s_subs[i].sid, ev->sid)) sub = &s_subs[i];
    }
    if (!sub) return; /* Nachzügler eines bereits abgemeldeten Abos */
    if (!s_event_seen || s_st.link != SK_LINK_EVENTS) {
        s_event_seen = true;
        s_sub_wait = 0;
        if (s_st.link != SK_LINK_EVENTS) {
            printf("[events] Meldungen kommen an – Abfragen nur noch alle %d s\n", EVENT_POLL_MS / 1000);
            set_link(SK_LINK_EVENTS);
        }
    }
    if (s_st.sleeping || s_st.status != SK_STATUS_READY || s_st.group < 0) return;
    const sk_player_t *coord = sk_coordinator(&s_st.topo, s_st.group);
    uint32_t now = sk_now_ms();
    bool changed = false;
    char v[64];

    if (sub->svc == SK_GENA_AV_TRANSPORT && !strcmp(sub->uuid, coord->uuid)) {
        char *lc = sk_gena_last_change(ev->body);
        bool state = sk_gena_lc_val(lc, "TransportState", v, sizeof v);
        if (state) s_st.transport = sk_parse_transport(v);
        if (sk_gena_lc_val(lc, "CurrentPlayMode", v, sizeof v)) sk_parse_play_mode(v, &s_st.shuffle, &s_st.repeat);
        static const char *const TRACK_VARS[] = {"CurrentTrackURI", "CurrentTrackMetaData", "AVTransportURI",
                                                 "AVTransportURIMetaData"};
        bool track = state;
        for (int i = 0; i < 4 && !track; i++) track = lc && sk_xml_find(lc, TRACK_VARS[i]) != NULL;
        bool next = false;
        const char *nm = lc ? sk_xml_find(lc, "NextTrackMetaData") : NULL;
        if (nm) { /* DIDL im Attribut val, kann einige kB groß sein */
            char *val = malloc(8192);
            if (val && sk_xml_attr(nm, "val", val, 8192)) {
                next = !s_next_md || strcmp(s_next_md, val) != 0;
                free(s_next_md);
                s_next_md = val;
                val = NULL;
            }
            free(val);
        }
        if (track) refresh_track();
        if (next && !track) { /* nur der nächste Titel hat sich geändert (z. B. Zufall) */
            s_st.has_next = false;
            next_from_event();
        }
        changed = lc != NULL;
        free(lc);
    } else if (sub->svc == SK_GENA_GROUP_RENDERING && !strcmp(sub->uuid, coord->uuid)) {
        bool turning = volume_turning(now);
        if (!turning && sk_gena_prop(ev->body, "GroupVolume", v, sizeof v)) {
            s_st.volume = atoi(v);
            changed = true;
        }
        if (sk_gena_prop(ev->body, "GroupMute", v, sizeof v)) {
            s_st.muted = !strcmp(v, "1");
            changed = true;
        }
    } else if (sub->svc == SK_GENA_RENDERING) {
        char *lc = sk_gena_last_change(ev->body);
        const sk_group_t *g = cur_group();
        bool turning = volume_turning(now);
        if (g->n_members > 1 && !turning && sk_gena_lc_val(lc, "Volume", v, sizeof v)) {
            for (int i = 0; i < g->n_members; i++) {
                if (!strcmp(s_st.topo.players[g->members[i]].uuid, sub->uuid)) {
                    s_st.member_volumes[i] = atoi(v);
                    changed = true;
                }
            }
        }
        if (!strcmp(sub->uuid, s_st.sound_uuid) && s_st.sound_loaded && !s_n_sound &&
            now - s_last_sound_send > VOLUME_SETTLE_MS) {
            for (int k = 0; k < SK_SND_COUNT; k++) {
                if ((s_st.sound.present & (1u << k)) && sk_gena_lc_val(lc, SOUND_VARS[k], v, sizeof v)) {
                    s_st.sound.value[k] = atoi(v);
                    changed = true;
                }
            }
        }
        free(lc);
    } else if (sub->svc == SK_GENA_TOPOLOGY) {
        if (ev->seq > 0) { /* die erste Meldung ist nur der Ausgangszustand */
            int rc = refresh_topology();
            if (rc != 0) note_failure(rc);
        }
    } else if (sub->svc == SK_GENA_CONTENT) {
        if (ev->seq > 0 && sk_gena_prop(ev->body, "FavoritesUpdateID", v, sizeof v) &&
            s_list_loaded[SK_LIST_FAVORITES]) {
            sk_list_t l;
            if (sk_get_favorites(coord->ip, &l) == 0) publish_list(SK_LIST_FAVORITES, &l, true);
            changed = true;
        }
    }
    if (changed) post();
}

/* ------------------------------------------------------------------ Kommandos */

static void free_cmd(sk_cmd_t *c)
{
    if (c->item) {
        sk_item_clear(c->item);
        free(c->item);
        c->item = NULL;
    }
    free(c->uuids);
    c->uuids = NULL;
    if (c->list) {
        sk_list_free(c->list);
        free(c->list);
        c->list = NULL;
    }
}

static void load_music(void)
{
    const char *ip = coord_ip();
    sk_list_t l;
    int rc = sk_get_favorites(ip, &l);
    if (rc != 0) toast_error(rc);
    publish_list(SK_LIST_FAVORITES, &l, true);
    rc = sk_get_playlists(ip, &l);
    if (rc != 0) toast_error(rc);
    publish_list(SK_LIST_PLAYLISTS, &l, true);
    post();
}

static void load_sound(const char *uuid)
{
    snprintf(s_st.sound_uuid, sizeof s_st.sound_uuid, "%s", uuid);
    s_st.sound_loaded = false;
    post();
    sk_player_t *p = find_player(uuid);
    memset(&s_st.sound, 0, sizeof s_st.sound);
    if (p) {
        int rc = sk_get_sound(p, &s_st.sound);
        if (rc != 0) {
            memset(&s_st.sound, 0, sizeof s_st.sound);
            if (mark_offline(p->uuid, p->name, rc)) toast(TR("%s ist nicht erreichbar"), p->name);
            else toast_error(rc);
        }
    }
    s_st.sound_loaded = true;
    s_subs_dirty = true; /* Klangwerte dieses Raums per Event verfolgen */
    post();
}

/* ------------------------------------------------------------------ Warten aufs WLAN nach dem Wecken */

static int clamp_volume(int v)
{
    return v < 0 ? 0 : v > s_max_volume ? s_max_volume : v;
}

/* Lautstärke nur in der Anzeige ändern: uuid = ein Raum der Gruppe, NULL = alle. Den echten Wert rechnet beim
 * Senden send_group_volume aus der frisch gelesenen Lautstärke. */
static void show_waiting_volume(const char *uuid, int delta)
{
    const sk_group_t *g = cur_group();
    if (!g) return;
    if (!uuid) {
        /* Weiterdrehen mit dem Verhältnis vom Drehbeginn, solange niemand sonst die Raumwerte geändert hat */
        static sk_volume_turn_t t;
        const size_t len = sizeof t.want[0] * (size_t)g->n_members;
        bool going = t.n == g->n_members && !memcmp(t.want, s_st.member_volumes, len);
        if (g->n_members > 1 && (going || sk_volume_begin(&t, s_st.member_volumes, g->n_members))) {
            const int v = sk_volume_turn(&t, delta, s_max_volume);
            if (v >= 0) s_st.volume = v;
            memcpy(s_st.member_volumes, t.want, len);
        } else if (s_st.volume >= 0) {
            s_st.volume = clamp_volume(s_st.volume + delta);
        }
    } else {
        for (int k = 0; k < g->n_members; k++) {
            if (strcmp(s_st.topo.players[g->members[k]].uuid, uuid) || s_st.member_volumes[k] < 0) continue;
            s_st.member_volumes[k] = clamp_volume(s_st.member_volumes[k] + delta);
        }
        member_volume_changed();
    }
    post();
}

/* Wiedergabe nur in der Anzeige umschalten; die Zeitanzeige läuft ab der gezeigten Stelle weiter */
static void show_transport(sk_transport_t t)
{
    uint32_t now = sk_now_ms();
    if (s_st.transport == SK_TRANSPORT_PLAYING) {
        s_st.track.position += (int)((now - s_st.track_time_ms) / 1000);
    }
    s_st.track_time_ms = now;
    s_st.transport = t;
    post();
}

/* Diese Befehle gehen schon ohne Netz, die übrigen bleiben in der Warteschlange stehen */
static bool works_offline(sk_cmd_type_t t)
{
    switch (t) {
    case SK_CMD_SLEEP:
    case SK_CMD_WAKE:
    case SK_CMD_VOLUME:
    case SK_CMD_MEMBER_VOLUME:
    case SK_CMD_SET_SOUND:
    case SK_CMD_PLAY_PAUSE:
    case SK_CMD_MUTE: return true;
    default: return false;
    }
}

static bool head_waits(void)
{
    if (!s_wait.on) return false;
    pthread_mutex_lock(&s_lock);
    bool waits = s_q_len > 0 && !works_offline(s_queue[s_q_head].type);
    pthread_mutex_unlock(&s_lock);
    return waits;
}

/* Das WLAN steht: erst die Gruppen neu lesen (sie können sich im Standby geändert haben), dann die gewünschten
 * Zustände senden – vor der ersten Abfrage, sonst zeigte sie kurz den alten Stand. */
static void waiting_done(void)
{
    const int play = s_want_play, mute = s_want_mute;
    s_want_play = s_want_mute = -1;
    s_vol_snap_valid = false;
    s_vol_single = -1;
    printf("[sonos] Netz da, %u ms nach dem Wecken\n", (unsigned)(sk_now_ms() - s_wait.t0));
    int rc = refresh_topology();
    if (rc != 0) {
        note_failure(rc);
        if (s_st.status != SK_STATUS_READY) return;
    }
    if (play >= 0 && writes_ok(N_("Wiedergabe"))) {
        rc = play ? sk_play(coord_ip()) : sk_pause(coord_ip());
        if (rc != 0) toast_error(rc);
    }
    if (mute >= 0 && writes_ok(N_("Stumm"))) {
        rc = sk_set_group_mute(coord_ip(), mute != 0);
        if (rc != 0) toast_error(rc);
    }
}

/* Wartende Eingaben verwerfen (nicht erst Minuten später ausführen); true = es gab welche */
static bool waiting_drop(void)
{
    bool lost = s_pending_vol || s_n_member || s_n_sound || s_want_play >= 0 || s_want_mute >= 0;
    sk_netwait_cancel(&s_wait);
    s_pending_vol = 0;
    s_n_member = s_n_sound = 0;
    s_want_play = s_want_mute = -1;
    pthread_mutex_lock(&s_lock);
    int n = s_q_len, kept = 0;
    for (int i = 0; i < n; i++) { /* Schlafen und Wecken behalten */
        sk_cmd_t *c = &s_queue[(s_q_head + i) % QUEUE_LEN];
        if (c->type == SK_CMD_SLEEP || c->type == SK_CMD_WAKE) {
            s_queue[(s_q_head + kept++) % QUEUE_LEN] = *c;
        } else {
            free_cmd(c);
            lost = true;
        }
    }
    s_q_len = kept;
    pthread_mutex_unlock(&s_lock);
    return lost;
}

static void handle(sk_cmd_t *c)
{
    if (c->type == SK_CMD_SLEEP) {
        if (s_wait.on) waiting_drop();
        s_st.sleeping = true;
        unsubscribe_all(); /* im Ruhezustand nur noch die seltene Wiedergabe-Prüfung */
        s_st.room_playing = s_st.transport == SK_TRANSPORT_PLAYING;
        s_next_activity = sk_now_ms() + SK_ACTIVITY_MS;
        post();
        return;
    }
    if (c->type == SK_CMD_WAKE) {
        if (s_st.sleeping && s_st.status == SK_STATUS_ERROR) s_last_try = sk_now_ms() - RETRY_MS; /* gleich suchen */
        if (s_st.sleeping) {
            s_st.sleeping = false;
            s_next_poll = s_next_topo = sk_now_ms(); /* sofort neu abfragen … */
            if (!s_online && s_st.status == SK_STATUS_READY) {
                sk_netwait_start(&s_wait, sk_now_ms()); /* Funkchip startet erst */
            }
            s_subs_dirty = true;                       /* … und wieder abonnieren */
            post();
        }
        return;
    }
    if (s_st.status != SK_STATUS_READY) return;
    const char *ip = coord_ip();
    const sk_player_t *coord = sk_coordinator(&s_st.topo, s_st.group);
    int rc = 0;
    switch (c->type) {
    case SK_CMD_SET_ROOM:
        if (sk_find_group(&s_st.topo, c->uuid) >= 0) {
            set_room(c->uuid);
            reset_room_state();
            post();
            poll_state();
        }
        return;
    case SK_CMD_VOLUME:
        if (!s_pending_vol) s_pending_vol_t = sk_now_ms();
        s_pending_vol += c->value;
        if (s_wait.on) show_waiting_volume(NULL, c->value);
        return; /* gesammelt, gesendet in flush() */
    case SK_CMD_MEMBER_VOLUME:
        add_pending(s_pending_member, &s_n_member, c->uuid, 0, c->value, true);
        if (s_wait.on) show_waiting_volume(c->uuid, c->value);
        return;
    case SK_CMD_SET_SOUND:
        add_pending(s_pending_sound, &s_n_sound, c->uuid, c->value, c->value2, false);
        if (!strcmp(s_st.sound_uuid, c->uuid) && c->value >= 0 && c->value < SK_SND_COUNT) {
            s_st.sound.value[c->value] = c->value2;
        }
        return;
    case SK_CMD_LOAD_MUSIC:
        load_music();
        return;
    case SK_CMD_LOAD_QUEUE:
        s_queue_wanted = true;
        publish_list(SK_LIST_QUEUE, NULL, false);
        load_queue();
        return;
    case SK_CMD_LOAD_SOUND:
        load_sound(c->uuid);
        return;
    case SK_CMD_PLAY_PAUSE:
        if (s_wait.on) {
            s_want_play = s_st.transport != SK_TRANSPORT_PLAYING;
            show_transport(s_want_play ? SK_TRANSPORT_PLAYING : SK_TRANSPORT_PAUSED);
            return;
        }
        if (!writes_ok(N_("Wiedergabe"))) return;
        if (s_st.transport == SK_TRANSPORT_PLAYING) {
            rc = sk_pause(ip);
            if (rc == 0) s_st.transport = SK_TRANSPORT_PAUSED;
        } else {
            rc = sk_play(ip);
            if (rc == 0) s_st.transport = SK_TRANSPORT_PLAYING;
        }
        post();
        break;
    case SK_CMD_NEXT:
    case SK_CMD_PREVIOUS:
        if (!writes_ok(N_("Titelsprung"))) return;
        rc = c->type == SK_CMD_NEXT ? sk_next(ip) : sk_previous(ip);
        break;
    case SK_CMD_MUTE: {
        const bool mute = c->value ? c->value > 0 : !s_st.muted;
        if (s_wait.on) {
            s_want_mute = mute;
            s_st.muted = s_want_mute;
            post();
            return;
        }
        if (!writes_ok(N_("Stumm"))) return;
        rc = sk_set_group_mute(ip, mute);
        if (rc == 0) s_st.muted = mute;
        post();
        break;
    }
    case SK_CMD_PLAY_MODE:
        if (!writes_ok(N_("Wiedergabemodus"))) return;
        rc = sk_set_play_mode(ip, c->value != 0, (sk_repeat_t)c->value2);
        if (rc == 0) {
            s_st.shuffle = c->value != 0;
            s_st.repeat = (sk_repeat_t)c->value2;
        }
        post();
        break;
    case SK_CMD_PLAY_ITEM:
        if (!c->item || !writes_ok(N_("Abspielen"))) return;
        rc = sk_play_item_track(ip, coord->uuid, c->item, c->value, c->track);
        if (rc == 0) {
            s_st.transport = SK_TRANSPORT_PLAYING;
            queue_changed();
        }
        break;
    case SK_CMD_PLAY_TRACKS:
        if (!c->list || !writes_ok(N_("Abspielen"))) return;
        rc = sk_play_tracks(ip, coord->uuid, c->list, c->value, 100);
        if (rc == 0) {
            s_st.transport = SK_TRANSPORT_PLAYING;
            queue_changed();
        }
        break;
    case SK_CMD_QUEUE_JUMP:
        if (!writes_ok(N_("Titelsprung"))) return;
        rc = sk_seek_track(ip, c->value);
        if (rc == 0) rc = sk_play(ip);
        if (rc == 0) s_st.transport = SK_TRANSPORT_PLAYING;
        break;
    case SK_CMD_ENQUEUE: {
        if (!c->item || !writes_ok(N_("Warteschlange"))) return;
        bool as_next = c->value != 0;
        int pos = as_next && s_st.from_queue && s_st.track.number ? s_st.track.number + 1 : 0;
        rc = sk_add_to_queue(ip, c->item, pos, as_next, NULL);
        if (rc == 0) {
            toast(pos ? TR("Spielt als Nächstes") : TR("Zur Warteschlange hinzugefügt"));
            queue_changed();
        }
        break;
    }
    case SK_CMD_QUEUE_REMOVE:
        if (!writes_ok(N_("Warteschlange"))) return;
        rc = sk_remove_from_queue(ip, c->value);
        if (rc == 0) queue_changed();
        break;
    case SK_CMD_SET_GROUP:
        if (!writes_ok(N_("Gruppe"))) return;
        set_group(c->uuids, c->value);
        return;
    default:
        return;
    }
    if (rc != 0) toast_error(rc);
    s_next_poll = sk_now_ms() + 300; /* Ergebnis bald abfragen */
}

static bool pop_cmd(sk_cmd_t *out)
{
    bool ok = false;
    pthread_mutex_lock(&s_lock);
    if (s_q_len > 0) {
        *out = s_queue[s_q_head];
        s_q_head = (s_q_head + 1) % QUEUE_LEN;
        s_q_len--;
        ok = true;
    }
    pthread_mutex_unlock(&s_lock);
    return ok;
}

/* ------------------------------------------------------------------ Wiedergabe im Standby */

/* Spielt der gewählte Raum? Ein SoKnob gehört zu einem Raum, andere Räume zählen nicht. Gefragt wird der
 * Lautsprecher des Raums selbst: In einer Gruppe meldet er den Zustand der Gruppe, und eine Gruppierung,
 * die im Standby (ohne Topologie-Events) entstand, verfälscht nichts. Eine kurze Anfrage je Minute.
 * Grundlage fürs Ausschalten im Akkubetrieb: Die Oberfläche schaltet aus, wenn dort lange keine Musik
 * lief. */
static void check_activity(void)
{
    bool playing = false;
    const sk_player_t *p = s_st.room_uuid[0] ? find_player(s_st.room_uuid) : NULL;
    if (!p && s_st.group >= 0) p = sk_coordinator(&s_st.topo, s_st.group);
    sk_transport_t t;
    if (p && !is_offline(p->uuid) && sk_get_transport(p->ip, &t) == 0) {
        playing = t == SK_TRANSPORT_PLAYING || t == SK_TRANSPORT_TRANSITIONING;
    }
    s_st.room_playing = playing;
    s_st.activity_seq++;
    post();
}

/* ------------------------------------------------------------------ Hauptschleife */

/* Nichts zu tun: auf den nächsten Befehl warten, höchstens ms. Ein Befehl weckt sofort (vorher bis zu
 * 20 ms Verzug). Im Standby lange Pausen: dann gibt es keine Meldungen, nur die Minutenprüfung. */
#define IDLE_AWAKE_MS 20   /* wach: Meldungen der Lautsprecher kommen ohne Signal an */
#define IDLE_SLEEP_MS 1000 /* Standby */
static void idle_wait(uint32_t ms)
{
    pthread_mutex_lock(&s_lock);
    if (s_q_len == 0 || s_wait.on) sk_cond_wait_ms(&s_cmd_cond, &s_lock, ms);
    pthread_mutex_unlock(&s_lock);
}

static void *task_main(void *arg)
{
    (void)arg;
    connect_sonos();
    while (s_running) {
        sk_cmd_t c;
        bool any = false;
        switch (sk_netwait_poll(&s_wait, sk_now_ms(), s_online)) {
        case SK_NETWAIT_UP: TIMED("Netz da", waiting_done()); break;
        case SK_NETWAIT_FAILED:
            printf("[sonos] Kein Netz nach dem Wecken\n");
            if (waiting_drop()) s_st.unsent_seq++; /* gemeldet mit dem Startbild (unten) */
            break;
        default: break;
        }
        while (!head_waits() && pop_cmd(&c)) {
            TIMED("Befehl", handle(&c));
            free_cmd(&c);
            any = true;
        }
        /* Lautstärke vor den Meldungen senden: deren Verarbeitung dauerte am Gerät bis 400 ms */
        if (s_st.status == SK_STATUS_READY && !s_st.sleeping && !s_wait.on) flush(sk_now_ms());
        sk_event_t ev;
        for (int k = 0; k < 8 && sk_events_pop(&ev); k++) { /* pro Durchlauf begrenzt, Kommandos gehen vor */
            TIMED("Meldung", on_event(&ev));
            sk_event_free(&ev);
            pump_volume();
            any = true;
        }
        uint32_t now = sk_now_ms();
        /* WLAN weg (außer beim gewollten Wechsel des Access Points): nichts abfragen – sonst gälten alle
         * Räume als nicht erreichbar und die Steuerung spränge um. Auf das Netz warten, dann neu verbinden. */
        /* Im Standby ist der Funkchip mit Absicht aus: den Stand für das Wecken behalten */
        if (!s_online && !s_wait.on && !s_st.sleeping && s_st.status == SK_STATUS_READY &&
            (int32_t)(s_wake_grace_until - now) <= 0) {
            s_st.found = 0; /* Startbild: keine alte Lautsprecherzahl zeigen, solange das Netz fehlt */
            set_status(SK_STATUS_ERROR, ""); /* wird zu „Verbinde mit WLAN …“ (set_status) */
            post();
        }
        if (s_wait.on) {
            /* nichts abfragen; set_online und Befehle wecken idle_wait */
        } else if (s_st.status == SK_STATUS_READY && !s_st.sleeping) {
            flush(now);
            if (s_subs_dirty) {
                s_subs_dirty = false;
                sync_subs();
            }
            check_subs(now);
            if ((int32_t)(now - s_next_topo) >= 0) {
                int rc;
                TIMED("Topologie", rc = refresh_topology());
                if (rc != 0) note_failure(rc);
            }
            if (s_st.status == SK_STATUS_READY && (int32_t)(now - s_next_poll) >= 0) TIMED("Abfrage", poll_state());
            if (s_st.status == SK_STATUS_READY && !any) TIMED("Geräteinfo", load_one_device());
        } else if (s_st.status == SK_STATUS_READY && s_st.sleeping && s_online &&
                   (int32_t)(now - s_next_activity) >= 0) {
            s_next_activity = now + SK_ACTIVITY_MS;
            TIMED("Wiedergabe prüfen", check_activity());
        } else if (s_st.status == SK_STATUS_ERROR &&
                   now - s_last_try >= (s_st.sleeping ? RETRY_SLEEP_MS : RETRY_MS)) {
            connect_sonos();
        } else if (s_wait_net && s_online) {
            connect_sonos(); /* WLAN ist da: sofort suchen */
        }
        if (!any) idle_wait(s_st.sleeping ? IDLE_SLEEP_MS : IDLE_AWAKE_MS);
    }
    unsubscribe_all();
    return NULL;
}

/* ------------------------------------------------------------------ Schnittstelle */

bool sk_sonos_start(const sk_sonos_config_t *cfg)
{
    s_cfg = *cfg;
    s_hard_max = cfg->max_volume > 0 && cfg->max_volume <= 100 ? cfg->max_volume : 100;
    sk_sonos_set_max_volume(s_max_volume); /* bisherige Einstellung, jetzt unter der Obergrenze */
    snprintf(s_ip_hint, sizeof s_ip_hint, "%s", cfg->ip_hint ? cfg->ip_hint : "");
    snprintf(s_start_room, sizeof s_start_room, "%s", cfg->start_room ? cfg->start_room : "");
    s_cfg.ip_hint = s_ip_hint;
    s_cfg.start_room = s_start_room;

    memset(&s_st, 0, sizeof s_st);
    s_st.group = -1;
    s_st.write_enabled = cfg->allow_write;
    s_n_subs = 0;
    s_event_seen = false;
    s_sub_wait = 0;
    s_events_ok = !cfg->no_events && sk_events_start();
    if (!cfg->no_events && !s_events_ok) printf("[events] Empfänger nicht startbar – nur Abfragen\n");
    reset_room_state();
    set_status(SK_STATUS_DISCOVERING, s_online ? N_("Suche Lautsprecher …") : N_("Verbinde mit WLAN …"));
    post();

    s_running = true;
    if (pthread_create(&s_thread, NULL, task_main, NULL) != 0) {
        s_running = false;
        return false;
    }
    if (!sk_spotify_start()) printf("[spotify] Thread nicht startbar – kein Spotify\n");
    return true;
}

void sk_sonos_stop(void)
{
    if (!s_running) return;
    s_running = false;
    pthread_join(s_thread, NULL);
    sk_spotify_stop();
    sk_events_stop();
    s_events_ok = false;
}

void sk_sonos_set_online(bool up)
{
    if (s_online == up) return;
    s_online = up;
    pthread_mutex_lock(&s_lock);
    pthread_cond_signal(&s_cmd_cond); /* Task wartet evtl. (idle_wait) */
    pthread_mutex_unlock(&s_lock);
}

void sk_sonos_net_grace(uint32_t ms)
{
    s_wake_grace_until = sk_now_ms() + ms; /* ein 32-Bit-Wert: ohne Sperre lesbar */
}

void sk_sonos_set_max_volume(int max_volume)
{
    int v = max_volume > 0 && max_volume <= 100 ? max_volume : 100;
    s_max_volume = v < s_hard_max ? v : s_hard_max;
}

int sk_sonos_max_volume(void)
{
    return s_max_volume;
}

bool sk_sonos_send(const sk_cmd_t *cmd)
{
    bool ok = false;
    pthread_mutex_lock(&s_lock);
    if (s_q_len < QUEUE_LEN) {
        s_queue[(s_q_head + s_q_len) % QUEUE_LEN] = *cmd;
        s_q_len++;
        ok = true;
        pthread_cond_signal(&s_cmd_cond); /* Task wartet evtl. (idle_wait) */
    }
    pthread_mutex_unlock(&s_lock);
    return ok;
}

void sk_sonos_demo_state(const sk_sonos_state_t *st)
{
    pthread_mutex_lock(&s_lock);
    uint32_t seq = s_shared.seq + 1;
    s_shared = *st;
    s_shared.seq = seq;
    pthread_mutex_unlock(&s_lock);
}

void sk_sonos_demo_list(sk_list_id_t id, sk_list_t *list)
{
    if ((int)id >= 0 && id < SK_LIST_COUNT) publish_list(id, list, true);
}

bool sk_sonos_get_state(sk_sonos_state_t *out, uint32_t last_seq)
{
    bool changed;
    pthread_mutex_lock(&s_lock);
    changed = s_shared.seq != last_seq;
    if (changed) *out = s_shared;
    pthread_mutex_unlock(&s_lock);
    return changed;
}

bool sk_sonos_get_list(sk_list_id_t id, sk_list_t *out, uint32_t *seq, bool *loaded)
{
    if ((int)id < 0 || id >= SK_LIST_COUNT) return false;
    bool changed;
    pthread_mutex_lock(&s_lock);
    changed = s_list_seq[id] != *seq;
    if (changed) {
        sk_list_free(out);
        sk_list_copy(out, &s_lists[id]);
        *seq = s_list_seq[id];
        *loaded = s_list_loaded[id];
    }
    pthread_mutex_unlock(&s_lock);
    return changed;
}

const char *sk_transport_name(sk_transport_t t)
{
    switch (t) {
    case SK_TRANSPORT_PLAYING: return "spielt";
    case SK_TRANSPORT_PAUSED: return "pausiert";
    case SK_TRANSPORT_STOPPED: return "gestoppt";
    case SK_TRANSPORT_TRANSITIONING: return "wechselt";
    default: return "unbekannt";
    }
}

const char *sk_source_name(sk_source_t s)
{
    switch (s) {
    case SK_SOURCE_MUSIC: return "Musik";
    case SK_SOURCE_RADIO: return "Radio";
    case SK_SOURCE_TV: return "TV";
    case SK_SOURCE_LINEIN: return "Line-In";
    default: return "keine";
    }
}
