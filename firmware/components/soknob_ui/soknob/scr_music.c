/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_music.c – Musikauswahl (screens/music.py): Seiten „Zuletzt“, „Favoriten“, „Playlists“ bzw.
 * nach Typ gruppiert „Sender“, „Playlists“, „Weitere“. Antippen spielt, langes Drücken öffnet das
 * Mehr-Menü (als Nächstes, zur Warteschlange).
 *
 * Spotify (screens/spotify.py): Mit Anmeldung erscheint direkt nach „Zuletzt“ die Seite „Spotify“.
 * Sie blättert in Ebenen (Ordner, Playlists, Alben); „‹ Zurück“ geht eine Ebene hoch, „Alle abspielen“
 * spielt die ganze Playlist bzw. das ganze Album. Geladen wird im Spotify-Thread (sk_spotify.h).
 */
#include "ui_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

#define MAX_PAGES 5

typedef struct {
    const char *id;    /* bleibt beim Blättern gleich (gemerkte Seite) */
    const char *title; /* Anzeige; bei Spotify der Titel der aktuellen Ebene */
    const sk_item_t **items;
    int count; /* -1 = lädt */
    bool spotify;
} page_t;

/* ------------------------------------------------------------------ Spotify-Ebenen */

#define SP_DEPTH 8

typedef struct {
    char level[SK_SP_LEVEL_LEN];
    char title[SK_TEXT_LEN];
    sk_item_t container; /* Playlist/Album der Ebene (für „Alle abspielen“), kind SPOTIFY */
    bool has_container;
} sp_level_t;

static sp_level_t s_sp[SP_DEPTH];
static int s_sp_n;
static sk_list_t s_sp_list;   /* Inhalt der obersten Ebene (Kopie aus dem Zwischenspeicher) */
static bool s_sp_loaded;
static char s_sp_have[SK_SP_LEVEL_LEN]; /* Ebene, zu der s_sp_list gehört */
static uint32_t s_sp_seq, s_sp_version;
static char s_sp_asked[SK_SP_LEVEL_LEN];

static bool sp_on(void)
{
    return ui.sp.status == SK_SP_LINKED;
}

static sp_level_t *sp_top(void)
{
    if (!s_sp_n) {
        memset(&s_sp[0], 0, sizeof s_sp[0]);
        snprintf(s_sp[0].level, sizeof s_sp[0].level, "%s", SK_SP_ROOT);
        snprintf(s_sp[0].title, sizeof s_sp[0].title, "Spotify");
        s_sp_n = 1;
    }
    return &s_sp[s_sp_n - 1];
}

/* Liste der obersten Ebene holen bzw. anfordern */
static void sp_sync(void)
{
    if (!sp_on()) return;
    sp_level_t *t = sp_top();
    bool other = strcmp(s_sp_have, t->level) != 0;
    if (!other && s_sp_loaded && ui.sp.level_seq == s_sp_seq) return;
    if (!other && !s_sp_loaded && ui.sp.level_seq == s_sp_seq) return;
    s_sp_seq = ui.sp.level_seq;
    bool failed = false;
    bool loaded = sk_spotify_get_level(t->level, &s_sp_list, &failed);
    if (!loaded && strcmp(s_sp_asked, t->level) != 0) {
        snprintf(s_sp_asked, sizeof s_sp_asked, "%s", t->level);
        sk_spotify_browse(t->level, false);
    }
    if (loaded) s_sp_asked[0] = 0;
    if (other || loaded != s_sp_loaded) s_sp_version++;
    else if (loaded) s_sp_version++; /* neu geladen */
    snprintf(s_sp_have, sizeof s_sp_have, "%s", t->level);
    s_sp_loaded = loaded;
}

static void sp_push(const sk_item_t *it)
{
    if (s_sp_n >= SP_DEPTH) return;
    sp_level_t *l = &s_sp[s_sp_n++];
    sk_item_clear(&l->container);
    memset(l, 0, sizeof *l);
    snprintf(l->level, sizeof l->level, "%s", it->id);
    snprintf(l->title, sizeof l->title, "%s", it->title);
    if (it->kind == SK_ITEM_SPOTIFY) {
        sk_item_copy(&l->container, it);
        l->has_container = true;
    }
    s_sp_asked[0] = 0;
    sp_sync();
}

static void sp_pop(void)
{
    if (s_sp_n <= 1) return;
    sk_item_clear(&s_sp[--s_sp_n].container);
    s_sp_asked[0] = 0;
    sp_sync();
}

/* Öffnet der Eintrag eine Ebene, statt zu spielen? (_entry_opens im Emulator) */
static bool sp_opens(const sk_item_t *it)
{
    char kind[16];
    sk_spotify_kind(it->id, kind, sizeof kind);
    return it->kind == SK_ITEM_SPOTIFY_DIR || !strcmp(kind, "playlist") || !strcmp(kind, "album") ||
           !strcmp(kind, "show");
}

/* Nur einzelne Titel/Folgen (is_song_list): passen in Zeilen, spielen als Titelliste */
static bool sp_song_list(void)
{
    if (!s_sp_loaded || !s_sp_list.n) return false;
    for (int i = 0; i < s_sp_list.n; i++) {
        const char *id = s_sp_list.items[i].id;
        if (strncmp(id, "spotify:track:", 14) && strncmp(id, "spotify:episode:", 16)) return false;
    }
    return true;
}

static page_t s_pages[MAX_PAGES];
static int s_n_pages, s_page;
static char s_page_id[24] = ""; /* merkt sich die Seite, nicht ihre Position */
static char s_sp_origin[24] = ""; /* Playlist aus „Zuletzt“ geöffnet: „‹ Zurück“ führt dorthin zurück */
static const sk_item_t **s_buf;
static int s_buf_cap;
static uint32_t s_version; /* Zusammenfassung der Eingaben, aus denen die Seiten gebaut wurden */

static int by_title(const void *a, const void *b)
{
    return strcasecmp((*(const sk_item_t *const *)a)->title, (*(const sk_item_t *const *)b)->title);
}

/* Art des Eintrags (item_type im Emulator) */
static int item_type(const sk_item_t *it)
{
    if (sk_uri_is_radio(it->uri)) return 0; /* Sender */
    char low[SK_TEXT_LEN + SK_URL_LEN];
    snprintf(low, sizeof low, "%s %s", it->subtitle, it->uri);
    for (char *p = low; *p; p++) *p = (char)((*p >= 'A' && *p <= 'Z') ? *p + 32 : *p);
    if (it->kind == SK_ITEM_PLAYLIST || strstr(low, "playlist")) return 1;
    return 2;
}

static const sk_item_t **take(int n)
{
    static int used;
    if (n < 0) { /* zurücksetzen */
        used = 0;
        return NULL;
    }
    const sk_item_t **p = s_buf + used;
    used += n;
    return p;
}

static void add_page(const char *title, const sk_item_t *const *src, int n, bool sort)
{
    if (s_n_pages >= MAX_PAGES) return;
    page_t *p = &s_pages[s_n_pages++];
    p->id = p->title = title;
    p->spotify = false;
    p->count = n;
    p->items = n > 0 ? take(n) : NULL;
    for (int i = 0; i < n; i++) p->items[i] = src[i];
    if (sort && sok_cfg.sort == 1 && n > 1) qsort(p->items, (size_t)n, sizeof *p->items, by_title);
}

/* weitere Einträge hinten an die zuletzt angelegte Seite hängen (eigens sortiert) */
static void append_page(const sk_item_t *const *src, int n, bool sort)
{
    page_t *p = &s_pages[s_n_pages - 1];
    if (n <= 0 || p->count < 0) return;
    const sk_item_t **more = take(n); /* liegt direkt hinter p->items (take reiht hintereinander) */
    if (!p->items) p->items = more;
    for (int i = 0; i < n; i++) more[i] = src[i];
    if (sort && sok_cfg.sort == 1 && n > 1) qsort(more, (size_t)n, sizeof *more, by_title);
    p->count += n;
}

/* Favoriten und Sonos-Playlists als eine Ebene oder, nach Typ gruppiert, als mehrere */
static void favorite_pages(void)
{
    const sk_list_t *favs = &ui.lists[SK_LIST_FAVORITES], *pls = &ui.lists[SK_LIST_PLAYLISTS];
    if (!ui.list_loaded[SK_LIST_FAVORITES]) {
        add_page(N_("Favoriten"), NULL, -1, false);
        return;
    }
    int nf = favs->n, np = ui.list_loaded[SK_LIST_PLAYLISTS] ? pls->n : 0;
    const sk_item_t **all = malloc((size_t)(nf + np + 1) * sizeof *all);
    if (!all) return;
    if (sok_cfg.group_by_type) {
        static const char *const TITLES[] = {N_("Sender"), N_("Playlists"), N_("Weitere")};
        bool any = false;
        for (int type = 0; type < 3; type++) {
            int n = 0;
            for (int i = 0; i < nf; i++) {
                if (item_type(&favs->items[i]) == type) all[n++] = &favs->items[i];
            }
            if (type == 1) {
                for (int i = 0; i < np; i++) all[n++] = &pls->items[i];
            }
            if (n) add_page(TITLES[type], all, n, true), any = true;
        }
        if (!any) add_page(N_("Favoriten"), NULL, 0, false);
    } else {
        for (int i = 0; i < nf; i++) all[i] = &favs->items[i];
        add_page(N_("Favoriten"), all, nf, true);
        for (int i = 0; i < np; i++) all[i] = &pls->items[i];
        append_page(all, np, true);
    }
    free(all);
}

/* Seiten neu bauen, wenn sich Listen oder Einstellungen geändert haben (music_pages im Emulator) */
static void build_pages(void)
{
    const sk_list_t *favs = &ui.lists[SK_LIST_FAVORITES], *pls = &ui.lists[SK_LIST_PLAYLISTS];
    uint32_t v = ui.list_seq[SK_LIST_FAVORITES] * 31u + ui.list_seq[SK_LIST_PLAYLISTS] * 7u +
                 (uint32_t)sok_cfg.recent.n * 131u + (uint32_t)sok_cfg.sort * 3u + (uint32_t)sok_cfg.group_by_type * 5u +
                 (uint32_t)sok_cfg.show_recent * 11u + (uint32_t)sok_cfg.show_favorites * 13u + (sok_cfg.recent.n ? (uint32_t)(uintptr_t)sok_cfg.recent.items : 0) +
                 (sp_on() ? 1000003u + s_sp_version * 17u : 0);
    if (v == s_version && s_n_pages) return;
    s_version = v;
    int need = sok_cfg.recent.n + favs->n + pls->n + s_sp_list.n + 1;
    if (need > s_buf_cap) {
        s_buf_cap = need * 2;
        s_buf = realloc(s_buf, (size_t)s_buf_cap * sizeof *s_buf);
    }
    take(-1);
    s_n_pages = 0;
    if (sok_cfg.show_recent && sok_cfg.recent.n) {
        const sk_item_t **src = malloc((size_t)sok_cfg.recent.n * sizeof *src);
        for (int i = 0; src && i < sok_cfg.recent.n; i++) src[i] = &sok_cfg.recent.items[i];
        if (src) add_page(N_("Zuletzt"), src, sok_cfg.recent.n, false);
        free(src);
    }
    /* Ebenen von der Wiedergabe aus nach oben: Zuletzt, Favoriten (Sonos-Playlists hinten angehängt;
     * nach Typ gruppiert: Sender, Playlists, Weitere), Spotify. Senkrecht wischen wechselt die Ebene,
     * waagerecht blättert im Karussell (früher: Seiten nebeneinander, Abweichung vom Emulator bis 19.12.) */
    if (sok_cfg.show_favorites) favorite_pages();
    if (sp_on()) {
        int n = s_sp_loaded ? s_sp_list.n : -1;
        const sk_item_t **src = n > 0 ? malloc((size_t)n * sizeof *src) : NULL;
        for (int i = 0; src && i < n; i++) src[i] = &s_sp_list.items[i];
        add_page(sp_top()->title, src, n > 0 && !src ? 0 : n, false);
        s_pages[s_n_pages - 1].id = "Spotify";
        s_pages[s_n_pages - 1].spotify = true;
        free(src);
    }
}

/* gemerkte Seite wiederfinden (_resolve_music_page im Emulator) */
static void resolve_page(void)
{
    for (int i = 0; i < s_n_pages; i++) {
        if (!strcmp(s_pages[i].id, s_page_id)) {
            s_page = i;
            return;
        }
    }
    if (!strcmp(s_page_id, "Favoriten")) { /* Platzhalter beim Laden → erste Favoriten-Seite */
        for (int i = 0; i < s_n_pages; i++) {
            const char *t = s_pages[i].title;
            if (!strcmp(t, "Sender") || !strcmp(t, "Playlists") || !strcmp(t, "Weitere")) {
                s_page = i;
                snprintf(s_page_id, sizeof s_page_id, "%s", t);
                return;
            }
        }
    }
    s_page = s_page < 0 ? 0 : s_page > s_n_pages - 1 ? s_n_pages - 1 : s_page;
    if (s_n_pages) snprintf(s_page_id, sizeof s_page_id, "%s", s_pages[s_page].id);
}

static page_t *cur(void)
{
    sp_sync();
    build_pages();
    resolve_page();
    return s_n_pages ? &s_pages[s_page] : NULL;
}

static void list_key(char *key, size_t n)
{
    page_t *p = cur();
    if (p && p->spotify) snprintf(key, n, "music:sp:%s", sp_top()->level); /* Auswahl je Ebene merken */
    else snprintf(key, n, "music:%s", p ? p->id : "");
}

int scr_music_get_page(void)
{
    return s_page;
}

void scr_music_set_page(int page)
{
    build_pages();
    s_page = page < 0 ? 0 : page > s_n_pages - 1 ? s_n_pages - 1 : page;
    if (s_n_pages) snprintf(s_page_id, sizeof s_page_id, "%s", s_pages[s_page].id);
}

/* ------------------------------------------------------------------ Ansicht */

static void tile_of(int i, const char **url, const char **name)
{
    const sk_item_t *it = cur()->items[i];
    *url = it->art_url;
    *name = it->title;
}

static const char *title_of(int i)
{
    return cur()->items[i]->title;
}

static const char *sub_of(int i, char *buf, size_t n)
{
    page_t *p = cur();
    const char *sub = p->items[i]->subtitle, *dot = strstr(sub, " · ");
    /* Titelliste: Spotify meldet „Titel · Interpret“; die Art ist in einer Titelliste überflüssig */
    if (p->spotify && dot && sp_song_list()) sub = dot + strlen(" · ");
    snprintf(buf, n, "%s", sub);
    return buf;
}

/* läuft dieser Spotify-Titel gerade? (die Titel-URI enthält die kodierte Spotify-Kennung) */
static bool playing_of(int i)
{
    const char *id = cur()->items[i]->id;
    char enc[200];
    size_t o = 0;
    for (const char *s = id; *s && o + 4 < sizeof enc; s++) {
        if (*s == ':') memcpy(enc + o, "%3a", 3), o += 3;
        else enc[o++] = *s;
    }
    enc[o] = 0;
    return o > 0 && strstr(ui.st.track.uri, enc) != NULL;
}

/* Hinweis unter dem gewählten Eintrag: nur anbieten, was Antippen oder Halten wirklich tut */
static const char *hint_of(page_t *p, const char *key)
{
    if (p->count <= 0) return "";
    int sel = ui_list(key, p->count)->sel;
    const sk_item_t *it = p->items[sel < 0 ? 0 : sel >= p->count ? p->count - 1 : sel];
    if (p->spotify && sp_opens(it)) return TR("Tippen zum Öffnen");
    if (item_type(it) == 0) return ""; /* Sender: Halten öffnet kein Menü, nur die Position zeigen */
    return TR("Halten für mehr");
}

void scr_music_render(uint32_t now, float dt)
{
    page_t *p = cur();
    if (!p) return;
    char key[UI_LIST_KEY_LEN];
    list_key(key, sizeof key);
    ui_listview_t v = {
        .key = key, .count = p->count, .title = TR(p->title), .hint = hint_of(p, key), .empty = TR("Keine Einträge"),
        .pages = 0, .page = 0, .tile = tile_of, .title_of = title_of, .sub_of = sub_of,
    };
    if (p->spotify) {
        if (s_sp_n > 1) v.top_button = TR("‹ Zurück"), v.top_hit = HIT_SP_BACK;
        if (sp_top()->has_container && p->count > 0) v.bottom_button = TR("Alle abspielen"), v.bottom_hit = HIT_SP_ALL;
        if (sok_cfg.track_style == 0 && sp_song_list()) {
            v.playing = playing_of;
            v.tile = NULL; /* Titellisten ohne Cover: viele Vorschaubilder kosteten am Gerät Bildrate */
            scr_list_rows(&v, now, dt);
            return;
        }
    }
    scr_list_carousel(&v, now, dt);
}

void scr_music_enter(void)
{
    ui_send(SK_CMD_LOAD_MUSIC, 0, 0, NULL);
}

int scr_music_pages(void)
{
    build_pages();
    return s_n_pages;
}

void scr_music_level(int page)
{
    s_sp_origin[0] = 0; /* von Hand gewechselt: „‹ Zurück“ bleibt auf der Spotify-Ebene */
    scr_music_set_page(page);
}

void scr_music_turn(int n)
{
    page_t *p = cur();
    if (!p || p->count <= 0) return;
    char key[UI_LIST_KEY_LEN];
    list_key(key, sizeof key);
    ui_list_move(ui_list(key, p->count), p->count, n);
}

/* Spotify-Eintrag antippen (activate im Emulator) */
static void sp_activate(int sel)
{
    const sk_item_t *it = &s_sp_list.items[sel];
    if (sp_opens(it)) { /* Ordner, Playlist oder Album öffnen */
        ui_nav_slide(1);
        sp_push(it);
        return;
    }
    ui_fly_prepare(it->art_url);
    sp_level_t *t = sp_top();
    if (t->has_container || sp_song_list()) ui_fly_expect(it); /* einzelner Titel: gleich als Vorschau */
    if (t->has_container) { /* Titel in Playlist/Album: das Ganze ab diesem Titel */
        ui_play_item_track(&t->container, sel, it);
        return;
    }
    if (sp_song_list()) { /* Titelliste ohne Playlist (Meine Songs): ab diesem Titel samt Rest */
        sk_list_t *copy = calloc(1, sizeof *copy);
        if (!copy || !sk_list_copy(copy, &s_sp_list)) {
            free(copy);
            return;
        }
        sk_cmd_t c = {.type = SK_CMD_PLAY_TRACKS, .value = sel, .list = copy};
        if (!sk_sonos_send(&c)) {
            sk_list_free(copy);
            free(copy);
            return;
        }
        sok_add_recent(it);
        char t2[200];
        snprintf(t2, sizeof t2, TR("Spielt: %s"), it->title);
        ui_toast(t2);
        ui_nav_go(SCR_NOW, 0);
        return;
    }
    ui_play_item(it);
}

void scr_music_tap(int hit)
{
    page_t *p = cur();
    if (!p) return;
    if (p->spotify && hit == HIT_SP_BACK) {
        if (s_sp_n > 1) {
            ui_nav_slide(-1);
            sp_pop();
            if (s_sp_n == 1 && s_sp_origin[0]) { /* zurück zur Seite, von der die Playlist kam */
                snprintf(s_page_id, sizeof s_page_id, "%s", s_sp_origin);
                s_sp_origin[0] = 0;
            }
        }
        return;
    }
    if (p->spotify && hit == HIT_SP_ALL) {
        if (sp_top()->has_container) {
            ui_fly_prepare(sp_top()->container.art_url);
            ui_play_item(&sp_top()->container);
        }
        return;
    }
    if (p->count <= 0) return;
    char key[UI_LIST_KEY_LEN];
    list_key(key, sizeof key);
    ui_list_t *l = ui_list(key, p->count);
    if (hit == HIT_LEFT && l->sel > 0) l->sel--;
    else if (hit == HIT_RIGHT && l->sel < p->count - 1) l->sel++;
    else if (hit == HIT_SELECT && p->spotify) sp_activate(l->sel);
    else if (hit == HIT_SELECT && sp_on() && p->items[l->sel]->kind == SK_ITEM_SPOTIFY && sp_opens(p->items[l->sel])) {
        /* Spotify-Playlist oder -Album (z. B. in „Zuletzt“): auf der Spotify-Seite öffnen statt spielen;
         * ganz abspielen über „Alle abspielen“ oder das Mehr-Menü. Abweichung vom Emulator. */
        sk_item_t it;
        sk_item_copy(&it, p->items[l->sel]); /* Seiten werden gleich neu gebaut */
        snprintf(s_sp_origin, sizeof s_sp_origin, "%s", p->id);
        ui_nav_slide(1);
        while (s_sp_n > 1) sk_item_clear(&s_sp[--s_sp_n].container);
        snprintf(s_page_id, sizeof s_page_id, "%s", "Spotify");
        sp_push(&it);
        sk_item_clear(&it);
    } else if (hit == HIT_SELECT) {
        ui_fly_prepare(p->items[l->sel]->art_url); /* Cover fliegt zur Wiedergabe */
        ui_play_item(p->items[l->sel]);
    }
}

/* ------------------------------------------------------------------ Mehr-Menü */

static sk_item_t s_menu_item; /* Kopie: Listen können sich ändern, während das Menü offen ist */

static void act_play(int arg)
{
    (void)arg;
    ui_play_item(&s_menu_item);
}

static void act_enqueue(int as_next)
{
    ui_enqueue(&s_menu_item, as_next != 0);
}

bool scr_music_long_press(int hit)
{
    page_t *p = cur();
    if (!p || p->count <= 0) return false;
    char key[UI_LIST_KEY_LEN];
    list_key(key, sizeof key);
    ui_list_t *l = ui_list(key, p->count);
    int i = l->sel + (hit == HIT_LEFT ? -1 : hit == HIT_RIGHT ? 1 : 0);
    if (i < 0 || i >= p->count) return false;
    l->sel = i;
    const sk_item_t *it = p->items[i];
    if (it->kind == SK_ITEM_SPOTIFY_DIR) return false; /* Ordner lassen sich nicht einreihen */
    if (item_type(it) == 0) {
        ui_toast(TR("Sender lassen sich nicht einreihen"));
        return false;
    }
    sk_item_clear(&s_menu_item);
    sk_item_copy(&s_menu_item, it);
    static const char *const LABELS[] = {N_("Jetzt spielen"), N_("Als Nächstes spielen"), N_("Zur Warteschlange")};
    static const ui_action_fn FNS[] = {act_play, act_enqueue, act_enqueue};
    static const int ARGS[] = {0, 1, 0};
    scr_actions_open(it->title, it->subtitle, it->art_url, LABELS, FNS, ARGS, 3);
    return true;
}
