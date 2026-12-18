/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_internal.h"
#include "xxwidgets/xxwidgets_hash.h"
#include <limits.h>

typedef struct hash_modal {
    xxwidgets_widget *window, *close;
    xxwidgets_hash *view;
    int done;
    xxwidgets_status failure;
} hash_modal;

static void hash_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    hash_modal *modal = user;
    xxwidgets_status status = XXWIDGETS_OK;
    (void)app;
    if ((event->type == XXWIDGETS_EVENT_CLOSE && event->widget == modal->window) || (event->type == XXWIDGETS_EVENT_CLICK && event->widget == modal->close) ||
        (event->type == XXWIDGETS_EVENT_SHORTCUT && event->value == 1))
        modal->done = 1;
    else if (event->type == XXWIDGETS_EVENT_RESIZE && event->widget == modal->window && modal->view) {
        xxwidgets_rect bounds = {0};
        status = xxwidgets_widget_get_rect(modal->window, &bounds);
        /* Backends may report less than the window minimum (Win32 and Cocoa
         * do not enforce it, GTK caps it at the work area): lay out at the
         * minimum and let the window clip, rather than fail the dialog. */
        if (bounds.width < modal->window->min_columns) bounds.width = modal->window->min_columns;
        if (bounds.height < modal->window->min_rows) bounds.height = modal->window->min_rows;
        if (status == XXWIDGETS_OK) status = xxwidgets_hash_set_rect(modal->view, (xxwidgets_rect){1, 1, bounds.width - 2, bounds.height - 6});
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(modal->close, (xxwidgets_rect){bounds.width - 13, bounds.height - 3, 12, 2});
    } else if (modal->view) status = xxwidgets_hash_handle_event(modal->view, event);
    if (status != XXWIDGETS_OK) {
        modal->failure = status;
        modal->done = 1;
    }
}

xxwidgets_status xxwidgets_hash_dialog(xxwidgets_widget *owner, const char *title, const char *path, uint64_t size, const xxwidgets_hash_entry *entries, size_t count)
{
    hash_modal modal = {0};
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    xxwidgets_widget *focus = NULL, *widget;
    xxwidgets_status status, cleanup;
    int enabled, hidden, disabled = 0, attached = 0;
    const xxwidgets_shortcut shortcuts[] = {{"Esc", 1}};
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !title || !xxwidgets_valid_utf8(title) || owner->rect.x > INT_MAX - 2 || owner->rect.y > INT_MAX - 2)
        return XXWIDGETS_INVALID_ARGUMENT;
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
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, title, (xxwidgets_rect){owner->rect.x + 2, owner->rect.y + 2, 100, 24}, &modal.window);
    app->create_hidden = hidden;
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = modal.window;
    status = xxwidgets_window_set_minimum_size(modal.window, 74, 18);
    if (status == XXWIDGETS_OK) status = xxwidgets_hash_create(modal.window, (xxwidgets_rect){1, 1, 98, 18}, &modal.view);
    if (status == XXWIDGETS_OK) status = xxwidgets_hash_set_data(modal.view, path, size, entries, count);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, modal.window, XXWIDGETS_BUTTON, XXW_TR(app, "Close"), (xxwidgets_rect){87, 21, 12, 2}, &modal.close);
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
    while (status == XXWIDGETS_OK && !modal.done && !app->quit) status = xxwidgets_app_poll(app, 30);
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
