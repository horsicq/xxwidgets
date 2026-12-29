/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_internal.h"
#include "xxwidgets/xxwidgets_hash.h"
#include "xxfclib/io/xx_io.h"
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct hash_modal {
    xxwidgets_widget *window, *close;
    xxwidgets_hash *view;
    const xxwidgets_hash_source *source;
    xxwidgets_widget *save, *reload, *region, *offset, *size, *method;
    uint64_t file_size, applied_offset, applied_size;
    size_t methods;
    int done, pending_save, pending_reload;
    xxwidgets_status failure;
} hash_modal;

static xxwidgets_status feedback(hash_modal *modal, const char *text)
{
    return xxwidgets_widget_set_text(xxwidgets_hash_control(modal->view, XXWIDGETS_HASH_STATUS), text);
}

static xxwidgets_status select_region(hash_modal *modal, int index)
{
    char text[24];
    uint64_t offset = 0, size = modal->file_size;
    if (index == 1) return XXWIDGETS_OK; /* Custom range keeps the current edits. */
    if (index < 0 || (size_t)index >= modal->source->count + 2) return XXWIDGETS_INVALID_ARGUMENT;
    if (index >= 2) {
        offset = modal->source->regions[index - 2].offset;
        size = modal->source->regions[index - 2].size;
    }
    snprintf(text, sizeof(text), "0x%" PRIX64, offset);
    xxwidgets_status status = xxwidgets_widget_set_text(modal->offset, text);
    snprintf(text, sizeof(text), "0x%" PRIX64, size);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(modal->size, text);
    return status;
}

static xxwidgets_status create_range_controls(hash_modal *modal, const xxwidgets_hash_entry *entries)
{
    xxwidgets_app *app = modal->window->app;
    xxwidgets_widget *label;
    const char *regions[1026], *methods[65];
    xxwidgets_status status;
    regions[0] = XXW_TR(app, "Whole file");
    regions[1] = XXW_TR(app, "Custom range");
    for (size_t i = 0; i < modal->source->count; ++i) {
        const xxwidgets_hash_region *r = modal->source->regions + i;
        if (r->offset > modal->file_size || r->size > modal->file_size - r->offset || !r->name) return XXWIDGETS_INVALID_ARGUMENT;
        regions[i + 2] = r->name;
    }
    methods[0] = XXW_TR(app, "All");
    for (size_t i = 0; i < modal->methods; ++i) methods[i + 1] = entries[i].algorithm;
#define ADD(kind, text, x, y, width, control)                                                                                   \
    do {                                                                                                                       \
        status = xxwidgets_widget_create(app, modal->window, kind, text, (xxwidgets_rect){x, y, width, 2}, &control);            \
        if (status != XXWIDGETS_OK) return status;                                                                             \
    } while (0)
    ADD(XXWIDGETS_LABEL, XXW_TR(app, "Region"), 1, 1, 10, label);
    ADD(XXWIDGETS_COMBOBOX, "", 12, 1, 38, modal->region);
    ADD(XXWIDGETS_LABEL, XXW_TR(app, "Method"), 52, 1, 10, label);
    ADD(XXWIDGETS_COMBOBOX, "", 63, 1, 25, modal->method);
    ADD(XXWIDGETS_LABEL, XXW_TR(app, "Offset"), 1, 4, 10, label);
    ADD(XXWIDGETS_EDIT, "", 12, 4, 22, modal->offset);
    ADD(XXWIDGETS_LABEL, XXW_TR(app, "Size"), 36, 4, 8, label);
    ADD(XXWIDGETS_EDIT, "", 45, 4, 22, modal->size);
    ADD(XXWIDGETS_BUTTON, XXW_TR(app, "Reload"), 69, 4, 19, modal->reload);
#undef ADD
    status = xxwidgets_combobox_set_items(modal->region, regions, modal->source->count + 2);
    if (status == XXWIDGETS_OK) status = xxwidgets_combobox_set_items(modal->method, methods, modal->methods + 1);
    if (status == XXWIDGETS_OK) status = select_region(modal, 0);
    return status;
}

/* Accept decimal and 0x-prefixed values, rejecting signs and overflow. */
static int range_number(xxwidgets_widget *edit, uint64_t *number)
{
    char text[32], *p = text;
    uint64_t value = 0;
    unsigned base = 10;
    if (xxwidgets_widget_get_text(edit, text, sizeof(text), NULL) != XXWIDGETS_OK) return 0;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    }
    if (!*p) return 0;
    for (; *p; ++p) {
        unsigned digit = *p >= '0' && *p <= '9' ? *p - '0' : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 : *p >= 'A' && *p <= 'F' ? *p - 'A' + 10 : 16;
        if (digit >= base || value > (UINT64_MAX - digit) / base) return 0;
        value = value * base + digit;
    }
    *number = value;
    return 1;
}

static xxwidgets_status reload_range(hash_modal *modal)
{
    uint64_t offset, size;
    int method;
    xxwidgets_app *app = modal->window->app;
    if (!range_number(modal->offset, &offset) || !range_number(modal->size, &size) || offset > modal->file_size || size > modal->file_size - offset ||
        (!size && modal->file_size))
        return feedback(modal, XXW_TR(app, "Invalid offset or size"));
    xxwidgets_status status = xxwidgets_widget_get_value(modal->method, &method);
    if (status != XXWIDGETS_OK) return status;
    if (method < 0 || (size_t)method > modal->methods) return XXWIDGETS_INVALID_ARGUMENT;
    status = modal->source->reload(modal->window, modal->view, offset, size, (size_t)method, modal->source->user);
    if (status != XXWIDGETS_OK) return feedback(modal, status == XXWIDGETS_UNAVAILABLE ? XXW_TR(app, "Cancelled") : XXW_TR(app, "Reload failed"));
    modal->applied_offset = offset;
    modal->applied_size = size;
    return XXWIDGETS_OK;
}

static xxwidgets_status save_hashes(hash_modal *modal)
{
    xxwidgets_app *app = modal->window->app;
    const char *message = "";
    char *path = NULL, *text = NULL;
    int accepted = 0;
    size_t required;
    xxwidgets_status status = xxwidgets_file_dialog(modal->window, XXWIDGETS_FILE_DIALOG_SAVE, XXW_TR(app, "Save hashes"), "hashes.txt", &path, &accepted);
    if (status != XXWIDGETS_OK) message = XXW_TR(app, "Save failed");
    else if (accepted && xx_io_file_exists_a(path)) message = XXW_TR(app, "File exists. Choose another name.");
    else if (accepted) {
        message = XXW_TR(app, "Save failed");
        /* Describe the last successful calculation even if edits are pending. */
        if (xxwidgets_hash_export_text(modal->view, NULL, 0, &required) == XXWIDGETS_OK && required <= SIZE_MAX - 80 && (text = malloc(80 + required))) {
            int n = snprintf(text, 80, "Offset: 0x%" PRIX64 "\nSize: 0x%" PRIX64 "\n", modal->applied_offset, modal->applied_size);
            if (n > 0 && n < 80 && xxwidgets_hash_export_text(modal->view, text + n, required, NULL) == XXWIDGETS_OK &&
                xxwidgets_write_text_file(app, path, text, 0))
                message = XXW_TR(app, "Saved");
        }
    }
    free(path);
    free(text);
    return feedback(modal, message);
}

static void hash_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    hash_modal *modal = user;
    xxwidgets_status status = XXWIDGETS_OK;
    if ((event->type == XXWIDGETS_EVENT_CLOSE && event->widget == modal->window) || (event->type == XXWIDGETS_EVENT_CLICK && event->widget == modal->close) ||
        (event->type == XXWIDGETS_EVENT_SHORTCUT && event->value == 1))
        modal->done = 1;
    else if (modal->save && event->type == XXWIDGETS_EVENT_CLICK && event->widget == modal->save) modal->pending_save = 1;
    else if (modal->reload && ((event->type == XXWIDGETS_EVENT_CLICK && event->widget == modal->reload) ||
                               (event->type == XXWIDGETS_EVENT_ACTIVATE && (event->widget == modal->offset || event->widget == modal->size))))
        modal->pending_reload = 1;
    else if (modal->reload && event->type == XXWIDGETS_EVENT_SELECT && (event->widget == modal->region || event->widget == modal->method)) {
        if (event->widget == modal->region) status = select_region(modal, event->value);
        if (status == XXWIDGETS_OK) status = feedback(modal, XXW_TR(app, "Reload to apply changes"));
    } else if (modal->reload && event->type == XXWIDGETS_EVENT_CHANGE && (event->widget == modal->offset || event->widget == modal->size)) {
        if (modal->region->value != 1) status = xxwidgets_widget_set_value(modal->region, 1);
        if (status == XXWIDGETS_OK) status = feedback(modal, XXW_TR(app, "Reload to apply changes"));
    } else if (event->type == XXWIDGETS_EVENT_RESIZE && event->widget == modal->window && modal->view && modal->close) {
        xxwidgets_rect bounds = {0};
        status = xxwidgets_widget_get_rect(modal->window, &bounds);
        /* Backends may report less than the window minimum (Win32 and Cocoa
         * do not enforce it, GTK caps it at the work area): lay out at the
         * minimum and let the window clip, rather than fail the dialog. */
        if (bounds.width < modal->window->min_columns) bounds.width = modal->window->min_columns;
        if (bounds.height < modal->window->min_rows) bounds.height = modal->window->min_rows;
        int top = modal->source ? 7 : 1;
        if (status == XXWIDGETS_OK) status = xxwidgets_hash_set_rect(modal->view, (xxwidgets_rect){1, top, bounds.width - 2, bounds.height - top - 5});
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(modal->save, (xxwidgets_rect){1, bounds.height - 3, 12, 2});
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(modal->close, (xxwidgets_rect){bounds.width - 13, bounds.height - 3, 12, 2});
    } else if (modal->view) status = xxwidgets_hash_handle_event(modal->view, event);
    if (status != XXWIDGETS_OK) {
        modal->failure = status;
        modal->done = 1;
    }
}

xxwidgets_status xxwidgets_hash_dialog(xxwidgets_widget *owner, const char *title, const char *path, uint64_t size, const xxwidgets_hash_entry *entries, size_t count)
{
    return xxwidgets_hash_dialog_ex(owner, title, path, size, entries, count, NULL);
}

xxwidgets_status xxwidgets_hash_dialog_ex(xxwidgets_widget *owner, const char *title, const char *path, uint64_t size, const xxwidgets_hash_entry *entries,
                                           size_t count, const xxwidgets_hash_source *source)
{
    hash_modal modal = {0};
    int extra = source ? 6 : 0;
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    xxwidgets_widget *focus = NULL, *widget;
    xxwidgets_status status, cleanup;
    int enabled, hidden, disabled = 0, attached = 0;
    const xxwidgets_shortcut shortcuts[] = {{"Esc", 1}};
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !title || !xxwidgets_valid_utf8(title) || owner->rect.x > INT_MAX - 2 || owner->rect.y > INT_MAX - 2)
        return XXWIDGETS_INVALID_ARGUMENT;
    if (source && (!source->reload || !count || source->count > 1024 || (source->count && !source->regions))) return XXWIDGETS_INVALID_ARGUMENT;
    modal.source = source;
    modal.file_size = modal.applied_size = size;
    modal.methods = count;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || app->modal_window || app->quit) return XXWIDGETS_BUSY;
    previous_event = app->on_event;
    previous_user = app->user_data;
    enabled = owner->enabled;
    /* Return focus to the owner's focused control, else its first one. */
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->parent == owner && xxwidgets_focusable(widget)) {
            if (!focus) focus = widget;
            if (xxwidgets_widget_has_focus(widget) == 1) {
                focus = widget;
                break;
            }
        }
    app->on_event = hash_event;
    app->user_data = &modal;
    /* Built hidden and shown once complete; an app that creates its windows
     * hidden (smoke tests, headless hosts) keeps the dialog hidden. */
    hidden = app->create_hidden;
    app->create_hidden = 1;
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, title, (xxwidgets_rect){owner->rect.x + 2, owner->rect.y + 2, 100, 24 + extra}, &modal.window);
    app->create_hidden = hidden;
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = modal.window;
    status = xxwidgets_window_set_minimum_size(modal.window, source ? 90 : 74, 18 + extra);
    if (status == XXWIDGETS_OK) status = xxwidgets_hash_create(modal.window, (xxwidgets_rect){1, 1 + extra, 98, 18}, &modal.view);
    if (status == XXWIDGETS_OK) status = xxwidgets_hash_set_data(modal.view, path, size, entries, count);
    if (status == XXWIDGETS_OK && source) status = create_range_controls(&modal, entries);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, modal.window, XXWIDGETS_BUTTON, XXW_TR(app, "Save"), (xxwidgets_rect){1, 21 + extra, 12, 2}, &modal.save);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(modal.save, count && xxwidgets_file_dialog_available(app));
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, modal.window, XXWIDGETS_BUTTON, XXW_TR(app, "Close"), (xxwidgets_rect){87, 21 + extra, 12, 2}, &modal.close);
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_shortcuts(modal.window, shortcuts, 1);
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_set_enabled(owner, 0);
    if (status != XXWIDGETS_OK) goto finish;
    disabled = 1;
    status = xxwidgets_window_set_modality(modal.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    attached = 1;
    /* A hidden window's controls cannot take focus. */
    if (!hidden) {
        status = xxwidgets_widget_set_visible(modal.window, 1);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_focus(xxwidgets_hash_control(modal.view, XXWIDGETS_HASH_LIST));
    }
    while (status == XXWIDGETS_OK && !modal.done && !app->quit) {
        modal.pending_reload = modal.pending_save = 0;
        status = xxwidgets_app_poll(app, 30);
        if (status != XXWIDGETS_OK || modal.done || app->quit) break;
        if (modal.pending_reload) status = reload_range(&modal);
        else if (modal.pending_save) status = save_hashes(&modal);
    }
    if (status == XXWIDGETS_OK) status = modal.failure;
finish:
    if (modal.window) {
        cleanup = xxwidgets_widget_set_visible(modal.window, 0);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (attached) {
        cleanup = xxwidgets_window_set_modality(modal.window, NULL, XXWIDGETS_MODELESS);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal.view) {
        cleanup = xxwidgets_hash_destroy(modal.view);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal.window) {
        cleanup = xxwidgets_widget_destroy(modal.window);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    app->modal_window = NULL;
    app->on_event = previous_event;
    app->user_data = previous_user;
    if (disabled) {
        cleanup = xxwidgets_widget_set_enabled(owner, enabled);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (focus) (void)xxwidgets_widget_focus(focus);
    return status;
}
