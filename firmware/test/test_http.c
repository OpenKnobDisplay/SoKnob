/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Test für sk_http.c: Abgebrochene Übertragungen sind ein Fehler, keine halben Daten.
 *  Ein kleiner Server im selben Programm (nur 127.0.0.1) schickt je Verbindung eine feste Antwort. */
#include "sk_http.h"
#include "sk_test.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int s_listen;
static const char *s_answer;

static void *serve(void *arg)
{
    (void)arg;
    int fd = accept(s_listen, NULL, NULL);
    char buf[2048];
    if (recv(fd, buf, sizeof buf, 0) > 0) send(fd, s_answer, strlen(s_answer), 0);
    close(fd);
    return NULL;
}

static int get(int port, const char *answer, size_t max, sk_http_resp_t *resp)
{
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/bild", port);
    s_answer = answer;
    pthread_t t;
    pthread_create(&t, NULL, serve, NULL);
    int rc = sk_http_request("GET", url, NULL, NULL, 0, 2000, max, resp);
    pthread_join(t, NULL);
    return rc;
}

int main(void)
{
    s_listen = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t al = sizeof a;
    CHECK(bind(s_listen, (struct sockaddr *)&a, sizeof a) == 0 && listen(s_listen, 1) == 0);
    getsockname(s_listen, (struct sockaddr *)&a, &al);
    const int port = ntohs(a.sin_port);
    sk_http_resp_t r;
#define CHUNKED "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
    /* vollständig */
    CHECK(get(port, CHUNKED "5\r\nHallo\r\n3\r\nduu\r\n0\r\n\r\n", 4096, &r) == 0);
    CHECK(r.status == 200 && r.len == 8);
    CHECK_STR(r.body, "Halloduu");
    sk_http_free(&r);
    CHECK(get(port, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nHallo", 4096, &r) == 0 && r.len == 5);
    sk_http_free(&r);
    CHECK(get(port, "HTTP/1.1 200 OK\r\n\r\nHallo", 4096, &r) == 0 && r.len == 5); /* ohne Länge: nicht prüfbar */
    sk_http_free(&r);
    /* abgebrochen: im Stück, zwischen zwei Stücken, gleich zu Beginn, zu kurz für Content-Length */
    CHECK(get(port, CHUNKED "5\r\nHal", 4096, &r) != 0);
    CHECK(get(port, CHUNKED "5\r\nHallo\r\n", 4096, &r) != 0);
    CHECK(get(port, CHUNKED, 4096, &r) != 0);
    CHECK(get(port, "HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nHallo", 4096, &r) != 0);
    close(s_listen);
    return TEST_RESULT();
}
