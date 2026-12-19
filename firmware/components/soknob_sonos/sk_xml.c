/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_xml.c – minimaler XML-Scanner (siehe sk_xml.h).
 */
#include "sk_xml.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static bool is_name_char(char c)
{
    return isalnum((unsigned char)c) || c == '_' || c == ':' || c == '-' || c == '.';
}

/* Länge des Elementnamens ab name (z. B. "dc:title") */
static size_t name_len(const char *name)
{
    size_t n = 0;
    while (is_name_char(name[n])) n++;
    return n;
}

/* Passt der qualifizierte Name (Länge qlen) lokal auf local? "dc:title" passt auf "title". */
static bool local_matches(const char *qname, size_t qlen, const char *local)
{
    const char *colon = memchr(qname, ':', qlen);
    const char *l = colon ? colon + 1 : qname;
    size_t ll = qlen - (size_t)(l - qname);
    return ll == strlen(local) && memcmp(l, local, ll) == 0;
}

const char *sk_xml_find(const char *p, const char *local)
{
    while (p && (p = strchr(p, '<')) != NULL) {
        char c = p[1];
        if (c == '/' || c == '?' || c == '!') {
            p++;
            continue;
        }
        size_t qlen = name_len(p + 1);
        if (qlen && local_matches(p + 1, qlen, local)) {
            return p;
        }
        p++;
    }
    return NULL;
}

const char *sk_xml_tag_end(const char *tag)
{
    char quote = 0;
    for (const char *p = tag; *p; p++) {
        if (quote) {
            if (*p == quote) quote = 0;
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == '>') {
            return p;
        }
    }
    return NULL;
}

bool sk_xml_attr(const char *tag, const char *name, char *out, size_t out_len)
{
    const char *end = sk_xml_tag_end(tag);
    size_t nl = strlen(name);
    if (!end || out_len == 0) {
        return false;
    }
    for (const char *p = tag + 1 + name_len(tag + 1); p < end; p++) {
        /* Attributname muss nach Leerraum beginnen und mit '=' enden */
        if (!isspace((unsigned char)p[-1]) || strncmp(p, name, nl) != 0) continue;
        const char *q = p + nl;
        while (isspace((unsigned char)*q)) q++;
        if (*q != '=') continue;
        q++;
        while (isspace((unsigned char)*q)) q++;
        char quote = *q;
        if (quote != '"' && quote != '\'') return false;
        const char *v = q + 1;
        const char *ve = strchr(v, quote);
        if (!ve || ve > end) return false;
        size_t vl = (size_t)(ve - v);
        char *tmp = malloc(vl + 1);
        if (!tmp) return false;
        memcpy(tmp, v, vl);
        tmp[vl] = 0;
        sk_xml_unescape(tmp);
        sk_strlcpy_utf8(out, tmp, out_len);
        free(tmp);
        return true;
    }
    return false;
}

static void trim(char *s)
{
    size_t n = strlen(s), a = 0;
    while (a < n && isspace((unsigned char)s[a])) a++;
    while (n > a && isspace((unsigned char)s[n - 1])) n--;
    memmove(s, s + a, n - a);
    s[n - a] = 0;
}

char *sk_xml_text_dup(const char *xml, const char *local)
{
    const char *tag = sk_xml_find(xml, local);
    if (!tag) {
        return NULL;
    }
    const char *gt = sk_xml_tag_end(tag);
    if (!gt) {
        return NULL;
    }
    if (gt[-1] == '/') { /* <leer/> */
        char *e = malloc(1);
        if (e) e[0] = 0;
        return e;
    }
    /* Schließendes Tag mit demselben qualifizierten Namen suchen: "</dc:title>" */
    size_t qlen = name_len(tag + 1);
    char close[96];
    if (qlen + 4 > sizeof close) {
        return NULL;
    }
    close[0] = '<';
    close[1] = '/';
    memcpy(close + 2, tag + 1, qlen);
    close[qlen + 2] = '>';
    close[qlen + 3] = 0;
    const char *ce = strstr(gt + 1, close);
    if (!ce) {
        return NULL;
    }
    size_t len = (size_t)(ce - (gt + 1));
    char *out = malloc(len + 1);
    if (!out) {
        return NULL;
    }
    memcpy(out, gt + 1, len);
    out[len] = 0;
    sk_xml_unescape(out);
    trim(out);
    return out;
}

bool sk_xml_text(const char *xml, const char *local, char *out, size_t out_len)
{
    char *t = sk_xml_text_dup(xml, local);
    if (out_len) out[0] = 0;
    if (!t) {
        return false;
    }
    sk_strlcpy_utf8(out, t, out_len);
    free(t);
    return true;
}

/* Unicode-Codepunkt als UTF-8 schreiben; liefert die Anzahl Bytes (≤ 4) */
static size_t put_utf8(char *o, uint32_t cp)
{
    if (cp < 0x80) {
        o[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        o[0] = (char)(0xC0 | (cp >> 6));
        o[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        o[0] = (char)(0xE0 | (cp >> 12));
        o[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        o[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    o[0] = (char)(0xF0 | (cp >> 18));
    o[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    o[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

void sk_xml_unescape(char *s)
{
    static const struct {
        const char *name;
        char c;
    } named[] = {{"lt;", '<'}, {"gt;", '>'}, {"amp;", '&'}, {"quot;", '"'}, {"apos;", '\''}};
    char *in = s, *out = s;
    while (*in) {
        if (*in != '&') {
            *out++ = *in++;
            continue;
        }
        bool done = false;
        for (size_t i = 0; i < sizeof named / sizeof named[0]; i++) {
            size_t l = strlen(named[i].name);
            if (strncmp(in + 1, named[i].name, l) == 0) {
                *out++ = named[i].c;
                in += 1 + l;
                done = true;
                break;
            }
        }
        if (!done && in[1] == '#') {
            char *end = NULL;
            uint32_t cp = (in[2] == 'x' || in[2] == 'X') ? (uint32_t)strtoul(in + 3, &end, 16)
                                                         : (uint32_t)strtoul(in + 2, &end, 10);
            /* UTF-8 einer numerischen Entity ist nie länger als die Entity selbst ("&#9;" = 4 Bytes) */
            if (end && *end == ';' && cp > 0 && cp <= 0x10FFFF) {
                out += put_utf8(out, cp);
                in = end + 1;
                done = true;
            }
        }
        if (!done) {
            *out++ = *in++; /* unbekannt: unverändert lassen */
        }
    }
    *out = 0;
}

size_t sk_xml_escape(const char *s, char *out, size_t out_len)
{
    size_t n = 0;
    for (; *s; s++) {
        const char *rep = NULL;
        switch (*s) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        case '"': rep = "&quot;"; break;
        case '\'': rep = "&apos;"; break;
        default: break;
        }
        size_t l = rep ? strlen(rep) : 1;
        if (n + l < out_len) {
            if (rep) memcpy(out + n, rep, l);
            else out[n] = *s;
        }
        n += l;
    }
    if (out_len) out[n < out_len ? n : out_len - 1] = 0;
    return n;
}

void sk_strlcpy_utf8(char *dst, const char *src, size_t dst_len)
{
    if (dst_len == 0) return;
    size_t n = strlen(src);
    if (n >= dst_len) {
        n = dst_len - 1;
        /* nicht mitten in einem Mehrbyte-Zeichen abschneiden (Folgebytes sind 10xxxxxx) */
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}
