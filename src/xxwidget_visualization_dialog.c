/* SPDX-License-Identifier: MIT */
#include "xxwidgets/xxwidget_visualization.h"
#include "xxwidgets_internal.h"

typedef struct visualization_modal {
    xxwidgets_widget *window, *close, *save;
    xxwidget_visualization *view;
    int done, save_pending;
    xxwidgets_status failure;
} visualization_modal;

static void visualization_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    visualization_modal *dialog = user;
    (void)app;
    if (dialog->done || dialog->failure != XXWIDGETS_OK) return;
    if (event->widget == dialog->window) {
        if (event->type == XXWIDGETS_EVENT_CLOSE || (event->type == XXWIDGETS_EVENT_SHORTCUT && event->value == 1)) dialog->done = 1;
        else if (event->type == XXWIDGETS_EVENT_RESIZE && dialog->close) {
            xxwidgets_rect rect = dialog->window->rect;
            if (rect.width < dialog->window->min_columns) rect.width = dialog->window->min_columns;
            if (rect.height < dialog->window->min_rows) rect.height = dialog->window->min_rows;
            dialog->failure = xxwidget_visualization_set_rect(dialog->view, (xxwidgets_rect){1, 1, rect.width - 2, rect.height - 5});
            if (dialog->failure == XXWIDGETS_OK)
                dialog->failure = xxwidgets_widget_set_rect(dialog->close, (xxwidgets_rect){rect.width - 13, rect.height - 3, 12, 2});
        }
    } else if (event->type == XXWIDGETS_EVENT_CLICK && event->widget == dialog->close) dialog->done = 1;
    else if (event->type == XXWIDGETS_EVENT_CLICK && event->widget == dialog->save) {
        /* The widget opens a file picker, which cannot run during dispatch. */
        dialog->save_pending = 1;
    } else if (dialog->view) {
        xxwidgets_status status = xxwidget_visualization_handle_event(dialog->view, event);
        if (status != XXWIDGETS_UNAVAILABLE) dialog->failure = status;
    }
}

xxwidgets_status xxwidget_visualization_dialog(xxwidgets_widget *owner, const char *path)
{
    const xxwidgets_shortcut escape = {"Esc", 1};
    visualization_modal dialog = {0};
    xxwidgets_widget *focus = NULL;
    xxwidgets_status status, cleanup;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !path || !*path || !xxwidgets_valid_utf8(path)) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_app *app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || app->modal_window || app->quit) return XXWIDGETS_BUSY;
    xxwidgets_event_fn previous_event = app->on_event;
    void *previous_user = app->user_data;
    xxwidgets_widget *previous_default = app->modal_default;
    for (xxwidgets_widget *w = app->widgets; w; w = w->next)
        if (w->parent == owner && xxwidgets_focusable(w) && xxwidgets_widget_has_focus(w) == 1) {
            focus = w;
            break;
        }
    status = xxwidgets_modal_create_window(owner, XXW_TR(app, "Visualization"), 108, 32, &dialog.window);
    if (status != XXWIDGETS_OK) return status;
    app->modal_window = dialog.window;
    app->modal_default = NULL;
    app->on_event = visualization_event;
    app->user_data = &dialog;
    status = xxwidgets_window_set_minimum_size(dialog.window, 64, 18);
    if (status == XXWIDGETS_OK) status = xxwidget_visualization_create(dialog.window, (xxwidgets_rect){1, 1, 106, 27}, &dialog.view);
    if (status == XXWIDGETS_OK) status = xxwidget_visualization_set_file(dialog.view, path, 1);
    if (status == XXWIDGETS_OK) {
        dialog.save = xxwidget_visualization_control(dialog.view, XXWIDGET_VISUALIZATION_CONTROL_SAVE);
        if (!xxwidgets_file_dialog_available(app)) status = xxwidgets_widget_set_enabled(dialog.save, 0);
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, dialog.window, XXWIDGETS_BUTTON, XXW_TR(app, "Close"), (xxwidgets_rect){95, 29, 12, 2}, &dialog.close);
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_shortcuts(dialog.window, &escape, 1);
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_modality(dialog.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status == XXWIDGETS_OK) status = xxwidgets_modal_present(dialog.window, dialog.close);
    while (status == XXWIDGETS_OK && !dialog.done && !app->quit) {
        status = xxwidgets_app_poll(app, 30);
        if (status == XXWIDGETS_OK) status = dialog.failure;
        if (status == XXWIDGETS_OK && dialog.save_pending && !dialog.done && !app->quit) {
            xxwidgets_event click = {.type = XXWIDGETS_EVENT_CLICK, .widget = dialog.save};
            dialog.save_pending = 0;
            status = xxwidget_visualization_handle_event(dialog.view, &click);
        }
    }
    cleanup = xxwidgets_window_set_modality(dialog.window, NULL, XXWIDGETS_MODELESS);
    if (status == XXWIDGETS_OK) status = cleanup;
    if (dialog.view) {
        cleanup = xxwidget_visualization_destroy(dialog.view);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    cleanup = xxwidgets_widget_destroy(dialog.window);
    if (status == XXWIDGETS_OK) status = cleanup;
    app->modal_window = NULL;
    app->modal_default = previous_default;
    app->on_event = previous_event;
    app->user_data = previous_user;
    if (focus) (void)xxwidgets_widget_focus(focus);
    return status;
}
