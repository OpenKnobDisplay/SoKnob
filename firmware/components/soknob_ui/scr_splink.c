/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_splink.c – Spotify verbinden (Einstellungen → Spotify antippen).
 *
 * Der Knob hat weder Tastatur noch Browser. Deshalb zeigt er den Anmeldelink von Spotify als
 * QR-Code; man scannt ihn mit dem Handy und meldet sich dort an. Der Spotify-Thread fragt währenddessen
 * alle 5 s nach (sk_spotify.h) und speichert den Token. Wischen bricht ab.
 *
 * Abweichung vom Emulator: Dort meldet man sich einmalig auf der Konsole an (`smapi.py link`).
 */
#include "ui_priv.h"

#include <stdio.h>
#include <string.h>

#define QR_SIZE 184
#define QR_PAD  12
#define QR_CY   (UI_R - 26)

static lv_obj_t *s_root, *s_card, *s_qr, *s_spinner, *s_code, *s_hint, *s_cancel;
static bool s_active, s_seen;
static char s_url[sizeof ui.sp.link_url];

void scr_splink_create(lv_obj_t *parent)
{
    s_root = ui_plain(parent);
    lv_obj_set_size(s_root, UI_D, UI_D);
    s_card = ui_plain(s_root); /* heller Grund mit Ruhezone, damit Kameras den Code sicher lesen */
    lv_obj_set_size(s_card, QR_SIZE + 2 * QR_PAD, QR_SIZE + 2 * QR_PAD);
    lv_obj_set_pos(s_card, UI_R - QR_SIZE / 2 - QR_PAD, QR_CY - QR_SIZE / 2 - QR_PAD);
    lv_obj_set_style_bg_color(s_card, UI_COL_WHITE, 0);
    lv_obj_set_style_bg_opa(s_card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_card, 18, 0);
#if LV_USE_QRCODE
    s_qr = lv_qrcode_create(s_card);
    lv_qrcode_set_size(s_qr, QR_SIZE);
    lv_qrcode_set_dark_color(s_qr, lv_color_black());
    lv_qrcode_set_light_color(s_qr, lv_color_white());
    lv_obj_set_pos(s_qr, QR_PAD, QR_PAD);
#endif
    s_spinner = ui_spinner_create(s_root, UI_R, QR_CY, 24);
    s_code = ui_label(s_root, 17, UI_FONT_SEMIBOLD, UI_COL_WHITE);
    ui_label_center(s_code, QR_CY + QR_SIZE / 2 + QR_PAD + 22, 30, false);
    s_hint = ui_label(s_root, 15, UI_FONT_REGULAR, UI_COL_GREY);
    ui_label_center(s_hint, QR_CY + QR_SIZE / 2 + QR_PAD + 48, 24, false);
    s_cancel = ui_label(s_root, 14, UI_FONT_REGULAR, UI_COL_DIM);
    ui_label_center(s_cancel, QR_CY + QR_SIZE / 2 + QR_PAD + 72, 30, false);
    lv_obj_set_hidden(s_root, true);
}

void scr_splink_hide(void)
{
    if (s_root) lv_obj_set_hidden(s_root, true);
}

bool scr_splink_active(void)
{
    return s_active;
}

void scr_spotify_link_open(void)
{
    s_active = true;
    s_seen = false;
    s_url[0] = 0;
    sk_spotify_link(true);
}

void scr_splink_cancel(void)
{
    if (!s_active) return;
    s_active = false;
    sk_spotify_link(false);
    scr_splink_hide();
}

/* Liefert false, wenn die Anmeldung vorbei ist (Erfolg oder Fehler): dann wieder die Einstellungen */
bool scr_splink_render(void)
{
    if (!s_active) return false;
    if (ui.sp.status == SK_SP_LINKED) {
        s_active = false;
        scr_splink_hide();
        ui_toast(TR("Spotify verbunden"));
        return false;
    }
    if (ui.sp.linking) s_seen = true;
    else if (s_seen) { /* abgelaufen oder Fehler (Hinweis kommt vom Spotify-Thread) */
        s_active = false;
        scr_splink_hide();
        return false;
    }
    scr_list_hide();
    scr_opts_hide();
    lv_obj_set_hidden(s_root, false);
    ui_header_set(ui_menu_header(), TR("Spotify verbinden"), NULL, 0, 0);
    bool ready = ui.sp.linking && ui.sp.link_url[0];
    lv_obj_set_hidden(s_card, !ready);
    lv_obj_set_hidden(s_spinner, ready);
    if (ready && strcmp(s_url, ui.sp.link_url) != 0) {
        snprintf(s_url, sizeof s_url, "%s", ui.sp.link_url);
#if LV_USE_QRCODE
        lv_qrcode_update(s_qr, s_url, (uint32_t)strlen(s_url));
#endif
    }
    char code[96];
    if (ready && ui.sp.link_code[0]) snprintf(code, sizeof code, TR("Code: %s"), ui.sp.link_code);
    else snprintf(code, sizeof code, "%s", ready ? "" : TR("Anmeldelink wird geholt …"));
    ui_text(s_code, code);
    ui_text(s_hint, TR("Mit dem Handy scannen, bei Spotify anmelden"));
    ui_text(s_cancel, TR("Wischen bricht ab"));
    return true;
}
