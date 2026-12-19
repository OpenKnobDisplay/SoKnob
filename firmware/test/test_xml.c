/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für den XML-Scanner (sk_xml.c). */
#include "sk_test.h"
#include "sk_xml.h"

#include <stdlib.h>

TEST(find_matches_local_name)
{
    const char *xml = "<a><dc:title>X</dc:title><titles>Y</titles></a>";
    const char *t = sk_xml_find(xml, "title");
    CHECK(t != NULL && strncmp(t, "<dc:title>", 10) == 0);
    /* "titles" darf nicht auf "title" passen, schließende Tags werden übersprungen */
    CHECK(sk_xml_find(t + 1, "title") == NULL);
    CHECK(sk_xml_find(xml, "fehlt") == NULL);
}

TEST(text_trims_and_unescapes)
{
    char out[64];
    CHECK(sk_xml_text("<r><v>  Rock &amp; Roll \n</v></r>", "v", out, sizeof out));
    CHECK_STR(out, "Rock & Roll");
    CHECK(sk_xml_text("<r><leer/></r>", "leer", out, sizeof out));
    CHECK_STR(out, "");
    CHECK(!sk_xml_text("<r></r>", "v", out, sizeof out));
    CHECK_STR(out, "");
}

TEST(nested_escaped_xml)
{
    /* So liefert Sonos TrackMetaData: DIDL-Lite als escapter Text, darin wieder escapte Zeichen */
    const char *soap = "<TrackMetaData>&lt;DIDL-Lite&gt;&lt;item&gt;&lt;dc:title&gt;A &amp;amp; B"
                       "&lt;/dc:title&gt;&lt;/item&gt;&lt;/DIDL-Lite&gt;</TrackMetaData>";
    char *didl = sk_xml_text_dup(soap, "TrackMetaData");
    CHECK_STR(didl, "<DIDL-Lite><item><dc:title>A &amp; B</dc:title></item></DIDL-Lite>");
    char title[32];
    CHECK(sk_xml_text(didl, "title", title, sizeof title));
    CHECK_STR(title, "A & B");
    free(didl);
}

TEST(attributes)
{
    const char *tag = "<ZoneGroupMember UUID=\"RINCON_1\" ZoneName=\"B&#252;ro &amp; Archiv\" "
                      "Invisible='1' xUUID=\"falsch\"/>";
    char v[64];
    CHECK(sk_xml_attr(tag, "UUID", v, sizeof v));
    CHECK_STR(v, "RINCON_1");
    CHECK(sk_xml_attr(tag, "ZoneName", v, sizeof v));
    CHECK_STR(v, "Büro & Archiv");
    CHECK(sk_xml_attr(tag, "Invisible", v, sizeof v));
    CHECK_STR(v, "1");
    CHECK(!sk_xml_attr(tag, "Location", v, sizeof v));
}

TEST(unescape_numeric)
{
    char s[] = "&#x2013;&#8230;&lt;&unbekannt;";
    sk_xml_unescape(s);
    CHECK_STR(s, "–…<&unbekannt;");
}

TEST(escape_roundtrip)
{
    char out[64];
    size_t n = sk_xml_escape("a<b>&\"'", out, sizeof out);
    CHECK_STR(out, "a&lt;b&gt;&amp;&quot;&apos;");
    CHECK_INT(n, strlen(out));
    CHECK_INT(sk_xml_escape("&&", NULL, 0), 10); /* nur Länge ermitteln */
    sk_xml_unescape(out);
    CHECK_STR(out, "a<b>&\"'");
}

TEST(utf8_safe_truncation)
{
    char out[5];
    sk_strlcpy_utf8(out, "abcü", sizeof out); /* "ü" = 2 Bytes passt genau nicht mehr ganz */
    CHECK_STR(out, "abc");
    sk_strlcpy_utf8(out, "ab", sizeof out);
    CHECK_STR(out, "ab");
}

int main(void)
{
    printf("test_xml\n");
    RUN(find_matches_local_name);
    RUN(text_trims_and_unescapes);
    RUN(nested_escaped_xml);
    RUN(attributes);
    RUN(unescape_numeric);
    RUN(escape_roundtrip);
    RUN(utf8_safe_truncation);
    return TEST_RESULT();
}
