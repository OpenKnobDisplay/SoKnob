/* SPDX-FileCopyrightText: 2026 SoKnob contributors
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * sk_test.h – winziges Test-Gerüst für die Host-Tests (ohne externe Abhängigkeiten).
 *
 *   TEST(name) { CHECK(a == b); CHECK_STR(s, "erwartet"); }
 *   int main(void) { RUN(name); return TEST_RESULT(); }
 *
 * Jede Testdatei ist ein eigenes Programm; CTest führt sie aus und wertet den Exit-Code aus.
 */
#pragma once

#include <stdio.h>
#include <string.h>

static int sk_test_failures;
static int sk_test_checks;

#define TEST(name) static void name(void)

#define CHECK(cond)                                                                     \
    do {                                                                                \
        sk_test_checks++;                                                               \
        if (!(cond)) {                                                                  \
            sk_test_failures++;                                                         \
            fprintf(stderr, "%s:%d: Prüfung fehlgeschlagen: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                               \
    } while (0)

#define CHECK_STR(actual, expected)                                                        \
    do {                                                                                   \
        sk_test_checks++;                                                                  \
        const char *a_ = (actual), *e_ = (expected);                                       \
        if (!a_ || strcmp(a_, e_) != 0) {                                                  \
            sk_test_failures++;                                                            \
            fprintf(stderr, "%s:%d: erwartet \"%s\", erhalten \"%s\"\n", __FILE__, __LINE__, e_, \
                    a_ ? a_ : "(NULL)");                                                   \
        }                                                                                  \
    } while (0)

#define CHECK_INT(actual, expected)                                                               \
    do {                                                                                          \
        sk_test_checks++;                                                                         \
        long a_ = (long)(actual), e_ = (long)(expected);                                          \
        if (a_ != e_) {                                                                           \
            sk_test_failures++;                                                                   \
            fprintf(stderr, "%s:%d: erwartet %ld, erhalten %ld (%s)\n", __FILE__, __LINE__, e_, a_, \
                    #actual);                                                                     \
        }                                                                                         \
    } while (0)

#define RUN(name)                \
    do {                         \
        name();                  \
        printf("  %s\n", #name); \
    } while (0)

#define TEST_RESULT()                                                                            \
    (printf("%d Prüfungen, %d fehlgeschlagen\n", sk_test_checks, sk_test_failures), sk_test_failures != 0)
