/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/** Tests für die gezeichneten Lautsprecher (ui_devart.c). */
#include "sk_test.h"
#include "ui_devart.h"

#include <stdlib.h>

TEST(families)
{
    CHECK_INT(ui_dev_family("Sub Mini"), UI_DEV_SUBMINI);
    CHECK_INT(ui_dev_family("Sub"), UI_DEV_SUB);
    CHECK_INT(ui_dev_family("Beam"), UI_DEV_SOUNDBAR);
    CHECK_INT(ui_dev_family("Arc Ultra"), UI_DEV_ARC);
    CHECK_INT(ui_dev_family("Era 100"), UI_DEV_ERA);
    CHECK_INT(ui_dev_family("Era 300"), UI_DEV_LARGE);
    CHECK_INT(ui_dev_family("One SL"), UI_DEV_SPEAKER);
    CHECK_INT(ui_dev_family(""), UI_DEV_SPEAKER);
    CHECK_INT(ui_dev_family(NULL), UI_DEV_SPEAKER);
    CHECK_INT(ui_dev_color("White"), UI_DEV_WHITE);
    CHECK_INT(ui_dev_color("black"), UI_DEV_BLACK);
    CHECK_INT(ui_dev_color(""), UI_DEV_GREY);
}

static const uint8_t *px(const uint8_t *img, int size, int x, int y)
{
    return img + ((size_t)y * size + x) * 3;
}

TEST(white_speaker_is_bright_in_the_middle)
{
    enum { S = 60 };
    uint8_t *img = malloc(S * S * 3);
    ui_dev_part_t one = {0, UI_DEV_SPEAKER, UI_DEV_WHITE};
    CHECK_INT(ui_devart_render(&one, 1, S, img), 0);
    CHECK(px(img, S, S / 2, S * 6 / 10)[0] > 180); /* Gehäuse */
    CHECK(px(img, S, 2, S - 3)[0] < 40);           /* dunkler Hintergrund unten am Rand */
    free(img);
}

TEST(home_theater_places_sub_right)
{
    enum { S = 60 };
    uint8_t *a = malloc(S * S * 3), *b = malloc(S * S * 3);
    ui_dev_part_t bar[] = {{0, UI_DEV_SOUNDBAR, UI_DEV_BLACK}};
    ui_dev_part_t bar_sub[] = {{0, UI_DEV_SOUNDBAR, UI_DEV_BLACK}, {2, UI_DEV_SUB, UI_DEV_WHITE}};
    CHECK_INT(ui_devart_render(bar, 1, S, a), 0);
    CHECK_INT(ui_devart_render(bar_sub, 2, S, b), 0);
    CHECK(px(b, S, S * 75 / 100, S * 80 / 100)[0] > 150); /* weißer Sub vorne rechts (neben dem Schlitz) */
    CHECK(px(a, S, S * 75 / 100, S * 80 / 100)[0] < 80);
    ui_dev_part_t bad = {0, 99, 0};
    CHECK_INT(ui_devart_render(&bad, 1, S, a), -1);
    free(a);
    free(b);
}

int main(void)
{
    RUN(families);
    RUN(white_speaker_is_bright_in_the_middle);
    RUN(home_theater_places_sub_right);
    return TEST_RESULT();
}
