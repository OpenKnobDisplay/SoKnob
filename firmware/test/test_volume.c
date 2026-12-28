/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für die Gruppenlautstärke (sk_volume.c). */
#include "sk_test.h"
#include "sk_volume.h"

static sk_volume_turn_t t;

TEST(total_is_the_average)
{
    CHECK_INT(sk_volume_average((int[]){5, 5}, 2), 5);
    CHECK_INT(sk_volume_average((int[]){10, 20, -1}, 3), 15); /* unbekannter Raum zählt nicht */
    CHECK_INT(sk_volume_average((int[]){-1, -1}, 2), -1);
}

TEST(equal_rooms_follow_the_total)
{
    CHECK(sk_volume_begin(&t, (int[]){5, 5}, 2));
    CHECK_INT(sk_volume_turn(&t, -3, 100), 2);
    CHECK_INT(t.want[0], 2);
    CHECK_INT(t.want[1], 2);
    CHECK_INT(sk_volume_turn(&t, 3, 100), 5);
    CHECK_INT(t.want[0], 5);
}

TEST(rooms_keep_their_ratio)
{
    CHECK(sk_volume_begin(&t, (int[]){10, 30}, 2));
    CHECK_INT(sk_volume_turn(&t, 10, 100), 30);
    CHECK_INT(t.want[0], 15);
    CHECK_INT(t.want[1], 45);
    /* ganz leise und zurück: Das Verhältnis vom Drehbeginn bleibt */
    CHECK_INT(sk_volume_turn(&t, -50, 100), 0);
    CHECK_INT(t.want[1], 0);
    CHECK_INT(sk_volume_turn(&t, 20, 100), 20);
    CHECK_INT(t.want[0], 10);
    CHECK_INT(t.want[1], 30);
}

TEST(silent_and_missing_rooms)
{
    CHECK(sk_volume_begin(&t, (int[]){0, 10, -1}, 3));
    CHECK_INT(sk_volume_turn(&t, 5, 100), 10);
    CHECK_INT(t.want[0], 0); /* auf 0 bleibt auf 0 */
    CHECK_INT(t.want[1], 20);
    CHECK_INT(t.want[2], -1);
    CHECK(sk_volume_begin(&t, (int[]){0, 0}, 2)); /* alle auf 0: gemeinsam lauter */
    CHECK_INT(sk_volume_turn(&t, 4, 100), 4);
    CHECK_INT(t.want[0], 4);
    CHECK(!sk_volume_begin(&t, (int[]){-1, -1}, 2));
    CHECK_INT(sk_volume_turn(&t, 4, 100), -1);
}

TEST(loudest_room_stops_at_the_limit)
{
    CHECK(sk_volume_begin(&t, (int[]){20, 40}, 2));
    CHECK_INT(sk_volume_turn(&t, 50, 50), 38); /* 25 und 50 */
    CHECK_INT(t.want[0], 25);
    CHECK_INT(t.want[1], 50);
}

int main(void)
{
    RUN(total_is_the_average);
    RUN(equal_rooms_follow_the_total);
    RUN(rooms_keep_their_ratio);
    RUN(silent_and_missing_rooms);
    RUN(loudest_room_stops_at_the_limit);
    return TEST_RESULT();
}
