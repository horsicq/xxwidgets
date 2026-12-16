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

#include "xxwidgets_internal.h"
#include "xxwidgets/xxwidgets_recent_files.h"
#include "xxwidgets/xxwidgets_forms.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct xxwidgets_recent_files {
    char **paths; /* most recent first */
    size_t count, limit;
};

static int recent_same(const char *a, const char *b)
{
#ifdef _WIN32
    /* Windows paths ignore case (ASCII letters here; good enough for history). */
    for (; *a && *b; ++a, ++b) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'A' && x <= 'Z') x = (unsigned char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (unsigned char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return *a == *b;
#else
    return strcmp(a, b) == 0;
#endif
}

static int recent_valid(const char *path)
{
    return path && *path && !strchr(path, '\n') && !strchr(path, '\r');
}

static char *recent_copy(const char *text)
{
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

xxwidgets_status xxwidgets_recent_files_create(size_t limit, xxwidgets_recent_files **recent)
{
    xxwidgets_recent_files *list;
    if (!recent) return XXWIDGETS_INVALID_ARGUMENT;
    *recent = NULL;
    if (!limit) limit = XXWIDGETS_RECENT_FILES_DEFAULT_LIMIT;
    if (limit > XXWIDGETS_RECENT_FILES_MAX_LIMIT) return XXWIDGETS_INVALID_ARGUMENT;
    list = calloc(1, sizeof(*list));
    if (!list) return XXWIDGETS_OUT_OF_MEMORY;
    list->paths = calloc(limit, sizeof(*list->paths));
    if (!list->paths) {
        free(list);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    list->limit = limit;
    *recent = list;
    return XXWIDGETS_OK;
}

void xxwidgets_recent_files_clear(xxwidgets_recent_files *recent)
{
    if (!recent) return;
    for (size_t i = 0; i < recent->count; ++i) free(recent->paths[i]);
    recent->count = 0;
}

void xxwidgets_recent_files_destroy(xxwidgets_recent_files *recent)
{
    if (!recent) return;
    xxwidgets_recent_files_clear(recent);
    free(recent->paths);
    free(recent);
}

size_t xxwidgets_recent_files_count(const xxwidgets_recent_files *recent)
{
    return recent ? recent->count : 0;
}

size_t xxwidgets_recent_files_limit(const xxwidgets_recent_files *recent)
{
    return recent ? recent->limit : 0;
}

const char *xxwidgets_recent_files_get(const xxwidgets_recent_files *recent, size_t index)
{
    return recent && index < recent->count ? recent->paths[index] : NULL;
}

xxwidgets_status xxwidgets_recent_files_remove(xxwidgets_recent_files *recent, size_t index)
{
    if (!recent || index >= recent->count) return XXWIDGETS_INVALID_ARGUMENT;
    free(recent->paths[index]);
    memmove(recent->paths + index, recent->paths + index + 1, (recent->count - index - 1) * sizeof(*recent->paths));
    --recent->count;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_recent_files_add(xxwidgets_recent_files *recent, const char *path)
{
    size_t found = SIZE_MAX;
    char *copy;
    if (!recent || !recent_valid(path)) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < recent->count; ++i)
        if (recent_same(recent->paths[i], path)) {
            found = i;
            break;
        }
    /* Keep the spelling just given (the case may differ on Windows). */
    copy = recent_copy(path);
    if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
    if (found != SIZE_MAX) (void)xxwidgets_recent_files_remove(recent, found);
    else if (recent->count == recent->limit) (void)xxwidgets_recent_files_remove(recent, recent->count - 1);
    memmove(recent->paths + 1, recent->paths, recent->count * sizeof(*recent->paths));
    recent->paths[0] = copy;
    ++recent->count;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_recent_files_set_all(xxwidgets_recent_files *recent, const char *const *paths, size_t count)
{
    char **fresh;
    size_t kept = 0;
    if (!recent || (count && !paths)) return XXWIDGETS_INVALID_ARGUMENT;
    fresh = calloc(recent->limit, sizeof(*fresh));
    if (!fresh) return XXWIDGETS_OUT_OF_MEMORY;
    for (size_t i = 0; i < count && kept < recent->limit; ++i) {
        int repeated = 0;
        if (!recent_valid(paths[i])) continue;
        for (size_t j = 0; j < kept && !repeated; ++j) repeated = recent_same(fresh[j], paths[i]);
        if (repeated) continue;
        fresh[kept] = recent_copy(paths[i]);
        if (!fresh[kept]) {
            for (size_t j = 0; j < kept; ++j) free(fresh[j]);
            free(fresh);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
        ++kept;
    }
    xxwidgets_recent_files_clear(recent);
    free(recent->paths);
    recent->paths = fresh;
    recent->count = kept;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_recent_files_dialog(xxwidgets_widget *owner, xxwidgets_recent_files *recent, char *path, size_t capacity,
                                               xxwidgets_recent_files_outcome *outcome)
{
    const char **items;
    size_t count, selection = 0;
    int accepted = 0;
    xxwidgets_status status;
    if (!owner || !recent || !path || !capacity || !outcome) return XXWIDGETS_INVALID_ARGUMENT;
    *outcome = XXWIDGETS_RECENT_FILES_CANCELLED;
    count = recent->count;
    items = calloc(count + 1, sizeof(*items));
    if (!items) return XXWIDGETS_OUT_OF_MEMORY;
    for (size_t i = 0; i < count; ++i) items[i] = recent->paths[i];
    /* As in Detect It Easy's Recent files menu, the list ends with Clear. */
    if (count) items[count] = XXW_TR(owner->app, "Clear recent files");
    status = xxwidgets_choice_dialog(owner, XXW_TR(owner->app, "Recent files"), items, count ? count + 1 : 0, &selection, &accepted);
    free(items);
    if (status != XXWIDGETS_OK || !accepted || selection > count) return status;
    if (selection == count) {
        xxwidgets_recent_files_clear(recent);
        *outcome = XXWIDGETS_RECENT_FILES_CLEARED;
        return XXWIDGETS_OK;
    }
    if (strlen(recent->paths[selection]) >= capacity) return XXWIDGETS_BUFFER_TOO_SMALL;
    strcpy(path, recent->paths[selection]);
    status = xxwidgets_recent_files_add(recent, path);
    if (status == XXWIDGETS_OK) *outcome = XXWIDGETS_RECENT_FILES_CHOSEN;
    return status;
}
