/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets/xxwidgets_imports.h"
#include "xxwidgets_internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct xxwidgets_imports {
    xxwidgets_widget *owner, *controls[XXWIDGETS_IMPORTS_CONTROL_COUNT];
    xx_import_record *records;
    size_t count, displayed_count;
    char *path, *format, *filter;
    uint64_t file_size;
    int pending;
};
#define C(v, id) ((v)->controls[XXWIDGETS_IMPORTS_##id])
enum {
    FILTER = 1,
    RESET,
    COPY,
    COPY_ALL,
    SAVE
};
static int valid_bounds(xxwidgets_rect b)
{
    return b.x >= 0 && b.y >= 0 && b.width >= 96 && b.height >= 20 && b.x <= 32767 - b.width && b.y <= 32767 - b.height;
}
xxwidgets_status xxwidgets_imports_set_rect(xxwidgets_imports *v, xxwidgets_rect b)
{
    xxwidgets_rect r[XXWIDGETS_IMPORTS_CONTROL_COUNT], old[XXWIDGETS_IMPORTS_CONTROL_COUNT];
    if (!v || !valid_bounds(b)) return XXWIDGETS_INVALID_ARGUMENT;
#define R(id, dx, dy, w, h)                      \
    r[XXWIDGETS_IMPORTS_##id] = (xxwidgets_rect) \
    {                                            \
        b.x + (dx), b.y + (dy), w, h             \
    }
    R(PATH, 0, 0, b.width, 1);
    R(SUMMARY, 0, 2, b.width, 1);
    R(FILTER_LABEL, 0, 4, 8, 2);
    R(FILTER, 9, 4, b.width - 26, 2);
    R(RESET, b.width - 15, 4, 15, 2);
    R(TABLE, 0, 4, b.width, b.height - 10);
    R(DETAILS, 0, b.height - 5, b.width, 1);
    R(COPY, 0, b.height - 3, 16, 2);
    R(COPY_ALL, 18, b.height - 3, 16, 2);
    R(SAVE, 36, b.height - 3, 12, 2);
    R(STATUS, 50, b.height - 3, b.width - 50, 2);
#undef R
    for (size_t i = 0; i < XXWIDGETS_IMPORTS_CONTROL_COUNT; ++i) old[i] = v->controls[i]->rect;
    for (size_t i = 0; i < XXWIDGETS_IMPORTS_CONTROL_COUNT; ++i) {
        xxwidgets_status status = xxwidgets_widget_set_rect(v->controls[i], r[i]);
        if (status != XXWIDGETS_OK) {
            for (size_t j = 0; j < i; ++j) (void)xxwidgets_widget_set_rect(v->controls[j], old[j]);
            return status;
        }
    }
    return XXWIDGETS_OK;
}
static void free_records(xx_import_record *records, size_t count)
{
    if (records)
        for (size_t i = 0; i < count; ++i) {
            free(records[i].name);
            free(records[i].library_name);
        }
    free(records);
}
static void describe(const xxwidgets_app *app, const xx_import_record *r, char *out, size_t capacity)
{
    char offset[32], address[32];
    if (!r) {
        snprintf(out, capacity, "%s", XXW_TR(app, "No import selected"));
        return;
    }
    if (r->offset < 0) strcpy(offset, "-");
    else snprintf(offset, sizeof(offset), "0x%" PRIX64, (uint64_t)r->offset);
    if (r->address == UINT64_MAX) strcpy(address, "-");
    else snprintf(address, sizeof(address), "0x%" PRIX64, r->address);
    snprintf(out, capacity, "File offset %s | Address %s | Hint %" PRIu32 " | %s%s", offset, address, r->hint, r->is_delay ? "Delay " : "",
             r->by_ordinal ? "Ordinal" : "Named");
}
static int matches(const char *text, const char *filter)
{
    size_t length = strlen(filter);
    if (!length) return 1;
    if (!text) return 0;
    for (; *text; ++text) {
        size_t i;
        for (i = 0; i < length && text[i]; ++i) {
            unsigned char a = (unsigned char)text[i], b = (unsigned char)filter[i];
            if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
            if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
            if (a != b) break;
        }
        if (i == length) return 1;
    }
    return 0;
}
static xxwidgets_status present(xxwidgets_imports *v, const xxwidgets_imports_data *data, const char *filter)
{
    xx_import_record *rows = data->count ? malloc(data->count * sizeof(*rows)) : NULL;
    size_t count = 0;
    char summary[256], details[256];
    char *filter_copy = xxwidgets_strdup(filter);
    char *texts[5] = {0}, *old[5];
    xxwidgets_widget *labels[] = {C(v, PATH), C(v, SUMMARY), C(v, FILTER), C(v, DETAILS), C(v, STATUS)};
    xxwidgets_widget *buttons[] = {C(v, COPY), C(v, COPY_ALL), C(v, SAVE)};
    enum { BUTTONS = sizeof(buttons) / sizeof(*buttons) };
    int enabled[BUTTONS];
    xxwidgets_status status = XXWIDGETS_OUT_OF_MEMORY;
    if ((data->count && !rows) || !filter_copy) {
        free(rows);
        free(filter_copy);
        return status;
    }
    for (size_t i = 0; i < data->count; ++i)
        if (matches(data->records[i].library_name, filter) || matches(data->records[i].name, filter)) rows[count++] = data->records[i];
    snprintf(summary, sizeof(summary), "%s | %" PRIu64 " %s | %zu / %zu %s", data->format, data->file_size, XXW_TR(v->owner->app, "bytes"), count, data->count,
             xxwidgets_app_ngettext(v->owner->app, "import", "imports", data->count));
    describe(v->owner->app, count ? rows : NULL, details, sizeof(details));
    texts[0] = xxwidgets_strdup(data->path);
    texts[1] = xxwidgets_strdup(summary);
    texts[2] = xxwidgets_strdup(filter);
    texts[3] = xxwidgets_strdup(details);
    texts[4] = xxwidgets_strdup(count ? XXW_TR(v->owner->app, "Select an import") : XXW_TR(v->owner->app, "No imports match"));
    for (size_t i = 0; i < 5; ++i)
        if (!texts[i]) goto finish;
    for (size_t i = 0; i < 5; ++i) {
        old[i] = labels[i]->text;
        labels[i]->text = texts[i];
    }
    for (size_t i = 0; i < BUTTONS; ++i) {
        enabled[i] = buttons[i]->enabled;
        buttons[i]->enabled = count && (buttons[i] != C(v, SAVE) || xxwidgets_file_dialog_available(v->owner->app));
    }
    status = XXWIDGETS_OK;
    ++v->owner->app->syncing;
    for (size_t i = 0; i < 5 && status == XXWIDGETS_OK; ++i) status = v->owner->app->ops->sync(labels[i]);
    for (size_t i = 0; i < BUTTONS && status == XXWIDGETS_OK; ++i) status = v->owner->app->ops->sync(buttons[i]);
    --v->owner->app->syncing;
    if (status == XXWIDGETS_OK) status = xxwidget_importsviewer_set_records(C(v, TABLE), rows, count);
    if (status != XXWIDGETS_OK) {
        for (size_t i = 0; i < 5; ++i) labels[i]->text = old[i];
        for (size_t i = 0; i < BUTTONS; ++i) buttons[i]->enabled = enabled[i];
        ++v->owner->app->syncing;
        for (size_t i = 0; i < 5; ++i) (void)v->owner->app->ops->sync(labels[i]);
        for (size_t i = 0; i < BUTTONS; ++i) (void)v->owner->app->ops->sync(buttons[i]);
        --v->owner->app->syncing;
        goto finish;
    }
    for (size_t i = 0; i < 5; ++i) {
        free(old[i]);
        texts[i] = NULL;
    }
    free(v->filter);
    v->filter = filter_copy;
    v->displayed_count = count;
    filter_copy = NULL;
finish:
    for (size_t i = 0; i < 5; ++i) free(texts[i]);
    free(rows);
    free(filter_copy);
    return status;
}
xxwidgets_status xxwidgets_imports_create(xxwidgets_widget *owner, xxwidgets_rect bounds, xxwidgets_imports **out)
{
    static const xxwidgets_kind kinds[] = {XXWIDGETS_LABEL, XXWIDGETS_LABEL, XXWIDGETS_LABEL, XXWIDGETS_EDIT, XXWIDGETS_BUTTON, XXWIDGET_IMPORTSVIEWER,
                                           XXWIDGETS_LABEL, XXWIDGETS_BUTTON, XXWIDGETS_BUTTON, XXWIDGETS_LABEL, XXWIDGETS_BUTTON};
    static const char *const names[] = {
        "", "", XXW_N_("Filter"), "", XXW_N_("Reset"), XXW_N_("Imports"), XXW_N_("No import selected"), XXW_N_("Copy row"), XXW_N_("Copy visible"), "", XXW_N_("Save")};
    xxwidgets_imports *v;
    xxwidgets_status status;
    if (!out) return XXWIDGETS_INVALID_ARGUMENT;
    *out = NULL;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !valid_bounds(bounds)) return XXWIDGETS_INVALID_ARGUMENT;
    if (owner->app->dispatch_depth || owner->app->polling || owner->app->syncing) return XXWIDGETS_BUSY;
    v = calloc(1, sizeof(*v));
    if (!v) return XXWIDGETS_OUT_OF_MEMORY;
    v->owner = owner;
    for (size_t i = 0; i < XXWIDGETS_IMPORTS_CONTROL_COUNT; ++i) {
        status = xxwidgets_widget_create(owner->app, owner, kinds[i], XXW_TR(owner->app, names[i]), (xxwidgets_rect){0, 0, 1, 1}, v->controls + i);
        if (status != XXWIDGETS_OK) goto fail;
    }
    /* One row: a long path keeps its file name, and '&' is shown as is. */
    C(v, PATH)->keep_end = 1;
    /* Column headers provide the visible filters. Retain these controls for
     * the existing programmatic filtering API and control IDs. */
    status = xxwidgets_widget_set_visible(C(v, FILTER_LABEL), 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(C(v, FILTER), 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(C(v, RESET), 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_imports_set_rect(v, bounds);
    if (status == XXWIDGETS_OK) {
        xxwidgets_imports_data empty = {"", "", 0, NULL, 0};
        status = xxwidgets_imports_set_data(v, &empty);
    }
    if (status != XXWIDGETS_OK) goto fail;
    *out = v;
    return XXWIDGETS_OK;
fail:
    xxwidgets_imports_destroy(v);
    return status;
}
xxwidgets_status xxwidgets_imports_destroy(xxwidgets_imports *v)
{
    if (!v) return XXWIDGETS_INVALID_ARGUMENT;
    if (v->owner->app->dispatch_depth || v->owner->app->polling || v->owner->app->syncing) return XXWIDGETS_BUSY;
    for (size_t i = 0; i < XXWIDGETS_IMPORTS_CONTROL_COUNT; ++i)
        if (v->controls[i]) (void)xxwidgets_widget_destroy(v->controls[i]);
    free_records(v->records, v->count);
    free(v->path);
    free(v->format);
    free(v->filter);
    free(v);
    return XXWIDGETS_OK;
}
xxwidgets_widget *xxwidgets_imports_control(const xxwidgets_imports *v, xxwidgets_imports_control_id id)
{
    return v && id >= 0 && id < XXWIDGETS_IMPORTS_CONTROL_COUNT ? v->controls[id] : NULL;
}
size_t xxwidgets_imports_count(const xxwidgets_imports *v)
{
    return v ? v->count : 0;
}
size_t xxwidgets_imports_visible_count(const xxwidgets_imports *v)
{
    return v ? xxwidgets_table_visible_count(C(v, TABLE)) : 0;
}
static xxwidgets_status update_visible_state(xxwidgets_imports *v)
{
    size_t count = xxwidgets_imports_visible_count(v);
    char summary[256];
    xxwidgets_status status;
    if (count == v->displayed_count) return XXWIDGETS_OK;
    snprintf(summary, sizeof(summary), "%s | %" PRIu64 " %s | %zu / %zu %s", v->format, v->file_size, XXW_TR(v->owner->app, "bytes"), count, v->count,
             xxwidgets_app_ngettext(v->owner->app, "import", "imports", v->count));
    status = xxwidgets_widget_set_text(C(v, SUMMARY), summary);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(C(v, COPY), count != 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(C(v, COPY_ALL), count != 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(C(v, SAVE), count && xxwidgets_file_dialog_available(v->owner->app));
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_set_text(C(v, STATUS), count ? XXW_TR(v->owner->app, "Select an import") : XXW_TR(v->owner->app, "No imports match"));
    if (status == XXWIDGETS_OK) v->displayed_count = count;
    return status;
}
xxwidgets_status xxwidgets_imports_set_data(xxwidgets_imports *v, const xxwidgets_imports_data *data)
{
    xx_import_record *copy = NULL;
    char *path = NULL, *format = NULL;
    size_t total = 0;
    xxwidgets_status status = XXWIDGETS_OUT_OF_MEMORY;
    if (!v || !data || !xxwidgets_valid_utf8(data->path) || !xxwidgets_valid_utf8(data->format) || strlen(data->format) > 128 ||
        data->count > XXWIDGETS_IMPORTS_MAX_RECORDS || (data->count && !data->records))
        return XXWIDGETS_INVALID_ARGUMENT;
    if (v->owner->app->dispatch_depth || v->owner->app->polling || v->owner->app->syncing) return XXWIDGETS_BUSY;
    for (size_t i = 0; i < data->count; ++i) {
        const xx_import_record *r = data->records + i;
        const char *strings[] = {r->library_name ? r->library_name : "", r->name ? r->name : ""};
        if (r->offset < -1 || (r->offset >= 0 && (uint64_t)r->offset >= data->file_size)) return XXWIDGETS_INVALID_ARGUMENT;
        for (size_t j = 0; j < 2; ++j) {
            size_t n = strlen(strings[j]);
            if (n > XXWIDGETS_IMPORTS_MAX_NAME || !xxwidgets_valid_utf8(strings[j]) || n + 1 > XXWIDGETS_IMPORTS_MAX_TEXT - total) return XXWIDGETS_INVALID_ARGUMENT;
            total += n + 1;
        }
    }
    path = xxwidgets_strdup(data->path);
    format = xxwidgets_strdup(data->format);
    copy = data->count ? calloc(data->count, sizeof(*copy)) : NULL;
    if (!path || !format || (data->count && !copy)) goto finish;
    for (size_t i = 0; i < data->count; ++i) {
        copy[i] = data->records[i];
        copy[i].name = xxwidgets_strdup(data->records[i].name ? data->records[i].name : "");
        copy[i].library_name = xxwidgets_strdup(data->records[i].library_name ? data->records[i].library_name : "");
        if (!copy[i].name || !copy[i].library_name) goto finish;
    }
    {
        xxwidgets_imports_data owned = {path, format, data->file_size, copy, data->count};
        status = present(v, &owned, "");
    }
    if (status != XXWIDGETS_OK) goto finish;
    free_records(v->records, v->count);
    free(v->path);
    free(v->format);
    v->records = copy;
    v->count = data->count;
    v->path = path;
    v->format = format;
    v->file_size = data->file_size;
    v->pending = 0;
    copy = NULL;
    path = format = NULL;
finish:
    free_records(copy, copy ? data->count : 0);
    free(path);
    free(format);
    return status;
}
xxwidgets_status xxwidgets_imports_set_filter(xxwidgets_imports *v, const char *filter)
{
    xxwidgets_imports_data data;
    if (!v || !xxwidgets_valid_utf8(filter) || strlen(filter) > 256) return XXWIDGETS_INVALID_ARGUMENT;
    if (v->owner->app->dispatch_depth || v->owner->app->polling || v->owner->app->syncing) return XXWIDGETS_BUSY;
    data = (xxwidgets_imports_data){v->path, v->format, v->file_size, v->records, v->count};
    return present(v, &data, filter);
}
static size_t row_text(xxwidgets_widget *table, size_t i, char *out, size_t capacity)
{
    xx_import_record r;
    char offset[32];
    xxwidget_importsviewer_get_record(table, i, &r);
    if (r.offset < 0) strcpy(offset, "-");
    else snprintf(offset, sizeof(offset), "0x%" PRIX64, (uint64_t)r.offset);
    return (size_t)snprintf(out, capacity, "%s\t%s\t%s\t%" PRIu32 "\t%s\t%s\t%s\n", xxwidgets_binaryviewer_cell(table, i, 0), xxwidgets_binaryviewer_cell(table, i, 1),
                            xxwidgets_binaryviewer_cell(table, i, 2), r.hint, offset, xxwidgets_binaryviewer_cell(table, i, 3), xxwidgets_binaryviewer_cell(table, i, 4));
}
static xxwidgets_status export_text(const xxwidgets_imports *v, size_t index, char *buffer, size_t capacity, size_t *required, size_t limit)
{
    static const char header[] = "Library\tName\tOrdinal\tHint\tFile offset\tAddress\tKind\n";
    size_t count, first, last, length = sizeof(header) - 1, pos = 0;
    xxwidgets_widget *table;
    if (!v || (!buffer && capacity)) return XXWIDGETS_INVALID_ARGUMENT;
    table = C(v, TABLE);
    count = xxwidget_importsviewer_count(table);
    if (index != SIZE_MAX && (index >= count || xxwidgets_tabular_display_row(table, index) == SIZE_MAX)) return XXWIDGETS_INVALID_ARGUMENT;
    first = index == SIZE_MAX ? 0 : index;
    last = index == SIZE_MAX ? count : index + 1;
    for (size_t i = first; i < last; ++i) {
        if (xxwidgets_tabular_display_row(table, i) == SIZE_MAX) continue;
        size_t bytes = row_text(table, i, NULL, 0);
        if (bytes > limit - length) return XXWIDGETS_UNAVAILABLE;
        length += bytes;
    }
    if (required) *required = length + 1;
    if (!buffer && !capacity) return XXWIDGETS_OK;
    if (capacity <= length) {
        if (capacity) buffer[0] = 0;
        return XXWIDGETS_BUFFER_TOO_SMALL;
    }
    memcpy(buffer, header, sizeof(header) - 1);
    pos = sizeof(header) - 1;
    for (size_t i = first; i < last; ++i)
        if (xxwidgets_tabular_display_row(table, i) != SIZE_MAX) pos += row_text(table, i, buffer + pos, capacity - pos);
    buffer[pos] = 0;
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_imports_export_text(const xxwidgets_imports *v, size_t index, char *buffer, size_t capacity, size_t *required)
{
    return export_text(v, index, buffer, capacity, required, 32U * 1024U * 1024U);
}
static xxwidgets_status save_visible(xxwidgets_imports *v)
{
    xxwidgets_app *app = v->owner->app;
    char *path = NULL, *text = NULL;
    const char *message = "";
    size_t required;
    int accepted = 0;
    xxwidgets_status status;
    if (!C(v, SAVE)->enabled) return XXWIDGETS_OK;
    status = xxwidgets_file_dialog(v->owner, XXWIDGETS_FILE_DIALOG_SAVE, XXW_TR(app, "Save visible imports"), "imports.tsv", &path, &accepted);
    if (status != XXWIDGETS_OK) message = XXW_TR(app, "Save failed");
    else if (accepted) {
        /* Use the Copy visible format without the clipboard size limit. */
        message = XXW_TR(app, "Save failed");
        if (export_text(v, SIZE_MAX, NULL, 0, &required, SIZE_MAX - 1) == XXWIDGETS_OK && (text = malloc(required)) &&
            export_text(v, SIZE_MAX, text, required, NULL, SIZE_MAX - 1) == XXWIDGETS_OK && xxwidgets_write_text_file(app, path, text, 1))
            message = XXW_TR(app, "Saved");
    }
    free(text);
    free(path);
    return xxwidgets_widget_set_text(C(v, STATUS), message);
}
xxwidgets_status xxwidgets_imports_handle_event(xxwidgets_imports *v, const xxwidgets_event *event)
{
    if (!v || !event) return XXWIDGETS_INVALID_ARGUMENT;
    if (event->type == XXWIDGETS_EVENT_CHANGE && event->widget == C(v, TABLE)) return update_visible_state(v);
    if (event->type == XXWIDGETS_EVENT_SELECT && event->widget == C(v, TABLE)) {
        size_t index;
        xx_import_record r;
        char details[256];
        xxwidgets_status status = xxwidget_importsviewer_get_selection(C(v, TABLE), &index, &r);
        if (status != XXWIDGETS_OK) return status;
        describe(v->owner->app, index == SIZE_MAX ? NULL : &r, details, sizeof(details));
        return xxwidgets_widget_set_text(C(v, DETAILS), details);
    }
    if (event->type == XXWIDGETS_EVENT_CHANGE && event->widget == C(v, FILTER)) v->pending = FILTER;
    if (event->type == XXWIDGETS_EVENT_CLICK) {
        if (event->widget == C(v, RESET)) v->pending = RESET;
        else if (event->widget == C(v, COPY)) v->pending = COPY;
        else if (event->widget == C(v, COPY_ALL)) v->pending = COPY_ALL;
        else if (event->widget == C(v, SAVE) && C(v, SAVE)->enabled) v->pending = SAVE;
    }
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_imports_process(xxwidgets_imports *v)
{
    int action;
    xxwidgets_status status = XXWIDGETS_OK;
    if (!v) return XXWIDGETS_INVALID_ARGUMENT;
    if (v->owner->app->dispatch_depth || v->owner->app->polling || v->owner->app->syncing) return XXWIDGETS_BUSY;
    status = update_visible_state(v);
    if (status != XXWIDGETS_OK) return status;
    action = v->pending;
    v->pending = 0;
    if (!action) return XXWIDGETS_OK;
    if (action == SAVE) return save_visible(v);
    if (action == FILTER || action == RESET) {
        char filter[257] = {0};
        if (action == FILTER) status = xxwidgets_widget_get_text(C(v, FILTER), filter, sizeof(filter), NULL);
        if (status == XXWIDGETS_OK) status = xxwidgets_imports_set_filter(v, filter);
        if (status == XXWIDGETS_OK) return status;
        (void)xxwidgets_widget_set_text(C(v, FILTER), v->filter ? v->filter : "");
        return xxwidgets_widget_set_text(C(v, STATUS), XXW_TR(v->owner->app, "Cannot apply filter (maximum 256 bytes)"));
    }
    if (action == COPY || action == COPY_ALL) {
        size_t index = SIZE_MAX, required;
        char *text;
        xx_import_record r;
        if (action == COPY) {
            status = xxwidget_importsviewer_get_selection(C(v, TABLE), &index, &r);
            if (status != XXWIDGETS_OK || index == SIZE_MAX) return status;
        }
        status = xxwidgets_imports_export_text(v, index, NULL, 0, &required);
        if (status != XXWIDGETS_OK) return xxwidgets_widget_set_text(C(v, STATUS), XXW_TR(v->owner->app, "Cannot copy that many imports"));
        text = malloc(required);
        if (!text) return XXWIDGETS_OUT_OF_MEMORY;
        status = xxwidgets_imports_export_text(v, index, text, required, NULL);
        if (status == XXWIDGETS_OK) status = xxwidgets_clipboard_set_text(v->owner, text);
        free(text);
        return xxwidgets_widget_set_text(C(v, STATUS), status == XXWIDGETS_OK ? XXW_TR(v->owner->app, "Copied") : XXW_TR(v->owner->app, "Clipboard unavailable"));
    }
    return status;
}
