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


/* xxwidgets_result_dialog: a summary of a finished job, laid out in units
 * (xxwidgets_widget_set_frame) so it fits its text in any backend:
 *
 *   Heading (bold)
 *   Message
 *
 *   Caption   [value                      ]
 *   Caption   [value                      ]
 *
 *   [Copy]                           [  OK  ]
 */
#include "xxwidgets_internal.h"
#include <stdlib.h>
#include <string.h>

typedef struct result_state {
    xxwidgets_widget *window, *ok, *copy;
    const char *copy_text;
    int done, copy_pending;
} result_state;

static void result_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    result_state *state = (result_state *)user;
    (void)app;
    if ((event->widget == state->window && (event->type == XXWIDGETS_EVENT_CLOSE || (event->type == XXWIDGETS_EVENT_SHORTCUT && event->value == 1))) ||
        (event->widget == state->ok && event->type == XXWIDGETS_EVENT_CLICK))
        state->done = 1;
    else if (event->widget == state->copy && event->type == XXWIDGETS_EVENT_CLICK)
        state->copy_pending = 1;
}

static xxwidgets_status result_place(result_state *state, xxwidgets_kind kind, const char *text, xxwidgets_rect frame, xxwidgets_widget **out)
{
    xxwidgets_widget *widget = NULL;
    xxwidgets_status status = xxwidgets_widget_create(state->window->app, state->window, kind, text ? text : "", (xxwidgets_rect){1, 1, 1, 1}, &widget);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_frame(widget, frame);
    if (status == XXWIDGETS_OK && out) *out = widget;
    return status;
}

static int result_width(xxwidgets_widget *measure, const char *text)
{
    int width = 0, height = 0;
    if (!text || !text[0] || xxwidgets_widget_measure_text(measure, text, &width, &height) != XXWIDGETS_OK) return 0;
    return width;
}

static int content_valid(const xxwidgets_result_dialog_content *content)
{
    size_t i;
    if (!content || !content->title || !xxwidgets_valid_utf8(content->title) || !content->heading || !xxwidgets_valid_utf8(content->heading) ||
        (content->message && !xxwidgets_valid_utf8(content->message)) || (content->copy_text && !xxwidgets_valid_utf8(content->copy_text)) ||
        (content->close_label && (!content->close_label[0] || !xxwidgets_valid_utf8(content->close_label))) || content->count > XXWIDGETS_RESULT_ROWS_MAX ||
        (content->count && !content->rows))
        return 0;
    for (i = 0; i < content->count; ++i)
        if (!content->rows[i].caption || !xxwidgets_valid_utf8(content->rows[i].caption) ||
            (content->rows[i].value && !xxwidgets_valid_utf8(content->rows[i].value)))
            return 0;
    return 1;
}

static xxwidgets_status result_content(result_state *state, const xxwidgets_result_dialog_content *content)
{
    xxwidgets_app *app = state->window->app;
    xxwidgets_metrics m;
    xxwidgets_widget *measure = NULL, *bold = NULL, *widget = NULL;
    const char *close_label = content->close_label ? content->close_label : XXW_TR(app, "OK");
    const char *copy_label = XXW_TR(app, "Copy");
    xxwidgets_kind value_kind = xxwidgets_app_supports_kind(app, XXWIDGETS_VALUE) ? XXWIDGETS_VALUE : XXWIDGETS_LABEL;
    int caption = 0, value = 0, top_width, y;
    size_t i;
    xxwidgets_status status = xxwidgets_app_get_metrics(app, &m);
    if (status != XXWIDGETS_OK) return status;
    int H = m.control_height, L = m.label_height, S = m.spacing, M = m.margin, cw = m.cell_width;
    int pad = m.unit_is_cell ? 2 : 3 * cw;
    status = result_place(state, XXWIDGETS_LABEL, "", (xxwidgets_rect){0, 0, 1, 1}, &measure);
    if (status == XXWIDGETS_OK) status = result_place(state, XXWIDGETS_LABEL, "", (xxwidgets_rect){0, 0, 1, 1}, &bold);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_bold(bold, 1);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(measure, 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(bold, 0);
    if (status != XXWIDGETS_OK) return status;
    for (i = 0; i < content->count; ++i) {
        int width = result_width(measure, content->rows[i].caption);
        if (width > caption) caption = width;
        width = result_width(measure, content->rows[i].value);
        if (width > value) value = width;
    }
    caption += 2 * cw;
    value += 2 * pad; /* the value box's frame and some air */
    if (value < 36 * cw) value = 36 * cw;
    if (value > 96 * cw) value = 96 * cw; /* longer values scroll in their box */
    top_width = result_width(bold, content->heading);
    if (content->message && result_width(measure, content->message) > top_width) top_width = result_width(measure, content->message);
    int inner = caption + S + value;
    if (inner < top_width) {
        value += top_width - inner;
        inner = top_width;
    }
    if (inner > 2 * caption + 120 * cw) inner = 2 * caption + 120 * cw;
    y = M;
    status = result_place(state, XXWIDGETS_LABEL, content->heading, (xxwidgets_rect){M, y, inner, L}, &widget);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_bold(widget, 1);
    y += L;
    if (status == XXWIDGETS_OK && content->message && content->message[0]) {
        y += S / 2;
        status = result_place(state, XXWIDGETS_LABEL, content->message, (xxwidgets_rect){M, y, inner, L}, NULL);
        y += L;
    }
    if (content->count) y += m.unit_is_cell ? 1 : 2 * S;
    for (i = 0; status == XXWIDGETS_OK && i < content->count; ++i) {
        status = result_place(state, XXWIDGETS_LABEL, content->rows[i].caption, (xxwidgets_rect){M, y + (H - L) / 2, caption, L}, NULL);
        if (status == XXWIDGETS_OK) status = result_place(state, value_kind, content->rows[i].value, (xxwidgets_rect){M + caption + S, y, value, H}, &widget);
        if (status == XXWIDGETS_OK && value_kind == XXWIDGETS_VALUE) status = xxwidgets_widget_set_alignment(widget, XXWIDGETS_ALIGN_LEFT);
        y += H + (m.unit_is_cell ? 0 : S / 2);
    }
    y += m.unit_is_cell ? 1 : 2 * S;
    int ok_width = result_width(measure, close_label) + 2 * pad, copy_width = result_width(measure, copy_label) + 2 * pad;
    if (ok_width < 12 * cw) ok_width = 12 * cw;
    if (copy_width < 12 * cw) copy_width = 12 * cw;
    if (status == XXWIDGETS_OK) status = result_place(state, XXWIDGETS_BUTTON, close_label, (xxwidgets_rect){M + inner - ok_width, y, ok_width, H}, &state->ok);
    if (status == XXWIDGETS_OK && content->copy_text)
        status = result_place(state, XXWIDGETS_BUTTON, copy_label, (xxwidgets_rect){M, y, copy_width, H}, &state->copy);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_frame(state->window, (xxwidgets_rect){0, 0, inner + 2 * M, y + H + M});
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_minimum_size(state->window, (inner + 2 * M + cw - 1) / cw, (y + H + M + m.cell_height - 1) / m.cell_height);
    return status;
}

xxwidgets_status xxwidgets_result_dialog(xxwidgets_widget *owner, const xxwidgets_result_dialog_content *content)
{
    const xxwidgets_shortcut shortcuts[] = {{"Esc", 1}};
    xxwidgets_app *app;
    xxwidgets_widget *previous_focus = NULL, *widget, *previous_modal, *previous_default;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    result_state state = {0};
    xxwidgets_status status, cleanup;
    int create_hidden;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !content_valid(content)) return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || (app->modal_window && app->modal_window != owner) || app->quit) return XXWIDGETS_BUSY;
    previous_modal = app->modal_window;
    previous_default = app->modal_default;
    previous_event = app->on_event;
    previous_user = app->user_data;
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->parent == owner && xxwidgets_focusable(widget)) {
            if (!previous_focus) previous_focus = widget;
            if (xxwidgets_widget_has_focus(widget) == 1) {
                previous_focus = widget;
                break;
            }
        }
    app->on_event = result_event;
    app->user_data = &state;
    state.copy_text = content->copy_text;
    create_hidden = app->create_hidden;
    app->create_hidden = 1;
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, content->title, (xxwidgets_rect){owner->rect.x + 2, owner->rect.y + 2, 60, 12}, &state.window);
    app->create_hidden = create_hidden;
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = state.window;
    status = xxwidgets_widget_set_visible(state.window, 0);
    if (status == XXWIDGETS_OK) status = result_content(&state, content);
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_shortcuts(state.window, shortcuts, 1);
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_default = state.ok;
    status = xxwidgets_window_set_modality(state.window, owner, XXWIDGETS_APPLICATION_MODAL);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(state.window, 1);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_focus(state.ok);
    if (status == XXWIDGETS_OK && content->poll && content->poll(state.window, content->poll_user)) state.done = 1;
    while (status == XXWIDGETS_OK && !state.done && !app->quit) {
        status = xxwidgets_app_poll(app, 30);
        if (status == XXWIDGETS_OK && state.copy_pending) {
            state.copy_pending = 0;
            /* Report on the button; a failed copy changes nothing else. */
            xxwidgets_status copied = xxwidgets_clipboard_set_text(state.window, state.copy_text);
            status = xxwidgets_widget_set_text(state.copy, copied == XXWIDGETS_OK ? XXW_TR(app, "Copied") : XXW_TR(app, "Copy failed"));
        }
        if (status == XXWIDGETS_OK && !state.done && content->poll && content->poll(state.window, content->poll_user)) state.done = 1;
    }
finish:
    if (state.window) {
        cleanup = xxwidgets_widget_set_visible(state.window, 0);
        if (status == XXWIDGETS_OK) status = cleanup;
        cleanup = xxwidgets_window_set_modality(state.window, NULL, XXWIDGETS_MODELESS);
        if (status == XXWIDGETS_OK) status = cleanup;
        cleanup = xxwidgets_widget_destroy(state.window);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    app->modal_window = previous_modal;
    app->modal_default = previous_default;
    app->on_event = previous_event;
    app->user_data = previous_user;
    if (previous_focus) xxwidgets_widget_focus(previous_focus);
    return status;
}
