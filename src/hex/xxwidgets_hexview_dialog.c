/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_internal.h"
#include "xxwidgets/xxwidgets_hexview_browser.h"
#include "xxfclib/io/xx_io.h"
#include <limits.h>

typedef struct hex_modal {
    xxwidgets_widget *window, *close;
    xxwidgets_hexview_browser *view;
    int done;
    xxwidgets_status failure;
} hex_modal;

static xxwidgets_status hex_shortcut(xxwidgets_hexview_browser *view, int action)
{
    xxwidgets_widget *hex = xxwidgets_hexview_browser_control(view, XXWIDGETS_HEX_BROWSER_HEX);
    if (action == XXWIDGETS_VIEWER_HEX_OFFSET) return xxwidgets_widget_focus(xxwidgets_hexview_browser_control(view, XXWIDGETS_HEX_BROWSER_OFFSET));
    if (action == XXWIDGETS_VIEWER_HEX_COPY) action = hex->hex_header == 2 ? XXWIDGETS_VIEWER_HEX_COPY_TEXT : XXWIDGETS_VIEWER_HEX_COPY_HEX;
    /* The read-only portion of the body menu runs from Dump through Copy
     * offset. Reuse its selection checks and deferred clipboard/file work. */
    if (action >= XXWIDGETS_VIEWER_HEX_DUMP && action <= XXWIDGETS_VIEWER_HEX_COPY_OFFSET)
        return xxwidgets_hexview_body_action(hex, (size_t)(action - XXWIDGETS_VIEWER_HEX_DUMP));
    xxwidgets_hexview_browser_control_id id;
    if (action == XXWIDGETS_VIEWER_HEX_REFRESH) id = XXWIDGETS_HEX_BROWSER_REFRESH;
    else if (action == XXWIDGETS_VIEWER_HEX_PREVIOUS) id = XXWIDGETS_HEX_BROWSER_PREVIOUS;
    else if (action == XXWIDGETS_VIEWER_HEX_NEXT) id = XXWIDGETS_HEX_BROWSER_NEXT;
    else return XXWIDGETS_OK;
    xxwidgets_event click = {0};
    click.type = XXWIDGETS_EVENT_CLICK;
    click.widget = xxwidgets_hexview_browser_control(view, id);
    return xxwidgets_focusable(click.widget) ? xxwidgets_hexview_browser_handle_event(view, &click) : XXWIDGETS_OK;
}

static void hex_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    hex_modal *modal = user;
    xxwidgets_status status = XXWIDGETS_OK;
    (void)app;
    if (event->type == XXWIDGETS_EVENT_SHORTCUT && event->widget == modal->window && modal->view) {
        status = hex_shortcut(modal->view, event->value);
        if (status != XXWIDGETS_OK) {
            modal->failure = status;
            modal->done = 1;
        }
        if (event->value != 1) return;
    }
    if ((event->type == XXWIDGETS_EVENT_CLOSE && event->widget == modal->window) || (event->type == XXWIDGETS_EVENT_CLICK && event->widget == modal->close) ||
        (event->type == XXWIDGETS_EVENT_SHORTCUT && event->value == 1))
        modal->done = 1;
    else if (event->type == XXWIDGETS_EVENT_RESIZE && event->widget == modal->window && modal->view) {
        xxwidgets_rect bounds = {0};
        status = xxwidgets_widget_get_rect(modal->window, &bounds);
        /* Backends may report less than the window minimum: lay out at the
         * minimum and let the window clip, rather than fail the dialog. */
        if (bounds.width < modal->window->min_columns) bounds.width = modal->window->min_columns;
        if (bounds.height < modal->window->min_rows) bounds.height = modal->window->min_rows;
        if (status == XXWIDGETS_OK) status = xxwidgets_hexview_browser_set_rect(modal->view, (xxwidgets_rect){1, 1, bounds.width - 2, bounds.height - 6});
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(modal->close, (xxwidgets_rect){bounds.width - 13, bounds.height - 3, 12, 2});
    } else if (modal->view) status = xxwidgets_hexview_browser_handle_event(modal->view, event);
    if (status != XXWIDGETS_OK) {
        modal->failure = status;
        modal->done = 1;
    }
}

xxwidgets_status xxwidgets_hexview_dialog(xxwidgets_widget *owner, const char *title, const char *path, xx_io_device *device)
{
    return xxwidgets_hexview_dialog_with_options(owner, title, path, device, NULL);
}

static xxwidgets_status hex_dialog(xxwidgets_widget *owner, const char *title, const char *path, xx_io_device *device, const xxwidgets_hex_options *options, int at,
                                   uint64_t offset, uint64_t length);

xxwidgets_status xxwidgets_hexview_dialog_with_options(xxwidgets_widget *owner, const char *title, const char *path, xx_io_device *device,
                                                       const xxwidgets_hex_options *options)
{
    return hex_dialog(owner, title, path, device, options, 0, 0, 0);
}

xxwidgets_status xxwidgets_hexview_dialog_at(xxwidgets_widget *owner, const char *title, const char *path, xx_io_device *device, const xxwidgets_hex_options *options,
                                             uint64_t offset, uint64_t length)
{
    int64_t size = device ? xx_io_total_size(device) : -1;
    /* Refuse a range past EOF before any window opens. */
    if (size < 0 || offset > (uint64_t)size || length > (uint64_t)size - offset) return XXWIDGETS_INVALID_ARGUMENT;
    return hex_dialog(owner, title, path, device, options, 1, offset, length);
}

static xxwidgets_status hex_dialog(xxwidgets_widget *owner, const char *title, const char *path, xx_io_device *device, const xxwidgets_hex_options *options, int at,
                                   uint64_t offset, uint64_t length)
{
    hex_modal modal = {0};
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    xxwidgets_widget *focus = NULL, *widget, *previous_default;
    xxwidgets_status status, cleanup;
    int enabled, disabled = 0, attached = 0;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !title || !xxwidgets_valid_utf8(title) || owner->rect.x > INT_MAX - 2 || owner->rect.y > INT_MAX - 2)
        return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || app->modal_window || app->quit) return XXWIDGETS_BUSY;
    previous_default = app->modal_default;
    app->modal_default = NULL;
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
    app->on_event = hex_event;
    app->user_data = &modal;
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, title, (xxwidgets_rect){owner->rect.x + 2, owner->rect.y + 2, 128, 34}, &modal.window);
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = modal.window;
    status = xxwidgets_window_set_minimum_size(modal.window, 110, 26);
    if (status == XXWIDGETS_OK) status = xxwidgets_hexview_browser_create(modal.window, (xxwidgets_rect){1, 1, 126, 28}, &modal.view);
    if (status == XXWIDGETS_OK) status = xxwidgets_hexview_browser_set_device(modal.view, path, device);
    if (status == XXWIDGETS_OK && options) status = xxwidgets_hexview_browser_set_options(modal.view, options);
    if (status == XXWIDGETS_OK && at) status = xxwidgets_hexview_browser_select(modal.view, offset, length);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, modal.window, XXWIDGETS_BUTTON, XXW_TR(app, "Close"), (xxwidgets_rect){114, 31, 12, 2}, &modal.close);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_install_viewer_shortcuts(owner, modal.window, xxwidgets_hexview_browser_control(modal.view, XXWIDGETS_HEX_BROWSER_HEX));
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_set_enabled(owner, 0);
    if (status != XXWIDGETS_OK) goto finish;
    disabled = 1;
    status = xxwidgets_window_set_modality(modal.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    attached = 1;
    status = xxwidgets_widget_focus(xxwidgets_hexview_browser_control(modal.view, XXWIDGETS_HEX_BROWSER_HEX));
    while (status == XXWIDGETS_OK && !modal.done && !app->quit) {
        status = xxwidgets_app_poll(app, 30);
        if (status == XXWIDGETS_OK && !modal.done && !app->quit) status = xxwidgets_hexview_browser_process(modal.view);
    }
    if (status == XXWIDGETS_OK) status = modal.failure;
finish:
    if (attached) {
        cleanup = xxwidgets_window_set_modality(modal.window, NULL, XXWIDGETS_MODELESS);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal.view) {
        cleanup = xxwidgets_hexview_browser_destroy(modal.view);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal.window) {
        cleanup = xxwidgets_widget_destroy(modal.window);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    app->modal_window = NULL;
    app->modal_default = previous_default;
    app->on_event = previous_event;
    app->user_data = previous_user;
    if (disabled) {
        cleanup = xxwidgets_widget_set_enabled(owner, enabled);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (focus) (void)xxwidgets_widget_focus(focus);
    return status;
}
