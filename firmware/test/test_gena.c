/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für das Zerlegen von Sonos-Events (sk_gena.c, sk_http_header). Kein Netzwerk. */
#include "sk_gena.h"
#include "sk_http.h"
#include "sk_sonos.h"
#include "sk_test.h"

#include <stdlib.h>

TEST(request_complete)
{
    const char *r = "NOTIFY /notify HTTP/1.1\r\nHOST: 192.0.2.5:40000\r\nCONTENT-TYPE: text/xml\r\n"
                    "content-length: 12\r\nNT: upnp:event\r\nSID: uuid:RINCON_000E58TEST01400_sub0000000042\r\n"
                    "SEQ: 7\r\n\r\n<e:x>1</e:x>";
    sk_gena_request_t q;
    CHECK_INT(sk_gena_parse_request(r, strlen(r), &q), 1);
    CHECK(q.notify);
    CHECK_STR(q.sid, "uuid:RINCON_000E58TEST01400_sub0000000042");
    CHECK_INT((int)q.seq, 7);
    CHECK_INT((int)q.content_length, 12);
    CHECK_STR(r + q.head_len, "<e:x>1</e:x>");
}

TEST(request_incomplete_and_other_method)
{
    sk_gena_request_t q;
    const char *part = "NOTIFY /notify HTTP/1.1\r\nSID: x\r\n";
    CHECK_INT(sk_gena_parse_request(part, strlen(part), &q), 0);
    const char *get = "GET / HTTP/1.1\r\n\r\n";
    CHECK_INT(sk_gena_parse_request(get, strlen(get), &q), 1);
    CHECK(!q.notify);
    CHECK_INT((int)q.seq, 0);
    CHECK_INT(sk_gena_parse_request("\r\n\r\n", 4, &q), -1);
}

TEST(header_values)
{
    const char *h = "HTTP/1.1 200 OK\r\nSid: uuid:abc\r\nTIMEOUT: Second-3600 \r\nServer: Test\r\n";
    char v[64];
    CHECK_STR(sk_http_header(h, "SID", v, sizeof v), "uuid:abc");
    CHECK_STR(sk_http_header(h, "timeout", v, sizeof v), "Second-3600");
    CHECK(sk_http_header(h, "Location", v, sizeof v) == NULL);
    CHECK_INT(sk_gena_timeout("Second-3600", 600), 3600);
    CHECK_INT(sk_gena_timeout("infinite", 600), 600);
    CHECK_INT(sk_gena_timeout(NULL, 600), 600);
}

/* AVTransport-Meldung: LastChange ist escaptes XML, darin wiederum escapte DIDL-Metadaten */
static const char *AVT =
    "<e:propertyset xmlns:e=\"urn:schemas-upnp-org:event-1-0\"><e:property><LastChange>"
    "&lt;Event xmlns=&quot;urn:schemas-upnp-org:metadata-1-0/AVT/&quot;&gt;&lt;InstanceID val=&quot;0&quot;&gt;"
    "&lt;TransportState val=&quot;PAUSED_PLAYBACK&quot;/&gt;"
    "&lt;CurrentPlayMode val=&quot;SHUFFLE_REPEAT_ONE&quot;/&gt;"
    "&lt;CurrentTrackMetaData val=&quot;&amp;lt;DIDL-Lite&amp;gt;&amp;lt;dc:title&amp;gt;Lied&amp;lt;/dc:title&amp;gt;&quot;/&gt;"
    "&lt;/InstanceID&gt;&lt;/Event&gt;</LastChange></e:property></e:propertyset>";

TEST(av_transport_last_change)
{
    char *lc = sk_gena_last_change(AVT);
    CHECK(lc != NULL);
    char v[256];
    CHECK(sk_gena_lc_val(lc, "TransportState", v, sizeof v));
    CHECK_INT(sk_parse_transport(v), SK_TRANSPORT_PAUSED);
    CHECK(sk_gena_lc_val(lc, "CurrentPlayMode", v, sizeof v));
    bool shuffle;
    sk_repeat_t rep;
    sk_parse_play_mode(v, &shuffle, &rep);
    CHECK(shuffle);
    CHECK_INT(rep, SK_REPEAT_ONE);
    CHECK(sk_gena_lc_val(lc, "CurrentTrackMetaData", v, sizeof v));
    CHECK_STR(v, "<DIDL-Lite><dc:title>Lied</dc:title>");
    CHECK(!sk_gena_lc_val(lc, "AVTransportURI", v, sizeof v));
    free(lc);
}

TEST(rendering_master_channel_only)
{
    const char *b = "<e:propertyset><e:property><LastChange>&lt;Event&gt;&lt;InstanceID val=&quot;0&quot;&gt;"
                    "&lt;Volume channel=&quot;LF&quot; val=&quot;100&quot;/&gt;"
                    "&lt;Volume channel=&quot;Master&quot; val=&quot;23&quot;/&gt;"
                    "&lt;Bass val=&quot;-4&quot;/&gt;"
                    "&lt;/InstanceID&gt;&lt;/Event&gt;</LastChange></e:property></e:propertyset>";
    char *lc = sk_gena_last_change(b);
    char v[16];
    CHECK(sk_gena_lc_val(lc, "Volume", v, sizeof v));
    CHECK_STR(v, "23");
    CHECK(sk_gena_lc_val(lc, "Bass", v, sizeof v));
    CHECK_STR(v, "-4");
    free(lc);
}

TEST(group_rendering_properties)
{
    const char *b = "<e:propertyset><e:property><GroupVolume>31</GroupVolume></e:property>"
                    "<e:property><GroupMute>1</GroupMute></e:property></e:propertyset>";
    char v[16];
    CHECK(sk_gena_prop(b, "GroupVolume", v, sizeof v));
    CHECK_STR(v, "31");
    CHECK(sk_gena_prop(b, "GroupMute", v, sizeof v));
    CHECK_STR(v, "1");
    CHECK(!sk_gena_prop(b, "FavoritesUpdateID", v, sizeof v));
    CHECK(sk_gena_last_change(b) == NULL);
}

int main(void)
{
    RUN(request_complete);
    RUN(request_incomplete_and_other_method);
    RUN(header_values);
    RUN(av_transport_last_change);
    RUN(rendering_master_channel_only);
    RUN(group_rendering_properties);
    return TEST_RESULT();
}
