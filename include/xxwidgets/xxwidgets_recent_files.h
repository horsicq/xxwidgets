/* Copyright (c) 2026 hors<horsicq@gmail.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef XXWIDGETS_RECENT_FILES_H
#define XXWIDGETS_RECENT_FILES_H

#include "xxwidgets/xxwidgets.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A recent files list, as Detect It Easy keeps one: most recent first, each
 * path once (compared case-insensitively on Windows), at most `limit` paths.
 * Adding a path that is already listed moves it to the top. The list holds
 * copies of the paths; it does not touch the file system, so the caller
 * decides what to add (DiE adds a file when it is opened) and where the list
 * is stored (as a string list in its settings, for example). Not thread-safe.
 * A file name bar's Recent files button (xxwidgets_file_name_bar.h) opens
 * xxwidgets_recent_files_dialog. */
typedef struct xxwidgets_recent_files xxwidgets_recent_files;

#define XXWIDGETS_RECENT_FILES_DEFAULT_LIMIT 16u
#define XXWIDGETS_RECENT_FILES_MAX_LIMIT 64u

/* limit 0 means XXWIDGETS_RECENT_FILES_DEFAULT_LIMIT; more than
 * XXWIDGETS_RECENT_FILES_MAX_LIMIT is INVALID_ARGUMENT. */
XXWIDGETS_API xxwidgets_status xxwidgets_recent_files_create(size_t limit, xxwidgets_recent_files **recent);
XXWIDGETS_API void xxwidgets_recent_files_destroy(xxwidgets_recent_files *recent);
XXWIDGETS_API size_t xxwidgets_recent_files_count(const xxwidgets_recent_files *recent);
XXWIDGETS_API size_t xxwidgets_recent_files_limit(const xxwidgets_recent_files *recent);
/* The path at index (0 is the most recent), or NULL past the end. Valid until
 * the list next changes. */
XXWIDGETS_API const char *xxwidgets_recent_files_get(const xxwidgets_recent_files *recent, size_t index);
/* Puts a non-empty UTF-8 path at the top; the oldest path falls off when the
 * list is full. A path with a line break is INVALID_ARGUMENT. */
XXWIDGETS_API xxwidgets_status xxwidgets_recent_files_add(xxwidgets_recent_files *recent, const char *path);
XXWIDGETS_API xxwidgets_status xxwidgets_recent_files_remove(xxwidgets_recent_files *recent, size_t index);
XXWIDGETS_API void xxwidgets_recent_files_clear(xxwidgets_recent_files *recent);
/* Replaces the list with paths (most recent first), as loaded from settings.
 * Empty, invalid and repeated paths are skipped and only the first `limit`
 * are kept. On failure the list is unchanged. */
XXWIDGETS_API xxwidgets_status xxwidgets_recent_files_set_all(xxwidgets_recent_files *recent, const char *const *paths, size_t count);

typedef enum xxwidgets_recent_files_outcome {
    XXWIDGETS_RECENT_FILES_CANCELLED = 0, /* closed, nothing changed */
    XXWIDGETS_RECENT_FILES_CHOSEN = 1,    /* a path was chosen; it is copied out and moved to the top */
    XXWIDGETS_RECENT_FILES_CLEARED = 2    /* "Clear recent files" emptied the list */
} xxwidgets_recent_files_outcome;

/* The modal "Recent files" list (xxwidgets_choice_dialog): every path, most
 * recent first, then "Clear recent files". Choosing a path copies it to
 * `path` (BUFFER_TOO_SMALL if it does not fit, list unchanged). An empty list
 * shows Close only. Same UI-thread rules as the other modal dialogs. */
XXWIDGETS_API xxwidgets_status xxwidgets_recent_files_dialog(xxwidgets_widget *owner, xxwidgets_recent_files *recent, char *path, size_t capacity,
                                                             xxwidgets_recent_files_outcome *outcome);

#ifdef __cplusplus
}
#endif

#endif
