/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_https_esp.c – HTTPS-Anfragen auf dem ESP32-P4 über esp_http_client.
 *
 * Die Zertifikate prüft das in ESP-IDF enthaltene Zertifikatspaket (esp_crt_bundle; in menuconfig
 * CONFIG_MBEDTLS_CERTIFICATE_BUNDLE). Wird erst mit dem ESP-IDF-Projekt gebaut und auf der
 * Hardware geprüft.
 */
#ifdef ESP_PLATFORM

#include "sk_http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"

typedef struct {
    char *data;
    size_t len, cap, max;
    bool overflow;
} sink_t;

static esp_err_t on_event(esp_http_client_event_t *ev)
{
    sink_t *s = ev->user_data;
    if (ev->event_id != HTTP_EVENT_ON_DATA || s->overflow) return ESP_OK;
    size_t add = (size_t)ev->data_len;
    if (s->len + add > s->max) {
        s->overflow = true;
        return ESP_OK;
    }
    if (s->len + add + 1 > s->cap) {
        size_t cap = s->cap ? s->cap : 65536;
        while (cap < s->len + add + 1) cap *= 2;
        char *nd = realloc(s->data, cap); /* landet bei großen Blöcken im PSRAM */
        if (!nd) {
            s->overflow = true;
            return ESP_OK;
        }
        s->data = nd;
        s->cap = cap;
    }
    memcpy(s->data + s->len, ev->data, add);
    s->len += add;
    s->data[s->len] = 0;
    return ESP_OK;
}

int sk_https_request(const char *method, const char *url, const char *headers, const char *body,
                     size_t body_len, int timeout_ms, size_t max_len, sk_http_resp_t *resp)
{
    memset(resp, 0, sizeof *resp);
    sink_t sink = {.max = max_len};
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = timeout_ms,
        .event_handler = on_event,
        .user_data = &sink,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .max_redirection_count = 3,
        .user_agent = sk_http_user_agent(),
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return SK_ERR_NET;
    esp_http_client_set_method(c, !strcmp(method, "POST") ? HTTP_METHOD_POST : HTTP_METHOD_GET);
    while (headers && *headers) { /* "Name: Wert\r\n" je Zeile */
        const char *e = strstr(headers, "\r\n"), *colon = strchr(headers, ':');
        size_t n = e ? (size_t)(e - headers) : strlen(headers);
        if (colon && colon < headers + n) {
            char name[64], value[512];
            snprintf(name, sizeof name, "%.*s", (int)(colon - headers), headers);
            const char *v = colon + 1;
            while (*v == ' ') v++;
            snprintf(value, sizeof value, "%.*s", (int)(headers + n - v), v);
            esp_http_client_set_header(c, name, value);
        }
        headers = e ? e + 2 : headers + n;
    }
    if (body) esp_http_client_set_post_field(c, body, (int)body_len);
    esp_err_t err = esp_http_client_perform(c);
    int status = esp_http_client_get_status_code(c);
    esp_http_client_cleanup(c);
    if (err != ESP_OK || sink.overflow) {
        free(sink.data);
        return SK_ERR_NET;
    }
    if (!sink.data) sink.data = calloc(1, 1);
    resp->status = status;
    resp->body = sink.data;
    resp->len = sink.len;
    return 0;
}

int sk_https_get(const char *url, int timeout_ms, size_t max_len, sk_http_resp_t *resp)
{
    return sk_https_request("GET", url, NULL, NULL, 0, timeout_ms, max_len, resp);
}

#endif /* ESP_PLATFORM */
