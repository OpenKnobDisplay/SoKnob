/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_xml.h – minimaler XML-Scanner für SOAP- und DIDL-Antworten von Sonos.
 *
 * Kein vollständiger XML-Parser: Er findet Elemente über ihren lokalen Namen (ohne Namensraum-
 * Präfix, also "title" passt auf <dc:title>), liest Attribute und Textinhalte und löst Entities auf.
 * Das genügt für die Antworten von Sonos und braucht keinen Speicher für einen Dokumentbaum.
 *
 * Sonos verschachtelt XML gern als Text in XML (z. B. TrackMetaData enthält escaptes DIDL-Lite).
 * Dann zuerst den Text mit sk_xml_text_dup() holen – das löst eine Ebene Entities auf – und das
 * Ergebnis erneut durchsuchen.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

/**
 * Nächstes Start-Tag mit dem lokalen Namen local ab p.
 * Liefert einen Zeiger auf das '<' oder NULL. Schließende Tags, Kommentare und <?…?> werden übersprungen.
 */
const char *sk_xml_find(const char *p, const char *local);

/** Ende des Start-Tags, auf das tag zeigt (Zeiger auf '>'), oder NULL. */
const char *sk_xml_tag_end(const char *tag);

/** Attributwert aus dem Start-Tag, auf das tag zeigt; Entities werden aufgelöst. */
bool sk_xml_attr(const char *tag, const char *name, char *out, size_t out_len);

/**
 * Textinhalt des ersten Elements mit lokalem Namen local: Entities aufgelöst, Leerraum am Rand entfernt.
 * Ergebnis mit free() freigeben. NULL, wenn das Element fehlt.
 */
char *sk_xml_text_dup(const char *xml, const char *local);

/** Wie sk_xml_text_dup, aber in einen Puffer (wird bei Bedarf abgeschnitten, UTF-8-sicher). */
bool sk_xml_text(const char *xml, const char *local, char *out, size_t out_len);

/** Löst &lt; &gt; &amp; &quot; &apos; &#N; &#xH; am Platz auf. */
void sk_xml_unescape(char *s);

/** Schreibt s mit escapten Sonderzeichen (&, <, >, ", ') nach out; liefert die benötigte Länge. */
size_t sk_xml_escape(const char *s, char *out, size_t out_len);

/** Kopiert src nach dst (höchstens dst_len - 1 Bytes) ohne ein UTF-8-Zeichen zu zerschneiden. */
void sk_strlcpy_utf8(char *dst, const char *src, size_t dst_len);
