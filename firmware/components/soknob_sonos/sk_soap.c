/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_soap.c – SOAP-Aufrufe und SSDP-Suche (soap() und discover() in sonos_local.py).
 *
 * SOAP ist hier nichts weiter als ein HTTP-POST mit einem kleinen XML-Umschlag:
 *
 *   POST /MediaRenderer/AVTransport/Control
 *   SOAPACTION: "urn:schemas-upnp-org:service:AVTransport:1#GetPositionInfo"
 *   <s:Envelope …><s:Body><u:GetPositionInfo …><InstanceID>0</InstanceID></u:…></s:Body></s:Envelope>
 *
 * SSDP ist ein UDP-Multicast an 239.255.255.250:1900; jeder Sonos-Player antwortet mit seiner Adresse.
 */
#include "sk_sonos.h"
#include "sk_xml.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#define SOAP_TIMEOUT_MS 4000
#define SOAP_MAX_LEN    (512 * 1024) /* ZoneGroupState großer Haushalte ist einige 10 kB groß */

static const struct {
    const char *path;
    const char *name;
} SERVICES[] = {
    [SK_SVC_AV_TRANSPORT] = {"/MediaRenderer/AVTransport/Control", "AVTransport"},
    [SK_SVC_RENDERING_CONTROL] = {"/MediaRenderer/RenderingControl/Control", "RenderingControl"},
    [SK_SVC_GROUP_RENDERING_CONTROL] = {"/MediaRenderer/GroupRenderingControl/Control",
                                        "GroupRenderingControl"},
    [SK_SVC_ZONE_GROUP_TOPOLOGY] = {"/ZoneGroupTopology/Control", "ZoneGroupTopology"},
    [SK_SVC_CONTENT_DIRECTORY] = {"/MediaServer/ContentDirectory/Control", "ContentDirectory"},
    [SK_SVC_MUSIC_SERVICES] = {"/MusicServices/Control", "MusicServices"},
    [SK_SVC_DEVICE_PROPERTIES] = {"/DeviceProperties/Control", "DeviceProperties"},
    [SK_SVC_SYSTEM_PROPERTIES] = {"/SystemProperties/Control", "SystemProperties"},
};

int sk_soap(const char *ip, sk_service_t service, const char *action, const sk_arg_t *args, int n_args,
            char **response)
{
    if (response) *response = NULL; /* NULL = Antwort wird nicht gebraucht (Schreibbefehle) */
    const char *svc = SERVICES[service].name;

    /* Argumente escapen und Umschlag bauen */
    size_t cap = 512 + strlen(action) * 2;
    for (int i = 0; i < n_args; i++) {
        cap += 2 * strlen(args[i].name) + 5 + sk_xml_escape(args[i].value, NULL, 0);
    }
    char *body = malloc(cap);
    if (!body) {
        return SK_ERR_NET;
    }
    int n = snprintf(body, cap,
                     "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                     "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                     "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
                     "<s:Body><u:%s xmlns:u=\"urn:schemas-upnp-org:service:%s:1\">",
                     action, svc);
    for (int i = 0; i < n_args; i++) {
        n += snprintf(body + n, cap - (size_t)n, "<%s>", args[i].name);
        n += (int)sk_xml_escape(args[i].value, body + n, cap - (size_t)n);
        n += snprintf(body + n, cap - (size_t)n, "</%s>", args[i].name);
    }
    n += snprintf(body + n, cap - (size_t)n, "</u:%s></s:Body></s:Envelope>", action);

    char url[96], headers[256];
    snprintf(url, sizeof url, "http://%s:%d%s", ip, SK_SONOS_PORT, SERVICES[service].path);
    snprintf(headers, sizeof headers,
             "Content-Type: text/xml; charset=\"utf-8\"\r\n"
             "SOAPACTION: \"urn:schemas-upnp-org:service:%s:1#%s\"\r\n",
             svc, action);

    sk_http_resp_t resp;
    int rc = sk_http_request("POST", url, headers, body, (size_t)n, SOAP_TIMEOUT_MS, SOAP_MAX_LEN, &resp);
    free(body);
    if (rc != 0) {
        return rc;
    }
    if (resp.status != 200) {
        /* UPnP-Fehler: <errorCode>701</errorCode> in der Antwort */
        char code[16];
        rc = sk_xml_text(resp.body, "errorCode", code, sizeof code) ? atoi(code) : SK_ERR_HTTP;
        sk_http_free(&resp);
        return rc > 0 ? rc : SK_ERR_HTTP;
    }
    if (response) {
        *response = resp.body; /* Besitz geht an den Aufrufer */
    } else {
        sk_http_free(&resp);
    }
    return 0;
}

/* ------------------------------------------------------------------ SSDP */

static const char SSDP_SEARCH[] = "M-SEARCH * HTTP/1.1\r\n"
                                  "HOST: 239.255.255.250:1900\r\n"
                                  "MAN: \"ssdp:discover\"\r\n"
                                  "MX: 1\r\n"
                                  "ST: urn:schemas-upnp-org:device:ZonePlayer:1\r\n\r\n";

/* IP aus der Kopfzeile "LOCATION: http://192.0.2.20:1400/xml/device_description.xml" */
static bool ssdp_location_ip(const char *msg, char *ip)
{
    for (const char *p = msg; p && *p; p = strchr(p, '\n')) {
        if (*p == '\n') p++;
        if (strncasecmp(p, "location:", 9) != 0) continue;
        p += 9;
        while (*p == ' ') p++;
        if (strncmp(p, "http://", 7) != 0) return false;
        p += 7;
        size_t n = strcspn(p, ":/\r\n");
        if (n == 0 || n >= SK_IP_LEN || strncmp(p + n, ":1400/", 6) != 0) return false;
        memcpy(ip, p, n);
        ip[n] = 0;
        return true;
    }
    return false;
}

int sk_discover(char ips[][SK_IP_LEN], int max, int timeout_ms, void (*on_found)(int n, void *ctx),
                void *ctx)
{
    char local[8][SK_IP_LEN];
    int n_local = sk_local_ipv4s(local, 8);
    if (n_local == 0) {
        strcpy(local[0], ""); /* Standardschnittstelle */
        n_local = 1;
    }

    struct sockaddr_in dst = {.sin_family = AF_INET, .sin_port = htons(1900)};
    inet_pton(AF_INET, "239.255.255.250", &dst.sin_addr);

    int socks[8], n_socks = 0;
    for (int i = 0; i < n_local; i++) {
        int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (fd < 0) continue;
        unsigned char ttl = 2;
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
        if (local[i][0]) {
            /* über genau diese Netzwerkkarte senden (wichtig bei mehreren Netzen, z. B. VPN) */
            struct in_addr ifa;
            inet_pton(AF_INET, local[i], &ifa);
            struct sockaddr_in src = {.sin_family = AF_INET, .sin_addr = ifa};
            if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &ifa, sizeof ifa) != 0 ||
                bind(fd, (struct sockaddr *)&src, sizeof src) != 0) {
                close(fd);
                continue;
            }
        }
        for (int k = 0; k < 2; k++) { /* UDP kann verloren gehen: zweimal senden */
            sendto(fd, SSDP_SEARCH, sizeof SSDP_SEARCH - 1, 0, (struct sockaddr *)&dst, sizeof dst);
        }
        socks[n_socks++] = fd;
    }

    int found = 0;
    uint32_t end = sk_now_ms() + (uint32_t)timeout_ms;
    while (n_socks > 0 && (int32_t)(end - sk_now_ms()) > 0) {
        fd_set rfds;
        FD_ZERO(&rfds);
        int maxfd = 0;
        for (int i = 0; i < n_socks; i++) {
            FD_SET(socks[i], &rfds);
            if (socks[i] > maxfd) maxfd = socks[i];
        }
        struct timeval tv = {0, 200 * 1000};
        if (select(maxfd + 1, &rfds, NULL, NULL, &tv) <= 0) continue;
        for (int i = 0; i < n_socks; i++) {
            if (!FD_ISSET(socks[i], &rfds)) continue;
            char buf[2048];
            ssize_t r = recv(socks[i], buf, sizeof buf - 1, 0);
            if (r <= 0) continue;
            buf[r] = 0;
            if (!strstr(buf, "Sonos") && !strstr(buf, "ZonePlayer")) continue;
            char ip[SK_IP_LEN];
            if (!ssdp_location_ip(buf, ip)) continue;
            bool known = false;
            for (int k = 0; k < found; k++) known |= strcmp(ips[k], ip) == 0;
            if (known || found >= max) continue;
            strcpy(ips[found++], ip);
            if (on_found) on_found(found, ctx);
        }
    }
    for (int i = 0; i < n_socks; i++) close(socks[i]);
    return found;
}
