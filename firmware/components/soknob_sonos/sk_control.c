/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_control.c – Transport, Lautstärke, Stumm, Zufall/Wiederholen, Gruppen, Klang, Geräteinfo.
 *
 * Lesende Aufrufe (Get…) sind jederzeit erlaubt. Schreibende Aufrufe verändern die Wiedergabe;
 * der Sonos-Task ruft sie nur bei erlaubtem Schreibzugriff auf.
 */
#include "sk_sonos.h"
#include "sk_http.h"
#include "sk_xml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Aktion ausführen und optional ein Ausgabeargument als Zahl lesen */
static int call_int(const char *ip, sk_service_t svc, const char *action, const sk_arg_t *args, int n,
                    const char *out_name, int *out)
{
    char *resp = NULL;
    int rc = sk_soap(ip, svc, action, args, n, &resp);
    if (rc == 0 && out_name) {
        char v[16];
        if (sk_xml_text(resp, out_name, v, sizeof v)) {
            *out = atoi(v);
        } else {
            rc = SK_ERR_HTTP;
        }
    }
    free(resp);
    return rc;
}

static int call_str(const char *ip, sk_service_t svc, const char *action, const sk_arg_t *args, int n,
                    const char *out_name, char *out, size_t out_len)
{
    char *resp = NULL;
    int rc = sk_soap(ip, svc, action, args, n, &resp);
    if (rc == 0 && !sk_xml_text(resp, out_name, out, out_len)) {
        rc = SK_ERR_HTTP;
    }
    free(resp);
    return rc;
}

static const sk_arg_t INSTANCE[] = {{"InstanceID", "0"}};
static const sk_arg_t INSTANCE_MASTER[] = {{"InstanceID", "0"}, {"Channel", "Master"}};

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* ------------------------------------------------------------------ Lesen */

sk_transport_t sk_parse_transport(const char *s)
{
    return !strcmp(s, "PLAYING")           ? SK_TRANSPORT_PLAYING
           : !strcmp(s, "PAUSED_PLAYBACK") ? SK_TRANSPORT_PAUSED
           : !strcmp(s, "STOPPED")         ? SK_TRANSPORT_STOPPED
           : !strcmp(s, "TRANSITIONING")   ? SK_TRANSPORT_TRANSITIONING
                                           : SK_TRANSPORT_UNKNOWN;
}

void sk_parse_play_mode(const char *mode, bool *shuffle, sk_repeat_t *repeat)
{
    /* NORMAL, REPEAT_ALL, REPEAT_ONE, SHUFFLE_NOREPEAT, SHUFFLE (= mit Wiederholen), SHUFFLE_REPEAT_ONE */
    *shuffle = strncmp(mode, "SHUFFLE", 7) == 0;
    *repeat = strstr(mode, "REPEAT_ONE")                                  ? SK_REPEAT_ONE
              : (!strcmp(mode, "REPEAT_ALL") || !strcmp(mode, "SHUFFLE")) ? SK_REPEAT_ALL
                                                                          : SK_REPEAT_NONE;
}

int sk_get_transport(const char *ip, sk_transport_t *out)
{
    char s[32];
    int rc = call_str(ip, SK_SVC_AV_TRANSPORT, "GetTransportInfo", INSTANCE, 1, "CurrentTransportState", s,
                      sizeof s);
    if (rc != 0) return rc;
    *out = sk_parse_transport(s);
    return 0;
}

int sk_get_group_volume(const char *ip, int *volume)
{
    return call_int(ip, SK_SVC_GROUP_RENDERING_CONTROL, "GetGroupVolume", INSTANCE, 1, "CurrentVolume", volume);
}

int sk_get_volume(const char *ip, int *volume)
{
    return call_int(ip, SK_SVC_RENDERING_CONTROL, "GetVolume", INSTANCE_MASTER, 2, "CurrentVolume", volume);
}

int sk_get_group_mute(const char *ip, bool *muted)
{
    int m = 0;
    int rc = call_int(ip, SK_SVC_GROUP_RENDERING_CONTROL, "GetGroupMute", INSTANCE, 1, "CurrentMute", &m);
    if (rc == 0) *muted = m == 1;
    return rc;
}

int sk_get_play_mode(const char *ip, bool *shuffle, sk_repeat_t *repeat)
{
    char mode[32];
    int rc = call_str(ip, SK_SVC_AV_TRANSPORT, "GetTransportSettings", INSTANCE, 1, "PlayMode", mode, sizeof mode);
    if (rc != 0) return rc;
    sk_parse_play_mode(mode, shuffle, repeat);
    return 0;
}

/* ------------------------------------------------------------------ Schreiben */

int sk_play(const char *ip)
{
    const sk_arg_t args[] = {{"InstanceID", "0"}, {"Speed", "1"}};
    return call_int(ip, SK_SVC_AV_TRANSPORT, "Play", args, 2, NULL, NULL);
}

int sk_pause(const char *ip)
{
    int rc = call_int(ip, SK_SVC_AV_TRANSPORT, "Pause", INSTANCE, 1, NULL, NULL);
    if (rc > 0) { /* manche Radiostreams kennen kein Pause */
        rc = call_int(ip, SK_SVC_AV_TRANSPORT, "Stop", INSTANCE, 1, NULL, NULL);
    }
    return rc;
}

int sk_next(const char *ip)
{
    return call_int(ip, SK_SVC_AV_TRANSPORT, "Next", INSTANCE, 1, NULL, NULL);
}

int sk_previous(const char *ip)
{
    return call_int(ip, SK_SVC_AV_TRANSPORT, "Previous", INSTANCE, 1, NULL, NULL);
}

int sk_set_volume(const char *ip, int volume)
{
    char v[8];
    snprintf(v, sizeof v, "%d", clamp(volume, 0, 100));
    const sk_arg_t args[] = {{"InstanceID", "0"}, {"Channel", "Master"}, {"DesiredVolume", v}};
    return call_int(ip, SK_SVC_RENDERING_CONTROL, "SetVolume", args, 3, NULL, NULL);
}

int sk_snapshot_group_volume(const char *ip)
{
    return call_int(ip, SK_SVC_GROUP_RENDERING_CONTROL, "SnapshotGroupVolume", INSTANCE, 1, NULL, NULL);
}

int sk_set_relative_group_volume(const char *ip, int delta, int *new_volume)
{
    char d[8];
    snprintf(d, sizeof d, "%d", clamp(delta, -100, 100));
    const sk_arg_t args[] = {{"InstanceID", "0"}, {"Adjustment", d}};
    return call_int(ip, SK_SVC_GROUP_RENDERING_CONTROL, "SetRelativeGroupVolume", args, 2, "NewVolume",
                    new_volume);
}

int sk_set_relative_volume(const char *ip, int delta, int *new_volume)
{
    char d[8];
    snprintf(d, sizeof d, "%d", clamp(delta, -100, 100));
    const sk_arg_t args[] = {{"InstanceID", "0"}, {"Channel", "Master"}, {"Adjustment", d}};
    return call_int(ip, SK_SVC_RENDERING_CONTROL, "SetRelativeVolume", args, 3, "NewVolume", new_volume);
}

int sk_set_group_mute(const char *ip, bool mute)
{
    const sk_arg_t args[] = {{"InstanceID", "0"}, {"DesiredMute", mute ? "1" : "0"}};
    return call_int(ip, SK_SVC_GROUP_RENDERING_CONTROL, "SetGroupMute", args, 2, NULL, NULL);
}

int sk_set_play_mode(const char *ip, bool shuffle, sk_repeat_t repeat)
{
    static const char *const MODES[2][3] = {
        {"NORMAL", "REPEAT_ALL", "REPEAT_ONE"},
        {"SHUFFLE_NOREPEAT", "SHUFFLE", "SHUFFLE_REPEAT_ONE"},
    };
    const sk_arg_t args[] = {{"InstanceID", "0"}, {"NewPlayMode", MODES[shuffle ? 1 : 0][clamp(repeat, 0, 2)]}};
    return call_int(ip, SK_SVC_AV_TRANSPORT, "SetPlayMode", args, 2, NULL, NULL);
}

/* ------------------------------------------------------------------ Gruppen */

int sk_join_group(const char *ip, const char *coordinator_uuid)
{
    char uri[SK_UUID_LEN + 16];
    snprintf(uri, sizeof uri, "x-rincon:%s", coordinator_uuid);
    const sk_arg_t args[] = {{"InstanceID", "0"}, {"CurrentURI", uri}, {"CurrentURIMetaData", ""}};
    return call_int(ip, SK_SVC_AV_TRANSPORT, "SetAVTransportURI", args, 3, NULL, NULL);
}

int sk_leave_group(const char *ip)
{
    return call_int(ip, SK_SVC_AV_TRANSPORT, "BecomeCoordinatorOfStandaloneGroup", INSTANCE, 1, NULL, NULL);
}

/* ------------------------------------------------------------------ Quelle, Gerät */

int sk_get_media_uri(const char *ip, char *out, size_t out_len)
{
    out[0] = 0;
    char *resp = NULL;
    int rc = sk_soap(ip, SK_SVC_AV_TRANSPORT, "GetMediaInfo", INSTANCE, 1, &resp);
    if (rc == 0) sk_xml_text(resp, "CurrentURI", out, out_len);
    free(resp);
    return rc;
}

/* Wert eines Schlüssels aus einfachem JSON: "key":"wert" (genügt für /info) */
static void json_str(const char *json, const char *key, char *out, size_t len)
{
    out[0] = 0;
    char pat[40];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return;
    p += strlen(pat);
    while (*p == ' ' || *p == ':') p++;
    if (*p != '"') return;
    p++;
    size_t n = strcspn(p, "\"");
    if (n >= len) n = len - 1;
    memcpy(out, p, n);
    out[n] = 0;
}

int sk_get_device_info(const char *ip, sk_device_t *out)
{
    memset(out, 0, sizeof *out);
    char url[64];
    sk_http_resp_t r;
    snprintf(url, sizeof url, "http://%s:%d/info", ip, SK_SONOS_PORT);
    if (sk_http_request("GET", url, NULL, NULL, 0, 3000, 64 * 1024, &r) == 0 && r.status == 200) {
        const char *dev = strstr(r.body, "\"device\"");
        if (dev) {
            json_str(dev, "model", out->model, sizeof out->model);
            json_str(dev, "modelDisplayName", out->name, sizeof out->name);
            json_str(dev, "color", out->color, sizeof out->color);
        }
        sk_http_free(&r);
        if (out->name[0]) return 0;
    } else if (r.body) {
        sk_http_free(&r);
    }
    /* ältere Firmware: Gerätebeschreibung */
    snprintf(url, sizeof url, "http://%s:%d/xml/device_description.xml", ip, SK_SONOS_PORT);
    int rc = sk_http_request("GET", url, NULL, NULL, 0, 3000, 256 * 1024, &r);
    if (rc != 0) return rc;
    if (r.status != 200) {
        sk_http_free(&r);
        return SK_ERR_HTTP;
    }
    sk_xml_text(r.body, "modelNumber", out->model, sizeof out->model);
    if (!sk_xml_text(r.body, "displayName", out->name, sizeof out->name)) {
        sk_xml_text(r.body, "modelName", out->name, sizeof out->name);
    }
    sk_http_free(&r);
    return 0;
}

/* ------------------------------------------------------------------ Klang */

/* EQ-Typen von GetEQ/SetEQ in der Reihenfolge von sk_sound_key_t ab SK_SND_NIGHT */
static const char *const EQ_TYPES[] = {"NightMode", "DialogLevel", "SubEnabled", "SubGain", "SurroundEnable",
                                       "SurroundLevel"};

int sk_get_sound(const sk_player_t *p, sk_sound_t *out)
{
    memset(out, 0, sizeof *out);
    int v, rc;
    if ((rc = call_int(p->ip, SK_SVC_RENDERING_CONTROL, "GetBass", INSTANCE, 1, "CurrentBass", &v)) != 0) return rc;
    out->value[SK_SND_BASS] = v;
    if ((rc = call_int(p->ip, SK_SVC_RENDERING_CONTROL, "GetTreble", INSTANCE, 1, "CurrentTreble", &v)) != 0) {
        return rc;
    }
    out->value[SK_SND_TREBLE] = v;
    if ((rc = call_int(p->ip, SK_SVC_RENDERING_CONTROL, "GetLoudness", INSTANCE_MASTER, 2, "CurrentLoudness",
                       &v)) != 0) {
        return rc;
    }
    out->value[SK_SND_LOUDNESS] = v;
    out->present = (1u << SK_SND_BASS) | (1u << SK_SND_TREBLE) | (1u << SK_SND_LOUDNESS);
    for (int k = SK_SND_NIGHT; k < SK_SND_COUNT; k++) {
        if ((k == SK_SND_SUB_ON || k == SK_SND_SUB_GAIN) && !p->has_sub) continue;
        if ((k == SK_SND_SURROUND_ON || k == SK_SND_SURROUND_LEVEL) && !p->has_surround) continue;
        const sk_arg_t args[] = {{"InstanceID", "0"}, {"EQType", EQ_TYPES[k - SK_SND_NIGHT]}};
        rc = call_int(p->ip, SK_SVC_RENDERING_CONTROL, "GetEQ", args, 2, "CurrentValue", &v);
        if (rc == SK_ERR_NET) return rc;
        if (rc == 0) { /* sonst vom Gerät nicht unterstützt (z. B. Nachtmodus bei Nicht-Soundbars) */
            out->value[k] = v;
            out->present |= 1u << k;
        }
    }
    return 0;
}

int sk_set_sound(const char *ip, sk_sound_key_t key, int value)
{
    char v[8];
    snprintf(v, sizeof v, "%d", value);
    if (key == SK_SND_BASS) {
        const sk_arg_t a[] = {{"InstanceID", "0"}, {"DesiredBass", v}};
        return call_int(ip, SK_SVC_RENDERING_CONTROL, "SetBass", a, 2, NULL, NULL);
    }
    if (key == SK_SND_TREBLE) {
        const sk_arg_t a[] = {{"InstanceID", "0"}, {"DesiredTreble", v}};
        return call_int(ip, SK_SVC_RENDERING_CONTROL, "SetTreble", a, 2, NULL, NULL);
    }
    if (key == SK_SND_LOUDNESS) {
        const sk_arg_t a[] = {{"InstanceID", "0"}, {"Channel", "Master"}, {"DesiredLoudness", v}};
        return call_int(ip, SK_SVC_RENDERING_CONTROL, "SetLoudness", a, 3, NULL, NULL);
    }
    if (key >= SK_SND_NIGHT && key < SK_SND_COUNT) {
        const sk_arg_t a[] = {{"InstanceID", "0"}, {"EQType", EQ_TYPES[key - SK_SND_NIGHT]}, {"DesiredValue", v}};
        return call_int(ip, SK_SVC_RENDERING_CONTROL, "SetEQ", a, 3, NULL, NULL);
    }
    return SK_ERR_HTTP;
}
