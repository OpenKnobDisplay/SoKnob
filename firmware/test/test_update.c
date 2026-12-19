/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für Updates über WLAN (sk_update.c): Versionen vergleichen, ota.json lesen. */
#include "sk_update.h"
#include "sk_test.h"

#include <string.h>

TEST(compare)
{
    CHECK_INT(sk_update_compare("v0.2.0", "v0.1.9") > 0, 1);
    CHECK_INT(sk_update_compare("v0.10.0", "v0.9.0") > 0, 1); /* Zahlen, nicht Text */
    CHECK_INT(sk_update_compare("v1.0.0", "v0.99.99") > 0, 1);
    CHECK_INT(sk_update_compare("v0.2.0", "0.2.0"), 0);         /* „v“ ist egal */
    CHECK_INT(sk_update_compare("v0.2.0", "v0.2.0-dirty"), 0);  /* -dirty zählt nicht */
    /* git describe: Commits nach dem Tag sind neuer, Vorabversionen älter */
    CHECK_INT(sk_update_compare("v0.2.0-3-gabc1234", "v0.2.0") > 0, 1);
    CHECK_INT(sk_update_compare("v0.2.0-3-gabc1234", "v0.2.0-12-gdef5678") < 0, 1);
    CHECK_INT(sk_update_compare("v0.2.0-rc1", "v0.2.0") < 0, 1);
    CHECK_INT(sk_update_compare("v0.2.0-rc1", "v0.1.9") > 0, 1);
    CHECK_INT(sk_update_compare("v0.2.0-rc1-2-gabc1234", "v0.2.0-rc1") > 0, 1);
    /* Entwicklungsstände (cmake/version.cmake): vor dem Release, untereinander nach Commits */
    CHECK_INT(sk_update_compare("0.2.0-dev.5", "0.2.0") < 0, 1);
    CHECK_INT(sk_update_compare("0.2.0-dev.5", "0.1.0") > 0, 1);
    CHECK_INT(sk_update_compare("0.2.0-dev.5", "0.2.0-dev.12") < 0, 1);
    CHECK_INT(sk_update_newer("v0.2.0", "0.2.0-dev.40"), 1);
    CHECK_INT(sk_update_newer("v0.1.0", "0.2.0-dev.3"), 0);
    /* unlesbar gilt als älteste */
    CHECK_INT(sk_update_compare("abc1234", "v0.0.1") < 0, 1);
    CHECK_INT(sk_update_compare("v0.1", "v0.0.1") < 0, 1);
    CHECK_INT(sk_update_compare("", ""), 0);
    CHECK_INT(sk_update_compare(NULL, "v0.1.0") < 0, 1);
}

TEST(newer)
{
    CHECK_INT(sk_update_newer("v0.2.0", "v0.1.0"), 1);
    CHECK_INT(sk_update_newer("v0.1.0", "v0.1.0"), 0);
    CHECK_INT(sk_update_newer("v0.1.0", "v0.1.0-4-g1234abcd"), 0); /* Entwicklungsstand nicht zurückstufen */
    CHECK_INT(sk_update_newer("v0.1.0", "v0.2.0"), 0);
    CHECK_INT(sk_update_newer("v0.1.0", "abc1234"), 1); /* ohne Tag gebaut: anbieten */
    CHECK_INT(sk_update_newer("kaputt", "v0.1.0"), 0);
    CHECK_INT(sk_update_newer("kaputt", "abc1234"), 0);
}

TEST(parse)
{
    sk_update_info_t u;
    const char *j = "{\n  \"version\": \"v0.2.0\",\n  \"file\" : \"soknob.bin\",\n  \"size\": 2345678\n}\n";
    CHECK_INT(sk_update_parse(j, strlen(j), &u), 1);
    CHECK_STR(u.version, "v0.2.0");
    CHECK_STR(u.file, "soknob.bin");
    CHECK_INT((int)u.size, 2345678);
    /* ohne Größe ok */
    j = "{\"version\":\"v1.0.0\",\"file\":\"a.bin\"}";
    CHECK_INT(sk_update_parse(j, strlen(j), &u), 1);
    CHECK_INT((int)u.size, 0);
    /* Länge wird beachtet: abgeschnitten fehlt file */
    CHECK_INT(sk_update_parse(j, 22, &u), 0);
    /* Pflichtfelder, Escapes, Pfade */
    j = "{\"file\":\"a.bin\"}";
    CHECK_INT(sk_update_parse(j, strlen(j), &u), 0);
    j = "{\"version\":\"v1\\\"\",\"file\":\"a.bin\"}";
    CHECK_INT(sk_update_parse(j, strlen(j), &u), 0);
    j = "{\"version\":\"v1.0.0\",\"file\":\"../x.bin\"}";
    CHECK_INT(sk_update_parse(j, strlen(j), &u), 0);
    j = "{\"version\":\"v1.0.0\",\"file\":\"https://example.com/x.bin\"}";
    CHECK_INT(sk_update_parse(j, strlen(j), &u), 0);
    j = "{\"version\":\"v1.0.0\",\"file\":\"\"}";
    CHECK_INT(sk_update_parse(j, strlen(j), &u), 0);
    /* zu lange Version */
    j = "{\"version\":\"v1.0.0-1234567890123456789012345678901234567890\",\"file\":\"a.bin\"}";
    CHECK_INT(sk_update_parse(j, strlen(j), &u), 0);
    CHECK_INT(sk_update_parse(NULL, 0, &u), 0);
}

int main(void)
{
    RUN(compare);
    RUN(newer);
    RUN(parse);
    return TEST_RESULT();
}
