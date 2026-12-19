/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für die Titelauswertung (sk_track.c). Kein Netzwerk: media_md wird immer mitgegeben. */
#include "sk_sonos.h"
#include "sk_test.h"

#define IP "192.0.2.10"

static sk_track_t t;

TEST(music_track)
{
    const char *md = "<DIDL-Lite><item id=\"-1\"><res>x</res>"
                     "<upnp:albumArtURI>/getaa?s=1&amp;u=x-sonos-spotify%3aabc</upnp:albumArtURI>"
                     "<dc:title>Titel &amp; Co</dc:title><dc:creator>Band</dc:creator>"
                     "<upnp:album>Album</upnp:album></item></DIDL-Lite>";
    CHECK_INT(sk_build_track(IP, "x-sonos-spotify:abc", md, "0:03:25", "0:01:02", "", &t), 0);
    CHECK_INT(t.source, SK_SOURCE_MUSIC);
    CHECK_STR(t.title, "Titel & Co");
    CHECK_STR(t.artist, "Band");
    CHECK_STR(t.album, "Album");
    CHECK_STR(t.art_url, "http://192.0.2.10:1400/getaa?s=1&u=x-sonos-spotify%3aabc");
    CHECK_INT(t.duration, 205);
    CHECK_INT(t.position, 62);
}

TEST(image_proxy_gets_larger_width)
{
    const char *md = "<DIDL-Lite><item><dc:title>T</dc:title>"
                     "<upnp:albumArtURI>http://192.0.2.99/image?w=60&amp;h=60&amp;u=y</upnp:albumArtURI>"
                     "</item></DIDL-Lite>";
    sk_build_track(IP, "x-file-cifs://nas/a.mp3", md, "", "", "", &t);
    CHECK_STR(t.art_url, "http://192.0.2.99/image?w=600&h=60&u=y");
}

TEST(radio_with_stream_content)
{
    const char *md = "<DIDL-Lite><item><dc:title>x</dc:title>"
                     "<r:streamContent>Interpret - Lied</r:streamContent></item></DIDL-Lite>";
    const char *media = "<DIDL-Lite><item><dc:title>Sender FM</dc:title>"
                        "<upnp:albumArtURI>/getaa?s=1&amp;u=radio</upnp:albumArtURI></item></DIDL-Lite>";
    sk_build_track(IP, "x-sonosapi-stream:s123?sid=254", md, "", "0:10:00", media, &t);
    CHECK_INT(t.source, SK_SOURCE_RADIO);
    CHECK_STR(t.title, "Lied");
    CHECK_STR(t.artist, "Interpret");
    CHECK_STR(t.station, "Sender FM");
    CHECK_STR(t.album, "Sender FM");
    CHECK_STR(t.art_url, "http://192.0.2.10:1400/getaa?s=1&u=radio"); /* Cover vom Sender */
}

TEST(radio_connecting_shows_station)
{
    const char *md = "<DIDL-Lite><item><r:streamContent>ZPSTR_CONNECTING</r:streamContent></item></DIDL-Lite>";
    const char *media = "<DIDL-Lite><item><dc:title>Sender FM</dc:title></item></DIDL-Lite>";
    sk_build_track(IP, "aac://example/stream", md, "", "", media, &t);
    CHECK_STR(t.title, "Sender FM");
    CHECK_STR(t.artist, "");
}

TEST(radio_stream_without_separator)
{
    const char *md = "<DIDL-Lite><item><r:streamContent>Nachrichten</r:streamContent></item></DIDL-Lite>";
    const char *media = "<DIDL-Lite><item><dc:title>Sender FM</dc:title></item></DIDL-Lite>";
    sk_build_track(IP, "x-rincon-mp3radio://example", md, "", "", media, &t);
    CHECK_STR(t.title, "Nachrichten");
    CHECK_STR(t.artist, "Sender FM");
}

TEST(tv_and_line_in)
{
    sk_build_track(IP, "x-sonos-htastream:RINCON_W:spdif", "", "", "", "", &t);
    CHECK_INT(t.source, SK_SOURCE_TV);
    CHECK_STR(t.title, "TV");
    sk_build_track(IP, "x-rincon-stream:RINCON_W", "", "", "", "", &t);
    CHECK_INT(t.source, SK_SOURCE_LINEIN);
    CHECK_STR(t.title, "Line-In");
}

TEST(nothing_and_unknown)
{
    sk_build_track(IP, "", "", "", "", "", &t);
    CHECK_INT(t.source, SK_SOURCE_NONE);
    CHECK_STR(t.title, "");
    sk_build_track(IP, "x-sonos-vli:RINCON_W:2,spotify:abc", "NOT_IMPLEMENTED", "", "", "", &t);
    CHECK_STR(t.title, "Spotify Connect");
    sk_build_track(IP, "x-file-cifs://nas/a.mp3", "", "", "", "", &t);
    CHECK_STR(t.title, "Unbekannter Titel");
}

TEST(hms)
{
    CHECK_INT(sk_parse_hms("1:02:03"), 3723);
    CHECK_INT(sk_parse_hms("0:00:00"), 0);
    CHECK_INT(sk_parse_hms("NOT_IMPLEMENTED"), 0);
    CHECK_INT(sk_parse_hms(""), 0);
    CHECK_INT(sk_parse_hms(NULL), 0);
}

TEST(same_track)
{
    sk_track_t a = {0}, b = {0};
    sk_build_track(IP, "x-file-cifs://nas/a.mp3", "<item><dc:title>A</dc:title></item>", "", "0:00:01", "", &a);
    sk_build_track(IP, "x-file-cifs://nas/a.mp3", "<item><dc:title>A</dc:title></item>", "", "0:00:09", "", &b);
    CHECK(sk_track_same(&a, &b)); /* nur die Position unterscheidet sich */
    sk_build_track(IP, "x-file-cifs://nas/b.mp3", "<item><dc:title>A</dc:title></item>", "", "", "", &b);
    CHECK(!sk_track_same(&a, &b));
}

int main(void)
{
    printf("test_track\n");
    RUN(music_track);
    RUN(image_proxy_gets_larger_width);
    RUN(radio_with_stream_content);
    RUN(radio_connecting_shows_station);
    RUN(radio_stream_without_separator);
    RUN(tv_and_line_in);
    RUN(nothing_and_unknown);
    RUN(hms);
    RUN(same_track);
    return TEST_RESULT();
}
