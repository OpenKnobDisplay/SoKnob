/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für die WLAN-Einrichtung (sk_setup_core.c): Formular, Prüfen, JSON, QR, DNS, HTTP, Ablauf. */
#include "sk_setup.h"
#include "sk_test.h"

#include <string.h>

/* ------------------------------------------------------------------ Formular und Prüfen */

TEST(form_fields)
{
    char out[40];
    const char *b = "xssid=nein&ssid=Test+Netz%21&pass=gr%C3%BCn%26blau&leer=";
    CHECK_INT(sk_form_field(b, strlen(b), "ssid", out, sizeof out), 10);
    CHECK_STR(out, "Test Netz!");
    CHECK_INT(sk_form_field(b, strlen(b), "pass", out, sizeof out), 10);
    CHECK_STR(out, "gr\xC3\xBCn&blau");
    CHECK_INT(sk_form_field(b, strlen(b), "leer", out, sizeof out), 0);
    CHECK_INT(sk_form_field(b, strlen(b), "fehlt", out, sizeof out), -1);
    /* zu lang, kaputte Kodierung, Nullbyte */
    CHECK_INT(sk_form_field("a=12345", 7, "a", out, 5), -2);
    CHECK_INT(sk_form_field("a=%G1", 5, "a", out, sizeof out), -2);
    CHECK_INT(sk_form_field("a=%4", 4, "a", out, sizeof out), -2);
    CHECK_INT(sk_form_field("a=x%00y", 7, "a", out, sizeof out), -2);
    /* Länge wird beachtet (kein Nullbyte am Ende nötig) */
    CHECK_INT(sk_form_field("a=abc&b=1", 5, "a", out, sizeof out), 3);
    CHECK_STR(out, "abc");
}

TEST(creds_check)
{
    CHECK_INT(sk_creds_check("", "12345678"), SK_CRED_SSID_EMPTY);
    CHECK_INT(sk_creds_check("123456789012345678901234567890123", ""), SK_CRED_SSID_LONG);
    CHECK_INT(sk_creds_check("Testnetz", ""), SK_CRED_OK);
    CHECK_INT(sk_creds_check("Testnetz", "1234567"), SK_CRED_PASS_SHORT);
    CHECK_INT(sk_creds_check("Testnetz", "12345678"), SK_CRED_OK);
    CHECK_INT(sk_creds_check("Testnetz", "mit\tTab1"), SK_CRED_PASS_CHARS);
    char hex[66];
    memset(hex, 'a', 64);
    hex[64] = 0;
    CHECK_INT(sk_creds_check("Testnetz", hex), SK_CRED_OK);
    hex[10] = 'x';
    CHECK_INT(sk_creds_check("Testnetz", hex), SK_CRED_PASS_HEX);
    hex[64] = 'a';
    hex[65] = 0;
    CHECK_INT(sk_creds_check("Testnetz", hex), SK_CRED_PASS_LONG);
    CHECK_STR(sk_cred_code(SK_CRED_PASS_SHORT), "pass_short");
}

TEST(wipe_clears)
{
    char s[8] = "geheim";
    sk_wipe(s, sizeof s);
    for (size_t i = 0; i < sizeof s; i++) CHECK_INT(s[i], 0);
}

/* ------------------------------------------------------------------ JSON, QR, Passwort */

TEST(json_escapes_and_truncates)
{
    char out[64];
    sk_json_str(out, sizeof out, "a\"b\\c\nd");
    CHECK_STR(out, "\"a\\\"b\\\\c\\u000ad\"");
    sk_json_str(out, sizeof out, NULL);
    CHECK_STR(out, "\"\"");
    /* gekürzt: nie mitten in „ä“ (2 Bytes) */
    char small[6];
    size_t n = sk_json_str(small, sizeof small, "ab\xC3\xA4");
    CHECK_STR(small, "\"ab\"");
    CHECK_INT((int)n, 4);
    n = sk_json_str(small, 2, "x");
    CHECK_INT((int)n, 0);
    CHECK_STR(small, "");
}

TEST(wifi_qr_text)
{
    char out[96];
    CHECK(sk_wifi_qr(out, sizeof out, "SoKnob-AB12", "abc;def") > 0);
    CHECK_STR(out, "WIFI:T:WPA;S:SoKnob-AB12;P:abc\\;def;;");
    CHECK(sk_wifi_qr(out, sizeof out, "a:b,c\"d\\", "") > 0);
    CHECK_STR(out, "WIFI:T:nopass;S:a\\:b\\,c\\\"d\\\\;;");
    CHECK_INT((int)sk_wifi_qr(out, 10, "SoKnob-AB12", "abcdefgh"), 0);
}

TEST(setup_password_alphabet)
{
    uint8_t rnd[64];
    for (int i = 0; i < 64; i++) rnd[i] = (uint8_t)(i * 37 + 11);
    char pass[65];
    sk_setup_password(rnd, 64, pass);
    CHECK_INT((int)strlen(pass), 64);
    for (int i = 0; i < 64; i++) {
        CHECK(strchr("abcdefghijkmnpqrstuvwxyz23456789", pass[i]) != NULL);
        CHECK(!strchr("lo01", pass[i]));
    }
}

/* ------------------------------------------------------------------ DNS */

static size_t dns_query(uint8_t *q, const char *name, uint16_t type)
{
    static const uint8_t head[12] = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
    memcpy(q, head, 12);
    size_t p = 12;
    while (*name) {
        const char *dot = strchr(name, '.');
        size_t l = dot ? (size_t)(dot - name) : strlen(name);
        q[p++] = (uint8_t)l;
        memcpy(q + p, name, l);
        p += l;
        name += l + (dot ? 1 : 0);
    }
    q[p++] = 0;
    q[p++] = (uint8_t)(type >> 8);
    q[p++] = (uint8_t)type;
    q[p++] = 0;
    q[p++] = 1;
    return p;
}

TEST(dns_answers_every_name)
{
    static const uint8_t ip[4] = {192, 0, 2, 1};
    uint8_t q[128], a[160];
    size_t ql = dns_query(q, "captive.example.com", 1);
    size_t al = sk_dns_answer(q, ql, ip, a, sizeof a);
    CHECK_INT((int)al, (int)ql + 16);
    CHECK_INT(a[0], 0x12);
    CHECK_INT(a[1], 0x34);
    CHECK(a[2] & 0x80);           /* Antwort */
    CHECK_INT(a[3] & 0x0F, 0);    /* kein Fehler */
    CHECK_INT(a[7], 1);           /* eine Antwort */
    CHECK(!memcmp(a + al - 4, ip, 4));
    /* IPv6-Frage: leere Antwort */
    ql = dns_query(q, "example.com", 28);
    al = sk_dns_answer(q, ql, ip, a, sizeof a);
    CHECK_INT((int)al, (int)ql);
    CHECK_INT(a[7], 0);
    /* Kaputtes und Fremdes verwerfen */
    CHECK_INT((int)sk_dns_answer(q, 11, ip, a, sizeof a), 0);
    CHECK_INT((int)sk_dns_answer(q, ql - 2, ip, a, sizeof a), 0);
    q[2] |= 0x80;
    CHECK_INT((int)sk_dns_answer(q, ql, ip, a, sizeof a), 0);
    q[2] &= 0x7F;
    q[12] = 200; /* Teil länger als erlaubt */
    CHECK_INT((int)sk_dns_answer(q, ql, ip, a, sizeof a), 0);
    CHECK_INT((int)sk_dns_answer(q, ql, ip, a, 10), 0);
}

/* ------------------------------------------------------------------ HTTP */

TEST(http_parse_requests)
{
    char buf[256];
    sk_http_req_t r;
    strcpy(buf, "GET /api/status?x=1 HTTP/1.1\r\nHost: soknob\r\n");
    CHECK_INT(sk_http_parse(buf, strlen(buf), &r), 0);
    strcpy(buf, "GET /api/status?x=1 HTTP/1.1\r\nhost:  soknob \r\nAccept: */*\r\n\r\n");
    CHECK_INT(sk_http_parse(buf, strlen(buf), &r), 1);
    CHECK_STR(r.method, "GET");
    CHECK_STR(r.path, "/api/status");
    CHECK_STR(r.host, "soknob");
    CHECK_INT((int)r.content_length, 0);
    const char *post = "POST /api/connect HTTP/1.1\r\nContent-Length: 12\r\n\r\nssid=a&pass=";
    strcpy(buf, post);
    CHECK_INT(sk_http_parse(buf, strlen(post), &r), 1);
    CHECK_STR(r.method, "POST");
    CHECK_INT((int)r.content_length, 12);
    CHECK_INT((int)(strlen(post) - r.head_len), 12);
    strcpy(buf, "Unsinn\r\n\r\n");
    CHECK_INT(sk_http_parse(buf, strlen(buf), &r), -1);
    strcpy(buf, "POST / HTTP/1.1\r\nContent-Length: 1x\r\n\r\n");
    CHECK_INT(sk_http_parse(buf, strlen(buf), &r), -1);
    CHECK(sk_is_captive_probe("/generate_204"));
    CHECK(sk_is_captive_probe("/hotspot-detect.html"));
    CHECK(!sk_is_captive_probe("/api/status"));
}

/* ------------------------------------------------------------------ Ablauf */

static unsigned step(sk_net_t *m, sk_net_ev_kind_t kind, int arg, uint32_t now)
{
    sk_net_ev_t ev = {.kind = kind, .arg = arg, .now_ms = now};
    return sk_net_step(m, &ev);
}

TEST(flow_first_setup)
{
    sk_net_t m = {0};
    CHECK_INT(step(&m, SK_EV_BOOT, 0, 0), SK_ACT_AP_OPEN);
    CHECK_INT(m.state, SK_NET_SETUP);
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, 10), 0); /* ohne Test: nichts */
    CHECK_INT(step(&m, SK_EV_SUBMIT, 0, 100), SK_ACT_CONNECT_NEW);
    CHECK_INT(m.state, SK_NET_TESTING);
    CHECK_INT(step(&m, SK_EV_SUBMIT, 0, 120), 0); /* doppelt: ignoriert */
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, 3000), SK_ACT_SAVE | SK_ACT_DROP_NEW);
    CHECK_INT(m.state, SK_NET_DONE);
    CHECK(m.has_saved);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 3000 + SK_NET_DONE_MS - 1), 0);
    /* Hotspot zu, Heimnetz frisch verbinden (am Gerät überlebt die Verbindung den Hotspot nicht) */
    CHECK_INT(step(&m, SK_EV_TICK, 0, 3000 + SK_NET_DONE_MS), SK_ACT_AP_CLOSE | SK_ACT_CONNECT_SAVED);
    CHECK_INT(m.state, SK_NET_CONNECTING);
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_NONE, 3100 + SK_NET_DONE_MS), 0); /* selbst getrennt */
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, 5000 + SK_NET_DONE_MS), 0);
    CHECK_INT(m.state, SK_NET_CONNECTED);
}

TEST(flow_saved_retry)
{
    sk_net_t m = {0};
    CHECK_INT(step(&m, SK_EV_BOOT, 1, 0), SK_ACT_CONNECT_SAVED);
    CHECK_INT(m.state, SK_NET_CONNECTING);
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_NOT_FOUND, 100), 0);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 1099), 0);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 1100), SK_ACT_CONNECT_SAVED);
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_NOT_FOUND, 1200), 0);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 3199), 0); /* Pause jetzt 2 s */
    CHECK_INT(step(&m, SK_EV_TICK, 0, 3200), SK_ACT_CONNECT_SAVED);
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, 4000), 0);
    CHECK_INT(m.state, SK_NET_CONNECTED);
    /* Verbindung bricht ab: nach 1 s erneut */
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_TIMEOUT, 9000), 0);
    CHECK_INT(m.state, SK_NET_CONNECTING);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 10000), SK_ACT_CONNECT_SAVED);
}

TEST(flow_pause_resume)
{
    sk_net_t m = {0};
    step(&m, SK_EV_BOOT, 1, 0);
    step(&m, SK_EV_GOT_IP, 0, 1000);
    CHECK_INT(step(&m, SK_EV_PAUSE, 0, 2000), SK_ACT_STA_STOP | SK_ACT_RADIO_OFF);
    CHECK_INT(m.state, SK_NET_PAUSED);
    /* Trennen und lange Zeit: kein Wiederholen, kein Hotspot */
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_TIMEOUT, 2100), 0);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 2000 + 2 * SK_NET_AUTO_SETUP_MS), 0);
    CHECK_INT(m.state, SK_NET_PAUSED);
    CHECK_INT(step(&m, SK_EV_RESUME, 0, 400000), SK_ACT_RADIO_ON | SK_ACT_CONNECT_SAVED);
    CHECK_INT(m.state, SK_NET_CONNECTING);
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, 403000), 0);
    CHECK_INT(m.state, SK_NET_CONNECTED);
    /* Ersteinrichtung ohne Handy: Standby macht den Hotspot zu, Wecken öffnet ihn wieder */
    sk_net_t s2 = {0};
    step(&s2, SK_EV_BOOT, 0, 0);
    CHECK_INT(step(&s2, SK_EV_PAUSE, 0, 100), SK_ACT_AP_CLOSE | SK_ACT_STA_STOP | SK_ACT_RADIO_OFF);
    CHECK_INT(s2.state, SK_NET_PAUSED);
    CHECK_INT(step(&s2, SK_EV_RESUME, 0, 200), SK_ACT_RADIO_ON | SK_ACT_AP_OPEN);
    CHECK_INT(s2.state, SK_NET_SETUP);
    /* mit Handy: erst, wenn es eine Weile weg ist; Wecken hebt den Wunsch auf */
    step(&s2, SK_EV_PHONE, 1, 1000);
    CHECK_INT(step(&s2, SK_EV_PAUSE, 0, 2000), 0);
    CHECK_INT(step(&s2, SK_EV_TICK, 0, 500000), 0);
    CHECK_INT(step(&s2, SK_EV_RESUME, 0, 500100), 0);
    step(&s2, SK_EV_PHONE, 0, 500200);
    CHECK_INT(step(&s2, SK_EV_TICK, 0, 600000), 0);
    step(&s2, SK_EV_PHONE, 1, 600100);
    step(&s2, SK_EV_PAUSE, 0, 600200);
    step(&s2, SK_EV_PHONE, 0, 600300);
    CHECK_INT(step(&s2, SK_EV_TICK, 0, 600300 + SK_NET_LEAVE_MS - 1), 0);
    CHECK_INT(step(&s2, SK_EV_TICK, 0, 600300 + SK_NET_LEAVE_MS), SK_ACT_AP_CLOSE | SK_ACT_STA_STOP | SK_ACT_RADIO_OFF);
    CHECK_INT(s2.state, SK_NET_PAUSED);
    /* Standby während „Verbunden“ gezeigt wird: danach Funk aus statt neu verbinden */
    sk_net_t s3 = {0};
    step(&s3, SK_EV_BOOT, 0, 0);
    step(&s3, SK_EV_SUBMIT, 0, 100);
    step(&s3, SK_EV_GOT_IP, 0, 1000);
    CHECK_INT(step(&s3, SK_EV_PAUSE, 0, 1100), 0);
    CHECK_INT(step(&s3, SK_EV_TICK, 0, 1000 + SK_NET_DONE_MS), SK_ACT_AP_CLOSE | SK_ACT_STA_STOP | SK_ACT_RADIO_OFF);
    CHECK_INT(s3.state, SK_NET_PAUSED);
}

/* Versuche mit dem gespeicherten WLAN, jeder scheitert nach 1 s mit err; liefert die Zeit, zu der der Hotspot
 * aufging, oder 0 */
static uint32_t fail_until_setup(sk_net_t *m, int err, uint32_t from, uint32_t to)
{
    uint32_t fail_at = from + 1000;
    for (uint32_t t = from; t <= to; t += 250) {
        unsigned a = 0;
        if (fail_at && t >= fail_at) {
            fail_at = 0;
            a |= step(m, SK_EV_DISCONNECTED, err, t);
        }
        a |= step(m, SK_EV_TICK, 0, t);
        if (a & SK_ACT_CONNECT_SAVED) fail_at = t + 1000;
        if (a & SK_ACT_AP_OPEN) return t;
    }
    return 0;
}

TEST(flow_missing_opens_setup)
{
    /* Netz nicht zu finden: nach wenigen Suchen, nicht erst nach 90 s */
    sk_net_t m = {0};
    step(&m, SK_EV_BOOT, 1, 0);
    uint32_t t = fail_until_setup(&m, SK_NET_ERR_NOT_FOUND, 0, 60000);
    CHECK(t >= SK_NET_MISSING_MS && t <= 20000);
    CHECK_INT(m.state, SK_NET_SETUP);
    CHECK_INT(m.error, SK_NET_ERR_NOT_FOUND); /* Display zeigt den Grund */
    CHECK(!m.manual);
    /* dem Handy Zeit lassen, dann das bekannte WLAN weiter versuchen */
    CHECK_INT(step(&m, SK_EV_TICK, 0, t + SK_NET_RETRY_MAX_MS - 1), 0);
    CHECK_INT(step(&m, SK_EV_TICK, 0, t + SK_NET_RETRY_MAX_MS), SK_ACT_CONNECT_SAVED);
    /* abgebrochen: bleibt zu, bis das WLAN wieder da war */
    CHECK_INT(step(&m, SK_EV_CANCEL_SETUP, 0, 100000), SK_ACT_AP_CLOSE | SK_ACT_CONNECT_SAVED);
    CHECK_INT(fail_until_setup(&m, SK_NET_ERR_NOT_FOUND, 100000, 500000), 0);
    step(&m, SK_EV_GOT_IP, 0, 500000);
    step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_TIMEOUT, 600000);
    step(&m, SK_EV_TICK, 0, 601000);
    CHECK(fail_until_setup(&m, SK_NET_ERR_NOT_FOUND, 601000, 700000) != 0);

    /* Router da, antwortet nur nicht: wie bisher erst nach 90 s */
    sk_net_t r = {0};
    step(&r, SK_EV_BOOT, 1, 0);
    CHECK(fail_until_setup(&r, SK_NET_ERR_TIMEOUT, 0, 200000) >= SK_NET_AUTO_SETUP_MS);
}

TEST(flow_away_keeps_setup_closed)
{
    sk_net_t m = {0};
    step(&m, SK_EV_BOOT, 1, 0);
    step(&m, SK_EV_PRESENT, 0, 10);
    CHECK_INT(fail_until_setup(&m, SK_NET_ERR_NOT_FOUND, 0, 300000), 0); /* Router nachts aus: Display bleibt dunkel */
    step(&m, SK_EV_PRESENT, 1, 300000);
    CHECK(step(&m, SK_EV_TICK, 0, 300250) & SK_ACT_AP_OPEN); /* geweckt: gleich anbieten */
    /* wieder Standby: schließt, mit Handy im Hotspot nicht */
    step(&m, SK_EV_PHONE, 1, 301000);
    CHECK_INT(step(&m, SK_EV_PRESENT, 0, 302000), 0);
    step(&m, SK_EV_PRESENT, 1, 303000);
    step(&m, SK_EV_PHONE, 0, 304000);
    CHECK_INT(step(&m, SK_EV_PRESENT, 0, 305000), SK_ACT_AP_CLOSE | SK_ACT_CONNECT_SAVED);
    CHECK_INT(m.state, SK_NET_CONNECTING);
    /* vom Nutzer geöffnet: bleibt offen */
    sk_net_t u = {0};
    step(&u, SK_EV_BOOT, 1, 0);
    CHECK_INT(step(&u, SK_EV_START_SETUP, 0, 100), SK_ACT_STA_STOP | SK_ACT_AP_OPEN);
    CHECK_INT(step(&u, SK_EV_PRESENT, 0, 200), 0);
    CHECK(u.ap_open);
}

TEST(flow_wrong_password)
{
    sk_net_t m = {0};
    step(&m, SK_EV_BOOT, 0, 0);
    step(&m, SK_EV_SUBMIT, 0, 100);
    /* eigenes Trennen (vom alten Netz) zählt nicht */
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_NONE, 150), 0);
    CHECK_INT(m.state, SK_NET_TESTING);
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_AUTH, 2000), SK_ACT_CONNECT_NEW); /* zweiter Versuch */
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_AUTH, 4000), SK_ACT_DROP_NEW | SK_ACT_STA_STOP);
    CHECK_INT(m.state, SK_NET_SETUP);
    CHECK_INT(m.error, SK_NET_ERR_AUTH);
    CHECK(m.ap_open);
    /* neuer Versuch löscht den Fehler */
    step(&m, SK_EV_SUBMIT, 0, 5000);
    CHECK_INT(m.error, SK_NET_ERR_NONE);
}

TEST(flow_test_timeout)
{
    sk_net_t m = {0};
    step(&m, SK_EV_BOOT, 0, 0);
    step(&m, SK_EV_SUBMIT, 0, 100);
    step(&m, SK_EV_ASSOCIATED, 0, 500);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 100 + SK_NET_TEST_MS - 1), 0);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 100 + SK_NET_TEST_MS), SK_ACT_DROP_NEW | SK_ACT_STA_STOP);
    CHECK_INT(m.error, SK_NET_ERR_NO_IP);
}

TEST(flow_auto_setup_and_phone_pause)
{
    sk_net_t m = {0};
    step(&m, SK_EV_BOOT, 1, 0);
    step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_TIMEOUT, 0);
    unsigned a = 0;
    for (uint32_t t = 250; t <= SK_NET_AUTO_SETUP_MS; t += 250) {
        a = step(&m, SK_EV_TICK, 0, t);
        if (a & SK_ACT_CONNECT_SAVED) step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_TIMEOUT, t);
    }
    CHECK(a & SK_ACT_AP_OPEN);
    CHECK_INT(m.state, SK_NET_SETUP);
    CHECK(!m.manual);
    /* Handy im Hotspot: keine weiteren Versuche (Kanalwechsel würde es rauswerfen) */
    step(&m, SK_EV_PHONE, 1, SK_NET_AUTO_SETUP_MS + 1);
    for (uint32_t t = SK_NET_AUTO_SETUP_MS + 250; t < SK_NET_AUTO_SETUP_MS + 120000; t += 250) {
        CHECK(!(step(&m, SK_EV_TICK, 0, t) & SK_ACT_CONNECT_SAVED));
    }
    step(&m, SK_EV_PHONE, 0, SK_NET_AUTO_SETUP_MS + 120000);
    CHECK(step(&m, SK_EV_TICK, 0, SK_NET_AUTO_SETUP_MS + 120250) & SK_ACT_CONNECT_SAVED);
    /* gespeichertes WLAN wieder da: automatischer Hotspot schließt */
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, SK_NET_AUTO_SETUP_MS + 121000), SK_ACT_AP_CLOSE | SK_ACT_CONNECT_SAVED);
    CHECK_INT(m.state, SK_NET_CONNECTING);
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, SK_NET_AUTO_SETUP_MS + 124000), 0);
    CHECK_INT(m.state, SK_NET_CONNECTED);
}

TEST(flow_manual_setup_cancel_forget)
{
    sk_net_t m = {0};
    step(&m, SK_EV_BOOT, 1, 0);
    step(&m, SK_EV_GOT_IP, 0, 500);
    CHECK_INT(step(&m, SK_EV_START_SETUP, 0, 1000), SK_ACT_AP_OPEN);
    CHECK_INT(m.state, SK_NET_SETUP);
    CHECK(m.manual);
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, 1100), 0); /* manuell: Hotspot bleibt */
    CHECK(m.ap_open);
    /* Abbrechen: Hotspot zu und zuletzt bekanntes WLAN neu verbinden */
    CHECK_INT(step(&m, SK_EV_CANCEL_SETUP, 0, 2000), SK_ACT_AP_CLOSE | SK_ACT_CONNECT_SAVED);
    CHECK_INT(m.state, SK_NET_CONNECTING);
    CHECK_INT(step(&m, SK_EV_GOT_IP, 0, 2500), 0);
    CHECK_INT(m.state, SK_NET_CONNECTED);
    /* Abbrechen während des Ausprobierens: zurück zum gespeicherten Netz */
    step(&m, SK_EV_START_SETUP, 0, 3000);
    step(&m, SK_EV_SUBMIT, 0, 3100);
    CHECK_INT(step(&m, SK_EV_CANCEL_SETUP, 0, 3200), SK_ACT_DROP_NEW | SK_ACT_AP_CLOSE | SK_ACT_CONNECT_SAVED);
    CHECK_INT(m.state, SK_NET_CONNECTING);
    /* Vergessen: löschen, Hotspot auf; Abbrechen geht dann nicht mehr */
    CHECK_INT(step(&m, SK_EV_FORGET, 0, 4000), SK_ACT_STA_STOP | SK_ACT_ERASE | SK_ACT_AP_OPEN);
    CHECK(!m.has_saved);
    CHECK_INT(step(&m, SK_EV_CANCEL_SETUP, 0, 4100), 0);
    CHECK_INT(m.state, SK_NET_SETUP);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 60000), 0); /* nichts mehr zu versuchen */
}

TEST(flow_own_leave_is_no_failure)
{
    sk_net_t m = {0};
    step(&m, SK_EV_BOOT, 1, 0);
    /* z. B. „Abbrechen“ während des Ausprobierens: Treiber trennt selbst und verbindet neu */
    CHECK_INT(step(&m, SK_EV_DISCONNECTED, SK_NET_ERR_NONE, 100), 0);
    CHECK(!m.failing);
    CHECK(!m.retry_pending);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 5000), 0); /* kein Versuch, der den laufenden abbräche */
    CHECK_INT(m.state, SK_NET_CONNECTING);
}

TEST(flow_ap_retry)
{
    sk_net_t m = {0};
    CHECK_INT(step(&m, SK_EV_BOOT, 0, 0), SK_ACT_AP_OPEN);
    step(&m, SK_EV_AP_FAILED, 0, 100);
    CHECK(!m.ap_open);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 100 + SK_NET_AP_RETRY_MS - 1), 0);
    CHECK_INT(step(&m, SK_EV_TICK, 0, 100 + SK_NET_AP_RETRY_MS), SK_ACT_AP_OPEN);
    CHECK(m.ap_open);
}

int main(void)
{
    printf("test_setup\n");
    RUN(form_fields);
    RUN(creds_check);
    RUN(wipe_clears);
    RUN(json_escapes_and_truncates);
    RUN(wifi_qr_text);
    RUN(setup_password_alphabet);
    RUN(dns_answers_every_name);
    RUN(http_parse_requests);
    RUN(flow_first_setup);
    RUN(flow_saved_retry);
    RUN(flow_pause_resume);
    RUN(flow_missing_opens_setup);
    RUN(flow_away_keeps_setup_closed);
    RUN(flow_wrong_password);
    RUN(flow_test_timeout);
    RUN(flow_auto_setup_and_phone_pause);
    RUN(flow_manual_setup_cancel_forget);
    RUN(flow_own_leave_is_no_failure);
    RUN(flow_ap_retry);
    return TEST_RESULT();
}
