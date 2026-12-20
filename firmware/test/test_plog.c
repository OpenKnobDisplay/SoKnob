/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * test_plog.c – Akkuprotokoll: Ringpuffer, Nachholen nach Lücken, CSV-Zeilen, Abfrage „?ab=“.
 */
#include "sk_plog.h"
#include "sk_test.h"

static sk_plog_sample_t sample(uint32_t up, uint8_t pct)
{
    return (sk_plog_sample_t){.up_s = up, .percent = pct, .vbat_mv = 3900, .mode = 2, .level = 12,
                              .flags = SK_PLOG_BATTERY | SK_PLOG_PLAYING, .rssi = -61};
}

TEST(ring)
{
    sk_plog_sample_t buf[4];
    sk_plog_t p;
    sk_plog_init(&p, buf, 4);
    char line[128];
    CHECK(sk_plog_line(&p, 0, line, sizeof line) == -1); /* leer */
    for (uint32_t i = 0; i < 6; i++) {
        sk_plog_sample_t s = sample(i * 30, (uint8_t)(90 - i));
        sk_plog_add(&p, &s);
    }
    CHECK(p.count == 6);
    CHECK(sk_plog_oldest(&p) == 2);                      /* 0 und 1 überschrieben */
    CHECK(sk_plog_line(&p, 1, line, sizeof line) == -1); /* zu alt */
    CHECK(sk_plog_line(&p, 6, line, sizeof line) == -1); /* noch nicht da */
    CHECK(sk_plog_line(&p, 2, line, sizeof line) > 0);
    CHECK_STR(line, "2,60,0,uhr,12,88,3900,0,0,1,-61,0\n");
    CHECK(sk_plog_line(&p, 5, line, sizeof line) > 0);
    CHECK_STR(line, "5,150,0,uhr,12,85,3900,0,0,1,-61,0\n");
    CHECK(sk_plog_line(&p, 5, line, 8) == -1); /* Puffer zu klein */
}

TEST(header_columns)
{
    /* Kopf und Zeile haben gleich viele Spalten */
    sk_plog_sample_t buf[1];
    sk_plog_t p;
    sk_plog_init(&p, buf, 1);
    sk_plog_sample_t s = sample(0, 50);
    sk_plog_add(&p, &s);
    char line[128];
    sk_plog_line(&p, 0, line, sizeof line);
    int a = 0, b = 0;
    for (const char *c = sk_plog_header(); *c; c++) a += *c == ',';
    for (const char *c = line; *c; c++) b += *c == ',';
    CHECK(a == b);
}

TEST(parse_from)
{
    CHECK(sk_plog_parse_from("/akku.csv") == 0);
    CHECK(sk_plog_parse_from("/akku.csv?ab=123") == 123);
    CHECK(sk_plog_parse_from("/akku.csv?x=1&ab=7") == 7);
    CHECK(sk_plog_parse_from("/akku.csv?x=1") == 0);
}

TEST(mode_names)
{
    CHECK_STR(sk_plog_mode_name(0), "betrieb");
    CHECK_STR(sk_plog_mode_name(4), "tief");
    CHECK_STR(sk_plog_mode_name(9), "?");
}

int main(void)
{
    RUN(ring);
    RUN(header_columns);
    RUN(parse_from);
    RUN(mode_names);
    return TEST_RESULT();
}
