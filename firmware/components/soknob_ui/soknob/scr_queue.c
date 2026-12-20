/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * scr_queue.c – Warteschlange (screens/playqueue.py): Titelzeilen, Sprung zu einem Titel,
 * Mehr-Menü (jetzt spielen, entfernen). Geöffnet durch langes Drücken auf der Wiedergabe.
 */
#include "ui_priv.h"

#include <stdio.h>

static const sk_list_t *items(void)
{
    return &ui.lists[SK_LIST_QUEUE];
}

static int count(void)
{
    return ui.list_loaded[SK_LIST_QUEUE] ? items()->n : -1;
}

static const char *title_of(int i)
{
    return items()->items[i].title;
}

static const char *sub_of(int i, char *buf, size_t n)
{
    snprintf(buf, n, "%s", items()->items[i].subtitle);
    return buf;
}

static bool playing(int i)
{
    char cur[24];
    snprintf(cur, sizeof cur, "Q:0/%d", ui.st.track.number);
    return ui.st.from_queue && !strcmp(items()->items[i].id, cur);
}

void scr_queue_render(uint32_t now, float dt)
{
    ui_listview_t v = {
        .key = "queue", .count = count(), .title = TR("Warteschlange"), .empty = ui.st.from_queue ? TR("Warteschlange ist leer") : TR("Keine Warteschlange bei dieser Quelle"),
        .pages = 2, .page = 0, /* rechts daneben der Player */
        /* ohne Cover (.tile NULL): Viele Vorschaubilder kosten Bildrate und Speicher, das Gerät flackerte */
        .title_of = title_of, .sub_of = sub_of, .playing = playing, .footer = TR("↓ Zurück"),
    };
    scr_list_rows(&v, now, dt);
}

void scr_queue_enter(void)
{
    ui_send(SK_CMD_LOAD_QUEUE, 0, 0, NULL);
    int n = ui.st.track.number - 1;
    ui_list_jump(ui_list("queue", 0), n < 0 ? 0 : n);
}

void scr_queue_open(void)
{
    if (!ui.st.from_queue) {
        ui_toast(TR("Keine Warteschlange bei dieser Quelle"));
        return;
    }
    ui_nav_go(SCR_QUEUE, 1);
}

static void jump(int index)
{
    ui_send(SK_CMD_QUEUE_JUMP, index + 1, 0, NULL);
    if (index < items()->n) {
        char t[200];
        snprintf(t, sizeof t, TR("Spielt: %s"), items()->items[index].title);
        ui_toast(t);
    }
    ui_nav_go(SCR_NOW, 0);
}

void scr_queue_turn(int n)
{
    if (count() > 0) ui_list_move(ui_list("queue", count()), count(), n);
}

void scr_queue_tap(int hit)
{
    int n = count();
    if (n <= 0) return;
    ui_list_t *l = ui_list("queue", n);
    if (hit == HIT_LEFT && l->sel > 0) l->sel--;
    else if (hit == HIT_RIGHT && l->sel < n - 1) l->sel++;
    else if (hit == HIT_SELECT) {
        if (playing(l->sel)) ui_nav_go(SCR_NOW, 0); /* laufender Titel: nur zurück, nicht neu starten */
        else jump(l->sel);
    }
}

static void act_jump(int i)
{
    jump(i);
}

static void act_remove(int i)
{
    ui_send(SK_CMD_QUEUE_REMOVE, i + 1, 0, NULL);
}

bool scr_queue_long_press(int hit)
{
    int n = count();
    if (n <= 0) return false;
    ui_list_t *l = ui_list("queue", n);
    int i = l->sel + (hit == HIT_LEFT ? -1 : hit == HIT_RIGHT ? 1 : 0);
    if (i < 0 || i >= n) return false;
    l->sel = i;
    static const char *const LABELS[] = {N_("Jetzt spielen"), N_("Aus Warteschlange entfernen")};
    const ui_action_fn fns[] = {act_jump, act_remove};
    const int args[] = {i, i};
    const sk_item_t *it = &items()->items[i];
    scr_actions_open(it->title, it->subtitle, it->art_url, LABELS, fns, args, 2);
    return true;
}
