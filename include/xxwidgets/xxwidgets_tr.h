/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT
 */
#ifndef XXWIDGETS_TR_H
#define XXWIDGETS_TR_H
#include <wchar.h>
#include "xxwidgets/xxwidgets_translation.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Interface translation for applications: short macros over the catalog of one
 * bound app, the --translation option, and the choice of a catalog by
 * language. The app owns the catalog (xxwidgets_translation.h), so the
 * application's captions and the xxwidgets controls share one PO file. See
 * docs/TRANSLATION.md.
 *
 * All of it belongs to the UI thread. An application binds one app at a time.
 */

/* Translate a caption. A missing translation is the English text itself. */
#define XXTR(text) xxwidgets_tr(text)
/* Translate a printf format; see xxwidgets_tr_format. */
#define XXTRF(format) xxwidgets_tr_format(format)
/* The plural form for n. */
#define XXTRN(singular, plural, n) xxwidgets_tr_plural((singular), (plural), (n))
/* Mark a literal for the catalog; translate it with XXTR where it is shown. */
#define XXTR_NOOP(text) text

/* Bind app and load its catalog, before creating controls. path is a PO file;
 * NULL reads the environment variable named by environment (NULL for none),
 * and when that is unset or empty the app is English. A failed load keeps the
 * previous catalog and binding. error_line is optional. */
XXWIDGETS_API xxwidgets_status xxwidgets_tr_open(xxwidgets_app *app, const char *path, const char *environment, size_t *error_line);
/* Bind an app without touching its catalog; NULL unbinds. Unbind before
 * destroying the app. With no app bound every text is English. */
XXWIDGETS_API void xxwidgets_tr_bind(xxwidgets_app *app);

XXWIDGETS_API const char *xxwidgets_tr(const char *text);
/* The translation only when it has exactly the same ordered printf
 * conversions; otherwise (also for %n and positional arguments) the English. */
XXWIDGETS_API const char *xxwidgets_tr_format(const char *format);
/* Checked like xxwidgets_tr_format, against the English form n selects. */
XXWIDGETS_API const char *xxwidgets_tr_plural(const char *singular, const char *plural, unsigned long long n);
/* The check itself, for texts that come from elsewhere: translated or format. */
XXWIDGETS_API const char *xxwidgets_tr_check_format(const char *format, const char *translated);

/* snprintf with a translated format. The text is always whole UTF-8: a
 * character cut by the end of the buffer is removed. */
#if defined(__MINGW32__)
__attribute__((format(gnu_printf, 3, 4)))
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 3, 4)))
#endif
XXWIDGETS_API int xxwidgets_tr_snprintf(char *buffer, size_t capacity, const char *format, ...);
#ifdef _WIN32
XXWIDGETS_API int xxwidgets_tr_swprintf(wchar_t *buffer, size_t capacity, const wchar_t *format, ...);
/* Same, for a UTF-8 format already selected (XXTRN): no further lookup. */
XXWIDGETS_API int xxwidgets_tr_swprintf_utf8(wchar_t *buffer, size_t capacity, const char *format, ...);
#endif

/* Remove "--translation FILE" and "--translation=FILE" from argv, up to "--".
 * The last one wins; *path is NULL without one. Returns 0 and leaves argv
 * alone when a path is missing or empty. Removed strings are not freed. */
XXWIDGETS_API int xxwidgets_tr_arguments(int *argc, char **argv, const char **path);

/* The languages of Detect It Easy and its family, sorted by code. */
typedef struct xxwidgets_tr_language {
    const char *code; /* "de", "pt_BR": the end of the catalog's name. */
    const char *name; /* The language's own name, then English: "Deutsch (German)". */
    int rtl;          /* Written from right to left. */
} xxwidgets_tr_language;
XXWIDGETS_API size_t xxwidgets_tr_language_count(void);
XXWIDGETS_API const xxwidgets_tr_language *xxwidgets_tr_language_at(size_t index);
XXWIDGETS_API const xxwidgets_tr_language *xxwidgets_tr_language_find(const char *code);

/* Values of a language setting besides a code. */
#define XXWIDGETS_TR_SYSTEM "System"
#define XXWIDGETS_TR_ENGLISH "English"

/* The best language for a locale tag ("de-AT", "pt_BR.UTF-8", "zh-Hant-HK")
 * among those has() accepts, or NULL. *english (optional) is 1 when the tag
 * asks for English, so a search through a list of tags can end there. */
XXWIDGETS_API const char *xxwidgets_tr_match(const char *tag, int (*has)(const char *code, void *user), void *user, int *english);
/* The system's preferred languages, best first, separated by commas. */
XXWIDGETS_API void xxwidgets_tr_system_languages(char *text, size_t capacity);

/* Paths below are UTF-8 and malloc'd: release them with free(). */

/* The catalogs folder of the running program: <folder> beside it, in the
 * Resources of its macOS bundle, or ../share/<application>/<folder>; then
 * fallback (optional). NULL when none exists. folder NULL is "translations". */
XXWIDGETS_API char *xxwidgets_tr_directory(const char *application, const char *folder, const char *fallback);
/* <directory>/<prefix><code>.po when it can be read, else NULL. A code that is
 * not in the table is refused, so a setting cannot name another file. */
XXWIDGETS_API char *xxwidgets_tr_catalog(const char *directory, const char *prefix, const char *code);
/* The catalog for a language setting: a code; "English" for none; "System",
 * empty or NULL for the first system language that has one, English ending the
 * search. system_languages replaces the system's list (tests); NULL asks it.
 * NULL means English. */
XXWIDGETS_API char *xxwidgets_tr_setting_catalog(const char *directory, const char *prefix, const char *setting, const char *system_languages);
#ifdef __cplusplus
}
#endif
#endif
