/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_items.c – Favoriten, Playlists, Warteschlange (Browse, play_item, add_to_queue … in sonos_local.py).
 *
 * ContentDirectory/Browse liefert die Einträge als escaptes DIDL-Lite im Feld „Result“:
 *
 *   <DIDL-Lite …>
 *     <item id="FV:2/12" parentID="FV:2" restricted="false">
 *       <dc:title>Radio Eins</dc:title>
 *       <upnp:albumArtURI>/image?u=…&amp;w=60</upnp:albumArtURI>
 *       <r:description>TuneIn</r:description>
 *       <res protocolInfo="…">x-sonosapi-stream:s25111?sid=254</res>
 *       <r:resMD>&lt;DIDL-Lite …&gt;…</r:resMD>      (Metadaten zum Abspielen)
 *     </item>
 *   </DIDL-Lite>
 *
 * Abspielen: Sender direkt per SetAVTransportURI; Alben und Playlists über die Warteschlange
 * (leeren, einreihen, auf die Warteschlange umschalten, ab Titel start spielen).
 */
#include "sk_sonos.h"
#include "sk_i18n.h"
#include "sk_xml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BROWSE_CHUNK 100 /* Sonos liefert höchstens 100 Einträge pro Abfrage */

static const char DIDL_HEADER[] =
    "<DIDL-Lite xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
    "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
    "xmlns:r=\"urn:schemas-rinconnetworks-com:metadata-1-0/\" "
    "xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\">";

static const char *const QUEUE_PREFIXES[] = {
    "x-rincon-cpcontainer:", "x-rincon-playlist:", "file:///jffs/settings/savedqueues.rsq",
};

/* ------------------------------------------------------------------ Listen */

void sk_item_clear(sk_item_t *it)
{
    free(it->meta);
    memset(it, 0, sizeof *it);
}

void sk_item_copy(sk_item_t *dst, const sk_item_t *src)
{
    *dst = *src;
    dst->meta = src->meta ? strdup(src->meta) : NULL;
}

bool sk_list_push(sk_list_t *l, const sk_item_t *it)
{
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 16;
        sk_item_t *ni = realloc(l->items, (size_t)cap * sizeof *ni);
        if (!ni) return false;
        l->items = ni;
        l->cap = cap;
    }
    sk_item_copy(&l->items[l->n++], it);
    return true;
}

void sk_list_free(sk_list_t *l)
{
    for (int i = 0; i < l->n; i++) free(l->items[i].meta);
    free(l->items);
    memset(l, 0, sizeof *l);
}

bool sk_list_copy(sk_list_t *dst, const sk_list_t *src)
{
    memset(dst, 0, sizeof *dst);
    for (int i = 0; i < src->n; i++) {
        if (!sk_list_push(dst, &src->items[i])) return false;
    }
    return true;
}

/* ------------------------------------------------------------------ DIDL */

/* Textinhalt des ersten Kindelements local im Bereich [p, end) */
static bool field(const char *p, const char *end, const char *local, char *out, size_t len)
{
    out[0] = 0;
    const char *tag = sk_xml_find(p, local);
    if (!tag || tag >= end) return false;
    return sk_xml_text(tag, local, out, len);
}

int sk_parse_didl(const char *didl, const char *ip, sk_item_kind_t kind, int art_width, sk_list_t *list)
{
    if (!didl || !strcmp(didl, "NOT_IMPLEMENTED")) return 0;
    const char *p = didl;
    for (;;) {
        const char *it = sk_xml_find(p, "item");
        const char *ct = sk_xml_find(p, "container");
        const char *tag = it && (!ct || it < ct) ? it : ct;
        if (!tag) break;
        const char *close = strstr(tag, tag == it ? "</item>" : "</container>");
        if (!close) break;
        /* Element ausschneiden, damit die Suche nach Kindern nicht in das nächste läuft */
        size_t len = (size_t)(close - tag);
        char *el = malloc(len + 1);
        if (!el) return SK_ERR_HTTP;
        memcpy(el, tag, len);
        el[len] = 0;
        const char *e_end = el + len;

        sk_item_t item = {0};
        item.kind = (uint8_t)kind;
        char art[SK_URL_LEN];
        sk_xml_attr(el, "id", item.id, sizeof item.id);
        field(el, e_end, "title", item.title, sizeof item.title);
        field(el, e_end, "res", item.uri, sizeof item.uri);
        if (!field(el, e_end, "description", item.subtitle, sizeof item.subtitle)) {
            if (!field(el, e_end, "creator", item.subtitle, sizeof item.subtitle)) {
                field(el, e_end, "album", item.subtitle, sizeof item.subtitle);
            }
        }
        if (field(el, e_end, "albumArtURI", art, sizeof art)) {
            sk_absolute_art_url(ip, art, art_width, item.art_url, sizeof item.art_url);
        }
        const char *md = sk_xml_find(el, "resMD");
        if (md && md < e_end) item.meta = sk_xml_text_dup(md, "resMD");
        free(el);
        sk_list_push(list, &item);
        sk_item_clear(&item);
        p = close + 1;
    }
    return 0;
}

/* Browse(ObjectID) ab start; hängt an out an, liefert die Zahl der gelesenen Einträge in *got */
static int browse(const char *ip, const char *object_id, int start, int count, sk_item_kind_t kind, int art_width,
                  sk_list_t *out, int *got)
{
    char s_start[12], s_count[12];
    snprintf(s_start, sizeof s_start, "%d", start);
    snprintf(s_count, sizeof s_count, "%d", count);
    sk_arg_t args[] = {
        {"ObjectID", object_id}, {"BrowseFlag", "BrowseDirectChildren"}, {"Filter", "*"},
        {"StartingIndex", s_start}, {"RequestedCount", s_count}, {"SortCriteria", ""},
    };
    char *resp = NULL;
    int rc = sk_soap(ip, SK_SVC_CONTENT_DIRECTORY, "Browse", args, 6, &resp);
    if (rc != 0) return rc;
    char *didl = sk_xml_text_dup(resp, "Result");
    free(resp);
    int before = out->n;
    rc = sk_parse_didl(didl, ip, kind, art_width, out);
    free(didl);
    *got = out->n - before;
    return rc;
}

/* Einträge ohne abspielbare Adresse entfernen (z. B. Ordner unter den Favoriten) */
static void drop_unplayable(sk_list_t *l)
{
    int w = 0;
    for (int i = 0; i < l->n; i++) {
        if (l->items[i].uri[0]) {
            l->items[w++] = l->items[i];
        } else {
            free(l->items[i].meta);
        }
    }
    l->n = w;
}

int sk_get_favorites(const char *ip, sk_list_t *out)
{
    memset(out, 0, sizeof *out);
    int got = 0, rc = 0;
    do {
        rc = browse(ip, "FV:2", out->n, BROWSE_CHUNK, SK_ITEM_FAVORITE, 400, out, &got);
    } while (rc == 0 && got == BROWSE_CHUNK && out->n < 1000);
    drop_unplayable(out);
    return rc;
}

int sk_get_playlists(const char *ip, sk_list_t *out)
{
    memset(out, 0, sizeof *out);
    int got = 0;
    int rc = browse(ip, "SQ:", 0, BROWSE_CHUNK, SK_ITEM_PLAYLIST, 400, out, &got);
    drop_unplayable(out);
    /* Sonos-Playlists bringen keine Metadaten mit: zum Abspielen als Container beschreiben */
    for (int i = 0; i < out->n; i++) {
        sk_item_t *it = &out->items[i];
        char id[160], title[SK_TEXT_LEN * 2];
        sk_xml_escape(it->id, id, sizeof id);
        sk_xml_escape(it->title, title, sizeof title);
        size_t n = sizeof DIDL_HEADER + strlen(id) + strlen(title) + 400;
        free(it->meta);
        it->meta = malloc(n);
        if (it->meta) {
            snprintf(it->meta, n,
                     "%s<item id=\"%s\" parentID=\"SQ:\" restricted=\"true\"><dc:title>%s</dc:title>"
                     "<upnp:class>object.container.playlistContainer</upnp:class>"
                     "<desc id=\"cdudn\" nameSpace=\"urn:schemas-rinconnetworks-com:metadata-1-0/\">"
                     "RINCON_AssociatedZPUDN</desc></item></DIDL-Lite>",
                     DIDL_HEADER, id, title);
        }
        snprintf(it->subtitle, sizeof it->subtitle, "Playlist");
    }
    return rc;
}

int sk_get_queue(const char *ip, int start, int count, sk_list_t *out)
{
    memset(out, 0, sizeof *out);
    int rc = 0;
    while (out->n < count) {
        int want = count - out->n < BROWSE_CHUNK ? count - out->n : BROWSE_CHUNK, got = 0;
        rc = browse(ip, "Q:0", start + out->n, want, SK_ITEM_QUEUE, 300, out, &got);
        if (rc != 0 || got < want) break;
    }
    for (int i = 0; i < out->n; i++) { /* Titelnummer statt Sonos-ID: Q:0/<Platz ab 1> */
        sk_item_t *it = &out->items[i];
        snprintf(it->id, sizeof it->id, "Q:0/%d", start + i + 1);
        if (!it->title[0]) snprintf(it->title, sizeof it->title, "%s", TR("Unbekannter Titel"));
    }
    return rc;
}

/* ------------------------------------------------------------------ Abspielen */

static int set_uri(const char *ip, const char *uri, const char *meta)
{
    sk_arg_t a[] = {{"InstanceID", "0"}, {"CurrentURI", uri}, {"CurrentURIMetaData", meta ? meta : ""}};
    return sk_soap(ip, SK_SVC_AV_TRANSPORT, "SetAVTransportURI", a, 3, NULL);
}

int sk_seek_track(const char *ip, int number)
{
    char n[12];
    snprintf(n, sizeof n, "%d", number);
    sk_arg_t a[] = {{"InstanceID", "0"}, {"Unit", "TRACK_NR"}, {"Target", n}};
    return sk_soap(ip, SK_SVC_AV_TRANSPORT, "Seek", a, 3, NULL);
}

int sk_add_to_queue(const char *ip, const sk_item_t *item, int position, bool as_next, int *first)
{
    char pos[12];
    snprintf(pos, sizeof pos, "%d", position);
    sk_arg_t a[] = {
        {"InstanceID", "0"}, {"EnqueuedURI", item->uri}, {"EnqueuedURIMetaData", item->meta ? item->meta : ""},
        {"DesiredFirstTrackNumberEnqueued", pos}, {"EnqueueAsNext", as_next ? "1" : "0"},
    };
    char *resp = NULL;
    int rc = sk_soap(ip, SK_SVC_AV_TRANSPORT, "AddURIToQueue", a, 5, &resp);
    if (rc == 0 && first) {
        char v[12] = "";
        sk_xml_text(resp, "FirstTrackNumberEnqueued", v, sizeof v);
        *first = atoi(v);
    }
    free(resp);
    return rc;
}

int sk_remove_from_queue(const char *ip, int number)
{
    char id[24];
    snprintf(id, sizeof id, "Q:0/%d", number);
    sk_arg_t a[] = {{"InstanceID", "0"}, {"ObjectID", id}, {"UpdateID", "0"}};
    return sk_soap(ip, SK_SVC_AV_TRANSPORT, "RemoveTrackFromQueue", a, 3, NULL);
}

/* ------------------------------------------------------------------ Spotify */

typedef struct {
    const char *kind, *prefix, *id_prefix, *upnp_class;
    int flags;
} sp_type_t;

/* SPOTIFY_TYPES in sonos_local.py */
static const sp_type_t SP_TYPES[] = {
    {"playlist", "x-rincon-cpcontainer:1006206c", "1006206c", "object.container.playlistContainer", 8300},
    {"show", "x-rincon-cpcontainer:1006206c", "1006206c", "object.container.playlistContainer", 8300},
    {"album", "x-rincon-cpcontainer:1004206c", "1004206c", "object.container.album.musicAlbum", 108},
    {"track", "x-sonos-spotify:", "00032020", "object.item.audioItem.musicTrack", 8224},
    {"episode", "x-sonos-spotify:", "00032020", "object.item.audioItem.musicTrack", 8224},
};

static const sp_type_t *sp_type(const char *spotify_uri)
{
    char kind[16];
    sk_spotify_kind(spotify_uri, kind, sizeof kind);
    for (size_t i = 0; i < sizeof SP_TYPES / sizeof SP_TYPES[0]; i++) {
        if (!strcmp(kind, SP_TYPES[i].kind)) return &SP_TYPES[i];
    }
    return NULL;
}

const char *sk_spotify_kind(const char *uri, char *out, size_t out_len)
{
    out[0] = 0;
    if (strncmp(uri, "spotify:", 8) != 0) return out;
    const char *k = uri + 8, *e = strchr(k, ':');
    size_t n = e ? (size_t)(e - k) : strlen(k);
    if (n < out_len) {
        memcpy(out, k, n);
        out[n] = 0;
    }
    return out;
}

/* "spotify:album:x" -> "spotify%3aalbum%3ax" */
static void sp_encode(const char *uri, char *out, size_t len)
{
    size_t o = 0;
    for (const char *p = uri; *p && o + 4 < len; p++) {
        if (*p == ':') {
            memcpy(out + o, "%3a", 3);
            o += 3;
        } else {
            out[o++] = *p;
        }
    }
    out[o] = 0;
}

static char *sp_didl(const char *item_id, const char *title, const char *upnp_class, const char *service_type)
{
    char id[300], t[SK_TEXT_LEN * 2];
    sk_xml_escape(item_id, id, sizeof id);
    sk_xml_escape(title, t, sizeof t);
    size_t n = sizeof DIDL_HEADER + strlen(id) + strlen(t) + 400;
    char *m = malloc(n);
    if (m) {
        snprintf(m, n,
                 "%s<item id=\"%s\" parentID=\"-1\" restricted=\"true\"><dc:title>%s</dc:title>"
                 "<upnp:class>%s</upnp:class><desc id=\"cdudn\" "
                 "nameSpace=\"urn:schemas-rinconnetworks-com:metadata-1-0/\">SA_RINCON%s_X_#Svc%s-0-Token</desc>"
                 "</item></DIDL-Lite>",
                 DIDL_HEADER, id, t, upnp_class, service_type, service_type);
    }
    return m;
}

bool sk_spotify_item(const char *spotify_uri, const char *service_id, const char *title, const char *art_url,
                     const char *subtitle, sk_item_t *out)
{
    const sp_type_t *t = sp_type(spotify_uri);
    if (!t) return false;
    int sid = service_id && *service_id ? atoi(service_id) : 9;
    char enc[200], st[16], id[260];
    sp_encode(spotify_uri, enc, sizeof enc);
    snprintf(st, sizeof st, "%d", sid * 256 + 7); /* Spotify: 9 -> 2311 */
    memset(out, 0, sizeof *out);
    snprintf(out->uri, sizeof out->uri, "%s%s?sid=%d&flags=%d&sn=1", t->prefix, enc, sid, t->flags);
    sk_strlcpy_utf8(out->title, title && *title ? title : "Spotify", sizeof out->title);
    sk_strlcpy_utf8(out->subtitle, subtitle ? subtitle : "", sizeof out->subtitle);
    snprintf(out->art_url, sizeof out->art_url, "%s", art_url ? art_url : "");
    snprintf(out->id, sizeof out->id, "%s", spotify_uri);
    out->kind = SK_ITEM_SPOTIFY;
    snprintf(id, sizeof id, "%s%s", t->id_prefix, enc);
    out->meta = sp_didl(id, out->title, t->upnp_class, st);
    return out->meta != NULL;
}

bool sk_spotify_variant(const sk_item_t *item, int k, sk_item_t *out)
{
    const sp_type_t *t = sp_type(item->id);
    if (!t || k < 0 || k > 1) return false;
    char enc[200], id[260];
    sp_encode(item->id, enc, sizeof enc);
    bool single = !strcmp(t->kind, "track") || !strcmp(t->kind, "episode");
    sk_item_copy(out, item);
    free(out->meta);
    snprintf(out->uri, sizeof out->uri, "%s%s", single ? "" : t->prefix, enc);
    snprintf(id, sizeof id, "%s%s", !strcmp(t->kind, "album") ? "00040000" : t->id_prefix, enc);
    out->meta = sp_didl(id, item->title, t->upnp_class, k == 0 ? "2311" : "3079");
    return out->meta != NULL;
}

static bool is_container(const sk_item_t *it)
{
    for (size_t i = 0; i < sizeof QUEUE_PREFIXES / sizeof QUEUE_PREFIXES[0]; i++) {
        if (!strncmp(it->uri, QUEUE_PREFIXES[i], strlen(QUEUE_PREFIXES[i]))) return true;
    }
    return it->meta && strstr(it->meta, "object.container") != NULL;
}

int sk_queue_find(const sk_list_t *queue, int first, const char *key)
{
    if (!key || !key[0]) return 0;
    for (int i = 0; i < queue->n; i++) {
        if (strstr(queue->items[i].uri, key)) return first + i;
    }
    return 0;
}

/* Platz des gewünschten Titels in der Warteschlange: zuerst dort, wo er ohne Mischen stünde, sonst
 * die ganze Warteschlange durchsuchen (höchstens 1000 Einträge); nicht gefunden = Platz start + 1 */
static int find_track(const char *ip, int start, const char *key)
{
    if (!key || !key[0]) return start + 1;
    sk_list_t q;
    int pos = 0;
    if (sk_get_queue(ip, start, 1, &q) == 0) pos = sk_queue_find(&q, start + 1, key);
    sk_list_free(&q);
    for (int from = 0; !pos && from < 1000; from += 100) {
        if (sk_get_queue(ip, from, 100, &q) != 0) break;
        pos = sk_queue_find(&q, from + 1, key);
        int n = q.n;
        sk_list_free(&q);
        if (n < 100) break;
    }
    return pos ? pos : start + 1;
}

/* Alben, Playlists, Spotify: Warteschlange ersetzen und daraus spielen */
static int play_via_queue(const char *ip, const char *coordinator_uuid, const sk_item_t *item, int start,
                          const char *key)
{
    int rc;
    sk_arg_t a[] = {{"InstanceID", "0"}};
    rc = sk_soap(ip, SK_SVC_AV_TRANSPORT, "RemoveAllTracksFromQueue", a, 1, NULL);
    if (rc == 0) rc = sk_add_to_queue(ip, item, 0, false, NULL);
    if (rc == 0) {
        char q[SK_UUID_LEN + 24];
        snprintf(q, sizeof q, "x-rincon-queue:%s#0", coordinator_uuid);
        rc = set_uri(ip, q, "");
    }
    if (rc == 0 && (start > 0 || (key && key[0]))) {
        int pos = find_track(ip, start, key);
        if (pos > 1) rc = sk_seek_track(ip, pos); /* TRACK_NR zählt ab 1 */
    }
    return rc ? rc : sk_play(ip);
}

int sk_play_item(const char *ip, const char *coordinator_uuid, const sk_item_t *item, int start)
{
    return sk_play_item_track(ip, coordinator_uuid, item, start, NULL);
}

int sk_play_item_track(const char *ip, const char *coordinator_uuid, const sk_item_t *item, int start,
                       const char *key)
{
    if (item->kind == SK_ITEM_SPOTIFY) { /* mehrere Schreibweisen probieren (Region, SoCo-Schema) */
        int rc = play_via_queue(ip, coordinator_uuid, item, start, key);
        for (int k = 0; rc > 0 && k < 2; k++) {
            sk_item_t v = {0};
            if (sk_spotify_variant(item, k, &v)) rc = play_via_queue(ip, coordinator_uuid, &v, start, key);
            sk_item_clear(&v);
        }
        return rc;
    }
    if (!is_container(item)) { /* Sender, einzelne Streams */
        int rc = set_uri(ip, item->uri, item->meta);
        return rc ? rc : sk_play(ip);
    }
    return play_via_queue(ip, coordinator_uuid, item, start, key);
}

int sk_add_many_to_queue(const char *ip, const sk_item_t *items, int n)
{
    int rc = 0;
    for (int i = 0; i < n; i += 16) {
        int k = n - i < 16 ? n - i : 16;
        size_t ul = 1, ml = 1;
        for (int j = 0; j < k; j++) {
            ul += strlen(items[i + j].uri) + 1;
            ml += (items[i + j].meta ? strlen(items[i + j].meta) : 0) + 1;
        }
        char *uris = malloc(ul), *metas = malloc(ml), cnt[8];
        if (!uris || !metas) {
            free(uris);
            free(metas);
            return SK_ERR_NET;
        }
        uris[0] = metas[0] = 0;
        for (int j = 0; j < k; j++) { /* durch Leerzeichen getrennt */
            if (j) strcat(uris, " "), strcat(metas, " ");
            strcat(uris, items[i + j].uri);
            if (items[i + j].meta) strcat(metas, items[i + j].meta);
        }
        snprintf(cnt, sizeof cnt, "%d", k);
        sk_arg_t a[] = {
            {"InstanceID", "0"}, {"UpdateID", "0"}, {"NumberOfURIs", cnt}, {"EnqueuedURIs", uris},
            {"EnqueuedURIsMetaData", metas}, {"ContainerURI", ""}, {"ContainerMetaData", ""},
            {"DesiredFirstTrackNumberEnqueued", "0"}, {"EnqueueAsNext", "0"},
        };
        rc = sk_soap(ip, SK_SVC_AV_TRANSPORT, "AddMultipleURIsToQueue", a, 9, NULL);
        free(uris);
        free(metas);
        if (rc > 0) { /* abgelehnt: einzeln */
            for (int j = 0; j < k; j++) rc = sk_add_to_queue(ip, &items[i + j], 0, false, NULL);
        }
        if (rc < 0) return rc;
    }
    return rc;
}

int sk_play_tracks(const char *ip, const char *coordinator_uuid, const sk_list_t *items, int start, int limit)
{
    if (start < 0 || start >= items->n) return SK_ERR_HTTP;
    int rc = sk_play_item(ip, coordinator_uuid, &items->items[start], 0);
    int rest = items->n - start - 1;
    if (rest > limit - 1) rest = limit - 1;
    if (rc == 0 && rest > 0) rc = sk_add_many_to_queue(ip, &items->items[start + 1], rest);
    return rc;
}
