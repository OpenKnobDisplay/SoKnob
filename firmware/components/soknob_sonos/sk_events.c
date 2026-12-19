/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_events.c – Empfänger für Sonos-Events (NOTIFY), siehe sk_events.h.
 *
 * Ablauf im Thread: auf Verbindungen warten (select mit kurzem Zeitlimit, damit Stoppen schnell
 * geht) → Kopfzeilen und Inhalt lesen → "200 OK" → Verbindung schließen → Meldung einreihen.
 * Sonos schickt je Abo nacheinander, daher genügt ein Thread, der eine Verbindung nach der
 * anderen bedient.
 */
#include "sk_events.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define BODY_MAX  (256 * 1024) /* größere Meldungen (Topologie großer Haushalte) ohne Inhalt weitergeben */
#define HEAD_MAX  8192
#define QUEUE_LEN 32
#define RECV_MS   2000

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static sk_event_t s_queue[QUEUE_LEN];
static int s_head, s_len;
static volatile bool s_running;
static pthread_t s_thread;
static int s_listen = -1, s_port;

static void push(sk_event_t *ev)
{
    pthread_mutex_lock(&s_lock);
    if (s_len == QUEUE_LEN) { /* voll: älteste verwerfen, der Task fragt ohnehin regelmäßig ab */
        sk_event_free(&s_queue[s_head]);
        s_head = (s_head + 1) % QUEUE_LEN;
        s_len--;
    }
    s_queue[(s_head + s_len) % QUEUE_LEN] = *ev;
    s_len++;
    pthread_mutex_unlock(&s_lock);
}

static void reply(int fd, const char *status)
{
    char r[128];
    int n = snprintf(r, sizeof r, "HTTP/1.1 %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", status);
    send(fd, r, (size_t)n, 0);
}

/* Eine Verbindung bedienen */
static void serve(int fd)
{
    struct timeval tv = {.tv_sec = RECV_MS / 1000, .tv_usec = (RECV_MS % 1000) * 1000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char *buf = malloc(HEAD_MAX + 1);
    if (!buf) return;
    size_t len = 0;
    sk_gena_request_t req;
    int r = 0;
    while (len < HEAD_MAX) {
        ssize_t n = recv(fd, buf + len, HEAD_MAX - len, 0);
        if (n <= 0) break;
        len += (size_t)n;
        buf[len] = 0;
        if ((r = sk_gena_parse_request(buf, len, &req)) != 0) break;
    }
    if (r != 1) {
        free(buf);
        return;
    }
    if (!req.notify) {
        reply(fd, "405 Method Not Allowed");
        free(buf);
        return;
    }
    sk_event_t ev = {.seq = req.seq};
    snprintf(ev.sid, sizeof ev.sid, "%s", req.sid);
    size_t have = len - req.head_len, want = req.content_length;
    if (want <= BODY_MAX) {
        ev.body = malloc(want + 1);
        if (ev.body) {
            memcpy(ev.body, buf + req.head_len, have < want ? have : want);
            ev.len = have < want ? have : want;
            while (ev.len < want) {
                ssize_t n = recv(fd, ev.body + ev.len, want - ev.len, 0);
                if (n <= 0) break;
                ev.len += (size_t)n;
            }
            ev.body[ev.len] = 0;
        }
    } else { /* zu groß: lesen und verwerfen, die Meldung selbst zählt trotzdem */
        char sink[1024];
        while (have < want) {
            ssize_t n = recv(fd, sink, sizeof sink, 0);
            if (n <= 0) break;
            have += (size_t)n;
        }
    }
    free(buf);
    reply(fd, "200 OK");
    push(&ev);
}

static void *server_main(void *arg)
{
    (void)arg;
    while (s_running) {
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(s_listen, &rd);
        struct timeval tv = {.tv_sec = 1, .tv_usec = 0}; /* nur fürs Beenden; Anfragen wecken sofort */
        if (select(s_listen + 1, &rd, NULL, NULL, &tv) <= 0) continue;
        int fd = accept(s_listen, NULL, NULL);
        if (fd < 0) continue;
        serve(fd);
        close(fd);
    }
    return NULL;
}

bool sk_events_start(void)
{
    if (s_running) return true;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_ANY), .sin_port = 0};
    socklen_t al = sizeof a;
    if (bind(fd, (struct sockaddr *)&a, sizeof a) != 0 || listen(fd, 4) != 0 ||
        getsockname(fd, (struct sockaddr *)&a, &al) != 0) {
        close(fd);
        return false;
    }
    s_listen = fd;
    s_port = ntohs(a.sin_port);
    s_running = true;
    if (pthread_create(&s_thread, NULL, server_main, NULL) != 0) {
        s_running = false;
        close(fd);
        s_listen = -1;
        s_port = 0;
        return false;
    }
    printf("[events] Empfänger auf Port %d\n", s_port);
    return true;
}

void sk_events_stop(void)
{
    if (!s_running) return;
    s_running = false;
    pthread_join(s_thread, NULL);
    close(s_listen);
    s_listen = -1;
    s_port = 0;
    sk_event_t ev;
    while (sk_events_pop(&ev)) sk_event_free(&ev);
}

int sk_events_port(void)
{
    return s_running ? s_port : 0;
}

bool sk_events_pop(sk_event_t *out)
{
    bool ok = false;
    pthread_mutex_lock(&s_lock);
    if (s_len > 0) {
        *out = s_queue[s_head];
        s_head = (s_head + 1) % QUEUE_LEN;
        s_len--;
        ok = true;
    }
    pthread_mutex_unlock(&s_lock);
    return ok;
}

void sk_event_free(sk_event_t *ev)
{
    free(ev->body);
    ev->body = NULL;
    ev->len = 0;
}

bool sk_route_ip(const char *remote_ip, char out[SK_IP_LEN])
{
    /* UDP-„Verbindung“ sendet nichts, legt aber die Route und damit die eigene Adresse fest */
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(1400)};
    bool ok = inet_pton(AF_INET, remote_ip, &a.sin_addr) == 1 && connect(fd, (struct sockaddr *)&a, sizeof a) == 0;
    socklen_t al = sizeof a;
    ok = ok && getsockname(fd, (struct sockaddr *)&a, &al) == 0;
    close(fd);
    /* lwIP (ESP32) legt die eigene Adresse einer UDP-„Verbindung“ erst beim ersten Senden fest und
     * meldet vorher 0.0.0.0. Sonos lehnt einen solchen Rückruf mit HTTP 412 ab. Dann die Adresse
     * der aktiven Schnittstelle nehmen (auf dem Gerät gibt es nur das WLAN). */
    if (ok && a.sin_addr.s_addr == htonl(INADDR_ANY)) {
        char ips[4][SK_IP_LEN];
        if (sk_local_ipv4s(ips, 4) < 1) return false;
        snprintf(out, SK_IP_LEN, "%s", ips[0]);
        return true;
    }
    return ok && inet_ntop(AF_INET, &a.sin_addr, out, SK_IP_LEN);
}
