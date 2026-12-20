/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * main.c – SoKnob-PC-Simulator.
 *
 * Ersetzt die Hardware des Waveshare ESP32-P4 Knob:
 *   Display 466×466 (rund)  → SDL-Fenster mit schwarzer Maske außerhalb des Kreises
 *   Touch (CST9217)         → Maus (Klicken = Tippen, Ziehen = Wischen)
 *   Drehring (GPIO20/21)    → Mausrad oder Tasten + / –; Pfeiltasten = Wischen
 *
 * Alles andere (components/soknob_*) ist derselbe Code wie auf dem Gerät.
 */
#ifdef SOKNOB_SIM_PROF
#include "sim_prof.h" /* Mess-Build */
#endif
#include "lvgl.h"
#include "ui.h"
#include "sok_app.h"
#include "ui_theme.h"
#include "ui_script.h"
#include "sk_http.h"
#include "sk_sonos_task.h"
#include "sim_demo.h"
#include "sim_net.h"
#include "sim_tokens.h"

#include "src/libs/lodepng/lodepng.h" /* PNG-Kodierer, in LVGL enthalten */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Kreismaske: ein Ring aus dickem schwarzen Rand um den Displaykreis deckt die Ecken ab.
 * Nur im Simulator nötig – das echte AMOLED ist rund. */
static void create_round_mask(void)
{
    const int32_t t = 100; /* Randbreite: reicht bis in die Ecken (Diagonale 329 px vom Mittelpunkt) */
    lv_obj_t *mask = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(mask);
    lv_obj_set_size(mask, UI_D + 2 * t, UI_D + 2 * t);
    lv_obj_center(mask);
    lv_obj_set_style_radius(mask, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(mask, t, 0);
    lv_obj_set_style_border_color(mask, lv_color_make(22, 22, 25), 0); /* Tischfarbe DESK */
    lv_obj_set_style_border_opa(mask, LV_OPA_COVER, 0);
    lv_obj_set_clickable(mask, false);
}

/* Drehring-Ersatz: ein unsichtbares Objekt empfängt das Mausrad (im Bearbeiten-Modus kommen die
 * Rasten als LV_KEY_LEFT/RIGHT). Die Tastatur hat eine eigene Gruppe mit eigenem Empfänger. */
static void wheel_key_cb(lv_event_t *e)
{
    uint32_t key = lv_event_get_key(e);
    if (key == LV_KEY_RIGHT || key == LV_KEY_UP) ui_input_detent(+1);
    else if (key == LV_KEY_LEFT || key == LV_KEY_DOWN) ui_input_detent(-1);
}

/* Tastatur: Pfeile = Wischen, + / – = Drehring, Leertaste, M, V, R, Esc, Enter; P/H = Gehäuseknopf
 * kurz/halten */
static void keyboard_cb(lv_event_t *e)
{
    uint32_t key = lv_event_get_key(e);
    switch (key) {
    case LV_KEY_UP: ui_input_key(UI_KEY_UP); break;
    case LV_KEY_DOWN: ui_input_key(UI_KEY_DOWN); break;
    case LV_KEY_LEFT: ui_input_key(UI_KEY_LEFT); break;
    case LV_KEY_RIGHT: ui_input_key(UI_KEY_RIGHT); break;
    case LV_KEY_ENTER: ui_input_key(UI_KEY_ENTER); break;
    case LV_KEY_ESC: ui_input_key(UI_KEY_BACK); break;
    case ' ': ui_input_key(UI_KEY_PLAY); break;
    case 'm': case 'M': ui_input_key(UI_KEY_MUTE); break;
    case 'v': case 'V': ui_input_key(UI_KEY_VIEW); break;
    case 'r': case 'R': ui_input_key(UI_KEY_ROTATION); break;
    case 'p': case 'P': ui_input_button(UI_BTN_CLICK); break;  /* Gehäuseknopf kurz */
    case 'h': case 'H': ui_input_button(UI_BTN_HOLD); break;   /* halten */
    case '+': case '=': ui_input_detent(+1); break;
    case '-': ui_input_detent(-1); break;
    default: break;
    }
}

static lv_obj_t *receiver(lv_indev_t *indev, lv_event_cb_t cb)
{
    lv_group_t *group = lv_group_create();
    lv_obj_t *obj = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, 0, 0);
    lv_obj_add_event_cb(obj, cb, LV_EVENT_KEY, NULL);
    lv_group_add_obj(group, obj);
    lv_group_focus_obj(obj);
    lv_group_set_editing(group, true);
    lv_indev_set_group(indev, group);
    return obj;
}

static void create_ring_input(void)
{
    receiver(lv_sdl_mousewheel_create(), wheel_key_cb);
    receiver(lv_sdl_keyboard_create(), keyboard_cb);
}

/* Bildschirmfoto als PNG (für Tests und Doku): Screen-Inhalt, darüber die oberste Ebene (Akkusymbol,
 * Hinweise), dazu die Kreismaske wie auf dem Gerät. */
static bool save_screenshot(const char *path)
{
    lv_draw_buf_t *snap = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_ARGB8888);
    if (!snap) {
        fprintf(stderr, "Snapshot nicht möglich\n");
        return false;
    }
    uint32_t w = snap->header.w, h = snap->header.h;
    lv_draw_buf_t *top = lv_snapshot_take(lv_layer_top(), LV_COLOR_FORMAT_ARGB8888);
    if (top && (top->header.w != w || top->header.h != h)) { /* nur bei gleicher Größe überlagern */
        lv_draw_buf_destroy(top);
        top = NULL;
    }
    unsigned char *rgba = malloc((size_t)w * h * 4);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *row = snap->data + (size_t)y * snap->header.stride;
        for (uint32_t x = 0; x < w; x++) {
            const uint8_t *s = row + x * 4; /* LVGL: B, G, R, A */
            unsigned char *d = rgba + ((size_t)y * w + x) * 4;
            float dx = x + 0.5f - UI_R, dy = y + 0.5f - UI_R;
            bool inside = dx * dx + dy * dy <= (float)UI_R * UI_R;
            int c[3] = {s[2], s[1], s[0]};
            if (top) { /* oberste Ebene mit ihrer Deckkraft darüberlegen */
                const uint8_t *t = top->data + (size_t)y * top->header.stride + x * 4;
                for (int k = 0; k < 3; k++) c[k] = (t[2 - k] * t[3] + c[k] * (255 - t[3])) / 255;
            }
            d[0] = inside ? (unsigned char)c[0] : 22;
            d[1] = inside ? (unsigned char)c[1] : 22;
            d[2] = inside ? (unsigned char)c[2] : 25;
            d[3] = 255;
        }
    }
    unsigned char *png = NULL;
    size_t png_size = 0;
    unsigned err = lodepng_encode32(&png, &png_size, rgba, w, h);
    if (!err) {
        FILE *f = fopen(path, "wb");
        err = !f || fwrite(png, 1, png_size, f) != png_size;
        if (f) {
            fclose(f);
        }
    }
    free(png);
    free(rgba);
    lv_draw_buf_destroy(snap);
    if (top) lv_draw_buf_destroy(top);
    return err == 0;
}

static const char *s_shot_path;

static void shot_timer_cb(lv_timer_t *t)
{
    (void)t;
    bool ok = save_screenshot(s_shot_path);
    printf("Bildschirmfoto %s: %s\n", ok ? "gespeichert" : "fehlgeschlagen", s_shot_path);
    exit(ok ? 0 : 1);
}

/* Finger für Testabläufe: ein zweites Zeigegerät neben der Maus, gesteuert über press/move/release */
static lv_point_t s_finger;
static bool s_finger_down;

static void finger_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point = s_finger;
    data->state = s_finger_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* Testabläufe (--do) laufen über ui_script.c, gleich wie auf dem Gerät (SOKNOB_BENCH) */
static char *s_script;

static void script_finger(int x, int y, bool down)
{
    if (down) s_finger.x = x, s_finger.y = y;
    s_finger_down = down;
}

static void script_echo(const char *text)
{
    (void)text;
#ifdef SOKNOB_SIM_PROF
    sim_prof_trace_reset();
#endif
}

static void script_quit(void)
{
    exit(0);
}

/* Testhilfen der Kurzform: zeitversetzt drehen oder antippen */
static int s_detents;
static lv_point_t s_tap;
static bool s_has_tap;

static void detent_timer_cb(lv_timer_t *t)
{
    (void)t;
    ui_input_detent(s_detents);
}

static void tap_timer_cb(lv_timer_t *t)
{
    (void)t;
    ui_input_tap(s_tap.x, s_tap.y);
}

#ifdef SOKNOB_SIM_PROF
/* Mess-Build: jeden ungültig gemeldeten Bereich mitzählen */
static void prof_invalidate_cb(lv_event_t *e)
{
    const lv_area_t *a = lv_event_get_param(e);
    if (a) sim_prof_invalidated(a->x1, a->y1, a->x2, a->y2);
}
#endif

/* Uhr für die Bildzeit-Messung (ui_frames_attach) */
static uint64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static void usage(void)
{
    puts("SoKnob-Simulator – steuert das echte Sonos-System im Heimnetz\n"
         "  --ip IP                        Lautsprecher-IP, falls die Suche nichts findet\n"
         "  --room NAME                    diesen Raum zuerst steuern\n"
         "  --write                        Befehle wirklich senden (Lautstärke, Wiedergabe …)\n"
         "  --no-events                    keine Sonos-Events, nur jede Sekunde abfragen\n"
         "                                 Ohne diese Option wird nur gelesen.\n"
         "  --max-volume N                 nie lauter als N stellen (Standard 100)\n"
         "  --demo                         erfundene Räume, Titel und Cover (Bildschirmfotos für die Doku);\n"
         "                                 kein Sonos, --settings DATEI ergänzt die Demo-Einstellungen\n"
         "  --setup                        WLAN-Einrichtung durchspielen (gespielt, Seite unter\n"
         "                                 http://127.0.0.1:8080/)\n"
         "  --battery PROZENT              Akkubetrieb spielen (Akkusymbol oben, ab 10 % Warnung)\n"
         "Tests:\n"
         "  --shot DATEI.png [--after MS]  Bildschirmfoto speichern und beenden (Standard 1500 ms)\n"
         "  --detents N                    kurz vor dem Foto N Rasten drehen\n"
         "  --tap X,Y                      kurz vor dem Foto an X,Y tippen\n"
         "  --do \"SCHRITTE\"                 Ablauf: wait MS; tap X Y; long X Y; hold; turn N;\n"
         "                                 key up|down|left|right|enter|back|play|mute|view;\n"
         "                                 press X Y; move X Y; release; shot DATEI.png;\n"
         "                                 echo NAME (Bildzeiten des Abschnitts ausgeben); quit\n"
         "  --settings DATEI               Einstellungen (Standard ~/.config/soknob/settings.ini)\n"
         "  --smapi-tokens DATEI           Spotify-Anmeldung (Standard ~/.config/soknob/smapi_tokens.json;\n"
         "                                 dasselbe Format wie smapi_tokens.json des Emulators)");
}

/* --battery: Akkubetrieb ohne USB spielen (am Gerät liefert das sk_power.c) */
static int s_battery = -1;

static bool sim_battery(ui_battery_t *out)
{
    *out = (ui_battery_t){.present = true, .usb = false, .charging = false, .percent = s_battery};
    return true;
}

int main(int argc, char **argv)
{
    int shot_after = 1500;
    bool wifi_setup = false, demo = false;
    sk_sonos_config_t sonos = {0};
    const char *settings = NULL, *tokens = NULL;
    char settings_buf[512], tokens_buf[512], dir[480];
    sk_http_set_version(SOKNOB_VERSION); /* Kennung „SoKnob/<version>“ für alle Anfragen */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) {
            s_shot_path = argv[++i];
        } else if (!strcmp(argv[i], "--after") && i + 1 < argc) {
            shot_after = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--detents") && i + 1 < argc) {
            s_detents = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--tap") && i + 1 < argc) {
            int x, y;
            if (sscanf(argv[++i], "%d,%d", &x, &y) == 2) {
                s_tap = (lv_point_t){x, y};
                s_has_tap = true;
            }
        } else if (!strcmp(argv[i], "--do") && i + 1 < argc) {
            s_script = strdup(argv[++i]);
        } else if (!strcmp(argv[i], "--settings") && i + 1 < argc) {
            settings = argv[++i];
        } else if (!strcmp(argv[i], "--smapi-tokens") && i + 1 < argc) {
            tokens = argv[++i];
        } else if (!strcmp(argv[i], "--ip") && i + 1 < argc) {
            sonos.ip_hint = argv[++i];
        } else if (!strcmp(argv[i], "--room") && i + 1 < argc) {
            sonos.start_room = argv[++i];
        } else if (!strcmp(argv[i], "--max-volume") && i + 1 < argc) {
            sonos.max_volume = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--write")) {
            sonos.allow_write = true;
        } else if (!strcmp(argv[i], "--no-events")) {
            sonos.no_events = true;
        } else if (!strcmp(argv[i], "--battery") && i + 1 < argc) {
            s_battery = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--setup")) {
            wifi_setup = true;
        } else if (!strcmp(argv[i], "--demo")) {
            demo = true;
        } else {
            usage();
            return !strcmp(argv[i], "--help") ? 0 : 2;
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    /* --max-volume ist eine harte Obergrenze im Sonos-Kern; die Einstellung kann sie nur senken */
    printf("Schreibzugriff: %s\n", sonos.allow_write ? "AN – Befehle gehen an die Lautsprecher"
                                                     : "aus (nur lesen, Start mit --write zum Steuern)");
    { /* Standardordner ~/.config/soknob (bei Bedarf anlegen) */
        const char *home = getenv("HOME");
        snprintf(dir, sizeof dir, "%s/.config", home ? home : ".");
        mkdir(dir, 0755);
        strncat(dir, "/soknob", sizeof dir - strlen(dir) - 1);
        mkdir(dir, 0755);
    }
    if (!tokens) {
        snprintf(tokens_buf, sizeof tokens_buf, "%s/smapi_tokens.json", dir);
        tokens = tokens_buf;
    }
    if (demo) { /* erfundene Daten, kein Netz, keine echten Einstellungen (sim_demo.c) */
        printf("Demo-Modus: erfundene Räume und Titel, kein Sonos\n");
        sim_demo_settings_extra(settings); /* Zustand erst nach ui_init (sonst übersieht ihn die Oberfläche) */
    } else {
        sim_tokens_init(tokens); /* vor dem Start: der Spotify-Thread liest den Token */
        sk_sonos_start(&sonos);
        atexit(sk_sonos_stop); /* beim Schließen Event-Abos abmelden, statt sie auslaufen zu lassen */
        atexit(ui_save_settings_now); /* gebündelt gespeicherte Einstellungen nicht verlieren */
    }
    sim_net_start(SOKNOB_FONT_DIR, wifi_setup); /* WLAN nur gespielt (Einrichtung ausprobieren) */

    lv_init();

    lv_display_t *disp = lv_sdl_window_create(UI_D, UI_D);
#ifdef SOKNOB_SIM_PROF
    lv_display_add_event_cb(disp, prof_invalidate_cb, LV_EVENT_INVALIDATE_AREA, NULL);
#endif
    ui_frames_attach(disp, now_us); /* Bildzeiten je Abschnitt eines Ablaufs („echo“) */
    lv_sdl_window_set_title(disp, "SoKnob – Simulator");
    lv_sdl_mouse_create(); /* Maus = Touch */
    lv_indev_t *finger = lv_indev_create(); /* Finger der Testabläufe (--do press/move/release) */
    lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(finger, finger_read_cb);
    create_ring_input();

    if (!settings) { /* Standard: ~/.config/soknob/settings.ini */
        snprintf(settings_buf, sizeof settings_buf, "%s/settings.ini", dir);
        settings = settings_buf;
    }
    ui_config_t cfg = {.font_dir = SOKNOB_FONT_DIR, .settings_path = settings, .module = sok_module(), .product = "SoKnob"};
    if (demo) { /* nur lesen: Demo-Einstellungen, --settings DATEI ergänzt sie (z. B. design=0) */
        cfg.settings_path = NULL;
        cfg.settings_read = sim_demo_settings_read;
    }
    if (s_battery >= 0) cfg.battery = sim_battery;
    if (!ui_init(&cfg)) {
        fprintf(stderr, "Hinweis: Schriften nicht gefunden in %s\n", SOKNOB_FONT_DIR);
    }
    if (demo) sim_demo_start();
    create_round_mask();
    if (s_shot_path) {
        uint32_t before = shot_after > 900 ? (uint32_t)shot_after - 900 : 1;
        if (s_detents) lv_timer_set_repeat_count(lv_timer_create(detent_timer_cb, before, NULL), 1);
        if (s_has_tap) lv_timer_set_repeat_count(lv_timer_create(tap_timer_cb, before, NULL), 1);
        lv_timer_create(shot_timer_cb, (uint32_t)shot_after, NULL);
    }
    if (s_script) {
        const ui_script_hooks_t hooks = {.finger = script_finger, .shot = save_screenshot, .echo = script_echo,
                                         .quit = script_quit};
        ui_script_start(s_script, &hooks);
    }

    /* Hauptschleife: LVGL zeichnet, was sich geändert hat, und sagt, wann es wieder dran ist.
     * Auf dem ESP32-P4 übernimmt das esp_lvgl_port in einem eigenen Task. */
    while (1) {
        uint32_t idle_ms = lv_timer_handler();
        if (idle_ms == LV_NO_TIMER_READY) {
            idle_ms = LV_DEF_REFR_PERIOD;
        }
        usleep(idle_ms * 1000);
    }
    return 0;
}
