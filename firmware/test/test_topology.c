/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für die Auswertung der Räume und Gruppen (sk_topology.c). Erfundene Namen und Adressen. */
#include "sk_sonos.h"
#include "sk_test.h"

/* Gekürztes ZoneGroupState wie von GetZoneGroupState (bereits ausgepackt):
 *  - Gruppe "Lounge" (Heimkino mit Sub und Rears, Satelliten unsichtbar) + "Diele"
 *  - Gruppe "Archiv" allein
 *  - Gruppe "Büro" + "Archiv 2" + "Garten" (drei Räume, Koordinator steht nicht zuerst)
 *  - eine Bridge (wird ausgeblendet) */
static const char ZGS[] =
    "<ZoneGroupState><ZoneGroups>"
    "<ZoneGroup Coordinator=\"RINCON_W\" ID=\"RINCON_W:1\">"
    "<ZoneGroupMember UUID=\"RINCON_W\" Location=\"http://192.0.2.10:1400/xml/device_description.xml\" "
    "ZoneName=\"Lounge\" HTSatChanMapSet=\"RINCON_W:LF,RF;RINCON_S:SW;RINCON_L:LR;RINCON_R:RR\">"
    "<Satellite UUID=\"RINCON_S\" Location=\"http://192.0.2.11:1400/xml/d.xml\" ZoneName=\"Lounge\" "
    "Invisible=\"1\"/>"
    "</ZoneGroupMember>"
    "<ZoneGroupMember UUID=\"RINCON_K\" Location=\"http://192.0.2.12:1400/xml/d.xml\" ZoneName=\"Diele\"/>"
    "</ZoneGroup>"
    "<ZoneGroup Coordinator=\"RINCON_B\" ID=\"RINCON_B:7\">"
    "<ZoneGroupMember UUID=\"RINCON_B\" Location=\"http://192.0.2.13:1400/xml/d.xml\" ZoneName=\"Archiv\"/>"
    "</ZoneGroup>"
    "<ZoneGroup Coordinator=\"RINCON_O\" ID=\"RINCON_O:3\">"
    "<ZoneGroupMember UUID=\"RINCON_G\" Location=\"http://192.0.2.14:1400/xml/d.xml\" ZoneName=\"Garten\"/>"
    "<ZoneGroupMember UUID=\"RINCON_O\" Location=\"http://192.0.2.15:1400/xml/d.xml\" ZoneName=\"B&#252;ro\"/>"
    "<ZoneGroupMember UUID=\"RINCON_2\" Location=\"http://192.0.2.16:1400/xml/d.xml\" ZoneName=\"Archiv 2\"/>"
    "</ZoneGroup>"
    "<ZoneGroup Coordinator=\"RINCON_X\" ID=\"RINCON_X:9\">"
    "<ZoneGroupMember UUID=\"RINCON_X\" Location=\"http://192.0.2.17:1400/xml/d.xml\" ZoneName=\"Bridge\" "
    "IsZoneBridge=\"1\"/>"
    "</ZoneGroup>"
    "</ZoneGroups></ZoneGroupState>";

static sk_topology_t topo;

TEST(parses_groups_sorted_by_coordinator)
{
    CHECK_INT(sk_parse_zone_group_state(ZGS, &topo), 0);
    CHECK_INT(topo.n_groups, 3); /* Bridge-Gruppe entfällt */
    CHECK_INT(topo.n_players, 6);
    /* sortiert nach Name des Koordinators: Archiv, Büro, Lounge */
    CHECK_STR(sk_coordinator(&topo, 0)->name, "Archiv");
    CHECK_STR(sk_coordinator(&topo, 1)->name, "Büro");
    CHECK_STR(sk_coordinator(&topo, 2)->name, "Lounge");
}

TEST(coordinator_first_then_alphabetical)
{
    const sk_group_t *g = &topo.groups[1];
    CHECK_INT(g->n_members, 3);
    CHECK_STR(topo.players[g->members[0]].name, "Büro");
    CHECK_STR(topo.players[g->members[1]].name, "Archiv 2");
    CHECK_STR(topo.players[g->members[2]].name, "Garten");
}

TEST(player_details)
{
    const sk_player_t *w = sk_coordinator(&topo, 2);
    CHECK_STR(w->uuid, "RINCON_W");
    CHECK_STR(w->ip, "192.0.2.10");
    CHECK(w->has_sub);
    CHECK(w->has_surround);
    const sk_player_t *b = sk_coordinator(&topo, 0);
    CHECK(!b->has_sub);
    CHECK_STR(sk_coordinator(&topo, 0)->ip, "192.0.2.13");
}

TEST(parts)
{
    /* Lounge: Hauptgerät, Sub (IP aus dem Satellite-Eintrag), zwei Rears ohne bekannte IP */
    const sk_player_t *w = sk_coordinator(&topo, 2);
    CHECK_INT(w->n_parts, 4);
    CHECK_STR(w->parts[0].uuid, "RINCON_W");
    CHECK_INT(w->parts[0].role, SK_ROLE_MAIN);
    CHECK_STR(w->parts[0].ip, "192.0.2.10");
    CHECK_STR(w->parts[1].uuid, "RINCON_S");
    CHECK_INT(w->parts[1].role, SK_ROLE_SUB);
    CHECK_STR(w->parts[1].ip, "192.0.2.11");
    CHECK_INT(w->parts[2].role, SK_ROLE_REAR_LEFT);
    CHECK_INT(w->parts[3].role, SK_ROLE_REAR_RIGHT);
    CHECK_STR(w->parts[3].ip, "");
    /* Einzelgerät */
    CHECK_INT(sk_coordinator(&topo, 0)->n_parts, 1);
}

TEST(stereo_pair)
{
    static const char PAIR[] =
        "<ZoneGroupState><ZoneGroups><ZoneGroup Coordinator=\"RINCON_A\" ID=\"RINCON_A:2\">"
        "<ZoneGroupMember UUID=\"RINCON_A\" Location=\"http://192.0.2.20:1400/xml/d.xml\" ZoneName=\"Flur\" "
        "ChannelMapSet=\"RINCON_A:LF,LF;RINCON_P:RF,RF\"/>"
        "<ZoneGroupMember UUID=\"RINCON_P\" Location=\"http://192.0.2.21:1400/xml/d.xml\" ZoneName=\"Flur\" "
        "Invisible=\"1\" ChannelMapSet=\"RINCON_A:LF,LF;RINCON_P:RF,RF\"/>"
        "</ZoneGroup></ZoneGroups></ZoneGroupState>";
    static sk_topology_t t;
    CHECK_INT(sk_parse_zone_group_state(PAIR, &t), 0);
    CHECK_INT(t.n_players, 1); /* Partner ist unsichtbar */
    const sk_player_t *f = sk_coordinator(&t, 0);
    CHECK_INT(f->n_parts, 2);
    CHECK_INT(f->parts[1].role, SK_ROLE_RIGHT);
    CHECK_STR(f->parts[1].ip, "192.0.2.21");
}

TEST(labels)
{
    char label[64];
    sk_group_label(&topo, 0, label, sizeof label);
    CHECK_STR(label, "Archiv");
    sk_group_label(&topo, 2, label, sizeof label);
    CHECK_STR(label, "Lounge + Diele");
    sk_group_label(&topo, 1, label, sizeof label);
    CHECK_STR(label, "Büro + 2");
    sk_group_label(&topo, 9, label, sizeof label);
    CHECK_STR(label, "");
}

TEST(find_group)
{
    CHECK_INT(sk_find_group(&topo, "RINCON_K"), 2);
    CHECK_INT(sk_find_group(&topo, "RINCON_G"), 1);
    CHECK_INT(sk_find_group(&topo, "RINCON_S"), -1); /* unsichtbarer Sub ist kein Raum */
}

TEST(rejects_garbage)
{
    CHECK(sk_parse_zone_group_state("<html>kein Sonos</html>", &topo) != 0);
    CHECK(sk_parse_zone_group_state(NULL, &topo) != 0);
    CHECK_INT(topo.n_groups, 0);
}

int main(void)
{
    printf("test_topology\n");
    RUN(parses_groups_sorted_by_coordinator);
    RUN(coordinator_first_then_alphabetical);
    RUN(player_details);
    RUN(parts);
    RUN(stereo_pair);
    RUN(labels);
    RUN(find_group);
    RUN(rejects_garbage);
    return TEST_RESULT();
}
