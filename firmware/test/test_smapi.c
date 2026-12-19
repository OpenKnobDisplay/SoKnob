/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/* Tests für Spotify über SMAPI (sk_smapi.c, Spotify-Einträge in sk_items.c): nur Auswertung und
 * Aufbau, ohne Netz. Alle Kennungen sind erfunden. */
#include "sk_smapi.h"
#include "sk_spotify.h"
#include "sk_test.h"

#include <stdlib.h>
#include <string.h>

TEST(finds_service)
{
    const char *xml =
        "<Services SchemaVersion=\"1\">"
        "<Service Capabilities=\"0\" Id=\"7\" Name=\"Beispielradio\" SecureUri=\"https://radio.example.org/smapi\">"
        "<Policy Auth=\"Anonymous\" PollInterval=\"30\"/></Service>"
        "<Service Capabilities=\"0\" Id=\"9\" Name=\"Spotify\" Uri=\"http://x\" "
        "SecureUri=\"https://spotify.example.org/smapi\"><Policy Auth=\"AppLink\" PollInterval=\"30\"/>"
        "<Presentation/></Service></Services>";
    sk_smapi_service_t s;
    CHECK(sk_smapi_parse_service(xml, "spotify", &s));
    CHECK_STR(s.id, "9");
    CHECK_STR(s.uri, "https://spotify.example.org/smapi");
    CHECK_STR(s.auth, "AppLink");
    CHECK(!sk_smapi_parse_service(xml, "Unbekannt", &s));
    CHECK(!sk_smapi_parse_service(NULL, "Spotify", &s));
}

TEST(parses_entries)
{
    const char *xml =
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body>"
        "<getMetadataResponse xmlns=\"http://www.sonos.com/Services/1.1\"><getMetadataResult>"
        "<index>0</index><count>3</count><total>120</total>"
        "<mediaCollection><id>spotify:playlist:abc123</id><itemType>playlist</itemType>"
        "<title>Ruhige &amp; Klare Musik</title><artist>Beispielnutzer</artist>"
        "<albumArtURI>https://img.example.org/a.jpg</albumArtURI><canPlay>true</canPlay></mediaCollection>"
        "<mediaCollection><id>spotify:user:spotify:collection</id><itemType>container</itemType>"
        "<title>Ordner</title></mediaCollection>"
        "<mediaMetadata><id>spotify:track:t1</id><itemType>track</itemType><title>Erstes Lied</title>"
        "<trackMetadata><artist>Die Erfundenen</artist><album>Album A</album>"
        "<albumArtURI>https://img.example.org/t.jpg</albumArtURI></trackMetadata></mediaMetadata>"
        "</getMetadataResult></getMetadataResponse></s:Body></s:Envelope>";
    sk_list_t l = {0};
    int total = 0;
    CHECK_INT(sk_smapi_parse_entries(xml, "9", &l, &total), 0);
    CHECK_INT(total, 120);
    CHECK_INT(l.n, 3);
    CHECK_INT(l.items[0].kind, SK_ITEM_SPOTIFY);
    CHECK_STR(l.items[0].title, "Ruhige & Klare Musik");
    CHECK_STR(l.items[0].subtitle, "Playlist · Beispielnutzer");
    CHECK_STR(l.items[0].id, "spotify:playlist:abc123");
    CHECK_STR(l.items[0].uri, "x-rincon-cpcontainer:1006206cspotify%3aplaylist%3aabc123?sid=9&flags=8300&sn=1");
    CHECK(l.items[0].meta && strstr(l.items[0].meta, "SA_RINCON2311_X_#Svc2311-0-Token"));
    CHECK(strstr(l.items[0].meta, "Ruhige &amp; Klare Musik") != NULL); /* im DIDL wieder escapt */
    CHECK_INT(l.items[1].kind, SK_ITEM_SPOTIFY_DIR);
    CHECK_STR(l.items[1].id, "spotify:user:spotify:collection");
    CHECK_STR(l.items[1].subtitle, "Spotify");
    CHECK_INT(l.items[2].kind, SK_ITEM_SPOTIFY);
    CHECK_STR(l.items[2].subtitle, "Titel · Die Erfundenen");
    CHECK_STR(l.items[2].art_url, "https://img.example.org/t.jpg");
    CHECK_STR(l.items[2].uri, "x-sonos-spotify:spotify%3atrack%3at1?sid=9&flags=8224&sn=1");
    sk_list_free(&l);

    CHECK_INT(sk_smapi_parse_entries("<x/>", "9", &l, &total), 0);
    CHECK_INT(l.n, 0);
    CHECK_INT(total, 0);
    CHECK(sk_smapi_parse_entries(NULL, "9", &l, &total) != 0);
}

TEST(spotify_variants)
{
    sk_item_t it = {0}, v = {0};
    CHECK(sk_spotify_item("spotify:album:x9", "9", "Album", "", "Album", &it));
    CHECK_STR(it.uri, "x-rincon-cpcontainer:1004206cspotify%3aalbum%3ax9?sid=9&flags=108&sn=1");
    CHECK(sk_spotify_variant(&it, 0, &v));
    CHECK_STR(v.uri, "x-rincon-cpcontainer:1004206cspotify%3aalbum%3ax9");
    CHECK(strstr(v.meta, "00040000spotify%3aalbum%3ax9") && strstr(v.meta, "Svc2311"));
    sk_item_clear(&v);
    CHECK(sk_spotify_variant(&it, 1, &v));
    CHECK(strstr(v.meta, "Svc3079") != NULL);
    sk_item_clear(&v);
    CHECK(!sk_spotify_variant(&it, 2, &v));
    sk_item_clear(&it);

    CHECK(sk_spotify_item("spotify:track:t1", "9", "Lied", "", "", &it));
    CHECK(sk_spotify_variant(&it, 0, &v));
    CHECK_STR(v.uri, "spotify%3atrack%3at1"); /* einzelne Titel ohne Präfix */
    sk_item_clear(&v);
    sk_item_clear(&it);

    CHECK(!sk_spotify_item("spotify:user:abc", "9", "", "", "", &it));
    CHECK(!sk_spotify_item("FV:2/1", "9", "", "", "", &it));
    char k[16];
    CHECK_STR(sk_spotify_kind("spotify:show:s1", k, sizeof k), "show");
    CHECK_STR(sk_spotify_kind("x-file:abc", k, sizeof k), "");
}

TEST(envelope_and_fault)
{
    sk_arg_t a[] = {{"id", "a<b"}, {"index", "0"}};
    char *e = sk_smapi_envelope("getMetadata", a, 2, "GERAET-1", "Haushalt_1", "tok&en", "schluessel");
    CHECK(e != NULL);
    CHECK(strstr(e, "<deviceId>GERAET-1</deviceId>") != NULL);
    CHECK(strstr(e, "<token>tok&amp;en</token><key>schluessel</key><householdId>Haushalt_1</householdId>"));
    CHECK(strstr(e, "<getMetadata xmlns=\"http://www.sonos.com/Services/1.1\"><id>a&lt;b</id><index>0</index>"));
    CHECK(strstr(e, "</getMetadata></s:Body></s:Envelope>") != NULL);
    free(e);
    e = sk_smapi_envelope("getAppLink", NULL, 0, "G", "H", NULL, NULL);
    CHECK(e && !strstr(e, "loginToken"));
    free(e);

    char code[64], msg[64];
    sk_smapi_fault("<s:Fault><faultcode>Client.NOT_LINKED_RETRY</faultcode><faultstring>bitte warten</faultstring>"
                   "</s:Fault>",
                   code, sizeof code, msg, sizeof msg);
    CHECK_STR(code, "Client.NOT_LINKED_RETRY");
    CHECK_STR(msg, "bitte warten");
    sk_smapi_fault(NULL, code, sizeof code, msg, sizeof msg);
    CHECK_STR(code, "");
}

TEST(root_levels)
{
    sk_list_t l = {0};
    CHECK_INT(sk_spotify_root(&l), 0);
    CHECK_INT(l.n, 7);
    CHECK_STR(l.items[0].id, "playlists");
    CHECK_STR(l.items[0].title, "Meine Playlists");
    CHECK_INT(l.items[6].kind, SK_ITEM_SPOTIFY_DIR);
    sk_list_free(&l);
}

int main(void)
{
    printf("test_smapi\n");
    RUN(finds_service);
    RUN(parses_entries);
    RUN(spotify_variants);
    RUN(envelope_and_fault);
    RUN(root_levels);
    return TEST_RESULT();
}
