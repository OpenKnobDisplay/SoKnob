/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_track.c – laufender Titel (get_track() und build_track() in sonos_local.py).
 *
 * GetPositionInfo liefert die Titel-URI und die Metadaten als escaptes DIDL-Lite:
 *
 *   <DIDL-Lite …><item …>
 *     <dc:title>Titel</dc:title><dc:creator>Interpret</dc:creator><upnp:album>Album</upnp:album>
 *     <upnp:albumArtURI>/getaa?s=1&amp;u=…</upnp:albumArtURI>
 *     <r:streamContent>Interpret - Titel</r:streamContent>   (nur bei Radio)
 *   </item></DIDL-Lite>
 *
 * Die Quelle (Musik, Radio, TV, Line-In) ergibt sich aus dem Anfang der URI.
 */
#include "sk_sonos.h"
#include "sk_i18n.h"
#include "sk_xml.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const RADIO_PREFIXES[] = {
    "x-sonosapi-stream:", "x-sonosapi-radio:", "x-sonosapi-hls:", "x-rincon-mp3radio:", "hls-radio:", "aac:",
};

static bool starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

bool sk_uri_is_radio(const char *uri)
{
    for (size_t i = 0; i < sizeof RADIO_PREFIXES / sizeof RADIO_PREFIXES[0]; i++) {
        if (starts_with(uri, RADIO_PREFIXES[i])) return true;
    }
    return false;
}

int sk_parse_hms(const char *s)
{
    int h, m, sec;
    char extra;
    if (!s || sscanf(s, "%d:%2d:%2d%c", &h, &m, &sec, &extra) != 3 || h < 0 || m > 59 || sec > 59) {
        return 0;
    }
    return h * 3600 + m * 60 + sec;
}

void sk_absolute_art_url(const char *ip, const char *url, int width, char *out, size_t out_len)
{
    if (url[0] == '/') {
        snprintf(out, out_len, "http://%s:%d%s", ip, SK_SONOS_PORT, url);
    } else {
        sk_strlcpy_utf8(out, url, out_len);
    }
    if (!strstr(out, "/image?")) return;
    for (char *w = out; (w = strstr(w, "w=")) != NULL; w += 2) {
        if (w == out || (w[-1] != '?' && w[-1] != '&') || !isdigit((unsigned char)w[2])) continue;
        char *end = w + 2;
        while (isdigit((unsigned char)*end)) end++;
        char rest[SK_URL_LEN];
        snprintf(rest, sizeof rest, "%s", end);
        snprintf(w + 2, out_len - (size_t)(w + 2 - out), "%d%s", width, rest);
        break;
    }
}

bool sk_small_art_url(const char *url, char *out, size_t out_len)
{
    /* Bildkennung: 8 Zeichen Art, 8 Zeichen Größe, dann das Bild selbst. Große und passende kleine Größe je Art: */
    static const char *const SIZES[][2] = {
        {"0000b273", "00001e02"}, /* Album 640 → 300 */
        {"0000e5eb", "00005174"}, /* Künstler 640 → 320 */
        {"00000003", "00000002"}, /* Playlist 640 → 300 */
        {"0000bebb", "0000da84"}, /* Playlist mit eigenem Bild 640 → 300 */
    };
    if (out_len) out[0] = 0;
    const char *id = strrchr(url, '/');
    if (strncmp(url, "https://i.scdn.co/", 18) != 0 || !id || strlen(url) >= out_len) return false;
    id++;
    if (strncmp(id, "ab67", 4) != 0 || strlen(id) <= 16) return false;
    for (size_t i = 0; i < sizeof SIZES / sizeof SIZES[0]; i++) {
        if (strncmp(id + 8, SIZES[i][0], 8) != 0) continue;
        snprintf(out, out_len, "%s", url);
        memcpy(out + (id - url) + 8, SIZES[i][1], 8);
        return true;
    }
    return false;
}

int sk_build_track(const char *ip, const char *uri, const char *track_md, const char *duration,
                   const char *rel_time, const char *media_md, sk_track_t *t)
{
    memset(t, 0, sizeof *t);
    uri = uri ? uri : "";
    char art[SK_URL_LEN] = "", stream[SK_TEXT_LEN] = "";
    if (track_md && strcmp(track_md, "NOT_IMPLEMENTED") != 0) {
        sk_xml_text(track_md, "title", t->title, sizeof t->title);
        if (!sk_xml_text(track_md, "creator", t->artist, sizeof t->artist) || !t->artist[0]) {
            sk_xml_text(track_md, "artist", t->artist, sizeof t->artist);
        }
        sk_xml_text(track_md, "album", t->album, sizeof t->album);
        sk_xml_text(track_md, "albumArtURI", art, sizeof art);
        sk_xml_text(track_md, "streamContent", stream, sizeof stream);
    }
    sk_strlcpy_utf8(t->uri, uri, sizeof t->uri);
    t->source = uri[0] ? SK_SOURCE_MUSIC : SK_SOURCE_NONE;
    t->position = sk_parse_hms(rel_time);
    t->duration = sk_parse_hms(duration);

    if (starts_with(uri, "x-sonos-htastream:")) {
        t->source = SK_SOURCE_TV;
        strcpy(t->title, "TV");
        t->artist[0] = 0;
    } else if (starts_with(uri, "x-rincon-stream:")) {
        t->source = SK_SOURCE_LINEIN;
        strcpy(t->title, "Line-In");
        t->artist[0] = 0;
    } else if (sk_uri_is_radio(uri)) {
        t->source = SK_SOURCE_RADIO;
        char *fetched = NULL;
        if (!media_md) { /* Sendername steht in den Metadaten der Quelle */
            char *resp = NULL;
            sk_arg_t args[] = {{"InstanceID", "0"}};
            if (sk_soap(ip, SK_SVC_AV_TRANSPORT, "GetMediaInfo", args, 1, &resp) == 0) {
                fetched = sk_xml_text_dup(resp, "CurrentURIMetaData");
                free(resp);
            }
            media_md = fetched ? fetched : "";
        }
        sk_xml_text(media_md, "title", t->station, sizeof t->station);
        if (stream[0] && !starts_with(stream, "ZPSTR_")) {
            char *sep = strstr(stream, " - ");
            if (sep) { /* "Interpret - Titel" */
                *sep = 0;
                sk_strlcpy_utf8(t->artist, stream, sizeof t->artist);
                sk_strlcpy_utf8(t->title, sep + 3, sizeof t->title);
            } else {
                sk_strlcpy_utf8(t->title, stream, sizeof t->title);
                sk_strlcpy_utf8(t->artist, t->station, sizeof t->artist);
            }
        } else { /* ZPSTR_CONNECTING o. Ä.: nur den Sender zeigen */
            if (t->station[0]) sk_strlcpy_utf8(t->title, t->station, sizeof t->title);
            t->artist[0] = 0;
        }
        sk_strlcpy_utf8(t->album, t->station, sizeof t->album);
        if (!art[0]) sk_xml_text(media_md, "albumArtURI", art, sizeof art);
        free(fetched);
    }

    if (t->source == SK_SOURCE_MUSIC && !t->title[0]) {
        /* z. B. Spotify Connect: Sonos liefert dann oft TrackMetaData=NOT_IMPLEMENTED */
        strcpy(t->title, starts_with(uri, "x-sonos-vli:") && strstr(uri, "spotify") ? "Spotify Connect"
                                                                                   : TR("Unbekannter Titel"));
    }
    if (art[0]) sk_absolute_art_url(ip, art, 600, t->art_url, sizeof t->art_url);
    return 0;
}

int sk_get_track(const char *ip, sk_track_t *out)
{
    char *resp = NULL;
    sk_arg_t args[] = {{"InstanceID", "0"}};
    int rc = sk_soap(ip, SK_SVC_AV_TRANSPORT, "GetPositionInfo", args, 1, &resp);
    if (rc != 0) {
        return rc;
    }
    char uri[SK_URL_LEN], dur[16], rel[16], num[12];
    sk_xml_text(resp, "TrackURI", uri, sizeof uri);
    sk_xml_text(resp, "TrackDuration", dur, sizeof dur);
    sk_xml_text(resp, "RelTime", rel, sizeof rel);
    sk_xml_text(resp, "Track", num, sizeof num);
    char *md = sk_xml_text_dup(resp, "TrackMetaData");
    free(resp);
    rc = sk_build_track(ip, uri, md, dur, rel, NULL, out);
    free(md);
    out->number = atoi(num);
    return rc;
}

bool sk_track_same(const sk_track_t *a, const sk_track_t *b)
{
    return strcmp(a->uri, b->uri) == 0 && strcmp(a->title, b->title) == 0 && strcmp(a->artist, b->artist) == 0;
}
