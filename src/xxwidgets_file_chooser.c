/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
/* File chooser built from ordinary controls, for backends without a native
 * one (the terminal): a folder list, a Name field, a Filter field and
 * Open / Up / Cancel. See xxwidgets_file_dialog in xxwidgets.h for the
 * behaviour. Paths are UTF-8; Windows paths use '\' and accept '/'. */
#include "xxwidgets_internal.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define FC_MAX_ENTRIES 20000U
#define FC_MAX_PATH 32767U
#ifdef _WIN32
#define FC_SEP '\\'
#else
#define FC_SEP '/'
#endif

typedef struct fc_entry {
    char *name;
    int is_dir;
} fc_entry;

enum { FC_NONE, FC_OK };
enum { FC_ACTION_PARENT = 1, FC_ACTION_BACKSPACE };

typedef struct fc_state {
    xxwidgets_app *app;
    xxwidgets_file_dialog_mode mode;
    xxwidgets_widget *window, *where, *list, *name, *filter, *message, *ok, *up, *cancel;
    char *dir; /* shown folder; "" is the drive list on Windows */
    fc_entry *entries;
    size_t count;
    int has_parent_row; /* row 0 is ".." */
    int pending, done, accepted;
    int filling; /* the dialog itself is changing a field */
    char *result;
} fc_state;

static int fc_is_sep(char c)
{
#ifdef _WIN32
    return c == '\\' || c == '/';
#else
    return c == '/';
#endif
}

static char *fc_strndup(const char *text, size_t length)
{
    char *copy = (char *)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    copy[length] = 0;
    return copy;
}

static int fc_fold(int c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

/* Glob with * and ?, ASCII case folded; iterative with one backtrack point. */
static int fc_glob(const char *pattern, size_t plen, const char *name)
{
    size_t p = 0, n = 0, star_p = (size_t)-1, star_n = 0, nlen = strlen(name);
    while (n < nlen) {
        if (p < plen && pattern[p] == '*') {
            star_p = ++p;
            star_n = n;
        } else if (p < plen && (pattern[p] == '?' || fc_fold((unsigned char)pattern[p]) == fc_fold((unsigned char)name[n]))) {
            /* '?' takes one whole UTF-8 scalar */
            if (pattern[p] == '?')
                while (n + 1 < nlen && ((unsigned char)name[n + 1] & 0xc0) == 0x80) ++n;
            ++p;
            ++n;
        } else if (star_p != (size_t)-1) {
            p = star_p;
            n = ++star_n;
        } else
            return 0;
    }
    while (p < plen && pattern[p] == '*') ++p;
    return p == plen;
}

/* Patterns separated by ';' (spaces around them ignored); empty matches all. */
static int fc_match(const char *patterns, const char *name)
{
    const char *cursor = patterns;
    int any = 0;
    if (!patterns) return 1;
    while (*cursor) {
        const char *start, *end;
        while (*cursor == ' ' || *cursor == ';') ++cursor;
        start = cursor;
        while (*cursor && *cursor != ';') ++cursor;
        end = cursor;
        while (end > start && end[-1] == ' ') --end;
        if (end == start) continue;
        any = 1;
        if (fc_glob(start, (size_t)(end - start), name)) return 1;
    }
    return !any;
}

static int fc_has_wildcard(const char *text)
{
    return strchr(text, '*') || strchr(text, '?');
}

/* ---- platform file system ------------------------------------------------ */

#ifdef _WIN32
static wchar_t *fc_wide(const char *text)
{
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    wchar_t *wide;
    if (count <= 0) return NULL;
    wide = (wchar_t *)malloc((size_t)count * sizeof(*wide));
    if (wide && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, count) != count) {
        free(wide);
        wide = NULL;
    }
    return wide;
}

static char *fc_utf8(const wchar_t *wide)
{
    int count = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    char *text;
    if (count <= 0) return NULL;
    text = (char *)malloc((size_t)count);
    if (text && WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, count, NULL, NULL) != count) {
        free(text);
        text = NULL;
    }
    return text;
}
#endif

/* 1 when @p path exists; *is_dir tells a folder. */
static int fc_stat(const char *path, int *is_dir)
{
    *is_dir = 0;
    if (!path || !*path) return 0;
#ifdef _WIN32
    {
        wchar_t *wide = fc_wide(path);
        DWORD attributes;
        if (!wide) return 0;
        attributes = GetFileAttributesW(wide);
        free(wide);
        if (attributes == INVALID_FILE_ATTRIBUTES) return 0;
        *is_dir = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        return 1;
    }
#else
    {
        struct stat info;
        if (stat(path, &info) != 0) return 0;
        *is_dir = S_ISDIR(info.st_mode) != 0;
        return 1;
    }
#endif
}

static char *fc_current_dir(void)
{
#ifdef _WIN32
    DWORD length = GetCurrentDirectoryW(0, NULL);
    wchar_t *wide;
    char *text = NULL;
    if (!length || length > FC_MAX_PATH) return xxwidgets_strdup("C:\\");
    wide = (wchar_t *)malloc((size_t)length * sizeof(*wide));
    if (wide && GetCurrentDirectoryW(length, wide) && (text = fc_utf8(wide)) != NULL) {
        free(wide);
        return text;
    }
    free(wide);
    return xxwidgets_strdup("C:\\");
#else
    char buffer[4096];
    if (getcwd(buffer, sizeof(buffer))) return xxwidgets_strdup(buffer);
    return xxwidgets_strdup("/");
#endif
}

/* Length of the root prefix of an absolute path ("/", "C:\", "\\server\share\"); 0 when relative. */
static size_t fc_root_length(const char *path)
{
#ifdef _WIN32
    if (((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':') return fc_is_sep(path[2]) ? 3 : 2;
    if (fc_is_sep(path[0]) && fc_is_sep(path[1])) {
        /* \\server\share */
        size_t i = 2, parts = 0;
        while (path[i] && parts < 2) {
            while (path[i] && !fc_is_sep(path[i])) ++i;
            ++parts;
            if (path[i]) ++i;
        }
        return i;
    }
    if (fc_is_sep(path[0])) return 1;
    return 0;
#else
    return path[0] == '/' ? 1 : 0;
#endif
}

/* @p name resolved against @p dir, "." and ".." folded, platform
 * separators; malloc'd, NULL on failure. */
static char *fc_resolve(const char *dir, const char *name)
{
    char *joined, *out, *cwd = NULL;
    size_t root, length, i, o, out_root;
    const char *base = dir;
    if (!name) name = "";
    if (!fc_root_length(name) && (!base || !*base)) base = cwd = fc_current_dir();
    if (fc_root_length(name)) joined = xxwidgets_strdup(name);
    else {
        size_t a = strlen(base), b = strlen(name);
        joined = (char *)malloc(a + b + 2);
        if (joined) {
            memcpy(joined, base, a);
            joined[a] = FC_SEP;
            memcpy(joined + a + 1, name, b + 1);
        }
    }
    free(cwd);
    if (!joined) return NULL;
    length = strlen(joined);
    root = fc_root_length(joined);
    out = (char *)malloc(length + 4);
    if (!out) {
        free(joined);
        return NULL;
    }
#ifdef _WIN32
    if (root == 1) {
        /* \folder: the root of the current drive */
        char *current = fc_current_dir();
        out[0] = current && current[0] && current[1] == ':' ? current[0] : 'C';
        out[1] = ':';
        out[2] = '\\';
        o = 3;
        free(current);
    } else {
        for (o = 0; o < root; ++o) out[o] = fc_is_sep(joined[o]) ? '\\' : joined[o];
        if (root == 2) out[o++] = '\\'; /* C:foo -> C:\foo */
        if (root > 3 && out[o - 1] != '\\') out[o++] = '\\';
    }
#else
    out[0] = '/';
    o = 1;
#endif
    out_root = o;
    i = root;
    while (i < length) {
        size_t start, part;
        while (i < length && fc_is_sep(joined[i])) ++i;
        start = i;
        while (i < length && !fc_is_sep(joined[i])) ++i;
        part = i - start;
        if (!part || (part == 1 && joined[start] == '.')) continue;
        if (part == 2 && joined[start] == '.' && joined[start + 1] == '.') {
            /* drop the last component, never the root */
            if (o > out_root) {
                --o; /* separator after it */
                while (o > out_root && out[o - 1] != FC_SEP) --o;
            }
            continue;
        }
        memcpy(out + o, joined + start, part);
        o += part;
        out[o++] = FC_SEP;
    }
    if (o > out_root) --o; /* no trailing separator except the root's */
    out[o] = 0;
    free(joined);
    return out;
}

/* The folder above @p dir; NULL at the top. Windows: a drive root goes to
 * the drive list (""). */
static char *fc_parent(const char *dir)
{
    size_t root, end;
    if (!dir || !*dir) return NULL;
    root = fc_root_length(dir);
    end = strlen(dir);
    if (end <= root) {
#ifdef _WIN32
        if (root == 3 && dir[1] == ':') return xxwidgets_strdup("");
#endif
        return NULL;
    }
    while (end > root && !fc_is_sep(dir[end - 1])) --end;
    if (end > root) --end;
    return fc_strndup(dir, end);
}

/* Last path component (after the last separator). */
static const char *fc_last_part(const char *path)
{
    const char *last = path;
    for (; *path; ++path)
        if (fc_is_sep(*path)) last = path + 1;
    return last;
}

static int fc_compare(const void *a, const void *b)
{
    const fc_entry *x = (const fc_entry *)a, *y = (const fc_entry *)b;
    const unsigned char *p = (const unsigned char *)x->name, *q = (const unsigned char *)y->name;
    if (x->is_dir != y->is_dir) return x->is_dir ? -1 : 1;
    while (*p && fc_fold(*p) == fc_fold(*q)) {
        ++p;
        ++q;
    }
    if (fc_fold(*p) != fc_fold(*q)) return fc_fold(*p) - fc_fold(*q);
    return strcmp(x->name, y->name);
}

static int fc_add(fc_entry **entries, size_t *count, size_t *capacity, const char *name, int is_dir)
{
    if (*count >= FC_MAX_ENTRIES) return 0;
    if (*count == *capacity) {
        size_t grown = *capacity ? *capacity * 2 : 64;
        fc_entry *next = (fc_entry *)realloc(*entries, grown * sizeof(*next));
        if (!next) return 0;
        *entries = next;
        *capacity = grown;
    }
    (*entries)[*count].name = xxwidgets_strdup(name);
    if (!(*entries)[*count].name) return 0;
    (*entries)[*count].is_dir = is_dir;
    ++*count;
    return 1;
}

/* Lists @p dir: folders, and files matching @p filter unless folders_only.
 * Returns 0 when the folder cannot be read; *truncated at the entry cap. */
static int fc_list(const char *dir, const char *filter, int folders_only, fc_entry **out, size_t *out_count, int *truncated)
{
    fc_entry *entries = NULL;
    size_t count = 0, capacity = 0;
    int ok = 1;
    *out = NULL;
    *out_count = 0;
    *truncated = 0;
#ifdef _WIN32
    if (!*dir) {
        /* the drive list */
        DWORD drives = GetLogicalDrives();
        int letter;
        char name[4] = "A:\\";
        for (letter = 0; letter < 26; ++letter)
            if (drives & (1UL << letter)) {
                name[0] = (char)('A' + letter);
                if (!fc_add(&entries, &count, &capacity, name, 1)) break;
            }
        *out = entries;
        *out_count = count;
        return 1;
    } else {
        size_t length = strlen(dir);
        char *pattern = (char *)malloc(length + 3);
        wchar_t *wide;
        WIN32_FIND_DATAW data;
        HANDLE find;
        if (!pattern) return 0;
        memcpy(pattern, dir, length);
        if (length && !fc_is_sep(dir[length - 1])) pattern[length++] = '\\';
        pattern[length++] = '*';
        pattern[length] = 0;
        wide = fc_wide(pattern);
        free(pattern);
        if (!wide) return 0;
        find = FindFirstFileExW(wide, FindExInfoBasic, &data, FindExSearchNameMatch, NULL, 0);
        if (find == INVALID_HANDLE_VALUE) {
            DWORD error = GetLastError();
            free(wide);
            return error == ERROR_FILE_NOT_FOUND;
        }
        free(wide);
        do {
            char *name;
            int is_dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
            if (!is_dir && folders_only) continue;
            name = fc_utf8(data.cFileName);
            if (!name) continue;
            if (is_dir || fc_match(filter, name)) {
                if (!fc_add(&entries, &count, &capacity, name, is_dir)) {
                    *truncated = count >= FC_MAX_ENTRIES;
                    free(name);
                    break;
                }
            }
            free(name);
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
#else
    {
        DIR *handle = opendir(dir);
        struct dirent *item;
        size_t dir_length = strlen(dir);
        if (!handle) return 0;
        while ((item = readdir(handle)) != NULL) {
            const char *name = item->d_name;
            size_t name_length = strlen(name);
            int is_dir = 0;
            char *full;
            if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
            full = (char *)malloc(dir_length + name_length + 2);
            if (!full) {
                ok = 0;
                break;
            }
            memcpy(full, dir, dir_length);
            full[dir_length] = '/';
            memcpy(full + dir_length + (dir_length && dir[dir_length - 1] == '/' ? 0 : 1), name, name_length + 1);
            if (!fc_stat(full, &is_dir)) is_dir = 0;
            free(full);
            if (!is_dir && folders_only) continue;
            if (is_dir || fc_match(filter, name)) {
                if (!fc_add(&entries, &count, &capacity, name, is_dir)) {
                    *truncated = count >= FC_MAX_ENTRIES;
                    break;
                }
            }
        }
        closedir(handle);
    }
#endif
    if (count) qsort(entries, count, sizeof(*entries), fc_compare);
    *out = entries;
    *out_count = count;
    return ok;
}

static void fc_free_entries(fc_entry *entries, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i) free(entries[i].name);
    free(entries);
}

/* ---- dialog --------------------------------------------------------------- */

static char *fc_text(xxwidgets_widget *edit)
{
    size_t required = 0;
    char *text;
    if (xxwidgets_widget_get_text(edit, NULL, 0, &required) != XXWIDGETS_OK || !required) return xxwidgets_strdup("");
    text = (char *)malloc(required);
    if (!text) return NULL;
    if (xxwidgets_widget_get_text(edit, text, required, NULL) != XXWIDGETS_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* Trims surrounding spaces and a pair of double quotes (pasted paths). */
static void fc_trim(char *text)
{
    size_t length = strlen(text), start = 0;
    while (length && (text[length - 1] == ' ' || text[length - 1] == '\t')) --length;
    while (start < length && (text[start] == ' ' || text[start] == '\t')) ++start;
    if (length - start >= 2 && text[start] == '"' && text[length - 1] == '"') {
        ++start;
        --length;
    }
    memmove(text, text + start, length - start);
    text[length - start] = 0;
}

static void fc_set_text(fc_state *state, xxwidgets_widget *widget, const char *text)
{
    state->filling = 1;
    xxwidgets_widget_set_text(widget, text);
    state->filling = 0;
}

static void fc_say(fc_state *state, const char *text)
{
    fc_set_text(state, state->message, text);
}

/* Fills the list from state->dir; @p select names a row to select. */
static void fc_refresh(fc_state *state, const char *select)
{
    char *filter = fc_text(state->filter), **rows;
    fc_entry *entries = NULL;
    size_t count = 0, i, shown = 0;
    int truncated = 0, readable;
    char where[1200];
    readable = fc_list(state->dir, filter, state->mode == XXWIDGETS_FILE_DIALOG_FOLDER, &entries, &count, &truncated);
    free(filter);
    fc_free_entries(state->entries, state->count);
    state->entries = entries;
    state->count = count;
    state->has_parent_row = *state->dir != 0;
#ifndef _WIN32
    if (!strcmp(state->dir, "/")) state->has_parent_row = 0;
#endif
    rows = (char **)calloc(count + 1, sizeof(*rows));
    if (rows) {
        if (state->has_parent_row) rows[shown++] = xxwidgets_strdup("..");
        for (i = 0; i < count; ++i) {
            size_t length = strlen(entries[i].name);
            char *row = (char *)malloc(length + 2);
            if (!row) break;
            memcpy(row, entries[i].name, length);
            /* folders end in the separator; drive roots already do */
            if (entries[i].is_dir && !(length && fc_is_sep(entries[i].name[length - 1]))) row[length++] = FC_SEP;
            row[length] = 0;
            rows[shown++] = row;
        }
        /* a failed strdup of ".." leaves a hole: drop it */
        if (shown && !rows[0]) {
            memmove(rows, rows + 1, (shown - 1) * sizeof(*rows));
            --shown;
            state->has_parent_row = 0;
        }
        xxwidgets_listbox_replace(state->list, rows, shown);
    } else
        xxwidgets_listbox_clear(state->list);
    snprintf(where, sizeof(where), "%s %s", XXW_TR(state->app, "Folder:"), *state->dir ? state->dir : XXW_TR(state->app, "(drives)"));
    fc_set_text(state, state->where, where);
    if (!readable) fc_say(state, XXW_TR(state->app, "Cannot read this folder"));
    else if (truncated) fc_say(state, XXW_TR(state->app, "Too many entries: the first 20000 are shown"));
    else fc_say(state, "");
    if (select && *select) {
        /* the row is selected and named, so Enter opens it */
        for (i = 0; i < count; ++i)
            if (!strcmp(entries[i].name, select)) {
                xxwidgets_widget_set_value(state->list, (int)i + state->has_parent_row);
                fc_set_text(state, state->name, entries[i].name);
                break;
            }
    }
}

/* Shows folder @p dir (taken over). */
static void fc_enter(fc_state *state, char *dir, const char *select)
{
    free(state->dir);
    state->dir = dir;
    fc_set_text(state, state->name, "");
    fc_refresh(state, select);
}

static void fc_go_up(fc_state *state)
{
    char *parent = fc_parent(state->dir), *came_from;
    if (!parent) return;
    came_from = xxwidgets_strdup(*state->dir ? fc_last_part(state->dir) : "");
#ifdef _WIN32
    /* a drive root: its row in the drive list is "C:\" */
    if (!*parent && came_from && !*came_from) {
        free(came_from);
        came_from = xxwidgets_strdup(state->dir);
    }
#endif
    fc_enter(state, parent, came_from);
    free(came_from);
}

static int fc_accept(fc_state *state, char *path)
{
    free(state->result);
    state->result = path;
    state->accepted = 1;
    state->done = 1;
    return 1;
}

/* Enter / Open: acts on the Name field. */
static void fc_open(fc_state *state)
{
    char *name = fc_text(state->name), *full;
    int is_dir = 0, exists;
    if (!name) return;
    fc_trim(name);
    if (!*name) {
        if (state->mode == XXWIDGETS_FILE_DIALOG_FOLDER && *state->dir) fc_accept(state, xxwidgets_strdup(state->dir));
        else fc_say(state, state->mode == XXWIDGETS_FILE_DIALOG_FOLDER ? XXW_TR(state->app, "Pick a folder") : XXW_TR(state->app, "Type or pick a name"));
        free(name);
        return;
    }
    if (!strcmp(name, "..")) {
        /* also from a drive root to the drive list */
        free(name);
        fc_go_up(state);
        return;
    }
    if (fc_has_wildcard(name)) {
        /* "pics/ *.png" style: go to the folder part, filter by the rest */
        const char *pattern = fc_last_part(name);
        if (pattern != name) {
            char *folder = fc_strndup(name, (size_t)(pattern - name)), *target = folder ? fc_resolve(state->dir, folder) : NULL;
            free(folder);
            if (!target || !fc_stat(target, &is_dir) || !is_dir) {
                fc_say(state, XXW_TR(state->app, "No such folder"));
                free(target);
                free(name);
                return;
            }
            free(state->dir);
            state->dir = target;
        }
        fc_set_text(state, state->filter, pattern);
        fc_set_text(state, state->name, "");
        fc_refresh(state, NULL);
        free(name);
        return;
    }
#ifdef _WIN32
    /* a bare drive "D:" means its root */
    if (((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= 'a' && name[0] <= 'z')) && name[1] == ':' && !name[2]) {
        char root[4] = {name[0], ':', '\\', 0};
        free(name);
        name = xxwidgets_strdup(root);
        if (!name) return;
    }
#endif
    full = fc_resolve(state->dir, name);
    free(name);
    if (!full) return;
    exists = fc_stat(full, &is_dir);
    if (exists && is_dir) {
        fc_enter(state, full, NULL);
        return;
    }
    if (state->mode == XXWIDGETS_FILE_DIALOG_FOLDER) {
        fc_say(state, exists ? XXW_TR(state->app, "Not a folder") : XXW_TR(state->app, "No such folder"));
        free(full);
        return;
    }
    if (state->mode == XXWIDGETS_FILE_DIALOG_OPEN) {
        if (!exists) {
            fc_say(state, XXW_TR(state->app, "No such file"));
            free(full);
            return;
        }
        fc_accept(state, full);
        return;
    }
    /* SAVE */
    if (exists) {
        int yes = 0;
        char question[1400];
        snprintf(question, sizeof(question), "%s\n%s", fc_last_part(full), XXW_TR(state->app, "already exists. Replace it?"));
        if (xxwidgets_question_dialog(state->window, XXW_TR(state->app, "Confirm Save As"), question, XXW_TR(state->app, "Replace"), XXW_TR(state->app, "Cancel"), &yes) !=
                XXWIDGETS_OK ||
            !yes) {
            free(full);
            return;
        }
        fc_accept(state, full);
        return;
    }
    {
        char *parent = fc_parent(full);
        int parent_dir = 0;
        if (!parent || !fc_stat(parent, &parent_dir) || !parent_dir) {
            fc_say(state, XXW_TR(state->app, "No such folder"));
            free(parent);
            free(full);
            return;
        }
        free(parent);
    }
    fc_accept(state, full);
}

/* Folder changes and the filter apply at once (setters are allowed in
 * callbacks), so keys typed ahead act on the new listing; Open waits for
 * the loop because it may ask for confirmation in a nested dialog. */
static void fc_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    fc_state *state = (fc_state *)user;
    (void)app;
    if (state->done) return;
    if (event->widget == state->window && event->type == XXWIDGETS_EVENT_CLOSE) state->done = 1;
    else if (event->widget == state->window && event->type == XXWIDGETS_EVENT_SHORTCUT && (event->value == FC_ACTION_PARENT || event->value == FC_ACTION_BACKSPACE))
        fc_go_up(state);
    else if (event->type == XXWIDGETS_EVENT_CLICK) {
        if (event->widget == state->ok) state->pending = FC_OK;
        else if (event->widget == state->up) fc_go_up(state);
        else if (event->widget == state->cancel) state->done = 1;
    } else if (event->widget == state->list && (event->type == XXWIDGETS_EVENT_SELECT || event->type == XXWIDGETS_EVENT_ACTIVATE)) {
        int row = event->value;
        if (row < 0) return;
        if (state->has_parent_row && row == 0) fc_set_text(state, state->name, "..");
        else if ((size_t)(row - state->has_parent_row) < state->count) fc_set_text(state, state->name, state->entries[row - state->has_parent_row].name);
        if (event->type == XXWIDGETS_EVENT_ACTIVATE) state->pending = FC_OK;
    } else if (event->widget == state->filter && event->type == XXWIDGETS_EVENT_CHANGE && !state->filling)
        fc_refresh(state, NULL);
}

/* Backspace goes up only from the list, where it does not edit text. */
static int fc_shortcut_filter(xxwidgets_widget *window, int action, void *user)
{
    fc_state *state = (fc_state *)user;
    (void)window;
    return action != FC_ACTION_BACKSPACE || xxwidgets_widget_has_focus(state->list) == 1;
}

xxwidgets_status xxwidgets_cell_file_dialog(xxwidgets_widget *owner, xxwidgets_file_dialog_mode mode, const char *title, const char *initial, char **path, int *accepted)
{
    static const xxwidgets_shortcut shortcuts[] = {{"Backspace", FC_ACTION_BACKSPACE}, {"Alt+Up", FC_ACTION_PARENT}};
    xxwidgets_widget *previous_focus = NULL, *widget, *previous_modal, *previous_default, *label;
    int owner_enabled, owner_disabled = 0, modal_attached = 0, hidden, width, height;
    xxwidgets_rect bounds;
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    fc_state state;
    char *select = NULL, *filter = NULL;
    xxwidgets_status status = XXWIDGETS_OK, cleanup;
    *path = NULL;
    *accepted = 0;
    app = owner->app;
    memset(&state, 0, sizeof(state));
    state.app = app;
    state.mode = mode;
    if (!title || !*title)
        title = mode == XXWIDGETS_FILE_DIALOG_SAVE ? XXW_TR(app, "Save As") : mode == XXWIDGETS_FILE_DIALOG_FOLDER ? XXW_TR(app, "Choose Folder") : XXW_TR(app, "Open");
    /* where to start */
    if (initial && *initial && xxwidgets_valid_utf8(initial)) {
        char *full = NULL;
        int is_dir = 0;
        if (fc_has_wildcard(fc_last_part(initial))) {
            const char *pattern = fc_last_part(initial);
            char *folder = fc_strndup(initial, (size_t)(pattern - initial));
            filter = xxwidgets_strdup(pattern);
            full = folder ? fc_resolve(NULL, folder) : NULL;
            free(folder);
            if (full && (!fc_stat(full, &is_dir) || !is_dir)) {
                free(full);
                full = NULL;
            }
            state.dir = full;
        } else {
            full = fc_resolve(NULL, initial);
            if (full && fc_stat(full, &is_dir) && is_dir) state.dir = full;
            else if (full) {
                char *parent = fc_parent(full);
                int parent_dir = 0;
                if (parent && fc_stat(parent, &parent_dir) && parent_dir) {
                    state.dir = parent;
                    select = xxwidgets_strdup(fc_last_part(full));
                } else
                    free(parent);
                free(full);
            }
        }
    }
    if (!state.dir) state.dir = fc_current_dir();
    if (!state.dir) {
        free(select);
        free(filter);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    previous_event = app->on_event;
    previous_user = app->user_data;
    previous_modal = app->modal_window;
    previous_default = app->modal_default;
    owner_enabled = owner->enabled;
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->parent == owner && xxwidgets_focusable(widget)) {
            if (!previous_focus) previous_focus = widget;
            if (xxwidgets_widget_has_focus(widget) == 1) {
                previous_focus = widget;
                break;
            }
        }
    app->on_event = fc_event;
    app->user_data = &state;
    width = owner->rect.width - 4;
    if (width > 100) width = 100;
    if (width < 50) width = 50;
    height = owner->rect.height - 2;
    if (height > 28) height = 28;
    if (height < 14) height = 14;
    bounds.x = owner->rect.x + 2;
    bounds.y = owner->rect.y + 1;
    bounds.width = width;
    bounds.height = height;
    hidden = app->create_hidden;
    app->create_hidden = 1;
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, title, bounds, &state.window);
    app->create_hidden = hidden;
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = state.window;
#define FC_MAKE(var, kind, text, left, top, wide, high)                                                                     \
    do {                                                                                                         \
        bounds.x = (left);                                                                                        \
        bounds.y = (top);                                                                                         \
        bounds.width = (wide);                                                                                    \
        bounds.height = (high);                                                                                   \
        status = xxwidgets_widget_create(app, state.window, (kind), (text), bounds, &(var));                    \
        if (status != XXWIDGETS_OK) goto finish;                                                                 \
    } while (0)
    FC_MAKE(state.where, XXWIDGETS_LABEL, "", 1, 0, width - 2, 1);
    FC_MAKE(state.list, XXWIDGETS_LISTBOX, "", 1, 1, width - 2, height - 7);
    FC_MAKE(label, XXWIDGETS_LABEL, XXW_TR(app, "Name:"), 1, height - 5, 8, 1);
    FC_MAKE(state.name, XXWIDGETS_EDIT, select ? select : "", 9, height - 5, width - 10, 1);
    FC_MAKE(label, XXWIDGETS_LABEL, XXW_TR(app, "Filter:"), 1, height - 4, 8, 1);
    FC_MAKE(state.filter, XXWIDGETS_EDIT, filter ? filter : (mode == XXWIDGETS_FILE_DIALOG_FOLDER ? "" : "*"), 9, height - 4, width - 10, 1);
    FC_MAKE(state.message, XXWIDGETS_LABEL, "", 1, height - 2, width - 37, 1);
    FC_MAKE(state.ok, XXWIDGETS_BUTTON, mode == XXWIDGETS_FILE_DIALOG_SAVE ? XXW_TR(app, "Save") : mode == XXWIDGETS_FILE_DIALOG_FOLDER ? XXW_TR(app, "Choose") : XXW_TR(app, "Open"),
            width - 35, height - 2, 10, 1);
    FC_MAKE(state.up, XXWIDGETS_BUTTON, XXW_TR(app, "Up"), width - 24, height - 2, 10, 1);
    FC_MAKE(state.cancel, XXWIDGETS_BUTTON, XXW_TR(app, "Cancel"), width - 13, height - 2, 10, 1);
#undef FC_MAKE
    if (mode == XXWIDGETS_FILE_DIALOG_FOLDER) {
        status = xxwidgets_widget_set_enabled(state.filter, 0);
        if (status != XXWIDGETS_OK) goto finish;
    }
    fc_refresh(&state, select);
    status = xxwidgets_window_set_shortcuts(state.window, shortcuts, sizeof(shortcuts) / sizeof(shortcuts[0]));
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_shortcut_filter(state.window, fc_shortcut_filter, &state);
    if (status != XXWIDGETS_OK) goto finish;
    /* Enter anywhere acts on the Name field */
    app->modal_default = state.ok;
    status = xxwidgets_widget_set_enabled(owner, 0);
    if (status != XXWIDGETS_OK) goto finish;
    owner_disabled = 1;
    status = xxwidgets_window_set_modality(state.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    modal_attached = 1;
    if (!hidden) {
        status = xxwidgets_widget_set_visible(state.window, 1);
        /* SAVE starts in the Name field, the others in the list */
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_focus(mode == XXWIDGETS_FILE_DIALOG_SAVE || !xxwidgets_listbox_count(state.list) ? state.name : state.list);
    }
    while (status == XXWIDGETS_OK && !state.done && !app->quit) {
        int pending;
        status = xxwidgets_app_poll(app, 30);
        if (status != XXWIDGETS_OK) break;
        pending = state.pending;
        state.pending = FC_NONE;
        if (pending == FC_OK) fc_open(&state);
    }
    if (status != XXWIDGETS_OK || app->quit) state.accepted = 0;
finish:
    if (owner_disabled) {
        cleanup = xxwidgets_widget_set_enabled(owner, owner_enabled);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (state.window) {
        cleanup = xxwidgets_widget_set_visible(state.window, 0);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal_attached) {
        cleanup = xxwidgets_window_set_modality(state.window, NULL, XXWIDGETS_MODELESS);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (state.window) {
        cleanup = xxwidgets_widget_destroy(state.window);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    app->modal_window = previous_modal;
    app->modal_default = previous_default;
    app->on_event = previous_event;
    app->user_data = previous_user;
    if (previous_focus) xxwidgets_widget_focus(previous_focus);
    if (status == XXWIDGETS_OK && state.accepted && state.result) {
        *path = state.result;
        state.result = NULL;
        *accepted = 1;
    }
    free(state.result);
    free(state.dir);
    fc_free_entries(state.entries, state.count);
    free(select);
    free(filter);
    return status;
}
