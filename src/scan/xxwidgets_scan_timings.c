/* SPDX-License-Identifier: MIT */
#include "xxwidgets_internal.h"
#include "xxwidgets/xxwidgets_scan_panel.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct timings_dialog {
    xxwidgets_widget *window, *table, *copy, *visible, *status, *close;
    int done, pending;
    xxwidgets_status failure;
} timings_dialog;

/* Sort references, keeping the caller's execution order for equal durations. */
static int longer_first(const void *left, const void *right)
{
    const xxwidgets_scan_timing *a = *(const xxwidgets_scan_timing *const *)left;
    const xxwidgets_scan_timing *b = *(const xxwidgets_scan_timing *const *)right;
    if (a->duration_ms != b->duration_ms) return a->duration_ms > b->duration_ms ? -1 : 1;
    return (a > b) - (a < b);
}

static xxwidgets_status fill_timings(xxwidgets_widget *table, const xxwidgets_scan_timing *rows, size_t count)
{
    const xxwidgets_scan_timing **order = calloc(count, sizeof(*order));
    const char **cells = calloc(count, 2 * sizeof(*cells));
    char (*numbers)[24] = calloc(count, sizeof(*numbers));
    xxwidgets_status status = XXWIDGETS_OUT_OF_MEMORY;
    if (order && cells && numbers) {
        for (size_t i = 0; i < count; ++i) order[i] = &rows[i];
        qsort(order, count, sizeof(*order), longer_first);
        for (size_t i = 0; i < count; ++i) {
            snprintf(numbers[i], sizeof(numbers[i]), "%lld", order[i]->duration_ms);
            cells[2 * i] = numbers[i];
            cells[2 * i + 1] = order[i]->script;
        }
        status = xxwidgets_table_set_rows(table, cells, count);
    }
    free(numbers);
    free(cells);
    free(order);
    return status;
}

static xxwidgets_status timing_selection(timings_dialog *d)
{
    size_t count = xxwidgets_table_visible_count(d->table);
    xxwidgets_app *app = d->window->app;
    char text[128];
    snprintf(text, sizeof(text), "%zu %s", count, xxwidgets_app_ngettext(app, "timing record", "timing records", count));
    xxwidgets_status status = xxwidgets_widget_set_enabled(d->copy, count && d->table->value >= 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(d->visible, count != 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(d->status, text);
    return status;
}

/* Model selection is independent of the visible row index. Use the same
 * escaped text as the table to keep tabs and newlines inside a single cell. */
static xxwidgets_status copy_timings(timings_dialog *d)
{
    size_t first = 0, last = xxwidgets_table_visible_count(d->table), bytes = 0;
    if (d->pending == XXWIDGETS_VIEWER_TABLE_COPY) {
        if (d->table->value < 0) return XXWIDGETS_OK;
        first = xxwidgets_tabular_display_row(d->table, (size_t)d->table->value);
        if (first == SIZE_MAX) return XXWIDGETS_OK;
        last = first + 1;
    }
    if (first == last) return XXWIDGETS_OK;
    for (size_t i = first; i < last; ++i) {
        for (size_t j = 0; j < 2; ++j) {
            size_t length = strlen(xxwidgets_tabular_cell(d->table, i, j));
            if (length >= SIZE_MAX - bytes) return XXWIDGETS_OUT_OF_MEMORY;
            bytes += length + 1;
        }
    }
    char *text = malloc(bytes), *out = text;
    if (!text) return XXWIDGETS_OUT_OF_MEMORY;
    for (size_t i = first; i < last; ++i) {
        for (size_t j = 0; j < 2; ++j) {
            const char *cell = xxwidgets_tabular_cell(d->table, i, j);
            size_t length = strlen(cell);
            memcpy(out, cell, length);
            out += length;
            *out++ = j ? '\n' : '\t';
        }
    }
    out[-1] = 0;
    xxwidgets_status status = xxwidgets_clipboard_set_text(d->window, text);
    free(text);
    return xxwidgets_widget_set_text(d->status, status == XXWIDGETS_OK ? XXW_TR(d->window->app, "Copied") : XXW_TR(d->window->app, "Clipboard unavailable"));
}

static xxwidgets_status layout_timings(timings_dialog *d)
{
    xxwidgets_rect rect = d->window->rect;
    int width = rect.width < 72 ? 72 : rect.width, height = rect.height < 14 ? 14 : rect.height;
    xxwidgets_status status = xxwidgets_widget_set_rect(d->table, (xxwidgets_rect){1, 1, width - 2, height - 5});
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(d->copy, (xxwidgets_rect){1, height - 3, 14, 2});
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(d->visible, (xxwidgets_rect){16, height - 3, 17, 2});
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(d->status, (xxwidgets_rect){34, height - 3, width - 48, 2});
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(d->close, (xxwidgets_rect){width - 13, height - 3, 12, 2});
    return status;
}

static void timings_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    timings_dialog *d = user;
    (void)app;
    if (d->failure != XXWIDGETS_OK) return;
    if (event->widget == d->window) {
        if (event->type == XXWIDGETS_EVENT_CLOSE || (event->type == XXWIDGETS_EVENT_SHORTCUT && event->value == 1)) d->done = 1;
        else if (event->type == XXWIDGETS_EVENT_SHORTCUT) d->failure = xxwidgets_table_dialog_shortcut(event->value, d->table, d->copy, d->visible);
        else if (event->type == XXWIDGETS_EVENT_RESIZE && d->close) d->failure = layout_timings(d);
    } else if (event->type == XXWIDGETS_EVENT_CLICK) {
        if (event->widget == d->close) d->done = 1;
        else if (event->widget == d->copy) d->pending = XXWIDGETS_VIEWER_TABLE_COPY;
        else if (event->widget == d->visible) d->pending = XXWIDGETS_VIEWER_TABLE_COPY_VISIBLE;
    } else if (event->widget == d->table && (event->type == XXWIDGETS_EVENT_SELECT || event->type == XXWIDGETS_EVENT_CHANGE))
        d->failure = timing_selection(d);
}

xxwidgets_status xxwidgets_scan_timings_dialog(xxwidgets_widget *owner, const xxwidgets_scan_timing *rows, size_t count)
{
    static const xxwidgets_shortcut keys[] = {{"Esc", 1}, {"Ctrl+C", XXWIDGETS_VIEWER_TABLE_COPY}, {"Meta+C", XXWIDGETS_VIEWER_TABLE_COPY},
                                                {"Ctrl+Shift+C", XXWIDGETS_VIEWER_TABLE_COPY_VISIBLE}, {"Meta+Shift+C", XXWIDGETS_VIEWER_TABLE_COPY_VISIBLE}};
    timings_dialog d = {0};
    xxwidgets_status status, cleanup;
    xxwidgets_widget *focus = NULL;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || (count && !rows) || count > INT_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_app *app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || app->modal_window || app->quit) return XXWIDGETS_BUSY;
    const char *title = XXW_TR(app, "Signature timings");
    if (!count) return xxwidgets_text_dialog(owner, title, XXW_TR(app, "No signature timings were recorded."));
    const char *titles[] = {XXW_TR(app, "Duration (ms)"), XXW_TR(app, "Script")};
    xxwidgets_event_fn previous_event = app->on_event;
    void *previous_user = app->user_data;
    xxwidgets_widget *previous_default = app->modal_default;
    for (xxwidgets_widget *w = app->widgets; w; w = w->next)
        if (w->parent == owner && xxwidgets_focusable(w) && xxwidgets_widget_has_focus(w) == 1) {
            focus = w;
            break;
        }
    status = xxwidgets_modal_create_window(owner, title, 86, 24, &d.window);
    if (status != XXWIDGETS_OK) return status;
    app->modal_window = d.window;
    app->modal_default = NULL;
    app->on_event = timings_event;
    app->user_data = &d;
    xxwidgets_rect initial = {1, 1, 1, 1};
    status = xxwidgets_window_set_minimum_size(d.window, 72, 14);
    if (status == XXWIDGETS_OK) status = xxwidgets_table_create_virtual(d.window, initial, titles, 2, &d.table);
    if (status == XXWIDGETS_OK) status = fill_timings(d.table, rows, count);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, d.window, XXWIDGETS_BUTTON, XXW_TR(app, "Copy row"), initial, &d.copy);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, d.window, XXWIDGETS_BUTTON, XXW_TR(app, "Copy visible"), initial, &d.visible);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, d.window, XXWIDGETS_LABEL, "", initial, &d.status);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, d.window, XXWIDGETS_BUTTON, XXW_TR(app, "Close"), initial, &d.close);
    if (status == XXWIDGETS_OK) status = layout_timings(&d);
    if (status == XXWIDGETS_OK) status = timing_selection(&d);
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_shortcuts(d.window, keys, sizeof(keys) / sizeof(*keys));
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_modality(d.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status == XXWIDGETS_OK) status = xxwidgets_modal_present(d.window, d.table);
    while (status == XXWIDGETS_OK && !d.done && !app->quit) {
        status = xxwidgets_app_poll(app, 30);
        if (status == XXWIDGETS_OK) status = d.failure;
        if (status == XXWIDGETS_OK && d.pending) status = copy_timings(&d);
        d.pending = 0;
    }
    cleanup = xxwidgets_window_set_modality(d.window, NULL, XXWIDGETS_MODELESS);
    if (status == XXWIDGETS_OK) status = cleanup;
    cleanup = xxwidgets_widget_destroy(d.window);
    if (status == XXWIDGETS_OK) status = cleanup;
    app->modal_window = NULL;
    app->modal_default = previous_default;
    app->on_event = previous_event;
    app->user_data = previous_user;
    if (focus) (void)xxwidgets_widget_focus(focus);
    return status;
}
