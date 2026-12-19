/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_settings.h – Einstellungen der Oberfläche und Spotify-Anmeldung im NVS.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

/** Gespeicherten Text lesen (malloc, NUL-terminiert) oder NULL beim ersten Start. */
char *sk_settings_read(void);
/** Text speichern (ersetzt den vorigen vollständig). */
void sk_settings_write(const char *text, size_t len);

/** Spotify-Anmeldung für sk_smapi_set_store(): key wie in smapi_tokens.json („<Dienst-ID>#<Haushalt>“). */
bool sk_tokens_load(const char *key, char *token, size_t token_len, char *pkey, size_t pkey_len);
/** Speichern; leerer Token entfernt die Anmeldung. */
void sk_tokens_save(const char *key, const char *token, const char *pkey);

/** Einstellungen und Spotify-Anmeldung löschen (ganzer Bereich sk_cfg). Teil der Werkseinstellungen (main.c). */
void sk_settings_erase_all(void);

/** fn(arg) so aufrufen, dass es in den Flash schreiben darf: aus einem Task mit PSRAM-Stack in einem
 *  kurzen Hilfstask mit internem Stack (wartet, bis fertig). Für alles, was NVS, OTA-Daten o. Ä. schreibt. */
void sk_flash_call(void (*fn)(void *), void *arg);
