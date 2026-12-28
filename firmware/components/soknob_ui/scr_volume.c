/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_volume.c – Lautstärkeanzeige beim Drehen (render_volume_hud in screens/volume.py).
 *
 * Bogen von ca. 7 Uhr (0) über 12 Uhr bis ca. 5 Uhr (100), Zeigerspitze am Bogenende, darüber eine
 * rollende Zahlenskala: Die eingestellte Zahl steht groß oben, die Nachbarn kleiner und blasser
 * daneben auf einem großen Kreis. Der angezeigte Wert folgt dem Ziel über eine gedämpfte Feder
 * (SPRING_DIAL), dadurch gleiten die Zahlen an ihren Platz und federn am Anschlag kurz über.
 *
 * In einer Gruppe wählt Tippen bei sichtbarer Anzeige, was der Ring verstellt: „Alle Räume“ (Gruppe,
 * proportional im Sonos-Kern) oder reihum einen einzelnen Raum (_cycle_hud_target im Emulator).
 *
 * Auf dem Gerät: lv_arc plus vier Labels mit transform_scale; die Feder ist eine Zeile Rechnung.
 */
#include "sk_volume.h"
#include "ui_priv.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Werte aus screens/common.py */
#define DIAL_CY   (UI_R - 70) /* Mitte der aktuellen Zahl */
#define DIAL_R    400         /* großer Kreis, Mittelpunkt weit unter dem Display */
#define DIAL_SPAN 1           /* sichtbare Nachbarn je Seite */
#define NB_FADE   0.5f        /* darüber hinaus blendet eine Zahl über diesen Abstand aus */
#define DIAL_FONT 84
#define ARC_START 120
#define ARC_SPAN  300
#define SPRING_OMEGA 30.0f /* SPRING_DIAL: Eigenfrequenz (rad/s) */
#define SPRING_ZETA  0.78f /* Dämpfung < 1: leichtes Überschwingen */
#define BUMP_KICK    18.0f /* Schwung am Anschlag */
#define N_NUMS 4
#define WIN_W    340 /* Fenster der Zahlen = Glasscheibe: nichts ragt heraus */
#define WIN_H    124
#define WIN_R    54
#define NUM_GAP  16  /* Mindestabstand zwischen gewählter Zahl und Nachbar */
#define EDGE_FADE 28 /* Nachbarn blenden am Fensterrand über so viele Pixel aus */
#define SMALL    0.44f /* Größe der Nachbarn relativ zur gewählten Zahl */
#define GROUP_MS 3500  /* HUD_GROUP_SEC: so lange bleibt die Anzeige nach der Raumwahl */

static ui_glass_t s_disc; /* Glas: Scheibe hinter der Zahl */
static lv_obj_t *s_bg; /* Glas: Menühintergrund statt abgedunkelter Wiedergabe */
static lv_obj_t *s_win; /* schneidet die Zahlen auf die Scheibe zu */
static lv_obj_t *s_root, *s_arc, *s_nums[N_NUMS], *s_pill, *s_name, *s_sub, *s_mode;
static float s_pos = -1, s_vel; /* Feder: angezeigter Wert und Geschwindigkeit */
static uint32_t s_until;        /* Anzeige bis */
static bool s_visible;
static int32_t s_num_h;         /* Zeilenhöhe der großen Zahl */
static lv_color_t s_accent;

/* Ziel des Drehrings: leer = ganze Gruppe, sonst ein Raum der Gruppe */
static char s_target[SK_UUID_LEN];
/* lokal angezeigte Werte einzelner Räume beim Drehen (member_ui im Emulator) */
static struct {
    char uuid[SK_UUID_LEN];
    int v;
} s_member_ui[SK_MAX_MEMBERS];
static sk_volume_turn_t s_turn; /* laufende Drehung am Gesamtwert */
static bool s_turning;

static void opa_cb(void *obj, int32_t v)
{
    lv_obj_set_style_opa(obj, (lv_opa_t)v, 0);
}

static void hidden_cb(lv_anim_t *a)
{
    lv_obj_set_hidden(a->var, true);
}

static void fade(bool in)
{
    s_visible = in;
    lv_anim_delete(s_root, opa_cb);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_root);
    lv_anim_set_exec_cb(&a, opa_cb);
    lv_anim_set_values(&a, lv_obj_get_style_opa(s_root, 0), in ? LV_OPA_COVER : LV_OPA_TRANSP);
    lv_anim_set_duration(&a, UI_DUR_SHORT);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (!in) lv_anim_set_completed_cb(&a, hidden_cb);
    lv_obj_set_hidden(s_root, false);
    lv_anim_start(&a);
}

static lv_obj_t *line(int size, ui_font_weight_t w, lv_color_t c, int32_t y, int32_t margin)
{
    lv_obj_t *l = lv_label_create(s_root);
    lv_obj_set_style_text_font(l, ui_font(size, w), 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    int32_t wdt = ui_chord_width(y + size, margin);
    lv_obj_set_width(l, wdt);
    lv_obj_set_pos(l, UI_R - wdt / 2, y);
    return l;
}

void scr_volume_create(lv_obj_t *parent)
{
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, UI_D, UI_D);
    lv_obj_set_clickable(s_root, false);
    lv_obj_set_scrollable(s_root, false);
    lv_obj_set_style_bg_color(s_root, UI_COL_BLACK, 0);
    lv_obj_set_style_bg_opa(s_root, (lv_opa_t)(255 * 9 / 10), 0); /* Wiedergabe scheint leicht durch */
    s_bg = lv_image_create(s_root);
    lv_obj_set_clickable(s_bg, false);
    lv_obj_set_hidden(s_bg, true);
    ui_glass_create(&s_disc, s_root);

    s_arc = lv_arc_create(s_root);
    lv_obj_set_size(s_arc, UI_D - 28, UI_D - 28);
    lv_obj_center(s_arc);
    lv_obj_set_clickable(s_arc, false);
    lv_arc_set_rotation(s_arc, ARC_START);
    lv_arc_set_bg_angles(s_arc, 0, ARC_SPAN);
    lv_arc_set_range(s_arc, 0, 1000);
    lv_obj_set_style_arc_width(s_arc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_arc, UI_COL_TRACK, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc, UI_COL_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_arc, UI_COL_WHITE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s_arc, 5, LV_PART_KNOB); /* Zeigerspitze 18 px */

    s_num_h = lv_font_get_line_height(ui_font(DIAL_FONT, UI_FONT_BOLD));
    s_win = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_win);
    lv_obj_set_size(s_win, WIN_W, WIN_H);
    lv_obj_set_pos(s_win, UI_R - WIN_W / 2, DIAL_CY - WIN_H / 2);
    lv_obj_set_clickable(s_win, false);
    lv_obj_set_scrollable(s_win, false);
    for (int i = 0; i < N_NUMS; i++) {
        lv_obj_t *l = lv_label_create(s_win);
        lv_obj_set_size(l, 200, s_num_h);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_transform_pivot_x(l, 100, 0);
        lv_obj_set_style_transform_pivot_y(l, s_num_h / 2, 0);
        s_nums[i] = l;
    }
    s_pill = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_pill);
    lv_obj_set_size(s_pill, 44, 8);
    lv_obj_set_pos(s_pill, UI_R - 22, DIAL_CY + 46);
    lv_obj_set_style_radius(s_pill, 4, 0);
    lv_obj_set_style_bg_opa(s_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_pill, UI_COL_ACCENT, 0);

    s_name = line(22, UI_FONT_SEMIBOLD, UI_COL_WHITE, UI_R + 42, 42);
    s_sub = line(15, UI_FONT_REGULAR, UI_COL_GREY, UI_R + 76, 56);
    s_mode = line(13, UI_FONT_REGULAR, UI_COL_DIM, UI_D - 86, 42);

    lv_obj_set_style_opa(s_root, LV_OPA_TRANSP, 0);
    lv_obj_set_hidden(s_root, true);
}

void scr_volume_set_accent(lv_color_t c)
{
    s_accent = c;
    lv_obj_set_style_arc_color(s_arc, c, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_pill, c, 0);
}

static void design(void);

static bool is_group(void)
{
    return ui.st.group >= 0 && ui.st.topo.groups[ui.st.group].n_members > 1;
}

/* Index des Raums in der aktuellen Gruppe, -1 = nicht (mehr) darin */
static int member_index(const char *uuid)
{
    if (ui.st.group < 0 || !uuid[0]) return -1;
    const sk_group_t *g = &ui.st.topo.groups[ui.st.group];
    for (int i = 0; i < g->n_members; i++) {
        if (!strcmp(ui.st.topo.players[g->members[i]].uuid, uuid)) return i;
    }
    return -1;
}

/* Kurz nach dem Drehen gelten die lokalen Werte (Räume und Gesamtwert immer zusammen), sonst die gemeldeten */
static bool holding(void)
{
    return ui.volume_ui >= 0 && lv_tick_elaps(ui.last_turn_ms) < UI_VOLUME_HOLD_MS;
}

/* Lautstärke eines Raums der Gruppe: kurz nach dem Drehen der lokale Wert, sonst der von Sonos */
static int member_volume(int i)
{
    const sk_group_t *g = &ui.st.topo.groups[ui.st.group];
    const char *uuid = ui.st.topo.players[g->members[i]].uuid;
    if (holding()) {
        for (int k = 0; k < SK_MAX_MEMBERS; k++) {
            if (s_member_ui[k].uuid[0] && !strcmp(s_member_ui[k].uuid, uuid)) return s_member_ui[k].v;
        }
    }
    return ui.st.member_volumes[i];
}

static void set_member_ui(const char *uuid, int v)
{
    int free_i = 0;
    for (int k = 0; k < SK_MAX_MEMBERS; k++) {
        if (!strcmp(s_member_ui[k].uuid, uuid)) {
            s_member_ui[k].v = v;
            return;
        }
        if (!s_member_ui[k].uuid[0]) free_i = k;
    }
    snprintf(s_member_ui[free_i].uuid, sizeof s_member_ui[free_i].uuid, "%s", uuid);
    s_member_ui[free_i].v = v;
}

/* Alle Räume der Gruppe, wie sie gerade angezeigt werden */
static int shown_rooms(int *rooms)
{
    const int n = ui.st.topo.groups[ui.st.group].n_members;
    for (int i = 0; i < n; i++) rooms[i] = member_volume(i);
    return n;
}

static void show_rooms(const int *rooms, int n)
{
    const sk_group_t *g = &ui.st.topo.groups[ui.st.group];
    memset(s_member_ui, 0, sizeof s_member_ui); /* keine Werte einer früheren Drehung */
    for (int i = 0; i < n; i++) {
        if (rooms[i] >= 0) set_member_ui(ui.st.topo.players[g->members[i]].uuid, rooms[i]);
    }
}

/* angezeigter Wert: gewählter Raum oder Gruppe */
static int hud_volume(void)
{
    int i = member_index(s_target);
    return i >= 0 ? member_volume(i) : ui_display_volume();
}

/* Texte unter der Skala: Raumname bzw. Einzelwerte der Gruppe */
static void update_texts(void)
{
    const sk_sonos_state_t *st = &ui.st;
    bool group = is_group();
    int ti = member_index(s_target);
    if (ti >= 0) {
        const sk_group_t *g = &st->topo.groups[st->group];
        ui_text(s_name, st->topo.players[g->members[ti]].name);
    } else {
        ui_text(s_name, st->muted ? TR("Stumm") : group ? TR("Alle Räume") : TR("Lautstärke"));
    }
    ui_color(s_name, ti >= 0 ? s_accent : UI_COL_WHITE);
    char sub[160] = "";
    if (group) {
        const sk_group_t *g = &st->topo.groups[st->group];
        for (int i = 0; i < g->n_members; i++) {
            char part[64];
            int v = member_volume(i);
            if (v >= 0) snprintf(part, sizeof part, "%s%s %d", i ? "  ·  " : "", st->topo.players[g->members[i]].name, v);
            else snprintf(part, sizeof part, "%s%s –", i ? "  ·  " : "", st->topo.players[g->members[i]].name);
            strncat(sub, part, sizeof sub - strlen(sub) - 1);
        }
    } else if (st->group >= 0) {
        sk_group_label(&st->topo, st->group, sub, sizeof sub);
    }
    ui_text(s_sub, sub);
    static const char *const MODES[] = {N_("Normal"), N_("Dynamisch"), N_("Boost")}; /* wie ui_cfg.rotation_mode */
    ui_text(s_mode, group ? TR("Tippen: Raum wählen") : st->muted ? TR("Tippen: Ton an") : TR(MODES[(unsigned)ui_cfg.rotation_mode % 3]));
}

bool scr_volume_visible(void)
{
    return s_visible;
}

/* Stumm schalten oder aufheben: sofort zeigen, der Task meldet danach den echten Stand */
static void set_mute(bool on)
{
    ui.st.muted = on;
    ui_send(SK_CMD_MUTE, on ? 1 : -1, 0, NULL);
}

/* Drehring auf der Wiedergabe: Gruppe oder gewählter Raum (_turn_volume im Emulator) */
void scr_volume_turn(int n, uint32_t dt_ms)
{
    int max = sk_sonos_max_volume(), step = n * ui_accel(dt_ms);
    int ti = member_index(s_target);
    if (ti >= 0) {
        int base = member_volume(ti);
        if (base < 0) return;
        int v = base + step;
        v = v < 0 ? 0 : v > max ? max : v;
        int rooms[SK_MAX_MEMBERS], cnt = shown_rooms(rooms);
        rooms[ti] = v;
        show_rooms(rooms, cnt);
        ui.volume_ui = sk_volume_average(rooms, cnt); /* Gesamtwert zieht gleich mit */
        s_turning = false;                            /* neues Verhältnis der Räume */
        ui.last_turn_ms = lv_tick_get();
        if (v != base) ui_send(SK_CMD_MEMBER_VOLUME, v - base, 0, s_target);
        scr_volume_turned(n, v != base);
        return;
    }
    int base = ui_display_volume();
    if (base < 0) return;
    int v = base + step;
    v = v < 0 ? 0 : v > max ? max : v;
    bool changed = v != base;
    if (is_group()) { /* Räume im Verhältnis mitziehen, dieselbe Rechnung wie beim Senden */
        int rooms[SK_MAX_MEMBERS], cnt = shown_rooms(rooms);
        if (!s_turning || !holding()) s_turning = sk_volume_begin(&s_turn, rooms, cnt);
        if (s_turning) {
            const float before = s_turn.target;
            v = sk_volume_turn(&s_turn, step, max);
            changed = s_turn.target != before;
            show_rooms(s_turn.want, cnt);
        }
    }
    ui.volume_ui = v;
    ui.last_turn_ms = lv_tick_get();
    if (changed) ui_send(SK_CMD_VOLUME, is_group() ? step : v - base, 0, NULL);
    if (n > 0 && ui.st.muted) set_mute(false); /* lauter drehen hebt „Stumm“ auf, auch am Anschlag */
    scr_volume_turned(n, changed);
}

/* Tippen bei sichtbarer Anzeige. Gruppe: nächstes Ziel (Alle → Raum 1 → Raum 2 …), einzelner Raum: stumm bzw.
 * Ton an */
bool scr_volume_tap(void)
{
    if (!s_visible) return false;
    if (!is_group()) {
        if (ui.st.volume < 0) return false;
        set_mute(!ui.st.muted);
        s_until = lv_tick_get() + GROUP_MS;
        update_texts();
        return true;
    }
    const sk_group_t *g = &ui.st.topo.groups[ui.st.group];
    int i = member_index(s_target) + 1; /* -1 (alle) → 0 */
    if (i >= g->n_members) s_target[0] = 0;
    else snprintf(s_target, sizeof s_target, "%s", ui.st.topo.players[g->members[i]].uuid);
    s_pos = (float)hud_volume(); /* neue Zahl ohne Rollen */
    s_vel = 0;
    s_until = lv_tick_get() + GROUP_MS;
    update_texts();
    return true;
}

void scr_volume_turned(int step, bool changed)
{
    int v = hud_volume();
    if (v < 0) return;
    if (s_pos < 0 || !s_visible) {
        s_pos = (float)v; /* beim Einblenden ohne Rollen beginnen */
        s_vel = 0;
    }
    if (!changed) s_vel += BUMP_KICK * (step > 0 ? 1.0f : -1.0f); /* Anschlag: kurz überfedern */
    update_texts();
    uint32_t until = lv_tick_get() + UI_HUD_MS;
    if (!s_visible || (int32_t)(until - s_until) > 0) s_until = until; /* Raumwahl-Zeit nicht kürzen */
    if (!s_visible) fade(true);
    design();
}

/* Klassisch oder Glas (beim Einblenden und bei jeder Raste; kostet nur, wenn sich etwas ändert) */
static void design(void)
{
    bool glass = ui_glass_backdrop_img(s_bg);
    lv_opa_t bg = glass ? LV_OPA_TRANSP : (lv_opa_t)(255 * 9 / 10);
    if (lv_obj_get_style_bg_opa(s_root, 0) != bg) lv_obj_set_style_bg_opa(s_root, bg, 0);
    lv_color_t track = glass ? ui_mix(UI_COL_WHITE, ui_glass_tone(), 0.16f) : UI_COL_TRACK;
    if (!lv_color_eq(lv_obj_get_style_arc_color(s_arc, LV_PART_MAIN), track))
        lv_obj_set_style_arc_color(s_arc, track, LV_PART_MAIN);
    ui_color(s_mode, ui_dim());
    if (glass) {
        ui_glass_style_t st;
        ui_glass_style(&st, UI_GLASS_VOLUME_DARK, UI_COL_BLACK, 0);
        ui_glass_place(&s_disc, UI_R - WIN_W / 2, DIAL_CY - WIN_H / 2, WIN_W, WIN_H, WIN_R, &st, 1);
    } else {
        ui_glass_hide(&s_disc);
    }
}

/* Breite einer Zahl in Schriftgröße DIAL_FONT (fett = gewählt) */
static float num_w(int n, bool bold)
{
    char t[8];
    snprintf(t, sizeof t, "%d", n);
    lv_point_t sz;
    lv_text_get_size(&sz, t, ui_font(DIAL_FONT, bold ? UI_FONT_BOLD : UI_FONT_REGULAR), 0, 0, LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    return (float)sz.x;
}

/* Abstand der Mitten von n und n+1: so groß, dass sich beide nie berühren, egal welche gerade groß ist */
static float spacing(int n)
{
    float a = num_w(n, true) / 2 + num_w(n + 1, false) * SMALL / 2;
    float b = num_w(n, false) * SMALL / 2 + num_w(n + 1, true) / 2;
    return fmaxf(a, b) + NUM_GAP;
}

/* Skala an Position pos zeichnen: Zahlen auf einem flachen Bogen, Abstand nach ihrer Breite, alles
 * innerhalb der Scheibe (s_win schneidet ab, am Rand blenden die Nachbarn vorher aus) */
static void layout(float pos, bool muted)
{
    lv_arc_set_value(s_arc, (int32_t)(fmaxf(0, fminf(100, pos)) * 10));
    int i0 = (int)floorf(pos);
    float f = pos - (float)i0, off[N_NUMS];
    off[1] = -f * spacing(i0);
    off[2] = (1 - f) * spacing(i0);
    off[0] = off[1] - spacing(i0 - 1);
    off[3] = off[2] + spacing(i0 + 1);
    for (int i = 0; i < N_NUMS; i++) {
        lv_obj_t *l = s_nums[i];
        int n = i0 - 1 + i;
        float dist = fabsf((float)n - pos);
        /* je Seite DIAL_SPAN Nachbarn; beim Drehen blendet der abgehende zwischen DIAL_SPAN und
         * DIAL_SPAN + NB_FADE aus (im Stand sind genau die Nachbarn zu sehen) */
        if (n < 0 || n > 100 || dist >= DIAL_SPAN + NB_FADE) {
            lv_obj_set_hidden(l, true);
            continue;
        }
        float t = fminf(dist, 1.0f), far = fmaxf(0.0f, dist - 1.0f);
        float scale = fmaxf(0.15f, 1 - (1 - SMALL) * t - 0.1f * far);
        bool near = t < 0.5f;
        float alpha = fmaxf(0.0f, 1 - 0.5f * t - 0.22f * far);
        if (dist > DIAL_SPAN) alpha *= (DIAL_SPAN + NB_FADE - dist) / NB_FADE;
        float dx = off[i], half_w = num_w(n, near) * scale / 2;
        /* am Fensterrand ausblenden, bevor die Zahl angeschnitten wird */
        float over = fabsf(dx) + half_w - (WIN_W / 2.0f - 10);
        alpha *= fmaxf(0.0f, fminf(1.0f, 1 - over / EDGE_FADE));
        if (alpha <= 0.02f) {
            lv_obj_set_hidden(l, true);
            continue;
        }
        float drop = DIAL_R - sqrtf(fmaxf(0, DIAL_R * DIAL_R - dx * dx)); /* flacher Bogen */
        lv_obj_set_hidden(l, false);
        /* Nur Geändertes setzen: layout() läuft in jedem Takt, solange die Anzeige sichtbar ist. Jeder
         * Setzer macht das Objekt ungültig; ungeprüft wurden die Zahlen (je eine Transform-Ebene) in
         * jedem Bild neu gezeichnet, auch wenn die Feder längst stand – Zeit, die dem Drehring fehlte. */
        char num[8];
        snprintf(num, sizeof num, "%d", n);
        ui_text(l, num);
        ui_style_ptr(l, LV_STYLE_TEXT_FONT, ui_font(DIAL_FONT, near ? UI_FONT_BOLD : UI_FONT_REGULAR), 0);
        ui_color(l, near ? (muted ? UI_COL_GREY : UI_COL_WHITE) : UI_COL_LIGHT);
        ui_style_num(l, LV_STYLE_TEXT_OPA, (lv_opa_t)(alpha * 255), 0);
        /* Stufen von 1/64: darunter sieht man keinen Unterschied, die ausschwingende Feder zeichnet nicht ewig */
        int32_t sc = (int32_t)lroundf(scale * 64) * 4;
        ui_style_num(l, LV_STYLE_TRANSFORM_SCALE_X, sc, 0);
        ui_style_num(l, LV_STYLE_TRANSFORM_SCALE_Y, sc, 0);
        lv_obj_set_pos(l, (int32_t)lroundf(WIN_W / 2.0f + dx) - 100, (int32_t)lroundf(WIN_H / 2.0f + drop) - s_num_h / 2);
    }
}

void scr_volume_tick(uint32_t now, float dt)
{
    if (!s_visible) return;
    if ((int32_t)(now - s_until) > 0) {
        fade(false);
        s_target[0] = 0; /* nächstes Mal wieder die ganze Gruppe */
        return;
    }
    if (s_target[0] && member_index(s_target) < 0) s_target[0] = 0; /* Raum hat die Gruppe verlassen */
    if (is_group()) update_texts(); /* Einzelwerte kommen mit Verzögerung von Sonos */
    int target = hud_volume();
    if (target < 0) return;
    /* gedämpfte Feder in Teilschritten ≤ 1/120 s (spring_step im Emulator) */
    int n = (int)ceilf(dt * 120.0f);
    if (n < 1) n = 1;
    float h = dt / (float)n;
    for (int i = 0; i < n; i++) {
        s_vel += (SPRING_OMEGA * SPRING_OMEGA * ((float)target - s_pos) - 2 * SPRING_ZETA * SPRING_OMEGA * s_vel) * h;
        s_pos += s_vel * h;
    }
    /* Angekommen: einrasten. Sonst schwingt die Feder unsichtbar aus und der Ring zeichnet noch ~1 s jedes Bild neu */
    if (fabsf((float)target - s_pos) < 0.04f && fabsf(s_vel) < 0.6f) {
        s_pos = (float)target;
        s_vel = 0;
    }
    layout(s_pos, ui.st.muted && !s_target[0]);
}
