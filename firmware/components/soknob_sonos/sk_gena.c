/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_gena.c – UPnP-Events: Abos (SUBSCRIBE/UNSUBSCRIBE) und Zerlegen der NOTIFY-Meldungen.
 * Beschreibung in sk_gena.h.
 */
#include "sk_gena.h"

#include "sk_http.h"
#include "sk_xml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SONOS_PORT 1400
#define TIMEOUT_MS 4000

/* Event-Adressen der Dienste (EVENT_PATHS im Emulator) */
static const char *const PATHS[SK_GENA_COUNT] = {
    "/MediaRenderer/AVTransport/Event",
    "/MediaRenderer/RenderingControl/Event",
    "/MediaRenderer/GroupRenderingControl/Event",
    "/ZoneGroupTopology/Event",
    "/MediaServer/ContentDirectory/Event",
};
static const char *const NAMES[SK_GENA_COUNT] = {
    "AVTransport", "RenderingControl", "GroupRenderingControl", "ZoneGroupTopology", "ContentDirectory",
};

const char *sk_gena_name(sk_gena_service_t svc)
{
    return svc < SK_GENA_COUNT ? NAMES[svc] : "?";
}

int sk_gena_timeout(const char *value, int def)
{
    const char *p = value ? strstr(value, "Second-") : NULL;
    if (!p) return def;
    int v = atoi(p + 7);
    return v > 0 ? v : def;
}

/* Eine GENA-Anfrage schicken; head bekommt die Kopfzeilen der Antwort */
static int gena(const char *ip, sk_gena_service_t svc, const char *method, const char *headers, char *head,
                size_t head_len)
{
    if (svc >= SK_GENA_COUNT) return SK_ERR_HTTP;
    char url[128];
    snprintf(url, sizeof url, "http://%s:%d%s", ip, SONOS_PORT, PATHS[svc]);
    int status = 0;
    int rc = sk_http_head_request(method, url, headers, TIMEOUT_MS, &status, head, head_len);
    if (rc != 0) {
        printf("[events] %s %s: keine Antwort (Fehler %d)\n", method, NAMES[svc], rc);
        return rc;
    }
    if (status != 200) printf("[events] %s %s: HTTP %d\n", method, NAMES[svc], status);
    return status == 200 ? 0 : SK_ERR_HTTP;
}

int sk_gena_subscribe(const char *ip, sk_gena_service_t svc, const char *callback, int timeout_s,
                      char sid[SK_SID_LEN], int *granted_s)
{
    char hdr[256], head[1024], tmo[32];
    snprintf(hdr, sizeof hdr, "CALLBACK: <%s>\r\nNT: upnp:event\r\nTIMEOUT: Second-%d\r\n", callback, timeout_s);
    int rc = gena(ip, svc, "SUBSCRIBE", hdr, head, sizeof head);
    if (rc != 0) return rc;
    if (!sk_http_header(head, "SID", sid, SK_SID_LEN) || !sid[0]) return SK_ERR_HTTP;
    *granted_s = sk_gena_timeout(sk_http_header(head, "TIMEOUT", tmo, sizeof tmo), timeout_s);
    return 0;
}

int sk_gena_renew(const char *ip, sk_gena_service_t svc, const char *sid, int timeout_s, int *granted_s)
{
    char hdr[192], head[1024], tmo[32];
    snprintf(hdr, sizeof hdr, "SID: %s\r\nTIMEOUT: Second-%d\r\n", sid, timeout_s);
    int rc = gena(ip, svc, "SUBSCRIBE", hdr, head, sizeof head);
    if (rc != 0) return rc;
    *granted_s = sk_gena_timeout(sk_http_header(head, "TIMEOUT", tmo, sizeof tmo), timeout_s);
    return 0;
}

int sk_gena_unsubscribe(const char *ip, sk_gena_service_t svc, const char *sid)
{
    char hdr[160], head[512];
    snprintf(hdr, sizeof hdr, "SID: %s\r\n", sid);
    return gena(ip, svc, "UNSUBSCRIBE", hdr, head, sizeof head);
}

/* ------------------------------------------------------------------ Meldungen zerlegen */

int sk_gena_parse_request(const char *buf, size_t len, sk_gena_request_t *out)
{
    memset(out, 0, sizeof *out);
    const char *end = strstr(buf, "\r\n\r\n");
    if (!end) return len > 8192 ? -1 : 0; /* Kopfzeilen dürfen nicht endlos sein */
    out->head_len = (size_t)(end - buf) + 4;
    size_t ml = strcspn(buf, " \r\n");
    if (ml == 0 || buf[ml] != ' ') return -1;
    out->notify = ml == 6 && strncmp(buf, "NOTIFY", 6) == 0;
    char v[32];
    sk_http_header(buf, "SID", out->sid, sizeof out->sid);
    if (sk_http_header(buf, "SEQ", v, sizeof v)) out->seq = (uint32_t)strtoul(v, NULL, 10);
    if (sk_http_header(buf, "Content-Length", v, sizeof v)) out->content_length = strtoul(v, NULL, 10);
    return 1;
}

bool sk_gena_prop(const char *body, const char *name, char *out, size_t out_len)
{
    return body && sk_xml_text(body, name, out, out_len);
}

char *sk_gena_last_change(const char *body)
{
    return body ? sk_xml_text_dup(body, "LastChange") : NULL;
}

bool sk_gena_lc_val(const char *last_change, const char *name, char *out, size_t out_len)
{
    if (!last_change) return false;
    for (const char *p = sk_xml_find(last_change, name); p; p = sk_xml_find(p + 1, name)) {
        char ch[16];
        if (sk_xml_attr(p, "channel", ch, sizeof ch) && strcmp(ch, "Master") != 0) continue;
        if (sk_xml_attr(p, "val", out, out_len)) return true;
    }
    return false;
}
