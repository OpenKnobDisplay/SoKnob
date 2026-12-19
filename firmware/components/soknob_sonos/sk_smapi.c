/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_smapi.c – Spotify über die Musikdienst-Schnittstelle von Sonos (SMAPI), siehe sk_smapi.h.
 *
 * Ablauf einer Anfrage:
 *
 *   POST <SecureUri>   SOAPACTION: "http://www.sonos.com/Services/1.1#getMetadata"
 *   <s:Header><credentials><deviceId>…</deviceId><deviceProvider>Sonos</deviceProvider>
 *             <loginToken><token>…</token><key>…</key><householdId>…</householdId></loginToken>
 *   </credentials></s:Header>
 *   <s:Body><getMetadata><id>playlists</id><index>0</index><count>50</count></getMetadata></s:Body>
 */
#include "sk_smapi.h"

#include "sk_i18n.h"
#include "sk_xml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define NS          "http://www.sonos.com/Services/1.1"
#define TIMEOUT_MS  10000
#define MAX_RESP    (2 * 1024 * 1024)
#define USER_AGENT  "Linux UPnP/1.0 Sonos/80.1-55014 (ACR_SoKnob)"

static sk_token_load_fn s_load;
static sk_token_save_fn s_save;

void sk_smapi_set_store(sk_token_load_fn load, sk_token_save_fn save)
{
    s_load = load;
    s_save = save;
}

/* ------------------------------------------------------------------ Auswertung */

bool sk_smapi_parse_service(const char *xml, const char *name, sk_smapi_service_t *out)
{
    memset(out, 0, sizeof *out);
    for (const char *p = xml ? sk_xml_find(xml, "Service") : NULL; p; p = sk_xml_find(p + 1, "Service")) {
        char n[sizeof out->name];
        if (!sk_xml_attr(p, "Name", n, sizeof n) || strcasecmp(n, name) != 0) continue;
        snprintf(out->name, sizeof out->name, "%s", n);
        sk_xml_attr(p, "Id", out->id, sizeof out->id);
        sk_xml_attr(p, "SecureUri", out->uri, sizeof out->uri);
        const char *next = sk_xml_find(p + 1, "Service"), *pol = sk_xml_find(p + 1, "Policy");
        if (pol && (!next || pol < next)) sk_xml_attr(pol, "Auth", out->auth, sizeof out->auth);
        return out->id[0] && out->uri[0];
    }
    return false;
}

void sk_smapi_fault(const char *xml, char *code, size_t code_len, char *msg, size_t msg_len)
{
    code[0] = msg[0] = 0;
    if (!xml) return;
    sk_xml_text(xml, "faultcode", code, code_len);
    sk_xml_text(xml, "faultstring", msg, msg_len);
}

/* Ende des Elements local, das bei tag beginnt (Zeiger hinter das schließende Tag) */
static const char *element_end(const char *tag, const char *local)
{
    size_t ln = strlen(local);
    for (const char *q = strstr(tag, "</"); q; q = strstr(q + 2, "</")) {
        const char *n = q + 2, *colon = strchr(n, ':'), *gt = strchr(n, '>');
        if (!gt) return NULL;
        if (colon && colon < gt) n = colon + 1; /* Präfix überspringen */
        if ((size_t)(gt - n) == ln && !strncmp(n, local, ln)) return gt + 1;
    }
    return NULL;
}

static const char *kind_label(const char *kind)
{
    static const struct {
        const char *kind, *label;
    } L[] = {{"playlist", N_("Playlist")}, {"album", N_("Album")}, {"track", N_("Titel")},
             {"show", N_("Podcast")},      {"episode", N_("Folge")}};
    for (size_t i = 0; i < sizeof L / sizeof L[0]; i++) {
        if (!strcmp(kind, L[i].kind)) return TR(L[i].label);
    }
    return "";
}

int sk_smapi_parse_entries(const char *xml, const char *service_id, sk_list_t *out, int *total)
{
    if (total) *total = 0;
    if (!xml) return SK_ERR_HTTP;
    char num[16];
    int got = 0;
    const char *p = xml;
    for (;;) {
        const char *a = sk_xml_find(p, "mediaCollection"), *b = sk_xml_find(p, "mediaMetadata");
        const char *tag = a && (!b || a < b) ? a : b;
        if (!tag) break;
        bool collection = tag == a;
        const char *end = element_end(tag, collection ? "mediaCollection" : "mediaMetadata");
        if (!end) break;
        char *el = malloc((size_t)(end - tag) + 1);
        if (!el) return SK_ERR_NET;
        memcpy(el, tag, (size_t)(end - tag));
        el[end - tag] = 0;

        char id[sizeof out->items[0].id], title[SK_TEXT_LEN], sub[SK_TEXT_LEN] = "", art[SK_URL_LEN] = "";
        char kind[16], full[SK_TEXT_LEN];
        sk_xml_text(el, "id", id, sizeof id);
        sk_xml_text(el, "title", title, sizeof title);
        if (!sk_xml_text(el, "artist", sub, sizeof sub) || !sub[0]) {
            if (!sk_xml_text(el, "summary", sub, sizeof sub) || !sub[0]) sk_xml_text(el, "album", sub, sizeof sub);
        }
        sk_xml_text(el, "albumArtURI", art, sizeof art);
        free(el);
        p = end;
        if (!id[0]) continue;

        sk_spotify_kind(id, kind, sizeof kind);
        const char *label = kind_label(kind);
        snprintf(full, sizeof full, "%s%s%s", label, label[0] && sub[0] ? " · " : "", sub);
        sk_item_t it = {0};
        if (!sk_spotify_item(id, service_id, title, art, full[0] ? full : "Spotify", &it)) {
            sk_item_clear(&it);
            memset(&it, 0, sizeof it); /* Ordner zum Blättern */
            sk_strlcpy_utf8(it.title, title, sizeof it.title);
            sk_strlcpy_utf8(it.subtitle, full[0] ? full : "Spotify", sizeof it.subtitle);
            snprintf(it.art_url, sizeof it.art_url, "%s", art);
            snprintf(it.id, sizeof it.id, "%s", id);
            it.kind = SK_ITEM_SPOTIFY_DIR;
        }
        (void)collection;
        bool ok = sk_list_push(out, &it);
        sk_item_clear(&it);
        if (!ok) return SK_ERR_NET;
        got++;
    }
    if (total) *total = sk_xml_text(xml, "total", num, sizeof num) && atoi(num) > 0 ? atoi(num) : got;
    return 0;
}

char *sk_smapi_envelope(const char *method, const sk_arg_t *args, int n_args, const char *device,
                        const char *household, const char *token, const char *pkey)
{
    size_t cap = 1024 + 2 * strlen(method) + sk_xml_escape(device, NULL, 0) + 2 * sk_xml_escape(household, NULL, 0);
    if (token) cap += sk_xml_escape(token, NULL, 0) + (pkey ? sk_xml_escape(pkey, NULL, 0) : 0);
    for (int i = 0; i < n_args; i++) cap += 2 * strlen(args[i].name) + 5 + sk_xml_escape(args[i].value, NULL, 0);
    char *b = malloc(cap);
    if (!b) return NULL;
    size_t o = 0;
#define PUT(s) (o += (size_t)snprintf(b + o, cap - o, "%s", (s)))
#define ESC(s) (o += sk_xml_escape((s), b + o, cap - o))
    PUT("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Header>"
        "<credentials xmlns=\"" NS "\"><deviceId>");
    ESC(device);
    PUT("</deviceId><deviceProvider>Sonos</deviceProvider>");
    if (token) {
        PUT("<loginToken><token>");
        ESC(token);
        PUT("</token>");
        if (pkey && *pkey) {
            PUT("<key>");
            ESC(pkey);
            PUT("</key>");
        }
        PUT("<householdId>");
        ESC(household);
        PUT("</householdId></loginToken>");
    }
    o += (size_t)snprintf(b + o, cap - o, "</credentials></s:Header><s:Body><%s xmlns=\"" NS "\">", method);
    for (int i = 0; i < n_args; i++) {
        o += (size_t)snprintf(b + o, cap - o, "<%s>", args[i].name);
        ESC(args[i].value);
        o += (size_t)snprintf(b + o, cap - o, "</%s>", args[i].name);
    }
    o += (size_t)snprintf(b + o, cap - o, "</%s></s:Body></s:Envelope>", method);
#undef PUT
#undef ESC
    return b;
}

/* ------------------------------------------------------------------ Netz */

static void save_token(sk_smapi_t *s, const char *token, const char *pkey)
{
    snprintf(s->token, sizeof s->token, "%s", token);
    snprintf(s->pkey, sizeof s->pkey, "%s", pkey ? pkey : "");
    if (s_save) s_save(s->key, s->token, s->pkey);
}

static int call(sk_smapi_t *s, const char *method, const sk_arg_t *args, int n, bool auth, char **resp_out)
{
    *resp_out = NULL;
    for (int attempt = 0; attempt < 2; attempt++) {
        if (auth && !s->token[0]) return SK_SMAPI_NOT_LINKED;
        char *body = sk_smapi_envelope(method, args, n, s->device, s->household, auth ? s->token : NULL, s->pkey);
        if (!body) return SK_ERR_NET;
        char headers[256];
        snprintf(headers, sizeof headers,
                 "Content-Type: text/xml; charset=\"utf-8\"\r\nSOAPACTION: \"" NS "#%s\"\r\nUser-Agent: " USER_AGENT
                 "\r\n",
                 method);
        sk_http_resp_t r;
        int rc = sk_https_request("POST", s->svc.uri, headers, body, strlen(body), TIMEOUT_MS, MAX_RESP, &r);
        free(body);
        if (rc) return rc;
        if (r.status == 200) {
            *resp_out = r.body;
            s->error[0] = 0;
            return 0;
        }
        char code[64], msg[64];
        sk_smapi_fault(r.body, code, sizeof code, msg, sizeof msg);
        if (strstr(code, "TokenRefreshRequired") && attempt == 0) { /* neuer Token steht in der Antwort */
            char *tok = sk_xml_text_dup(r.body, "authToken"), *key = sk_xml_text_dup(r.body, "privateKey");
            bool ok = tok && *tok;
            if (ok) save_token(s, tok, key ? key : "");
            free(tok);
            free(key);
            sk_http_free(&r);
            if (!ok) return SK_SMAPI_NOT_LINKED;
            continue;
        }
        snprintf(s->error, sizeof s->error, "%s%s%s", code[0] ? code : "HTTP", code[0] && msg[0] ? " " : "", msg);
        if (!code[0]) snprintf(s->error, sizeof s->error, "HTTP %d", r.status);
        sk_http_free(&r);
        return SK_SMAPI_FAULT;
    }
    return SK_SMAPI_FAULT;
}

int sk_smapi_init(sk_smapi_t *s, const char *ip, const char *name)
{
    memset(s, 0, sizeof *s);
    snprintf(s->ip, sizeof s->ip, "%s", ip);
    char *resp = NULL;
    int rc = sk_soap(ip, SK_SVC_MUSIC_SERVICES, "ListAvailableServices", NULL, 0, &resp);
    if (rc) return rc;
    char *list = sk_xml_text_dup(resp, "AvailableServiceDescriptorList");
    free(resp);
    bool found = sk_smapi_parse_service(list, name, &s->svc);
    free(list);
    if (!found) return SK_SMAPI_NO_SERVICE;

    rc = sk_soap(ip, SK_SVC_DEVICE_PROPERTIES, "GetHouseholdID", NULL, 0, &resp);
    if (rc) return rc;
    sk_xml_text(resp, "CurrentHouseholdID", s->household, sizeof s->household);
    free(resp);

    /* Kennung, mit der sich der Client meldet (wie SoCo: Seriennummer des Lautsprechers) */
    sk_arg_t a[] = {{"VariableName", "R_TrialZPSerial"}};
    if (sk_soap(ip, SK_SVC_SYSTEM_PROPERTIES, "GetString", a, 1, &resp) == 0) {
        sk_xml_text(resp, "StringValue", s->device, sizeof s->device);
        free(resp);
    }
    if (!s->device[0]) snprintf(s->device, sizeof s->device, "SoKnob");

    snprintf(s->key, sizeof s->key, "%s#%s", s->svc.id, s->household);
    if (s_load && !s_load(s->key, s->token, sizeof s->token, s->pkey, sizeof s->pkey)) s->token[0] = s->pkey[0] = 0;
    return 0;
}

bool sk_smapi_linked(const sk_smapi_t *s)
{
    return s->token[0] != 0;
}

int sk_smapi_begin_link(sk_smapi_t *s, sk_smapi_link_t *link)
{
    memset(link, 0, sizeof *link);
    /* Manche Dienste liefern nur der Sonos-App einen Link (so macht es auch sonoscli) */
    static const char *const V[][4] = {
        {"SoKnob", "1.0", "SoKnob", ""},
        {"iPhone15,2", "Version 17.5", "ICRU_iPhone15,2", "x-sonos-app://"},
    };
    int rc = SK_SMAPI_FAULT;
    for (size_t i = 0; i < sizeof V / sizeof V[0]; i++) {
        sk_arg_t a[] = {{"householdId", s->household}, {"hardware", V[i][0]}, {"osVersion", V[i][1]},
                        {"sonosAppName", V[i][2]},     {"callbackPath", V[i][3]}};
        char *resp = NULL;
        rc = call(s, "getAppLink", a, 5, false, &resp);
        if (rc) continue;
        sk_xml_text(resp, "regUrl", link->reg_url, sizeof link->reg_url);
        if (!link->reg_url[0]) sk_xml_text(resp, "appUrl", link->reg_url, sizeof link->reg_url);
        sk_xml_text(resp, "linkCode", link->link_code, sizeof link->link_code);
        sk_xml_text(resp, "linkDeviceId", link->link_device, sizeof link->link_device);
        free(resp);
        if (link->reg_url[0] && link->link_code[0]) return 0;
        rc = SK_SMAPI_FAULT;
        snprintf(s->error, sizeof s->error, "%s", "kein Anmeldelink");
    }
    return rc;
}

int sk_smapi_poll_link(sk_smapi_t *s, const sk_smapi_link_t *link)
{
    sk_arg_t a[] = {{"householdId", s->household}, {"linkCode", link->link_code}, {"linkDeviceId", link->link_device}};
    char *resp = NULL;
    int rc = call(s, "getDeviceAuthToken", a, 3, false, &resp);
    if (rc == SK_SMAPI_FAULT && strstr(s->error, "NOT_LINKED_RETRY")) return SK_SMAPI_WAIT;
    if (rc) return rc;
    char *tok = sk_xml_text_dup(resp, "authToken"), *key = sk_xml_text_dup(resp, "privateKey");
    free(resp);
    rc = tok && *tok ? 0 : SK_SMAPI_WAIT;
    if (rc == 0) save_token(s, tok, key ? key : "");
    free(tok);
    free(key);
    return rc;
}

int sk_smapi_browse(sk_smapi_t *s, const char *id, int index, int count, sk_list_t *out, int *total)
{
    char i[12], c[12];
    snprintf(i, sizeof i, "%d", index);
    snprintf(c, sizeof c, "%d", count);
    sk_arg_t a[] = {{"id", id}, {"index", i}, {"count", c}};
    char *resp = NULL;
    int rc = call(s, "getMetadata", a, 3, true, &resp);
    if (rc) return rc;
    rc = sk_smapi_parse_entries(resp, s->svc.id, out, total);
    free(resp);
    return rc;
}
