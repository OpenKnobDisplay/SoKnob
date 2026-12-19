/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_https_curl.c – HTTPS-Anfragen auf dem PC über libcurl (Simulator, Werkzeuge).
 *
 * libcurl ist bei macOS und den meisten Linux-Distributionen vorhanden und nutzt die
 * Zertifikate des Systems. Ohne libcurl (SK_HAVE_CURL nicht gesetzt) gibt es kein HTTPS.
 */
#ifndef ESP_PLATFORM

#include "sk_http.h"

#include <stdlib.h>
#include <string.h>

#ifdef SK_HAVE_CURL
#include <curl/curl.h>
#include <pthread.h>

typedef struct {
    char *data;
    size_t len, cap, max;
} sink_t;

static size_t on_data(char *ptr, size_t size, size_t n, void *user)
{
    sink_t *s = user;
    size_t add = size * n;
    if (s->len + add > s->max) return 0; /* zu groß: abbrechen */
    if (s->len + add + 1 > s->cap) {
        size_t cap = s->cap ? s->cap : 65536;
        while (cap < s->len + add + 1) cap *= 2;
        char *nd = realloc(s->data, cap);
        if (!nd) return 0;
        s->data = nd;
        s->cap = cap;
    }
    memcpy(s->data + s->len, ptr, add);
    s->len += add;
    s->data[s->len] = 0;
    return add;
}

static pthread_once_t s_init = PTHREAD_ONCE_INIT;

static void curl_init(void)
{
    curl_global_init(CURL_GLOBAL_DEFAULT); /* einmalig, nicht threadsicher */
}

/* Kopfzeilen "A: b\r\nC: d\r\n" in eine curl-Liste wandeln */
static struct curl_slist *header_list(const char *headers)
{
    struct curl_slist *list = NULL;
    while (headers && *headers) {
        const char *e = strstr(headers, "\r\n");
        size_t n = e ? (size_t)(e - headers) : strlen(headers);
        if (n) {
            char line[1024];
            if (n >= sizeof line) n = sizeof line - 1;
            memcpy(line, headers, n);
            line[n] = 0;
            list = curl_slist_append(list, line);
        }
        headers = e ? e + 2 : headers + n;
    }
    return list;
}

int sk_https_request(const char *method, const char *url, const char *headers, const char *body,
                     size_t body_len, int timeout_ms, size_t max_len, sk_http_resp_t *resp)
{
    pthread_once(&s_init, curl_init);
    memset(resp, 0, sizeof *resp);
    CURL *c = curl_easy_init();
    if (!c) return SK_ERR_NET;
    sink_t sink = {.max = max_len};
    struct curl_slist *hl = header_list(headers);
    if (hl) curl_easy_setopt(c, CURLOPT_HTTPHEADER, hl);
    if (body) {
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, body);
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)body_len);
    }
    if (strcmp(method, "GET") && strcmp(method, "POST")) curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method);
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, (long)timeout_ms);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L); /* threadsicher ohne Signale */
    curl_easy_setopt(c, CURLOPT_USERAGENT, sk_http_user_agent());
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &sink);
    CURLcode rc = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(c);
    curl_slist_free_all(hl);
    if (rc != CURLE_OK) {
        free(sink.data);
        return SK_ERR_NET;
    }
    if (!sink.data) sink.data = calloc(1, 1);
    resp->status = (int)status;
    resp->body = sink.data;
    resp->len = sink.len;
    return 0;
}

int sk_https_get(const char *url, int timeout_ms, size_t max_len, sk_http_resp_t *resp)
{
    return sk_https_request("GET", url, NULL, NULL, 0, timeout_ms, max_len, resp);
}

#else /* !SK_HAVE_CURL */

int sk_https_request(const char *method, const char *url, const char *headers, const char *body,
                     size_t body_len, int timeout_ms, size_t max_len, sk_http_resp_t *resp)
{
    (void)method, (void)url, (void)headers, (void)body, (void)body_len, (void)timeout_ms, (void)max_len;
    memset(resp, 0, sizeof *resp);
    return SK_ERR_HTTP;
}

int sk_https_get(const char *url, int timeout_ms, size_t max_len, sk_http_resp_t *resp)
{
    return sk_https_request("GET", url, NULL, NULL, 0, timeout_ms, max_len, resp);
}

#endif /* SK_HAVE_CURL */
#endif /* !ESP_PLATFORM */
