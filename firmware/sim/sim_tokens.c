/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sim_tokens.c – Token-Speicher für Spotify (SMAPI) im Simulator.
 *
 * Dasselbe Format wie smapi_tokens.json des Emulators, damit sich beide eine Anmeldung teilen können:
 *
 *   {"9#Sonos_…": {"authToken": "…", "privateKey": "…", "updatedAt": 1700000000}}
 *
 * Die Datei enthält Zugangsdaten: nie ausgeben, nie einchecken. Auf dem Gerät übernimmt der NVS
 * diese Aufgabe.
 */
#include "sim_tokens.h"

#include "sk_smapi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define MAX_ENTRIES 8

typedef struct {
    char key[100];
    char token[SK_SMAPI_TOKEN_LEN];
    char pkey[SK_SMAPI_TOKEN_LEN];
    long updated;
} entry_t;

static char s_path[512];

/* JSON-Zeichenkette ab dem öffnenden '"' lesen; liefert Zeiger hinter das schließende '"' */
static const char *read_str(const char *p, char *out, size_t len)
{
    size_t o = 0;
    if (*p != '"') return NULL;
    for (p++; *p && *p != '"'; p++) {
        char c = *p;
        if (c == '\\' && p[1]) {
            c = *++p;
            if (c == 'n') c = '\n';
            else if (c == 't') c = '\t';
            else if (c == 'u') { /* in Tokens nicht zu erwarten: übernehmen, wie es ist */
                c = '?';
                p += strlen(p) >= 5 ? 4 : 0;
            }
        }
        if (o + 1 < len) out[o++] = c;
    }
    out[o] = 0;
    return *p == '"' ? p + 1 : NULL;
}

static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == ',' || *p == ':') p++;
    return p;
}

static int load_all(entry_t *e, int max)
{
    FILE *f = fopen(s_path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = n > 0 && n < 1 << 20 ? malloc((size_t)n + 1) : NULL;
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return 0;
    }
    buf[n] = 0;
    fclose(f);
    int count = 0;
    const char *p = strchr(buf, '{');
    p = p ? skip_ws(p + 1) : NULL;
    while (p && *p == '"' && count < max) {
        entry_t *x = &e[count];
        memset(x, 0, sizeof *x);
        p = read_str(p, x->key, sizeof x->key);
        p = p ? skip_ws(p) : NULL;
        if (!p || *p != '{') break;
        p = skip_ws(p + 1);
        while (p && *p == '"') { /* Felder des Eintrags */
            char name[32];
            p = read_str(p, name, sizeof name);
            if (!p) break;
            p = skip_ws(p);
            if (*p == '"') {
                char *dst = !strcmp(name, "authToken") ? x->token : !strcmp(name, "privateKey") ? x->pkey : NULL;
                char dummy[64];
                p = dst ? read_str(p, dst, SK_SMAPI_TOKEN_LEN) : read_str(p, dummy, sizeof dummy);
            } else {
                char *end;
                long v = strtol(p, &end, 10);
                if (!strcmp(name, "updatedAt")) x->updated = v;
                p = end;
            }
            p = p ? skip_ws(p) : NULL;
        }
        if (!p || *p != '}') break;
        p = skip_ws(p + 1);
        count++;
    }
    free(buf);
    return count;
}

static void write_str(FILE *f, const char *s)
{
    fputc('"', f);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') fputc('\\', f);
        fputc(*s, f);
    }
    fputc('"', f);
}

static bool load(const char *key, char *token, size_t tl, char *pkey, size_t pl)
{
    entry_t *e = calloc(MAX_ENTRIES, sizeof *e);
    if (!e) return false;
    int n = load_all(e, MAX_ENTRIES);
    bool found = false;
    for (int i = 0; i < n && !found; i++) {
        if (strcmp(e[i].key, key) != 0 || !e[i].token[0]) continue;
        snprintf(token, tl, "%s", e[i].token);
        snprintf(pkey, pl, "%s", e[i].pkey);
        found = true;
    }
    free(e);
    return found;
}

static void save(const char *key, const char *token, const char *pkey)
{
    entry_t *e = calloc(MAX_ENTRIES, sizeof *e);
    if (!e) return;
    int n = load_all(e, MAX_ENTRIES), i = 0;
    while (i < n && strcmp(e[i].key, key) != 0) i++;
    if (i == n && n < MAX_ENTRIES) n++;
    if (i < n) {
        snprintf(e[i].key, sizeof e[i].key, "%s", key);
        snprintf(e[i].token, sizeof e[i].token, "%s", token);
        snprintf(e[i].pkey, sizeof e[i].pkey, "%s", pkey);
        e[i].updated = (long)time(NULL);
    }
    char tmp[sizeof s_path + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", s_path);
    FILE *f = fopen(tmp, "wb");
    if (f) {
        fputs("{\n", f);
        for (int k = 0; k < n; k++) {
            fputs("  ", f);
            write_str(f, e[k].key);
            fputs(": {\n    \"authToken\": ", f);
            write_str(f, e[k].token);
            fputs(",\n    \"privateKey\": ", f);
            write_str(f, e[k].pkey);
            fprintf(f, ",\n    \"updatedAt\": %ld\n  }%s\n", e[k].updated, k + 1 < n ? "," : "");
        }
        fputs("}\n", f);
        fclose(f);
        chmod(tmp, 0600); /* Zugangsdaten: nur für den eigenen Benutzer lesbar */
        rename(tmp, s_path);
    }
    free(e);
}

void sim_tokens_init(const char *path)
{
    snprintf(s_path, sizeof s_path, "%s", path);
    sk_smapi_set_store(load, save);
}
