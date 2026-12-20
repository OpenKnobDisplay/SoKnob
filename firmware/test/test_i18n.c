/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * test_i18n.c – Sprachpakete aus lang/xx.po: Nachschlagen, Platzhalter und Vollständigkeit.
 *
 * Durchsucht die Quelltexte der Komponenten nach TR("…") und N_("…") und prüft, dass das englische
 * Paket (vom Projekt gepflegt) jeden Text übersetzt. Andere Sprachen dürfen lückenhaft sein (dort bleibt
 * Deutsch stehen); für alle gilt: Platzhalter (%d, %s …) gleich und in gleicher Reihenfolge.
 */
#include "sk_i18n.h"
#include "sk_test.h"

#include <dirent.h>
#include <stdbool.h>
#include <stdlib.h>

/* Folge der Umwandlungen eines printf-Formats, z. B. "%d Räume %s" → "ds" */
static void conversions(const char *fmt, char *out, size_t n)
{
    size_t k = 0;
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') continue;
        p++;
        while (*p && strchr("-+ #0123456789.lhz", *p)) p++;
        if (!*p) break;
        if (*p != '%' && k + 1 < n) out[k++] = *p;
    }
    out[k] = 0;
}

TEST(lookup)
{
    sk_i18n_set(SK_LANG_DE);
    const char *src = "Lautstärke";
    CHECK(TR(src) == src); /* Deutsch: Quelltext unverändert */
    sk_i18n_set_code("en");
    CHECK(sk_i18n_get() != SK_LANG_DE);
    CHECK_STR(sk_i18n_code(), "en");
    CHECK_STR(TR("Lautstärke"), "Volume");
    CHECK_STR(TR("Höchstlautstärke %d erreicht"), "Maximum volume %d reached");
    CHECK_STR(TR("gibt es nicht"), "gibt es nicht"); /* unbekannt → Quelltext */
    CHECK(TR(NULL) == NULL);
    sk_i18n_set(99); /* ungültig → Deutsch */
    CHECK(sk_i18n_get() == SK_LANG_DE);
    sk_i18n_set_code("xx");
    CHECK_STR(sk_i18n_code(), "de");
    CHECK_STR(sk_i18n_pack(SK_LANG_DE)->name, "Deutsch");
}

TEST(packs_consistent)
{
    CHECK(sk_i18n_count() >= 2);
    for (int l = 0; l < sk_i18n_count(); l++) {
        const sk_lang_pack_t *p = sk_i18n_pack(l);
        CHECK(p && p->code && p->name);
        for (int i = 0; p && i < p->count; i++) {
            char a[16], b[16];
            conversions(p->entries[i].src, a, sizeof a);
            conversions(p->entries[i].text, b, sizeof b);
            if (strcmp(a, b) != 0) fprintf(stderr, "Platzhalter weichen ab: \"%s\"\n", p->entries[i].src);
            CHECK(strcmp(a, b) == 0);
            for (int j = i + 1; j < p->count; j++) {
                if (!strcmp(p->entries[i].src, p->entries[j].src)) fprintf(stderr, "doppelt: \"%s\"\n", p->entries[i].src);
                CHECK(strcmp(p->entries[i].src, p->entries[j].src) != 0);
            }
        }
    }
}

static int in_pack(const sk_lang_pack_t *p, const char *s)
{
    for (int i = 0; i < p->count; i++) {
        if (!strcmp(p->entries[i].src, s)) return 1;
    }
    return 0;
}

/* Alle TR("…")/N_("…") einer Datei prüfen; liefert die Zahl gefundener Texte */
static int scan_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = 0;
    fclose(f);
    int found = 0;
    for (char *p = buf; (p = strstr(p, "(\"")) != NULL; p++) {
        bool tr = p >= buf + 2 && (!strncmp(p - 2, "TR", 2) || !strncmp(p - 2, "N_", 2));
        if (!tr || (p >= buf + 3 && (p[-3] == '_' || (p[-3] >= 'A' && p[-3] <= 'Z') || (p[-3] >= 'a' && p[-3] <= 'z'))))
            continue;
        char s[256];
        size_t k = 0;
        const char *q = p + 2;
        for (; *q && *q != '"' && k + 1 < sizeof s; q++) {
            if (*q == '\\' && q[1]) q++;
            s[k++] = *q;
        }
        s[k] = 0;
        found++;
        for (int l = 1; l < sk_i18n_count(); l++) {
            const sk_lang_pack_t *pk = sk_i18n_pack(l);
            if (strcmp(pk->code, "en") != 0) continue; /* nur Englisch muss vollständig sein */
            if (!in_pack(pk, s)) fprintf(stderr, "%s: \"%s\" fehlt in lang/%s.po\n", path, s, pk->code);
            CHECK(in_pack(pk, s));
        }
    }
    free(buf);
    return found;
}

TEST(sources_complete)
{
    static const char *const DIRS[] = {SOKNOB_COMPONENTS "/knobcore/ui", SOKNOB_COMPONENTS "/knobcore/setup",
                                       SOKNOB_COMPONENTS "/soknob_ui", SOKNOB_COMPONENTS "/soknob_sonos"};
    int total = 0;
    for (size_t d = 0; d < sizeof DIRS / sizeof DIRS[0]; d++) {
        DIR *dir = opendir(DIRS[d]);
        CHECK(dir != NULL);
        if (!dir) continue;
        struct dirent *e;
        while ((e = readdir(dir)) != NULL) {
            size_t len = strlen(e->d_name);
            if (len < 3 || strcmp(e->d_name + len - 2, ".c") != 0) continue;
            char path[512];
            snprintf(path, sizeof path, "%s/%s", DIRS[d], e->d_name);
            total += scan_file(path);
        }
        closedir(dir);
    }
    CHECK(total > 100); /* Suche hat wirklich etwas gefunden */
}

int main(void)
{
    RUN(lookup);
    RUN(packs_consistent);
    RUN(sources_complete);
    return TEST_RESULT();
}
