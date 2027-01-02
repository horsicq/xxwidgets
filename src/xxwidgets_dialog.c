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
#include <stdlib.h>
#include <string.h>

typedef struct options_state {
    xxwidgets_widget *window, *ok, *cancel, *negative;
    int done, accepted;
} options_state;

static void options_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    options_state *state = (options_state *)user;
    (void)app;
    if (event->widget == state->window && event->type == XXWIDGETS_EVENT_CLOSE) state->done = 1;
    else if (event->type == XXWIDGETS_EVENT_CLICK) {
        if (event->widget == state->ok) {
            state->accepted = 1;
            state->done = 1;
        } else if (state->negative && event->widget == state->negative) {
            state->accepted = 2;
            state->done = 1;
        } else if (event->widget == state->cancel) state->done = 1;
    }
}

xxwidgets_status xxwidgets_options_dialog(xxwidgets_widget *owner, const char *title, xxwidgets_option *options, size_t count, int *accepted)
{
    xxwidgets_widget *controls[16] = {0}, *previous_focus = NULL, *widget, *previous_modal, *previous_default;
    int values[16], owner_enabled, owner_disabled = 0, modal_attached = 0, hidden;
    size_t i;
    xxwidgets_rect bounds;
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    options_state state = {0};
    xxwidgets_status status = XXWIDGETS_OK, cleanup;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !title || !accepted || (!options && count) || count > 16) return XXWIDGETS_INVALID_ARGUMENT;
    *accepted = 0;
    app = owner->app;
    /* The current modal window may own a confirmation (an editor's "discard
     * changes?"); any other modal blocks it. */
    if (app->dispatch_depth || app->polling || app->syncing || (app->modal_window && app->modal_window != owner) || app->quit) return XXWIDGETS_BUSY;
    for (i = 0; i < count; ++i)
        if (!options[i].label || (options[i].value != 0 && options[i].value != 1)) return XXWIDGETS_INVALID_ARGUMENT;
    previous_event = app->on_event;
    previous_user = app->user_data;
    previous_modal = app->modal_window;
    previous_default = app->modal_default;
    owner_enabled = owner->enabled;
    /* Focus goes back to the control that had it, else the first one. */
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->parent == owner && xxwidgets_focusable(widget)) {
            if (!previous_focus) previous_focus = widget;
            if (xxwidgets_widget_has_focus(widget) == 1) {
                previous_focus = widget;
                break;
            }
        }
    app->on_event = options_event;
    app->user_data = &state;
    bounds.x = owner->rect.x + 2;
    bounds.y = owner->rect.y + 2;
    bounds.width = 60;
    bounds.height = (int)count * 2 + 5;
    /* Built hidden and shown once complete; an app that creates its windows
     * hidden (smoke tests, headless hosts) keeps the dialog hidden. */
    hidden = app->create_hidden;
    app->create_hidden = 1;
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, title, bounds, &state.window);
    app->create_hidden = hidden;
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = state.window;
    for (i = 0; i < count; ++i) {
        bounds.x = 2;
        bounds.y = 1 + (int)i * 2;
        bounds.width = 56;
        bounds.height = 1;
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_CHECKBOX, options[i].label, bounds, &controls[i]);
        if (status != XXWIDGETS_OK) goto finish;
        status = xxwidgets_widget_set_value(controls[i], options[i].value);
        if (status != XXWIDGETS_OK) goto finish;
    }
    bounds.y = (int)count * 2 + 2;
    bounds.x = 34;
    bounds.width = 10;
    status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, XXW_TR(app, "OK"), bounds, &state.ok);
    if (status != XXWIDGETS_OK) goto finish;
    bounds.x = 46;
    status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, XXW_TR(app, "Cancel"), bounds, &state.cancel);
    if (status != XXWIDGETS_OK) goto finish;
    /* Enter is OK even when a catalog translates its caption. */
    app->modal_default = state.ok;
    status = xxwidgets_widget_set_enabled(owner, 0);
    if (status != XXWIDGETS_OK) goto finish;
    owner_disabled = 1;
    status = xxwidgets_window_set_modality(state.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    modal_attached = 1;
    if (!hidden) {
        status = xxwidgets_widget_set_visible(state.window, 1);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_focus(count ? controls[0] : state.ok);
    }
    while (status == XXWIDGETS_OK && !state.done && !app->quit) status = xxwidgets_app_poll(app, 30);
    if (status == XXWIDGETS_OK && state.accepted && !app->quit) {
        for (i = 0; i < count; ++i) {
            status = xxwidgets_widget_get_value(controls[i], &values[i]);
            if (status != XXWIDGETS_OK) break;
        }
    } else state.accepted = 0;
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
    if (status == XXWIDGETS_OK && state.accepted) {
        for (i = 0; i < count; ++i) options[i].value = values[i];
        *accepted = 1;
    }
    return status;
}

/* The same modal shell as the options dialog: labels instead of checkboxes,
 * yes where OK is and no where Cancel is, so options_event serves both. */
static xxwidgets_status question(xxwidgets_widget *owner, const char *title, const char *text, const char *yes_label,
                                 const char *no_label, const char *cancel_label, int *accepted)
{
    xxwidgets_widget *previous_focus = NULL, *widget, *previous_modal, *previous_default, *label;
    int owner_enabled, owner_disabled = 0, modal_attached = 0, hidden;
    size_t lines = 0, i;
    const char *cursor, *start;
    char line[256];
    xxwidgets_rect bounds;
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    options_state state = {0};
    xxwidgets_status status = XXWIDGETS_OK, cleanup;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !title || !text || !yes_label || !no_label || !accepted) return XXWIDGETS_INVALID_ARGUMENT;
    *accepted = cancel_label ? -1 : 0;
    for (cursor = text; *cursor; ++cursor)
        if (*cursor == '\n') ++lines;
    if (cursor > text && cursor[-1] != '\n') ++lines;
    if (lines > 12) return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || (app->modal_window && app->modal_window != owner) || app->quit) return XXWIDGETS_BUSY;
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
    app->on_event = options_event;
    app->user_data = &state;
    bounds.x = owner->rect.x + 2;
    bounds.y = owner->rect.y + 2;
    int width = 68;
    if (app->backend == XXWIDGETS_BACKEND_TUI && owner->rect.width < width)
        width = owner->rect.width < 40 ? 40 : owner->rect.width;
    bounds.width = width;
    bounds.height = (int)lines + 5;
    if (app->backend == XXWIDGETS_BACKEND_TUI) {
        bounds.x = owner->rect.x + (owner->rect.width > bounds.width ? (owner->rect.width - bounds.width) / 2 : 0);
        bounds.y = owner->rect.y + (owner->rect.height > bounds.height ? (owner->rect.height - bounds.height) / 2 : 0);
    }
    /* Built hidden and shown once complete; an app that creates its windows
     * hidden (smoke tests, headless hosts) keeps the dialog hidden. */
    hidden = app->create_hidden;
    app->create_hidden = 1;
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, title, bounds, &state.window);
    app->create_hidden = hidden;
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = state.window;
    for (i = 0, start = text; i < lines; ++i) {
        size_t bytes;
        for (cursor = start; *cursor && *cursor != '\n'; ++cursor) {
        }
        bytes = (size_t)(cursor - start);
        if (bytes >= sizeof(line)) {
            bytes = sizeof(line) - 1;
            while (bytes && ((unsigned char)start[bytes] & 0xc0) == 0x80) --bytes;
        }
        memcpy(line, start, bytes);
        line[bytes] = 0;
        bounds.x = 2;
        bounds.y = 1 + (int)i;
        bounds.width = width - 4;
        bounds.height = 1;
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_LABEL, line, bounds, &label);
        if (status != XXWIDGETS_OK) goto finish;
        start = *cursor ? cursor + 1 : cursor;
    }
    bounds.y = (int)lines + 2;
    bounds.x = width - (cancel_label ? 38 : 26);
    bounds.width = 10;
    status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, yes_label, bounds, &state.ok);
    if (status != XXWIDGETS_OK) goto finish;
    if (cancel_label) {
        bounds.x = width - 26;
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, no_label, bounds, &state.negative);
        if (status != XXWIDGETS_OK) goto finish;
    }
    bounds.x = width - 14;
    status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, cancel_label ? cancel_label : no_label, bounds, &state.cancel);
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_default = state.ok;
    status = xxwidgets_widget_set_enabled(owner, 0);
    if (status != XXWIDGETS_OK) goto finish;
    owner_disabled = 1;
    status = xxwidgets_window_set_modality(state.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    modal_attached = 1;
    if (!hidden) {
        status = xxwidgets_widget_set_visible(state.window, 1);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_focus(state.ok);
    }
    while (status == XXWIDGETS_OK && !state.done && !app->quit) status = xxwidgets_app_poll(app, 30);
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
    if (status == XXWIDGETS_OK && state.accepted) *accepted = state.accepted == 1;
    return status;
}

xxwidgets_status xxwidgets_question_dialog(xxwidgets_widget *owner, const char *title, const char *text,
                                           const char *yes_label, const char *no_label, int *accepted)
{
    return question(owner, title, text, yes_label, no_label, NULL, accepted);
}

xxwidgets_status xxwidgets_question_cancel_dialog(xxwidgets_widget *owner, const char *title, const char *text,
                                                  const char *yes_label, const char *no_label, const char *cancel_label, int *answer)
{
    if (!cancel_label) return XXWIDGETS_INVALID_ARGUMENT;
    return question(owner, title, text, yes_label, no_label, cancel_label, answer);
}

xxwidgets_status xxwidgets_file_dialog(xxwidgets_widget *owner, xxwidgets_file_dialog_mode mode, const char *title, const char *initial, char **path, int *accepted)
{
    xxwidgets_status status;
    xxwidgets_app *app;
    if (path) *path = NULL;
    if (accepted) *accepted = 0;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !path || !accepted ||
        (mode != XXWIDGETS_FILE_DIALOG_OPEN && mode != XXWIDGETS_FILE_DIALOG_SAVE && mode != XXWIDGETS_FILE_DIALOG_FOLDER) || (title && !xxwidgets_valid_utf8(title)))
        return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || app->quit || (app->modal_window && app->modal_window != owner)) return XXWIDGETS_BUSY;
    if (!app->ops->choose_file) return XXWIDGETS_UNAVAILABLE;
    status = app->ops->choose_file(owner, mode, title, initial, path, accepted);
    /* Cancellation, failure and an empty selection all leave no path behind. */
    if (status != XXWIDGETS_OK || !*accepted || !*path || !**path) {
        free(*path);
        *path = NULL;
        *accepted = 0;
    }
    return status;
}

int xxwidgets_file_dialog_available(const xxwidgets_app *app)
{
    return app && app->ops && app->ops->choose_file;
}
