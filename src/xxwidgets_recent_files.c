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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <wchar.h>
#else
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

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
    return path && *path && !strchr(path, '\n') && !strchr(path, '\r') && xxwidgets_valid_utf8(path);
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

static size_t recent_label(char *out, size_t size, size_t number, const char *path);

xxwidgets_status xxwidgets_recent_files_dialog(xxwidgets_widget *owner, xxwidgets_recent_files *recent, char *path, size_t capacity,
                                               xxwidgets_recent_files_outcome *outcome)
{
    const char **items;
    char *labels;
    size_t count, selection = 0, used = 0;
    int accepted = 0;
    xxwidgets_status status;
    if (!owner || !recent || !path || !capacity || !outcome) return XXWIDGETS_INVALID_ARGUMENT;
    *outcome = XXWIDGETS_RECENT_FILES_CANCELLED;
    count = recent->count;
    items = calloc(count + 1, sizeof(*items));
    labels = malloc(XXWIDGETS_RECENT_FILES_LABELS_SIZE);
    if (!items || !labels) {
        free(items);
        free(labels);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    /* "1 /Users/…/folder/file.pyc": the file name stays visible */
    for (size_t i = 0; i < count; ++i) {
        size_t written = recent_label(labels + used, XXWIDGETS_RECENT_FILES_LABELS_SIZE - used, i + 1, recent->paths[i]);
        items[i] = written ? labels + used : recent->paths[i];
        used += written;
    }
    /* As in Detect It Easy's Recent files menu, the list ends with Clear. */
    if (count) items[count] = XXW_TR(owner->app, "Clear recent files");
    status = xxwidgets_choice_dialog(owner, XXW_TR(owner->app, "Recent files"), items, count ? count + 1 : 0, &selection, &accepted);
    free(items);
    free(labels);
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

/* ------------------------------------------------------------- storage */

#ifdef _WIN32
static wchar_t *recent_wide(const char *text)
{
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    wchar_t *wide = count > 0 ? malloc((size_t)count * sizeof(*wide)) : NULL;
    if (wide && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, count)) {
        free(wide);
        wide = NULL;
    }
    return wide;
}
#endif

static FILE *recent_open(const char *path, const char *mode)
{
#ifdef _WIN32
    wchar_t *wide = recent_wide(path), wmode[8];
    FILE *file = NULL;
    size_t i;
    for (i = 0; mode[i] && i < 7; ++i) wmode[i] = (wchar_t)mode[i];
    wmode[i] = 0;
    if (wide) file = _wfopen(wide, wmode);
    free(wide);
    return file;
#else
    return fopen(path, mode);
#endif
}

xxwidgets_status xxwidgets_recent_files_load(xxwidgets_recent_files *recent, const char *utf8_path)
{
    FILE *file;
    char *data = NULL, **lines = NULL, *p;
    size_t size = 0, capacity = 0, count = 0, read;
    xxwidgets_status status;
    if (!recent || !utf8_path || !*utf8_path) return XXWIDGETS_INVALID_ARGUMENT;
    file = recent_open(utf8_path, "rb");
    if (!file) {
#ifdef _WIN32
        return XXWIDGETS_OK; /* missing (or unreadable): nothing to restore */
#else
        return errno == ENOENT ? (xxwidgets_recent_files_clear(recent), XXWIDGETS_OK) : XXWIDGETS_PLATFORM_ERROR;
#endif
    }
    do {
        if (size + 4096 + 1 > capacity) {
            char *bigger;
            if (capacity > 1048576) break; /* a history file is small */
            capacity = capacity ? capacity * 2 : 8192;
            bigger = realloc(data, capacity);
            if (!bigger) {
                free(data);
                fclose(file);
                return XXWIDGETS_OUT_OF_MEMORY;
            }
            data = bigger;
        }
        read = fread(data + size, 1, 4096, file);
        size += read;
    } while (read == 4096);
    if (ferror(file)) {
        free(data);
        fclose(file);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    fclose(file);
    if (!data && !(data = malloc(1))) return XXWIDGETS_OUT_OF_MEMORY;
    data[size] = 0;
    lines = calloc(recent->limit, sizeof(*lines));
    if (!lines) {
        free(data);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    p = data;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
    while (*p && count < recent->limit) {
        char *end = p + strcspn(p, "\r\n"), next = *end;
        *end = 0;
        /* Count distinct entries, just as set_all does. Repeated paths at
         * the top of an older history must not crowd out later files. */
        if (recent_valid(p)) {
            size_t i = 0;
            while (i < count && !recent_same(lines[i], p)) ++i;
            if (i == count) lines[count++] = p;
        }
        p = next ? end + 1 : end;
    }
    status = xxwidgets_recent_files_set_all(recent, (const char *const *)lines, count);
    free(lines);
    free(data);
    return status;
}

static int recent_make_parent(const char *path)
{
    const char *slash = strrchr(path, '/');
#ifdef _WIN32
    const char *back = strrchr(path, '\\');
    if (back && (!slash || back > slash)) slash = back;
#endif
    char *folder;
    int ok;
    if (!slash || slash == path) return 1;
    folder = malloc((size_t)(slash - path) + 1);
    if (!folder) return 0;
    memcpy(folder, path, (size_t)(slash - path));
    folder[slash - path] = 0;
#ifdef _WIN32
    {
        wchar_t *wide = recent_wide(folder);
        ok = wide && (CreateDirectoryW(wide, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
        free(wide);
    }
#else
    ok = mkdir(folder, 0700) == 0 || errno == EEXIST;
#endif
    free(folder);
    return ok;
}

xxwidgets_status xxwidgets_recent_files_save(const xxwidgets_recent_files *recent, const char *utf8_path)
{
    FILE *file;
    char *temporary;
    size_t i, length;
    int ok = 1;
    if (!recent || !utf8_path || !*utf8_path) return XXWIDGETS_INVALID_ARGUMENT;
    if (!recent_make_parent(utf8_path)) return XXWIDGETS_PLATFORM_ERROR;
    length = strlen(utf8_path);
    temporary = malloc(length + 32);
    if (!temporary) return XXWIDGETS_OUT_OF_MEMORY;
#ifdef _WIN32
    snprintf(temporary, length + 32, "%s.%lu.tmp", utf8_path, (unsigned long)GetCurrentProcessId());
#else
    snprintf(temporary, length + 32, "%s.%ld.tmp", utf8_path, (long)getpid());
#endif
    file = recent_open(temporary, "wb");
    if (!file) {
        free(temporary);
        return XXWIDGETS_PLATFORM_ERROR;
    }
    for (i = 0; i < recent->count && ok; ++i) ok = fputs(recent->paths[i], file) >= 0 && fputc('\n', file) != EOF;
    ok = fclose(file) == 0 && ok;
    if (ok) {
#ifdef _WIN32
        wchar_t *from = recent_wide(temporary), *to = recent_wide(utf8_path);
        ok = from && to && MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING);
        if (!ok && from) DeleteFileW(from);
        free(from);
        free(to);
#else
        ok = rename(temporary, utf8_path) == 0;
        if (!ok) unlink(temporary);
#endif
    } else {
#ifdef _WIN32
        wchar_t *from = recent_wide(temporary);
        if (from) DeleteFileW(from);
        free(from);
#else
        unlink(temporary);
#endif
    }
    free(temporary);
    return ok ? XXWIDGETS_OK : XXWIDGETS_PLATFORM_ERROR;
}

xxwidgets_status xxwidgets_recent_files_default_path(const char *application, char *path, size_t capacity)
{
    const char *base, *middle = "", *a;
    char home_config[4096];
    int written;
    if (!application || !*application || !path || !capacity) return XXWIDGETS_INVALID_ARGUMENT;
    for (a = application; *a; ++a)
        if (!((*a >= 'a' && *a <= 'z') || (*a >= 'A' && *a <= 'Z') || (*a >= '0' && *a <= '9') || strchr(".-_ ", *a)) || (a == application && *a == '.'))
            return XXWIDGETS_INVALID_ARGUMENT;
#ifdef _WIN32
    {
        wchar_t *value = _wgetenv(L"APPDATA");
        int count;
        if (!value || !*value) return XXWIDGETS_UNAVAILABLE;
        count = WideCharToMultiByte(CP_UTF8, 0, value, -1, home_config, (int)sizeof(home_config), NULL, NULL);
        if (count <= 0) return XXWIDGETS_UNAVAILABLE;
        base = home_config;
        written = snprintf(path, capacity, "%s\\%s\\recent_files.txt", base, application);
    }
#else
#ifdef __APPLE__
    base = getenv("HOME");
    middle = "/Library/Application Support";
#else
    base = getenv("XDG_CONFIG_HOME");
    if (!base || base[0] != '/') {
        base = getenv("HOME");
        middle = "/.config";
    }
#endif
    if (!base || !*base) return XXWIDGETS_UNAVAILABLE;
    (void)home_config;
    written = snprintf(path, capacity, "%s%s/%s/recent_files.txt", base, middle, application);
#endif
    if (written < 0 || (size_t)written >= capacity) {
        path[0] = 0;
        return XXWIDGETS_BUFFER_TOO_SMALL;
    }
    return XXWIDGETS_OK;
}

/* ----------------------------------------------------------------- menu */

/* "1 /long/pa…/file.pyc": at most 60 characters (a dialog line), cut at a
 * UTF-8 boundary, the end (the file name) kept. */
static size_t recent_label(char *out, size_t size, size_t number, const char *path)
{
    size_t length = strlen(path), head = 0, tail = length, chars = 0, basename = 0;
    int prefix = snprintf(out, size, "%zu ", number);
    if (prefix < 0 || (size_t)prefix >= size) return 0;
    /* Paths have already been validated. Count code points, not bytes,
     * so non-ASCII names get the same 60-character budget as ASCII. */
    for (size_t i = 0; i < length; ++i) {
        if (((unsigned char)path[i] & 0xC0) == 0x80) continue;
        ++chars;
        if (path[i] == '/' || path[i] == '\\') basename = chars;
    }
    if (chars <= 60) {
        if ((size_t)prefix + length + 1 > size) return 0;
        memcpy(out + prefix, path, length + 1);
        return (size_t)prefix + length + 1;
    }
    /* Leave more room for the file name if it would otherwise be cut. */
    size_t keep = chars - basename;
    if (keep < 43) keep = 43;
    if (keep > 59) keep = 59;
    for (size_t i = 0; i < 59 - keep; ++i) {
        ++head;
        while (((unsigned char)path[head] & 0xC0) == 0x80) ++head;
    }
    for (size_t i = 0; i < keep; ++i) {
        --tail;
        while (((unsigned char)path[tail] & 0xC0) == 0x80) --tail;
    }
    if ((size_t)prefix + head + 3 + (length - tail) + 1 > size) return 0;
    memcpy(out + prefix, path, head);
    memcpy(out + prefix + head, "\xE2\x80\xA6", 3); /* … */
    memcpy(out + prefix + head + 3, path + tail, length - tail + 1);
    return (size_t)prefix + head + 3 + (length - tail) + 1;
}

size_t xxwidgets_recent_files_menu_items(const xxwidgets_recent_files *recent, const char *menu, int first_action, int clear_action,
                                         xxwidgets_menu_item *items, size_t capacity, char *labels, size_t labels_size)
{
    size_t i, used = 0, n = 0;
    if (!recent || !menu || !items || !labels || !first_action || !clear_action) return 0;
    if (!recent->count) {
        if (capacity < 1) return 0;
        items[0].menu = menu;
        items[0].label = "No recent files";
        items[0].action = clear_action;
        items[0].enabled = 0;
        return 1;
    }
    if (capacity < recent->count + 2) return 0;
    for (i = 0; i < recent->count; ++i) {
        size_t written = recent_label(labels + used, labels_size - used, i + 1, recent->paths[i]);
        if (!written) return 0;
        items[n].menu = menu;
        items[n].label = labels + used;
        items[n].action = first_action + (int)i;
        items[n++].enabled = 1;
        used += written;
    }
    items[n].menu = menu;
    items[n].label = NULL;
    items[n].action = 0;
    items[n++].enabled = 0;
    items[n].menu = menu;
    items[n].label = "Clear recent files";
    items[n].action = clear_action;
    items[n++].enabled = 1;
    return n;
}

size_t xxwidgets_recent_files_menu_index(const xxwidgets_recent_files *recent, int first_action, int action)
{
    if (!recent || action < first_action || (size_t)(action - first_action) >= recent->count) return SIZE_MAX;
    return (size_t)(action - first_action);
}
