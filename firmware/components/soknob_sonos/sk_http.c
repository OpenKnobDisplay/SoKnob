/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_http.c – HTTP/1.1-Client auf BSD-Sockets.
 *
 * Ablauf: Adresse auflösen → verbinden (mit Zeitlimit) → Anfrage schicken → alles lesen, bis der
 * Server die Verbindung schließt ("Connection: close") → Kopfzeilen auswerten, ggf. "chunked"
 * zusammensetzen. Läuft unverändert auf lwIP (ESP-IDF).
 */
#include "sk_http.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define PROJECT_URL "https://github.com/OpenKnobDisplay/SoKnob"
#define HEADER_MAX (16 * 1024)

static char s_user_agent[96] = "SoKnob (+" PROJECT_URL ")";

void sk_http_set_version(const char *version)
{
    if (version && version[0]) snprintf(s_user_agent, sizeof s_user_agent, "SoKnob/%s (+%s)", version, PROJECT_URL);
}

const char *sk_http_user_agent(void)
{
    return s_user_agent;
}

typedef struct {
    char host[128];
    char port[8];
    const char *path;
} url_t;

static int parse_url(const char *url, url_t *u)
{
    if (strncmp(url, "http://", 7) != 0) {
        return -1; /* https und andere Schemata: nicht unterstützt */
    }
    const char *h = url + 7;
    size_t hl = strcspn(h, ":/");
    if (hl == 0 || hl >= sizeof u->host) {
        return -1;
    }
    memcpy(u->host, h, hl);
    u->host[hl] = 0;
    const char *p = h + hl;
    strcpy(u->port, "80");
    if (*p == ':') {
        size_t pl = strcspn(p + 1, "/");
        if (pl == 0 || pl >= sizeof u->port) {
            return -1;
        }
        memcpy(u->port, p + 1, pl);
        u->port[pl] = 0;
        p += 1 + pl;
    }
    u->path = *p ? p : "/";
    return 0;
}

static int connect_timeout(const url_t *u, int timeout_ms)
{
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *ai = NULL;
    if (getaddrinfo(u->host, u->port, &hints, &ai) != 0 || !ai) {
        return -1;
    }
    int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0) {
        freeaddrinfo(ai);
        return -1;
    }
    /* Nicht blockierend verbinden, damit ein ausgeschalteter Lautsprecher nicht ewig hängt */
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int rc = connect(fd, ai->ai_addr, ai->ai_addrlen);
    freeaddrinfo(ai);
    if (rc != 0) {
        if (errno != EINPROGRESS) {
            close(fd);
            return -1;
        }
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(fd, &wfds);
        struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        int err = 0;
        socklen_t el = sizeof err;
        if (select(fd + 1, NULL, &wfds, NULL, &tv) <= 0 ||
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) != 0 || err != 0) {
            close(fd);
            return -1;
        }
    }
    fcntl(fd, F_SETFL, flags); /* wieder blockierend, mit Zeitlimit fürs Lesen/Schreiben */
    struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#ifdef SO_NOSIGPIPE
    int one = 1; /* macOS: geschlossene Verbindung beendet sonst das Programm */
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    return fd;
}

static int send_all(int fd, const char *data, size_t len)
{
#ifdef MSG_NOSIGNAL
    const int fl = MSG_NOSIGNAL;
#else
    const int fl = 0;
#endif
    while (len > 0) {
        ssize_t n = send(fd, data, len, fl);
        if (n <= 0) {
            return -1;
        }
        data += n;
        len -= (size_t)n;
    }
    return 0;
}

/* Kopfzeile suchen (Groß-/Kleinschreibung egal); liefert den Wert oder NULL */
static const char *find_header(const char *headers, const char *end, const char *name)
{
    size_t nl = strlen(name);
    for (const char *p = headers; p && p < end; p = strstr(p, "\r\n")) {
        if (p[0] == '\r') p += 2;
        if (p >= end) break;
        if (strncasecmp(p, name, nl) == 0 && p[nl] == ':') {
            p += nl + 1;
            while (*p == ' ') p++;
            return p;
        }
    }
    return NULL;
}

/* "chunked": Größe in Hex, Zeilenumbruch, Daten, Zeilenumbruch … bis Größe 0. Arbeitet am Platz.
 * *complete: Die Schlussmarke (Größe 0) war dabei – sonst brach die Übertragung mittendrin ab. */
static size_t dechunk(char *data, size_t len, bool *complete)
{
    *complete = false;
    char *in = data, *out = data, *end = data + len;
    while (in < end) {
        char *nl = strstr(in, "\r\n");
        if (!nl) break;
        char *digits;
        size_t n = strtoul(in, &digits, 16);
        if (digits == in) break; /* keine Zahl: Daten beschädigt */
        in = nl + 2;
        if (n == 0) *complete = true;
        if (n == 0 || n > (size_t)(end - in)) break;
        memmove(out, in, n);
        out += n;
        in += n + 2;
    }
    return (size_t)(out - data);
}

static int request_once(const char *method, const char *url, const char *headers, const char *body,
                        size_t body_len, int timeout_ms, size_t max_len, sk_http_resp_t *resp,
                        char *location, size_t loc_len, char *head_out, size_t head_len)
{
    url_t u;
    if (parse_url(url, &u) != 0) {
        return SK_ERR_HTTP;
    }
    int fd = connect_timeout(&u, timeout_ms);
    if (fd < 0) {
        return SK_ERR_NET;
    }
    char head[1024];
    int hl = snprintf(head, sizeof head,
                      "%s %s HTTP/1.1\r\nHost: %s:%s\r\nUser-Agent: %s"
                      "\r\nConnection: close\r\nContent-Length: %zu\r\n%s\r\n",
                      method, u.path, u.host, u.port, s_user_agent, body_len, headers ? headers : "");
    if (hl <= 0 || (size_t)hl >= sizeof head || send_all(fd, head, (size_t)hl) != 0 ||
        (body_len && send_all(fd, body, body_len) != 0)) {
        close(fd);
        return SK_ERR_NET;
    }

    size_t cap = 8192, len = 0, limit = max_len + HEADER_MAX;
    bool whole = false; /* Antwort vollständig, oder absichtlich bei max_len abgeschnitten */
    char *buf = malloc(cap + 1);
    if (!buf) {
        close(fd);
        return SK_ERR_NET;
    }
    for (;;) {
        if (len == cap) {
            if (cap >= limit) { /* zu groß: abschneiden */
                whole = true;
                break;
            }
            cap = cap * 2 > limit ? limit : cap * 2;
            char *nb = realloc(buf, cap + 1);
            if (!nb) { /* kein Speicher: lieber ein Fehler als halbe Daten */
                free(buf);
                close(fd);
                return SK_ERR_NET;
            }
            buf = nb;
        }
        ssize_t n = recv(fd, buf + len, cap - len, 0);
        if (n < 0) {
            free(buf);
            close(fd);
            return SK_ERR_NET;
        }
        if (n == 0) break;
        len += (size_t)n;
    }
    close(fd);
    buf[len] = 0;

    char *hend = strstr(buf, "\r\n\r\n");
    int status = 0;
    if (!hend || sscanf(buf, "HTTP/%*d.%*d %d", &status) != 1) {
        free(buf);
        return SK_ERR_HTTP;
    }
    if (head_out && head_len) {
        size_t hl2 = (size_t)(hend - buf) + 2; /* mit letztem "\r\n" */
        if (hl2 >= head_len) hl2 = head_len - 1;
        memcpy(head_out, buf, hl2);
        head_out[hl2] = 0;
    }
    char *data = hend + 4;
    size_t dlen = len - (size_t)(data - buf);
    const char *te = find_header(buf, hend, "Transfer-Encoding");
    const char *cl = find_header(buf, hend, "Content-Length");
    const char *loc = find_header(buf, hend, "Location");
    if (loc && location) {
        size_t ll = strcspn(loc, "\r\n");
        if (ll < loc_len) {
            memcpy(location, loc, ll);
            location[ll] = 0;
        }
    }
    if (te && strncasecmp(te, "chunked", 7) == 0) {
        bool complete;
        dlen = dechunk(data, dlen, &complete);
        whole |= complete;
    } else if (cl) {
        size_t want = strtoul(cl, NULL, 10);
        whole |= dlen >= want;
        if (want < dlen) dlen = want;
    } else {
        whole = true; /* ohne Längenangabe nicht prüfbar */
    }
    if (!whole && strcmp(method, "HEAD") != 0) { /* Verbindung brach mittendrin ab: neu laden statt halbe Daten zeigen */
        free(buf);
        return SK_ERR_NET;
    }
    memmove(buf, data, dlen); /* Inhalt an den Anfang, damit free(body) passt */
    buf[dlen] = 0;
    resp->status = status;
    resp->body = buf;
    resp->len = dlen;
    return 0;
}

#ifndef ESP_PLATFORM
/* Nur PC: file://-Adressen lesen (Demo-Modus des Simulators zeigt eigene Bilder statt echter Cover) */
static int read_file_url(const char *url, size_t max_len, sk_http_resp_t *resp)
{
    FILE *f = fopen(url + 7, "rb");
    if (!f) return SK_ERR_NET;
    char *buf = malloc(max_len + 1);
    size_t n = buf ? fread(buf, 1, max_len, f) : 0;
    fclose(f);
    if (!buf) return SK_ERR_NET;
    buf[n] = 0;
    resp->status = 200;
    resp->body = buf;
    resp->len = n;
    return 0;
}
#endif

int sk_http_request(const char *method, const char *url, const char *headers, const char *body,
                    size_t body_len, int timeout_ms, size_t max_len, sk_http_resp_t *resp)
{
    char target[1024];
    snprintf(target, sizeof target, "%s", url);
    memset(resp, 0, sizeof *resp);
#ifndef ESP_PLATFORM
    if (!strncmp(url, "file://", 7)) return strcmp(method, "GET") ? SK_ERR_HTTP : read_file_url(url, max_len, resp);
#endif
    for (int hop = 0; hop < 4; hop++) {
        if (strncmp(target, "https://", 8) == 0) {
            return strcmp(method, "GET") == 0 ? sk_https_get(target, timeout_ms, max_len, resp) : SK_ERR_HTTP;
        }
        char location[1024] = "";
        int rc = request_once(method, target, headers, body, body_len, timeout_ms, max_len, resp,
                              location, sizeof location, NULL, 0);
        if (rc != 0) {
            return rc;
        }
        int s = resp->status;
        if (strcmp(method, "GET") == 0 && (s == 301 || s == 302 || s == 303 || s == 307 || s == 308) &&
            location[0]) {
            sk_http_free(resp);
            snprintf(target, sizeof target, "%s", location);
            continue;
        }
        return 0;
    }
    return SK_ERR_HTTP;
}

int sk_http_head_request(const char *method, const char *url, const char *headers, int timeout_ms,
                         int *status, char *head, size_t head_len)
{
    sk_http_resp_t resp = {0};
    int rc = request_once(method, url, headers, NULL, 0, timeout_ms, 4096, &resp, NULL, 0, head, head_len);
    if (rc == 0) *status = resp.status;
    sk_http_free(&resp);
    return rc;
}

const char *sk_http_header(const char *head, const char *name, char *out, size_t out_len)
{
    size_t nl = strlen(name);
    for (const char *p = head; p && *p; p = strstr(p, "\r\n")) {
        while (*p == '\r' || *p == '\n') p++;
        if (strncasecmp(p, name, nl) == 0 && p[nl] == ':') {
            const char *v = p + nl + 1;
            while (*v == ' ' || *v == '\t') v++;
            size_t vl = strcspn(v, "\r\n");
            while (vl && (v[vl - 1] == ' ' || v[vl - 1] == '\t')) vl--;
            if (vl >= out_len) vl = out_len - 1;
            memcpy(out, v, vl);
            out[vl] = 0;
            return out;
        }
    }
    return NULL;
}

void sk_http_free(sk_http_resp_t *resp)
{
    free(resp->body);
    resp->body = NULL;
    resp->len = 0;
}
