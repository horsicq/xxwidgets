/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_FILTER_TEXT_H
#define XXWIDGETS_FILTER_TEXT_H

#include <string.h>

#ifdef XXWIDGETS_FILTER_GLIB
#include <glib.h>

/* A search for a composed character must also find its decomposed form.
 * Fold before composing to handle expansions such as German sharp s. */
static char *fold_filter_text(const char *text)
{
    char *folded, *normalized;
    if (!g_utf8_validate(text, -1, NULL)) return NULL;
    folded = g_utf8_casefold(text, -1);
    normalized = g_utf8_normalize(folded, -1, G_NORMALIZE_DEFAULT_COMPOSE);
    g_free(folded);
    return normalized;
}
#endif

/* Case-insensitive for ASCII; other bytes must match exactly. */
static int filter_contains_ascii(const char *text, const char *needle)
{
    size_t length = strlen(needle), i;
    for (; *text; ++text) {
        for (i = 0; i < length && text[i]; ++i) {
            unsigned char a = (unsigned char)text[i], b = (unsigned char)needle[i];
            if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + 32);
            if (a != b) break;
        }
        if (i == length) return 1;
    }
    return !length;
}

/* Pass a pre-folded needle so each filter only needs normalization once. */
static int filter_contains(const char *text, const char *needle, const char *folded)
{
#ifdef XXWIDGETS_FILTER_GLIB
    if (folded && *folded) {
        if (g_str_is_ascii(text)) return filter_contains_ascii(text, folded);
        char *value = fold_filter_text(text);
        if (value) {
            int found = strstr(value, folded) != NULL;
            g_free(value);
            return found;
        }
    }
#else
    (void)folded;
#endif
    return filter_contains_ascii(text, needle);
}
#endif
