/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_spotify.c – Spotify-Thread mit Auftragsliste, Anmeldung und Zwischenspeicher der Ebenen.
 */
#include "sk_spotify.h"

#include "sk_i18n.h"
#include "sk_platform.h"
#include "sk_smapi.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CACHE_N      8    /* zuletzt geladene Ebenen (Zurück ohne neues Laden) */
#define MAX_ITEMS    500  /* je Ebene, wie im Emulator */
#define PAGE         50
#define LINK_POLL_MS 5000
#define LINK_MAX_MS  (10 * 60 * 1000)

typedef struct {
    char level[SK_SP_LEVEL_LEN];
    sk_list_t list;
    bool loaded, failed;
    uint32_t used;
} cache_t;

static pthread_t s_thread;
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cv = PTHREAD_COND_INITIALIZER;
static bool s_running, s_quit;

/* Aufträge (unter s_mx) */
static char s_ip[SK_IP_LEN], s_want[SK_SP_LEVEL_LEN];
static bool s_check, s_want_force, s_link_start, s_link_cancel;

/* Ergebnis (unter s_mx) */
static sk_spotify_state_t s_st;
static cache_t s_cache[CACHE_N];
static uint32_t s_use;

/* nur im Thread */
static sk_smapi_t *s_api;
static sk_smapi_link_t s_link;
static uint32_t s_link_t0, s_link_next;

static void changed(void) /* unter s_mx */
{
    s_st.seq++;
}

static void set_error(const char *msg)
{
    pthread_mutex_lock(&s_mx);
    snprintf(s_st.error, sizeof s_st.error, "%s", msg);
    s_st.error_seq++;
    changed();
    pthread_mutex_unlock(&s_mx);
}

static void set_status(sk_sp_status_t st)
{
    pthread_mutex_lock(&s_mx);
    if (s_st.status != st) {
        s_st.status = (uint8_t)st;
        changed();
    }
    pthread_mutex_unlock(&s_mx);
}

int sk_spotify_root(sk_list_t *out)
{
    static const char *const LEVELS[][2] = {
        {"playlists", N_("Meine Playlists")},  {"your_albums", N_("Meine Alben")},
        {"your_songs", N_("Meine Songs")},     {"featured_pls", N_("Beliebte Playlists")},
        {"charts", N_("Charts")},              {"new_releases", N_("Neuerscheinungen")},
        {"genres_and_moods", N_("Genres & Stimmungen")},
    };
    for (size_t i = 0; i < sizeof LEVELS / sizeof LEVELS[0]; i++) {
        sk_item_t it = {.kind = SK_ITEM_SPOTIFY_DIR};
        snprintf(it.title, sizeof it.title, "%s", TR(LEVELS[i][1]));
        snprintf(it.subtitle, sizeof it.subtitle, "Spotify");
        snprintf(it.id, sizeof it.id, "%s", LEVELS[i][0]);
        if (!sk_list_push(out, &it)) return SK_ERR_NET;
    }
    return 0;
}

static cache_t *find(const char *level) /* unter s_mx */
{
    for (int i = 0; i < CACHE_N; i++) {
        if (s_cache[i].level[0] && !strcmp(s_cache[i].level, level)) return &s_cache[i];
    }
    return NULL;
}

static void store(const char *level, sk_list_t *list, bool failed)
{
    pthread_mutex_lock(&s_mx);
    cache_t *c = find(level);
    if (!c) { /* am längsten nicht benutzte Ebene ersetzen */
        c = &s_cache[0];
        for (int i = 1; i < CACHE_N; i++) {
            if (s_cache[i].used < c->used) c = &s_cache[i];
        }
    }
    sk_list_free(&c->list);
    snprintf(c->level, sizeof c->level, "%s", level);
    c->list = *list; /* Besitz geht über */
    memset(list, 0, sizeof *list);
    c->loaded = true;
    c->failed = failed;
    c->used = ++s_use;
    s_st.level_seq++;
    changed();
    pthread_mutex_unlock(&s_mx);
}

static void forget_all(void)
{
    pthread_mutex_lock(&s_mx);
    for (int i = 0; i < CACHE_N; i++) {
        sk_list_free(&s_cache[i].list);
        memset(&s_cache[i], 0, sizeof s_cache[i]);
    }
    pthread_mutex_unlock(&s_mx);
}

static const char *api_error(int rc)
{
    switch (rc) {
    case SK_ERR_NET: return TR("Spotify nicht erreichbar");
    case SK_SMAPI_NOT_LINKED: return TR("Spotify nicht angemeldet");
    case SK_SMAPI_NO_SERVICE: return TR("Spotify ist in diesem System nicht verfügbar");
    default: return s_api && s_api->error[0] ? s_api->error : TR("Spotify-Fehler");
    }
}

/* Dienst und Token prüfen (einmal, oder nach einem neuen Lautsprecher) */
static bool ensure_api(const char *ip)
{
    if (s_api && !strcmp(s_api->ip, ip)) return true;
    if (!s_api) s_api = calloc(1, sizeof *s_api);
    if (!s_api) return false;
    int rc = sk_smapi_init(s_api, ip, "Spotify");
    if (rc) {
        s_api->ip[0] = 0; /* später erneut versuchen */
        set_status(rc == SK_SMAPI_NO_SERVICE ? SK_SP_UNAVAILABLE : SK_SP_UNKNOWN);
        if (rc != SK_SMAPI_NO_SERVICE) set_error(api_error(rc));
        return false;
    }
    set_status(sk_smapi_linked(s_api) ? SK_SP_LINKED : SK_SP_UNLINKED);
    return true;
}

static void load(const char *level)
{
    sk_list_t list = {0};
    int rc = 0;
    if (!strcmp(level, SK_SP_ROOT)) {
        rc = sk_spotify_root(&list);
    } else {
        for (int index = 0; index < MAX_ITEMS;) {
            int total = 0, before = list.n;
            rc = sk_smapi_browse(s_api, level, index, PAGE, &list, &total);
            if (rc) break;
            index += list.n - before;
            if (list.n == before || index >= total) break;
        }
    }
    if (rc) {
        if (rc == SK_SMAPI_NOT_LINKED) set_status(SK_SP_UNLINKED);
        set_error(api_error(rc));
        if (list.n) rc = 0; /* Teil geladen: zeigen, was da ist */
    }
    store(level, &list, rc != 0);
    sk_list_free(&list);
}

static void link_step(uint32_t now)
{
    if (!s_st.linking || (int32_t)(now - s_link_next) < 0) return;
    s_link_next = now + LINK_POLL_MS;
    int rc = sk_smapi_poll_link(s_api, &s_link);
    if (rc == SK_SMAPI_WAIT && now - s_link_t0 < LINK_MAX_MS) return;
    pthread_mutex_lock(&s_mx);
    s_st.linking = false;
    s_st.link_url[0] = s_st.link_code[0] = 0;
    changed();
    pthread_mutex_unlock(&s_mx);
    if (rc == 0) {
        forget_all();
        set_status(SK_SP_LINKED);
    } else {
        set_error(rc == SK_SMAPI_WAIT ? TR("Anmeldung abgelaufen") : api_error(rc));
    }
}

static void *thread_main(void *arg)
{
    (void)arg;
    for (;;) {
        char ip[SK_IP_LEN], want[SK_SP_LEVEL_LEN];
        bool check, force, link_start, link_cancel;
        pthread_mutex_lock(&s_mx);
        while (!s_quit && !s_check && !s_want[0] && !s_link_start && !s_link_cancel && !s_st.linking) {
            pthread_cond_wait(&s_cv, &s_mx);
        }
        if (s_quit) {
            pthread_mutex_unlock(&s_mx);
            break;
        }
        snprintf(ip, sizeof ip, "%s", s_ip);
        snprintf(want, sizeof want, "%s", s_want);
        check = s_check, force = s_want_force, link_start = s_link_start, link_cancel = s_link_cancel;
        s_want[0] = 0;
        s_check = s_want_force = s_link_start = s_link_cancel = false;
        pthread_mutex_unlock(&s_mx);

        if (!ip[0]) continue;
        if (check || want[0] || link_start) {
            if (!ensure_api(ip)) {
                if (want[0]) {
                    sk_list_t none = {0};
                    store(want, &none, true);
                }
                continue;
            }
        }
        if (link_cancel) {
            pthread_mutex_lock(&s_mx);
            s_st.linking = false;
            changed();
            pthread_mutex_unlock(&s_mx);
        }
        if (link_start) {
            int rc = sk_smapi_begin_link(s_api, &s_link);
            pthread_mutex_lock(&s_mx);
            s_st.linking = rc == 0;
            snprintf(s_st.link_url, sizeof s_st.link_url, "%s", rc == 0 ? s_link.reg_url : "");
            snprintf(s_st.link_code, sizeof s_st.link_code, "%s", rc == 0 ? s_link.link_code : "");
            changed();
            pthread_mutex_unlock(&s_mx);
            if (rc) set_error(api_error(rc));
            s_link_t0 = sk_now_ms();
            s_link_next = s_link_t0 + LINK_POLL_MS;
        }
        if (want[0]) {
            pthread_mutex_lock(&s_mx);
            cache_t *c = find(want);
            bool have = c && c->loaded && !c->failed && !force;
            pthread_mutex_unlock(&s_mx);
            if (!have) load(want);
        }
        if (s_st.linking) { /* während der Anmeldung schlafen, bis nachgefragt wird */
            link_step(sk_now_ms());
            pthread_mutex_lock(&s_mx);
            if (s_st.linking && !s_quit && !s_want[0] && !s_link_cancel) {
                pthread_mutex_unlock(&s_mx);
                sk_sleep_ms(200);
            } else {
                pthread_mutex_unlock(&s_mx);
            }
        }
    }
    return NULL;
}

bool sk_spotify_start(void)
{
    if (s_running) return true;
    s_quit = false;
    if (pthread_create(&s_thread, NULL, thread_main, NULL) != 0) return false;
    s_running = true;
    return true;
}

void sk_spotify_stop(void)
{
    if (!s_running) return;
    pthread_mutex_lock(&s_mx);
    s_quit = true;
    pthread_cond_signal(&s_cv);
    pthread_mutex_unlock(&s_mx);
    pthread_join(s_thread, NULL);
    s_running = false;
    forget_all();
    free(s_api);
    s_api = NULL;
}

void sk_spotify_set_ip(const char *ip)
{
    pthread_mutex_lock(&s_mx);
    if (strcmp(s_ip, ip) != 0 || s_st.status == SK_SP_UNKNOWN) {
        snprintf(s_ip, sizeof s_ip, "%s", ip);
        s_check = true;
        pthread_cond_signal(&s_cv);
    }
    pthread_mutex_unlock(&s_mx);
}

void sk_spotify_browse(const char *level, bool force)
{
    pthread_mutex_lock(&s_mx);
    cache_t *c = find(level);
    if (c && c->loaded && !c->failed && !force) {
        c->used = ++s_use;
    } else {
        snprintf(s_want, sizeof s_want, "%s", level);
        s_want_force = force;
        pthread_cond_signal(&s_cv);
    }
    pthread_mutex_unlock(&s_mx);
}

void sk_spotify_link(bool start)
{
    pthread_mutex_lock(&s_mx);
    if (start) s_link_start = true;
    else s_link_cancel = true;
    pthread_cond_signal(&s_cv);
    pthread_mutex_unlock(&s_mx);
}

bool sk_spotify_get_state(sk_spotify_state_t *out, uint32_t last_seq)
{
    pthread_mutex_lock(&s_mx);
    bool fresh = s_st.seq != last_seq;
    if (fresh) *out = s_st;
    pthread_mutex_unlock(&s_mx);
    return fresh;
}

bool sk_spotify_get_level(const char *level, sk_list_t *out, bool *failed)
{
    sk_list_free(out);
    pthread_mutex_lock(&s_mx);
    cache_t *c = find(level);
    bool loaded = c && c->loaded;
    if (failed) *failed = loaded && c->failed;
    if (loaded) sk_list_copy(out, &c->list);
    pthread_mutex_unlock(&s_mx);
    return loaded;
}
