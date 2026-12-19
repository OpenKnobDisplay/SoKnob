/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für Favoriten-, Playlist- und Warteschlangen-Einträge (sk_items.c). Erfundene Daten. */
#include "sk_sonos.h"
#include "sk_test.h"

#include <stdlib.h>

/* Ergebnis von Browse("FV:2"), bereits aus dem Feld "Result" ausgepackt: ein Sender mit
 * Beschreibung und eigenen Metadaten (resMD), ein Album als Container, ein Ordner ohne Adresse */
static const char FAVORITES[] =
    "<DIDL-Lite xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
    "xmlns:r=\"urn:schemas-rinconnetworks-com:metadata-1-0/\" xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\">"
    "<item id=\"FV:2/1\" parentID=\"FV:2\" restricted=\"false\">"
    "<dc:title>Testradio &amp; Freunde</dc:title><upnp:class>object.itemobject.item.sonos-favorite</upnp:class>"
    "<r:ordinal>0</r:ordinal>"
    "<res protocolInfo=\"x-rincon-mp3radio:*:*:*\">x-sonosapi-stream:s1234?sid=254&amp;flags=8224</res>"
    "<upnp:albumArtURI>/getaa?s=1&amp;u=x-sonosapi-stream%3as1234&amp;w=60</upnp:albumArtURI>"
    "<r:type>instantPlay</r:type><r:description>Webradio</r:description>"
    "<r:resMD>&lt;DIDL-Lite&gt;&lt;item id=&quot;F00092020s1234&quot;&gt;&lt;dc:title&gt;Testradio&lt;/dc:title&gt;"
    "&lt;upnp:class&gt;object.item.audioItem.audioBroadcast&lt;/upnp:class&gt;&lt;/item&gt;&lt;/DIDL-Lite&gt;</r:resMD>"
    "</item>"
    "<item id=\"FV:2/2\" parentID=\"FV:2\" restricted=\"false\">"
    "<dc:title>Erfundenes Album</dc:title>"
    "<res>x-rincon-cpcontainer:1004206calbum%3a42?sid=9&amp;flags=8300</res>"
    "<upnp:albumArtURI>https://images.example.com/image?id=7&amp;w=60</upnp:albumArtURI>"
    "<dc:creator>Die Testband</dc:creator>"
    "<r:resMD>&lt;DIDL-Lite&gt;&lt;item&gt;&lt;upnp:class&gt;object.container.album.musicAlbum&lt;/upnp:class&gt;"
    "&lt;/item&gt;&lt;/DIDL-Lite&gt;</r:resMD>"
    "</item>"
    "<container id=\"FV:2/3\" parentID=\"FV:2\"><dc:title>Ordner</dc:title></container>"
    "</DIDL-Lite>";

TEST(parses_favorites)
{
    sk_list_t l = {0};
    CHECK_INT(sk_parse_didl(FAVORITES, "192.0.2.10", SK_ITEM_FAVORITE, 400, &l), 0);
    CHECK_INT(l.n, 3);
    const sk_item_t *a = &l.items[0];
    CHECK_STR(a->id, "FV:2/1");
    CHECK_STR(a->title, "Testradio & Freunde");
    CHECK_STR(a->subtitle, "Webradio");
    CHECK_STR(a->uri, "x-sonosapi-stream:s1234?sid=254&flags=8224");
    CHECK_STR(a->art_url, "http://192.0.2.10:1400/getaa?s=1&u=x-sonosapi-stream%3as1234&w=60");
    CHECK(a->meta && strstr(a->meta, "<dc:title>Testradio</dc:title>"));
    CHECK(sk_uri_is_radio(a->uri));
    CHECK_INT(a->kind, SK_ITEM_FAVORITE);

    const sk_item_t *b = &l.items[1];
    CHECK_STR(b->subtitle, "Die Testband"); /* ohne Beschreibung: Interpret */
    CHECK_STR(b->art_url, "https://images.example.com/image?id=7&w=400"); /* Breite angepasst */
    CHECK(b->meta && strstr(b->meta, "object.container.album"));
    CHECK(!sk_uri_is_radio(b->uri));

    CHECK_STR(l.items[2].title, "Ordner");
    CHECK_STR(l.items[2].uri, "");
    sk_list_free(&l);
    CHECK_INT(l.n, 0);
    CHECK(l.items == NULL);
}

TEST(empty_and_invalid)
{
    sk_list_t l = {0};
    CHECK_INT(sk_parse_didl(NULL, "192.0.2.10", SK_ITEM_QUEUE, 300, &l), 0);
    CHECK_INT(sk_parse_didl("NOT_IMPLEMENTED", "192.0.2.10", SK_ITEM_QUEUE, 300, &l), 0);
    CHECK_INT(sk_parse_didl("<DIDL-Lite></DIDL-Lite>", "192.0.2.10", SK_ITEM_QUEUE, 300, &l), 0);
    CHECK_INT(sk_parse_didl("<DIDL-Lite><item id=\"x\"><dc:title>abgeschnitten", "192.0.2.10", SK_ITEM_QUEUE,
                            300, &l),
              0);
    CHECK_INT(l.n, 0);
    sk_list_free(&l);
}

TEST(list_copy_is_deep)
{
    sk_list_t a = {0}, b;
    sk_item_t it = {0};
    for (int i = 0; i < 40; i++) { /* mehr als die Anfangsgröße: Liste muss wachsen */
        snprintf(it.title, sizeof it.title, "Titel %d", i);
        it.meta = i % 2 ? strdup("<meta/>") : NULL;
        CHECK(sk_list_push(&a, &it));
        free(it.meta);
    }
    CHECK_INT(a.n, 40);
    CHECK(sk_list_copy(&b, &a));
    CHECK_INT(b.n, 40);
    CHECK_STR(b.items[39].title, "Titel 39");
    CHECK(b.items[1].meta && a.items[1].meta && b.items[1].meta != a.items[1].meta);
    CHECK(b.items[0].meta == NULL);
    sk_list_free(&a);
    CHECK_STR(b.items[1].meta, "<meta/>"); /* Kopie lebt weiter */
    sk_list_free(&b);
}

/* Gemischte Warteschlange („Zufall“): Der angetippte Titel wird über seine Kennung gefunden, nicht
 * über seinen Platz in der Playlist. Kennungen und Adressen sind erfunden. */
TEST(queue_find_by_key)
{
    static const char *const ids[] = {"AAAAAAAAAAAAAAAAAAAAA1", "BBBBBBBBBBBBBBBBBBBBB2", "CCCCCCCCCCCCCCCCCCCCC3"};
    sk_list_t q = {0};
    sk_item_t it = {0};
    for (int i = 0; i < 3; i++) {
        snprintf(it.uri, sizeof it.uri, "x-sonos-spotify:spotify%%3atrack%%3a%s?sid=9&flags=8232&sn=1", ids[2 - i]);
        CHECK(sk_list_push(&q, &it));
    }
    CHECK_INT(sk_queue_find(&q, 1, ids[0]), 3); /* in der Playlist Platz 1, gemischt Platz 3 */
    CHECK_INT(sk_queue_find(&q, 1, ids[2]), 1);
    CHECK_INT(sk_queue_find(&q, 11, ids[1]), 12); /* Ausschnitt ab Platz 11 */
    CHECK_INT(sk_queue_find(&q, 1, "XXXXXXXXXXXXXXXXXXXXX9"), 0);
    CHECK_INT(sk_queue_find(&q, 1, ""), 0);
    CHECK_INT(sk_queue_find(&q, 1, NULL), 0);
    sk_list_free(&q);
}

/* Schreibbefehle brauchen keine Antwort und übergeben response = NULL. Früher stürzte sk_soap
 * dabei sofort ab (Album abspielen, Titelsprung). Ziel ist die eigene Loopback-Adresse, auf deren
 * Port 1400 nichts lauscht: kein Heimnetz, die Verbindung scheitert sofort. */
TEST(soap_without_response)
{
    sk_arg_t a[] = {{"InstanceID", "0"}};
    int rc = sk_soap("127.0.0.1", SK_SVC_AV_TRANSPORT, "RemoveAllTracksFromQueue", a, 1, NULL);
    CHECK(rc != 0);
}

int main(void)
{
    printf("test_items\n");
    RUN(parses_favorites);
    RUN(empty_and_invalid);
    RUN(list_copy_is_deep);
    RUN(queue_find_by_key);
    RUN(soap_without_response);
    return TEST_RESULT();
}
