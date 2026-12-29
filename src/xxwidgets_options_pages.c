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
#include "xxwidgets/xxwidgets_tr.h"
#include "xxwidgets/xxwidgets_options_pages.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The dialog stacks every page in one window, since windows cannot be nested:
 * each page owns the controls its create callback made, and only the selected
 * page's controls are visible. */
typedef struct options_slot {
    const xxwidgets_options_page *page;
    void *state;
    int created, clipped;
    xxwidgets_widget **controls;
    unsigned char *own_visible; /* Visibility the page chose for each control. */
    size_t count;
} options_slot;

typedef struct options_state {
    xxwidgets_widget *window, *list, *error, *defaults, *ok, *cancel;
    options_slot slots[XXWIDGETS_OPTIONS_PAGES_MAX];
    size_t count, current;
    int done, accepted, pending_ok, pending_defaults, pending_select;
} options_state;

static int page_valid(const xxwidgets_options_page *page)
{
    return page->title && xxwidgets_valid_utf8(page->title) && page->create && page->reset && page->apply && page->destroy && page->width >= 1 && page->width <= 200 &&
           page->height >= 1 && page->height <= 60;
}

static size_t utf8_length(const char *text)
{
    size_t length = 0;
    for (; *text; ++text)
        if (((unsigned char)*text & 0xC0) != 0x80) ++length;
    return length;
}

static int slot_owns(const options_slot *slot, const xxwidgets_widget *widget)
{
    size_t i;
    for (i = 0; i < slot->count; ++i)
        if (slot->controls[i] == widget) return 1;
    return 0;
}

static void options_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    options_state *state = (options_state *)user;
    size_t i;
    (void)app;
    if ((event->type == XXWIDGETS_EVENT_CLOSE && event->widget == state->window) ||
        (event->type == XXWIDGETS_EVENT_SHORTCUT && event->widget == state->window && event->value == 1) ||
        (event->type == XXWIDGETS_EVENT_CLICK && event->widget == state->cancel)) {
        state->done = 1;
        return;
    }
    if (event->type == XXWIDGETS_EVENT_CLICK && event->widget == state->ok) {
        state->pending_ok = 1;
        return;
    }
    if (event->type == XXWIDGETS_EVENT_CLICK && event->widget == state->defaults) {
        state->pending_defaults = 1;
        return;
    }
    if (event->widget == state->list) {
        if (event->type == XXWIDGETS_EVENT_SELECT && event->value >= 0 && (size_t)event->value < state->count) state->pending_select = event->value;
        return;
    }
    for (i = 0; i < state->count; ++i)
        if (state->slots[i].created && slot_owns(&state->slots[i], event->widget)) {
            if (state->slots[i].page->event) state->slots[i].page->event(state->slots[i].state, event);
            return;
        }
}

/* Hides a page, remembering which of its controls the page itself shows. */
static xxwidgets_status hide_slot(options_slot *slot)
{
    size_t i;
    for (i = 0; i < slot->count; ++i) {
        if (!slot->controls[i]->visible) continue;
        slot->own_visible[i] = 1;
        xxwidgets_status status = xxwidgets_widget_set_visible(slot->controls[i], 0);
        if (status != XXWIDGETS_OK) return status;
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status show_slot(options_slot *slot)
{
    size_t i;
    for (i = 0; i < slot->count; ++i) {
        if (!slot->own_visible[i] || slot->controls[i]->visible) continue;
        xxwidgets_status status = xxwidgets_widget_set_visible(slot->controls[i], 1);
        if (status != XXWIDGETS_OK) return status;
    }
    return XXWIDGETS_OK;
}

/* Callbacks may change visibility while their page is hidden: keep it hidden. */
static xxwidgets_status conceal_hidden(options_state *state)
{
    size_t i;
    xxwidgets_status status = XXWIDGETS_OK;
    for (i = 0; i < state->count && status == XXWIDGETS_OK; ++i)
        if (i != state->current) status = hide_slot(&state->slots[i]);
    return status;
}

static xxwidgets_status select_page(options_state *state, size_t index)
{
    xxwidgets_status status = XXWIDGETS_OK;
    if (index != state->current) {
        options_slot *old = &state->slots[state->current];
        size_t i;
        /* Record the old page's own choices before hiding it. */
        for (i = 0; i < old->count; ++i) old->own_visible[i] = (unsigned char)old->controls[i]->visible;
        status = hide_slot(old);
        if (status == XXWIDGETS_OK) status = show_slot(&state->slots[index]);
        if (status == XXWIDGETS_OK) state->current = index;
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state->list, (int)state->current);
    if (status == XXWIDGETS_OK) (void)xxwidgets_widget_set_tooltip(state->list, state->slots[index].clipped ? state->slots[index].page->title : NULL);
    return status;
}

static xxwidgets_status create_slot(options_state *state, options_slot *slot, xxwidgets_rect bounds)
{
    xxwidgets_app *app = state->window->app;
    xxwidgets_widget *last = NULL, *widget;
    xxwidgets_status status;
    size_t count = 0;
    for (widget = app->widgets; widget; widget = widget->next) last = widget;
    status = slot->page->create(state->window, bounds, slot->page->user, &slot->state);
    if (status != XXWIDGETS_OK) return status;
    slot->created = 1;
    for (widget = last ? last->next : app->widgets; widget; widget = widget->next)
        if (widget->parent == state->window) ++count;
    if (!count) return XXWIDGETS_OK;
    slot->controls = (xxwidgets_widget **)calloc(count, sizeof(*slot->controls));
    slot->own_visible = (unsigned char *)calloc(count, 1);
    if (!slot->controls || !slot->own_visible) return XXWIDGETS_OUT_OF_MEMORY;
    for (widget = last ? last->next : app->widgets; widget; widget = widget->next)
        if (widget->parent == state->window) {
            slot->own_visible[slot->count] = (unsigned char)widget->visible;
            slot->controls[slot->count++] = widget;
        }
    return XXWIDGETS_OK;
}

static void set_error(options_state *state, const char *text)
{
    if (!text || !text[0] || !xxwidgets_valid_utf8(text)) text = "";
    /* A page failing on every pass must not redraw the line every pass. */
    if (state->error->text && !strcmp(state->error->text, text)) return;
    (void)xxwidgets_widget_set_text(state->error, text);
}

/* A page action that failed (a link that cannot open, a font the chooser
 * refused) is reported on that page; the dialog and every edit stay. */
static xxwidgets_status action_failed(options_state *state, size_t index, xxwidgets_status failure)
{
    xxwidgets_app *app = state->window->app;
    set_error(state, failure == XXWIDGETS_UNAVAILABLE        ? XXW_TR(app, "This action is not available here.")
                     : failure == XXWIDGETS_INVALID_ARGUMENT ? XXW_TR(app, "This action was refused; check the values here.")
                     : failure == XXWIDGETS_BUSY             ? XXW_TR(app, "Close the other window first, then try again.")
                                                             : XXW_TR(app, "This action failed; nothing was changed."));
    return select_page(state, index);
}

static xxwidgets_status reset_pages(options_state *state)
{
    xxwidgets_status status = XXWIDGETS_OK;
    size_t i;
    for (i = 0; i < state->count && status == XXWIDGETS_OK; ++i) status = state->slots[i].page->reset(state->slots[i].state);
    if (status == XXWIDGETS_OK) set_error(state, "");
    return status;
}

/* Validates every page, then applies them in order. Returns OK when the
 * dialog stays open on a rejected page; done/accepted mark success. */
static xxwidgets_status commit_pages(options_state *state)
{
    char error[512];
    size_t i;
    for (i = 0; i < state->count; ++i) {
        const xxwidgets_options_page *page = state->slots[i].page;
        error[0] = 0;
        if (page->validate && !page->validate(state->slots[i].state, error, sizeof(error))) goto rejected;
    }
    for (i = 0; i < state->count; ++i) {
        const xxwidgets_options_page *page = state->slots[i].page;
        error[0] = 0;
        if (!page->apply(state->slots[i].state, error, sizeof(error))) goto rejected;
    }
    state->accepted = state->done = 1;
    return XXWIDGETS_OK;
rejected:
    error[sizeof(error) - 1] = 0;
    set_error(state, error[0] ? error : XXW_TR(state->window->app, "Cannot apply these settings."));
    return select_page(state, i);
}

/* A native list can use a different font from the control grid. Measure the
 * translated rows after the list has its font, before laying out any pages.
 * Bound the growth for extreme fonts or translations and show the selected
 * title in a tooltip if it still does not fit. */
static xxwidgets_status fit_categories(options_state *state, int *list_width, int *width)
{
    enum { max_columns = 48 };
    xxwidgets_metrics metrics;
    xxwidgets_rect list = state->list->rect, window = state->window->rect;
    xxwidgets_status status = xxwidgets_app_get_metrics(state->window->app, &metrics);
    if (status != XXWIDGETS_OK || metrics.unit_is_cell) return status;
    for (size_t i = 0; i < state->count; ++i) {
        int w, h, columns;
        status = xxwidgets_widget_measure_text(state->list, state->slots[i].page->title, &w, &h);
        if (status != XXWIDGETS_OK) return status;
        columns = 1 + (w - 1) / metrics.cell_width;
        state->slots[i].clipped = columns > max_columns;
        if (columns > list.width) list.width = columns > max_columns ? max_columns : columns;
    }
    if (list.width == *list_width) return XXWIDGETS_OK;
    *width += list.width - *list_width;
    *list_width = list.width;
    window.width = *width;
    status = xxwidgets_widget_set_rect(state->window, window);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_rect(state->list, list);
    return status;
}

/* Native backends: Default, OK and Cancel at the natural button height,
 * fitted to their text, lined up with the category list on the left and the
 * pages on the right (both 2 cells in); the terminal keeps the cells. */
static xxwidgets_status place_buttons(options_state *state)
{
    xxwidgets_widget *buttons[3] = {state->defaults, state->ok, state->cancel};
    xxwidgets_metrics m;
    xxwidgets_rect window;
    int widths[3], width = 0, height = 0, x, y;
    size_t i;
    xxwidgets_status status = xxwidgets_app_get_metrics(state->window->app, &m);
    if (status != XXWIDGETS_OK || m.unit_is_cell) return status;
    status = xxwidgets_widget_get_frame(state->window, &window);
    for (i = 0; i < 3 && status == XXWIDGETS_OK; ++i) {
        status = xxwidgets_widget_measure_text(buttons[i], buttons[i]->text, &width, &height);
        widths[i] = width + 6 * m.cell_width;
        if (widths[i] < 12 * m.cell_width) widths[i] = 12 * m.cell_width;
    }
    if (status != XXWIDGETS_OK) return status;
    /* OK and Cancel share one width. */
    if (widths[1] < widths[2]) widths[1] = widths[2];
    widths[2] = widths[1];
    int inset = 2 * m.cell_width;
    y = window.height - inset - m.control_height;
    x = window.width - inset - widths[2];
    status = xxwidgets_widget_set_frame(state->cancel, (xxwidgets_rect){x, y, widths[2], m.control_height});
    x -= m.spacing + widths[1];
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_frame(state->ok, (xxwidgets_rect){x, y, widths[1], m.control_height});
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_frame(state->defaults, (xxwidgets_rect){inset, y, widths[0], m.control_height});
    return status;
}

xxwidgets_status xxwidgets_options_pages_dialog(xxwidgets_widget *owner, const char *title, const xxwidgets_options_page *pages, size_t count, size_t *page,
                                                int *accepted)
{
    const xxwidgets_shortcut shortcuts[] = {{"Esc", 1}};
    options_state state = {0};
    xxwidgets_app *app;
    xxwidgets_widget *focus = NULL, *widget, *previous_default, *previous_modal;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    xxwidgets_status status, cleanup;
    int list_width = 14, page_width = 1, page_height = 10, width, height, button_y, create_hidden;
    size_t i, first = page ? *page : 0;
    if (accepted) *accepted = 0;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !title || !xxwidgets_valid_utf8(title) || !pages || !count || count > XXWIDGETS_OPTIONS_PAGES_MAX ||
        first >= count || !accepted)
        return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < count; ++i) {
        size_t length;
        if (!page_valid(&pages[i])) return XXWIDGETS_INVALID_ARGUMENT;
        length = utf8_length(pages[i].title);
        if (length + 4 > (size_t)list_width) list_width = length + 4 > 30 ? 30 : (int)length + 4;
        if (pages[i].width > page_width) page_width = pages[i].width;
        if (pages[i].height > page_height) page_height = pages[i].height;
    }
    width = list_width + page_width + 6;
    if (width < 52) {
        page_width += 52 - width;
        width = 52;
    }
    button_y = page_height + 3;
    height = button_y + 3;
    if (owner->rect.x > INT_MAX - width - 2 || owner->rect.y > INT_MAX - height - 2) return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || app->quit || (app->modal_window && app->modal_window != owner)) return XXWIDGETS_BUSY;
    state.count = count;
    state.current = first;
    state.pending_select = -1;
    for (i = 0; i < count; ++i) state.slots[i].page = &pages[i];
    previous_event = app->on_event;
    previous_user = app->user_data;
    previous_default = app->modal_default;
    previous_modal = app->modal_window;
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->parent == owner && xxwidgets_focusable(widget)) {
            if (!focus || xxwidgets_widget_has_focus(widget) == 1) focus = widget;
        }
    app->on_event = options_event;
    app->user_data = &state;
    app->modal_default = NULL;
    /* Build all pages and attach the owner before the first native show. */
    create_hidden = app->create_hidden;
    app->create_hidden = 1;
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, title, (xxwidgets_rect){owner->rect.x + 2, owner->rect.y + 2, width, height}, &state.window);
    app->create_hidden = create_hidden;
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = state.window;
    status = xxwidgets_widget_create(app, state.window, XXWIDGETS_LISTBOX, "", (xxwidgets_rect){2, 1, list_width, page_height}, &state.list);
    if (status == XXWIDGETS_OK) status = fit_categories(&state, &list_width, &width);
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_minimum_size(state.window, width, height);
    for (i = 0; i < count && status == XXWIDGETS_OK; ++i) status = xxwidgets_listbox_add(state.list, pages[i].title);
    for (i = 0; i < count && status == XXWIDGETS_OK; ++i) status = create_slot(&state, &state.slots[i], (xxwidgets_rect){list_width + 4, 1, page_width, page_height});
    /* Two rows, up to the buttons: a message that names a path wraps on Win32
     * (GTK and Cocoa keep one ellipsized line; GTK's tooltip shows it all). */
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_LABEL, "", (xxwidgets_rect){list_width + 4, page_height + 1, page_width, 2}, &state.error);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, XXW_TR(app, "Default"), (xxwidgets_rect){2, button_y, 12, 2}, &state.defaults);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, XXW_TR(app, "OK"), (xxwidgets_rect){width - 28, button_y, 12, 2}, &state.ok);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, XXW_TR(app, "Cancel"), (xxwidgets_rect){width - 14, button_y, 12, 2}, &state.cancel);
    if (status == XXWIDGETS_OK) status = place_buttons(&state);
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_shortcuts(state.window, shortcuts, 1);
    if (status == XXWIDGETS_OK) status = conceal_hidden(&state);
    if (status == XXWIDGETS_OK) status = select_page(&state, first);
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_default = state.ok;
    status = xxwidgets_window_set_modality(state.window, owner, XXWIDGETS_APPLICATION_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    if (!create_hidden) {
        status = xxwidgets_widget_set_visible(state.window, 1);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_focus(state.list);
    }
    while (status == XXWIDGETS_OK && !state.done && !app->quit) {
        status = xxwidgets_app_poll(app, 30);
        if (status != XXWIDGETS_OK || state.done || app->quit) break;
        if (state.pending_select >= 0) {
            size_t selected = (size_t)state.pending_select;
            state.pending_select = -1;
            status = select_page(&state, selected);
        }
        for (i = 0; i < count && status == XXWIDGETS_OK; ++i)
            if (pages[i].process) {
                xxwidgets_status action = pages[i].process(state.slots[i].state);
                if (action != XXWIDGETS_OK) status = action_failed(&state, i, action);
            }
        if (status == XXWIDGETS_OK && state.pending_defaults) {
            state.pending_defaults = 0;
            status = reset_pages(&state);
        }
        if (status == XXWIDGETS_OK && state.pending_ok) {
            state.pending_ok = 0;
            status = commit_pages(&state);
        }
        if (status == XXWIDGETS_OK && !state.done) status = conceal_hidden(&state);
    }
    if (app->quit) state.accepted = 0;
finish:
    /* Do not paint partially dismantled pages while closing the dialog. */
    if (state.window) {
        cleanup = xxwidgets_widget_set_visible(state.window, 0);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (state.window) {
        cleanup = xxwidgets_window_set_modality(state.window, NULL, XXWIDGETS_MODELESS);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    for (i = 0; i < count; ++i) {
        if (state.slots[i].created) {
            cleanup = pages[i].destroy(state.slots[i].state);
            if (status == XXWIDGETS_OK) status = cleanup;
        }
        free(state.slots[i].controls);
        free(state.slots[i].own_visible);
    }
    if (state.window) {
        cleanup = xxwidgets_widget_destroy(state.window);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    app->modal_window = previous_modal;
    app->modal_default = previous_default;
    app->on_event = previous_event;
    app->user_data = previous_user;
    if (focus) (void)xxwidgets_widget_focus(focus);
    if (page) *page = state.current;
    if (status == XXWIDGETS_OK && state.accepted) *accepted = 1;
    return status;
}

static void copy_error(char *error, size_t capacity, const char *text)
{
    if (!error || !capacity) return;
    snprintf(error, capacity, "%s", text);
}

/* Fonts page. */
typedef struct font_page {
    xxwidgets_font_options_widget *form;
    xxwidgets_font_options *options;
    xxwidgets_app *app;
} font_page;

static xxwidgets_status font_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    font_page *page = (font_page *)calloc(1, sizeof(*page));
    xxwidgets_status status;
    if (!page) return XXWIDGETS_OUT_OF_MEMORY;
    page->options = (xxwidgets_font_options *)user;
    page->app = dialog->app;
    status = xxwidgets_font_options_widget_create(dialog, bounds, &page->form);
    if (status == XXWIDGETS_OK) status = xxwidgets_font_options_widget_set(page->form, page->options);
    if (status != XXWIDGETS_OK) {
        if (page->form) (void)xxwidgets_font_options_widget_destroy(page->form);
        free(page);
        return status;
    }
    *out = page;
    return XXWIDGETS_OK;
}

static void font_page_event(void *state, const xxwidgets_event *event)
{
    (void)xxwidgets_font_options_widget_handle_event(((font_page *)state)->form, event);
}

static xxwidgets_status font_page_process(void *state)
{
    return xxwidgets_font_options_widget_process(((font_page *)state)->form);
}

static xxwidgets_status font_page_reset(void *state)
{
    xxwidgets_font_options defaults;
    xxwidgets_status status = xxwidgets_font_options_init(&defaults);
    return status == XXWIDGETS_OK ? xxwidgets_font_options_widget_set(((font_page *)state)->form, &defaults) : status;
}

static int font_page_validate(void *state, char *error, size_t capacity)
{
    font_page *page = (font_page *)state;
    xxwidgets_font_options options;
    if (xxwidgets_font_options_widget_get(page->form, &options) == XXWIDGETS_OK) return 1;
    copy_error(error, capacity, XXW_TR(page->app, "Enter a font family and size 4..96; 0 uses the default size."));
    return 0;
}

static int font_page_apply(void *state, char *error, size_t capacity)
{
    font_page *page = (font_page *)state;
    return font_page_validate(state, error, capacity) && xxwidgets_font_options_widget_get(page->form, page->options) == XXWIDGETS_OK;
}

static xxwidgets_status font_page_destroy(void *state)
{
    font_page *page = (font_page *)state;
    xxwidgets_status status = xxwidgets_font_options_widget_destroy(page->form);
    free(page);
    return status;
}

xxwidgets_status xxwidgets_options_page_fonts(xxwidgets_options_page *page, const char *title, xxwidgets_font_options *options)
{
    if (!page || !title || !options) return XXWIDGETS_INVALID_ARGUMENT;
    memset(page, 0, sizeof(*page));
    page->title = title;
    page->width = 60;
    page->height = 23;
    page->create = font_page_create;
    page->event = font_page_event;
    page->process = font_page_process;
    page->reset = font_page_reset;
    page->validate = font_page_validate;
    page->apply = font_page_apply;
    page->destroy = font_page_destroy;
    page->user = options;
    return XXWIDGETS_OK;
}

/* Optimization page. */
typedef struct optimization_page {
    xxwidgets_optimization_options_widget *form;
    xxwidgets_optimization_page_values *values;
    xxwidgets_app *app;
} optimization_page;

static xxwidgets_status optimization_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    optimization_page *page = (optimization_page *)calloc(1, sizeof(*page));
    xxwidgets_status status;
    if (!page) return XXWIDGETS_OUT_OF_MEMORY;
    page->values = (xxwidgets_optimization_page_values *)user;
    page->app = dialog->app;
    status = xxwidgets_optimization_options_widget_create(dialog, bounds, &page->values->capabilities, &page->form);
    if (status == XXWIDGETS_OK) status = xxwidgets_optimization_options_widget_set(page->form, &page->values->options);
    if (status != XXWIDGETS_OK) {
        if (page->form) (void)xxwidgets_optimization_options_widget_destroy(page->form);
        free(page);
        return status;
    }
    *out = page;
    return XXWIDGETS_OK;
}

static xxwidgets_status optimization_page_reset(void *state)
{
    xxwidgets_optimization_options defaults;
    xxwidgets_status status = xxwidgets_optimization_options_init(&defaults);
    return status == XXWIDGETS_OK ? xxwidgets_optimization_options_widget_set(((optimization_page *)state)->form, &defaults) : status;
}

static int optimization_page_apply(void *state, char *error, size_t capacity)
{
    optimization_page *page = (optimization_page *)state;
    if (xxwidgets_optimization_options_widget_get(page->form, &page->values->options) == XXWIDGETS_OK) return 1;
    copy_error(error, capacity, XXW_TR(page->app, "Cannot read the optimization settings."));
    return 0;
}

static xxwidgets_status optimization_page_destroy(void *state)
{
    optimization_page *page = (optimization_page *)state;
    xxwidgets_status status = xxwidgets_optimization_options_widget_destroy(page->form);
    free(page);
    return status;
}

xxwidgets_status xxwidgets_options_page_optimization(xxwidgets_options_page *page, const char *title, xxwidgets_optimization_page_values *values)
{
    if (!page || !title || !values) return XXWIDGETS_INVALID_ARGUMENT;
    memset(page, 0, sizeof(*page));
    page->title = title;
    page->width = 60;
    /* The embedded form needs 12 rows on targets that show both families. */
    page->height = 12;
    page->create = optimization_page_create;
    page->reset = optimization_page_reset;
    page->apply = optimization_page_apply;
    page->destroy = optimization_page_destroy;
    page->user = values;
    return XXWIDGETS_OK;
}

/* HexView page: the embedded form plus a font chooser. */
typedef struct hex_page {
    xxwidgets_hex_options_widget *form;
    xxwidgets_widget *choose, *note;
    xxwidgets_hex_page_values *values;
    int pending_choose;
} hex_page;

static const char *hex_page_note(const xxwidgets_app *app)
{
    return app->backend == XXWIDGETS_BACKEND_TUI ? XXW_TR(app, "TUI uses the terminal font; this preference is saved for GUI.")
                                                 : XXW_TR(app, "Applies to Hex views opened after OK.");
}

static xxwidgets_status hex_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    hex_page *page = (hex_page *)calloc(1, sizeof(*page));
    xxwidgets_app *app = dialog->app;
    xxwidgets_status status;
    if (!page) return XXWIDGETS_OUT_OF_MEMORY;
    page->values = (xxwidgets_hex_page_values *)user;
    status = xxwidgets_hex_options_widget_create(dialog, (xxwidgets_rect){bounds.x, bounds.y, bounds.width, 5}, &page->form);
    if (status == XXWIDGETS_OK) status = xxwidgets_hex_options_widget_set(page->form, &page->values->options);
    if (status == XXWIDGETS_OK && !page->values->show_editable)
        status = xxwidgets_widget_set_visible(xxwidgets_hex_options_widget_control(page->form, XXWIDGETS_HEX_OPTIONS_EDITABLE), 0);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, dialog, XXWIDGETS_BUTTON, XXW_TR(app, "Choose font"), (xxwidgets_rect){bounds.x + 15, bounds.y + 6, 16, 1}, &page->choose);
    /* No chooser (Cocoa, terminal): the family and size edits are the way. */
    if (status == XXWIDGETS_OK && !xxwidgets_font_choose_available(app)) status = xxwidgets_widget_set_enabled(page->choose, 0);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, dialog, XXWIDGETS_LABEL, hex_page_note(app), (xxwidgets_rect){bounds.x, bounds.y + 8, bounds.width, 1}, &page->note);
    if (status != XXWIDGETS_OK) {
        if (page->note) (void)xxwidgets_widget_destroy(page->note);
        if (page->choose) (void)xxwidgets_widget_destroy(page->choose);
        if (page->form) (void)xxwidgets_hex_options_widget_destroy(page->form);
        free(page);
        return status;
    }
    *out = page;
    return XXWIDGETS_OK;
}

static void hex_page_event(void *state, const xxwidgets_event *event)
{
    hex_page *page = (hex_page *)state;
    if (event->type == XXWIDGETS_EVENT_CLICK && event->widget == page->choose) page->pending_choose = 1;
}

static xxwidgets_status hex_page_process(void *state)
{
    hex_page *page = (hex_page *)state;
    xxwidgets_hex_options options;
    xxwidgets_status status;
    int chosen = 0;
    if (!page->pending_choose) return XXWIDGETS_OK;
    page->pending_choose = 0;
    /* An invalid edit leaves nothing to start the chooser from. */
    if (xxwidgets_hex_options_widget_get(page->form, &options) != XXWIDGETS_OK)
        return xxwidgets_widget_focus(xxwidgets_hex_options_widget_control(page->form, XXWIDGETS_HEX_OPTIONS_FONT_SIZE));
    /* The Hex role: GTK titles its chooser by role. */
    status = xxwidgets_font_choose_dialog(page->choose->parent, XXWIDGETS_FONT_HEX_VIEWS, &options.font, &chosen);
    if (status == XXWIDGETS_UNAVAILABLE) return xxwidgets_widget_focus(xxwidgets_hex_options_widget_control(page->form, XXWIDGETS_HEX_OPTIONS_FONT_FAMILY));
    if (status == XXWIDGETS_OK && chosen) {
        status = xxwidgets_hex_options_widget_set(page->form, &options);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(page->note, hex_page_note(page->choose->app));
    } else if (status != XXWIDGETS_OK && status != XXWIDGETS_OUT_OF_MEMORY) {
        /* A refused font keeps the dialog and the edits: say so on the page. */
        status = xxwidgets_widget_set_text(page->note, XXW_TR(page->choose->app, "That font cannot be used. Pick 4..96 pt or edit above."));
        if (status == XXWIDGETS_OK) (void)xxwidgets_widget_focus(xxwidgets_hex_options_widget_control(page->form, XXWIDGETS_HEX_OPTIONS_FONT_FAMILY));
    }
    return status;
}

static xxwidgets_status hex_page_reset(void *state)
{
    hex_page *page = (hex_page *)state;
    xxwidgets_hex_options defaults;
    xxwidgets_status status = xxwidgets_hex_options_init(&defaults);
    if (status == XXWIDGETS_OK && !page->values->show_editable) defaults.editable = page->values->options.editable;
    return status == XXWIDGETS_OK ? xxwidgets_hex_options_widget_set(page->form, &defaults) : status;
}

static int hex_page_validate(void *state, char *error, size_t capacity)
{
    hex_page *page = (hex_page *)state;
    xxwidgets_hex_options options;
    if (xxwidgets_hex_options_widget_get(page->form, &options) == XXWIDGETS_OK) return 1;
    copy_error(error, capacity, XXW_TR(page->choose->app, "Font family: up to 127 UTF-8 bytes. Size: 4..96, or 0 for automatic."));
    return 0;
}

static int hex_page_apply(void *state, char *error, size_t capacity)
{
    hex_page *page = (hex_page *)state;
    xxwidgets_hex_options options;
    if (!hex_page_validate(state, error, capacity) || xxwidgets_hex_options_widget_get(page->form, &options) != XXWIDGETS_OK) return 0;
    if (!page->values->show_editable) options.editable = page->values->options.editable;
    page->values->options = options;
    return 1;
}

static xxwidgets_status hex_page_destroy(void *state)
{
    hex_page *page = (hex_page *)state;
    xxwidgets_status status = xxwidgets_hex_options_widget_destroy(page->form), cleanup;
    cleanup = xxwidgets_widget_destroy(page->choose);
    if (status == XXWIDGETS_OK) status = cleanup;
    cleanup = xxwidgets_widget_destroy(page->note);
    if (status == XXWIDGETS_OK) status = cleanup;
    free(page);
    return status;
}

xxwidgets_status xxwidgets_options_page_hex(xxwidgets_options_page *page, const char *title, xxwidgets_hex_page_values *values)
{
    if (!page || !title || !values || (values->show_editable != 0 && values->show_editable != 1)) return XXWIDGETS_INVALID_ARGUMENT;
    memset(page, 0, sizeof(*page));
    page->title = title;
    page->width = 60;
    page->height = 9;
    page->create = hex_page_create;
    page->event = hex_page_event;
    page->process = hex_page_process;
    page->reset = hex_page_reset;
    page->validate = hex_page_validate;
    page->apply = hex_page_apply;
    page->destroy = hex_page_destroy;
    page->user = values;
    return XXWIDGETS_OK;
}

/* Database folders page. */
typedef struct database_page {
    xxwidgets_database_paths_widget *form;
    xxwidgets_database_paths_page_values *values;
    xxwidgets_app *app;
} database_page;

static xxwidgets_status database_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    database_page *page = (database_page *)calloc(1, sizeof(*page));
    xxwidgets_status status;
    if (!page) return XXWIDGETS_OUT_OF_MEMORY;
    page->values = (xxwidgets_database_paths_page_values *)user;
    page->app = dialog->app;
    status =
        xxwidgets_database_paths_widget_create(dialog, (xxwidgets_rect){bounds.x, bounds.y, bounds.width, 10}, &page->values->callbacks, page->values->user, &page->form);
    if (status == XXWIDGETS_OK) status = xxwidgets_database_paths_widget_set(page->form, page->values->paths);
    if (status != XXWIDGETS_OK) {
        if (page->form) (void)xxwidgets_database_paths_widget_destroy(page->form);
        free(page);
        return status;
    }
    *out = page;
    return XXWIDGETS_OK;
}

static void database_page_event(void *state, const xxwidgets_event *event)
{
    (void)xxwidgets_database_paths_widget_handle_event(((database_page *)state)->form, event);
}

static xxwidgets_status database_page_process(void *state)
{
    return xxwidgets_database_paths_widget_process(((database_page *)state)->form);
}

/* Slots 0 (main) and 2 (custom); slot 1, the deprecated extra folder, is not
 * shown and apply receives "" for it. */
static xxwidgets_status database_page_reset(void *state)
{
    const char *const empty[3] = {"", NULL, ""};
    return xxwidgets_database_paths_widget_set(((database_page *)state)->form, empty);
}

static int database_page_validate(void *state, char *error, size_t capacity)
{
    database_page *page = (database_page *)state;
    size_t i, size;
    for (i = 0; i < 3; i += 2)
        if (xxwidgets_database_paths_widget_get(page->form, i, NULL, 0, &size) != XXWIDGETS_OK) {
            copy_error(error, capacity, XXW_TR(page->app, "Enter a valid UTF-8 path shorter than 16384 bytes."));
            return 0;
        }
    return 1;
}

static int database_page_apply(void *state, char *error, size_t capacity)
{
    database_page *page = (database_page *)state;
    char *paths[3] = {0};
    int applied = 0;
    size_t i, size;
    for (i = 0; i < 3; i += 2) {
        if (xxwidgets_database_paths_widget_get(page->form, i, NULL, 0, &size) != XXWIDGETS_OK || !(paths[i] = (char *)malloc(size)) ||
            xxwidgets_database_paths_widget_get(page->form, i, paths[i], size, NULL) != XXWIDGETS_OK)
            break;
    }
    if (i >= 3) {
        const char *const borrowed[3] = {paths[0], "", paths[2]};
        if (error && capacity) error[0] = 0;
        applied = page->values->callbacks.apply ? page->values->callbacks.apply(borrowed, error, capacity, page->values->user) : 1;
        if (!applied && error && capacity && !error[0]) copy_error(error, capacity, XXW_TR(page->app, "Cannot load databases. Check the main folder and try again."));
    } else copy_error(error, capacity, XXW_TR(page->app, "Enter a valid UTF-8 path shorter than 16384 bytes."));
    for (i = 0; i < 3; ++i) free(paths[i]);
    return applied;
}

static xxwidgets_status database_page_destroy(void *state)
{
    database_page *page = (database_page *)state;
    xxwidgets_status status = xxwidgets_database_paths_widget_destroy(page->form);
    free(page);
    return status;
}

xxwidgets_status xxwidgets_options_page_database_paths(xxwidgets_options_page *page, const char *title, xxwidgets_database_paths_page_values *values)
{
    size_t i;
    if (!page || !title || !values) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < 3; i += 2)
        if (values->paths[i] && !xxwidgets_valid_utf8(values->paths[i])) return XXWIDGETS_INVALID_ARGUMENT;
    memset(page, 0, sizeof(*page));
    page->title = title;
    page->width = 60;
    page->height = 10;
    page->create = database_page_create;
    page->event = database_page_event;
    page->process = database_page_process;
    page->reset = database_page_reset;
    page->validate = database_page_validate;
    page->apply = database_page_apply;
    page->destroy = database_page_destroy;
    page->user = values;
    return XXWIDGETS_OK;
}

/* Explorer context menu page; its own Apply button is replaced by OK. */
typedef struct context_page {
    xxwidgets_context_options *form;
    const xxwidgets_context_config *config;
    xxwidgets_app *app;
} context_page;

static xxwidgets_status context_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    context_page *page = (context_page *)calloc(1, sizeof(*page));
    xxwidgets_status status;
    if (!page) return XXWIDGETS_OUT_OF_MEMORY;
    page->config = (const xxwidgets_context_config *)user;
    page->app = dialog->app;
    status = xxwidgets_context_options_create(dialog, (xxwidgets_rect){bounds.x, bounds.y, bounds.width, 6}, page->config, &page->form);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(xxwidgets_context_options_control(page->form, XXWIDGETS_CONTEXT_OPTIONS_APPLY), 0);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_set_rect(xxwidgets_context_options_control(page->form, XXWIDGETS_CONTEXT_OPTIONS_STATUS),
                                           (xxwidgets_rect){bounds.x, bounds.y + 2, bounds.width, 2});
    if (status != XXWIDGETS_OK) {
        if (page->form) (void)xxwidgets_context_options_destroy(page->form);
        free(page);
        return status;
    }
    *out = page;
    return XXWIDGETS_OK;
}

static xxwidgets_status context_page_reset(void *state)
{
    context_page *page = (context_page *)state;
    return xxwidgets_widget_set_value(xxwidgets_context_options_control(page->form, XXWIDGETS_CONTEXT_OPTIONS_ENABLE), 0);
}

static int context_page_apply(void *state, char *error, size_t capacity)
{
    context_page *page = (context_page *)state;
    int wanted = 0, registered = 0;
    /* Leave the registry untouched when nothing changed. */
    if (xxwidgets_widget_get_value(xxwidgets_context_options_control(page->form, XXWIDGETS_CONTEXT_OPTIONS_ENABLE), &wanted) == XXWIDGETS_OK &&
        xxwidgets_context_is_registered(page->config, &registered) == XXWIDGETS_OK && wanted == registered)
        return 1;
    if (xxwidgets_context_options_apply(page->form) == XXWIDGETS_OK) return 1;
    copy_error(error, capacity, XXW_TR(page->app, "Cannot change the context menu. Check permissions and the application path."));
    return 0;
}

static xxwidgets_status context_page_destroy(void *state)
{
    context_page *page = (context_page *)state;
    xxwidgets_status status = xxwidgets_context_options_destroy(page->form);
    free(page);
    return status;
}

xxwidgets_status xxwidgets_options_page_context(xxwidgets_options_page *page, const char *title, const xxwidgets_context_config *config)
{
    int registered;
    xxwidgets_status status;
    if (!page || !title || !config) return XXWIDGETS_INVALID_ARGUMENT;
    status = xxwidgets_context_is_registered(config, &registered);
    if (status != XXWIDGETS_OK) return status;
    memset(page, 0, sizeof(*page));
    page->title = title;
    page->width = 40;
    page->height = 6;
    page->create = context_page_create;
    page->reset = context_page_reset;
    page->apply = context_page_apply;
    page->destroy = context_page_destroy;
    page->user = (void *)config;
    return XXWIDGETS_OK;
}

/* Scan page: the embedded xxwidgets_scan_options form. */
typedef struct scan_page {
    xxwidgets_scan_options_widget *form;
    xxwidgets_scan_options *options;
    /* xxwidgets_options_page_scan_values: Scan after open. */
    int *scan_after_open;
    xxwidgets_widget *after_open;
} scan_page;

#define SCAN_PAGE_FORM_HEIGHT 13

static xxwidgets_status scan_page_open(xxwidgets_widget *dialog, xxwidgets_rect bounds, scan_page *page, void **out)
{
    xxwidgets_status status;
    status = xxwidgets_scan_options_widget_create(dialog, (xxwidgets_rect){bounds.x, bounds.y, bounds.width, SCAN_PAGE_FORM_HEIGHT}, &page->form);
    if (status == XXWIDGETS_OK) status = xxwidgets_scan_options_widget_set(page->form, page->options);
    if (status == XXWIDGETS_OK && page->scan_after_open) {
        status = xxwidgets_widget_create(dialog->app, dialog, XXWIDGETS_CHECKBOX, XXW_TR(dialog->app, "Scan after open"),
                                         (xxwidgets_rect){bounds.x, bounds.y + SCAN_PAGE_FORM_HEIGHT + 1, bounds.width < 30 ? bounds.width : 30, 1}, &page->after_open);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(page->after_open, *page->scan_after_open != 0);
        /* A measured (native) form is shorter than its 13 cells: keep the
         * checkbox one row under the last flag, in the flags' column. */
        xxwidgets_widget *deep = xxwidgets_scan_options_widget_control(page->form, XXWIDGETS_SCAN_OPTIONS_DEEP);
        xxwidgets_widget *heuristic = xxwidgets_scan_options_widget_control(page->form, XXWIDGETS_SCAN_OPTIONS_HEURISTIC);
        xxwidgets_widget *last = xxwidgets_scan_options_widget_control(page->form, XXWIDGETS_SCAN_OPTIONS_FORMAT);
        if (status == XXWIDGETS_OK && deep && heuristic && last && xxwidgets_widget_has_frame(last)) {
            xxwidgets_rect first, second, below;
            status = xxwidgets_widget_get_frame(deep, &first);
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_frame(heuristic, &second);
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_frame(last, &below);
            if (status == XXWIDGETS_OK) {
                int pitch = second.y > first.y ? second.y - first.y : below.height;
                below.y += 2 * pitch;
                status = xxwidgets_widget_set_frame(page->after_open, below);
            }
        }
    }
    if (status != XXWIDGETS_OK) {
        if (page->after_open) (void)xxwidgets_widget_destroy(page->after_open);
        if (page->form) (void)xxwidgets_scan_options_widget_destroy(page->form);
        free(page);
        return status;
    }
    *out = page;
    return XXWIDGETS_OK;
}

static xxwidgets_status scan_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    scan_page *page = (scan_page *)calloc(1, sizeof(*page));
    if (!page) return XXWIDGETS_OUT_OF_MEMORY;
    page->options = (xxwidgets_scan_options *)user;
    return scan_page_open(dialog, bounds, page, out);
}

static xxwidgets_status scan_values_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    xxwidgets_scan_page_values *values = (xxwidgets_scan_page_values *)user;
    scan_page *page = (scan_page *)calloc(1, sizeof(*page));
    if (!page) return XXWIDGETS_OUT_OF_MEMORY;
    page->options = &values->options;
    page->scan_after_open = &values->scan_after_open;
    return scan_page_open(dialog, bounds, page, out);
}

static xxwidgets_status scan_page_reset(void *state)
{
    scan_page *page = (scan_page *)state;
    xxwidgets_scan_options defaults;
    xxwidgets_status status = xxwidgets_scan_options_init(&defaults);
    if (status == XXWIDGETS_OK) status = xxwidgets_scan_options_widget_set(page->form, &defaults);
    if (status == XXWIDGETS_OK && page->after_open) status = xxwidgets_widget_set_value(page->after_open, 1);
    return status;
}

static int scan_page_apply(void *state, char *error, size_t capacity)
{
    scan_page *page = (scan_page *)state;
    xxwidgets_scan_options edited;
    if (xxwidgets_scan_options_widget_get(page->form, &edited) != XXWIDGETS_OK) {
        copy_error(error, capacity, "Cannot read the scan settings.");
        return 0;
    }
    *page->options = edited;
    if (page->after_open) {
        int checked = 0;
        if (xxwidgets_widget_get_value(page->after_open, &checked) != XXWIDGETS_OK) {
            copy_error(error, capacity, "Cannot read the scan settings.");
            return 0;
        }
        *page->scan_after_open = checked != 0;
    }
    return 1;
}

static xxwidgets_status scan_page_destroy(void *state)
{
    scan_page *page = (scan_page *)state;
    xxwidgets_status status = xxwidgets_scan_options_widget_destroy(page->form);
    if (page->after_open) {
        xxwidgets_status destroyed = xxwidgets_widget_destroy(page->after_open);
        if (status == XXWIDGETS_OK) status = destroyed;
    }
    free(page);
    return status;
}

xxwidgets_status xxwidgets_options_page_scan(xxwidgets_options_page *page, const char *title, xxwidgets_scan_options *options)
{
    if (!page || !title || !options) return XXWIDGETS_INVALID_ARGUMENT;
    memset(page, 0, sizeof(*page));
    page->title = title;
    page->width = 60;
    page->height = 13;
    page->create = scan_page_create;
    page->reset = scan_page_reset;
    page->apply = scan_page_apply;
    page->destroy = scan_page_destroy;
    page->user = options;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_options_page_scan_values(xxwidgets_options_page *page, const char *title, xxwidgets_scan_page_values *values)
{
    xxwidgets_status status;
    if (!values || (values->scan_after_open != 0 && values->scan_after_open != 1)) return XXWIDGETS_INVALID_ARGUMENT;
    status = xxwidgets_options_page_scan(page, title, &values->options);
    if (status != XXWIDGETS_OK) return status;
    page->height = SCAN_PAGE_FORM_HEIGHT + 2;
    page->create = scan_values_page_create;
    page->user = values;
    return XXWIDGETS_OK;
}

/* Form page: an application's own checkboxes and text fields. */
typedef struct form_page {
    xxwidgets_options_form_field *fields;
    size_t count;
    xxwidgets_widget *controls[XXWIDGETS_FORM_FIELDS_MAX];
    xxwidgets_widget *labels[XXWIDGETS_FORM_FIELDS_MAX];
    xxwidgets_app *app;
} form_page;

static xxwidgets_status form_page_destroy(void *state)
{
    form_page *page = (form_page *)state;
    xxwidgets_status result = XXWIDGETS_OK;
    size_t i;
    for (i = 0; i < page->count; ++i) {
        xxwidgets_status status = XXWIDGETS_OK;
        if (page->controls[i]) status = xxwidgets_widget_destroy(page->controls[i]);
        if (page->labels[i] && status == XXWIDGETS_OK) status = xxwidgets_widget_destroy(page->labels[i]);
        if (result == XXWIDGETS_OK) result = status;
    }
    free(page);
    return result;
}

static xxwidgets_status form_page_fill(form_page *page, int defaults)
{
    size_t i;
    for (i = 0; i < page->count; ++i) {
        const xxwidgets_options_form_field *field = &page->fields[i];
        xxwidgets_status status = XXWIDGETS_OK;
        if (field->kind == XXWIDGETS_FORM_CHECKBOX)
            status = xxwidgets_widget_set_value(page->controls[i], defaults ? field->default_value != 0 : field->value != 0);
        else if (field->kind == XXWIDGETS_FORM_COMBOBOX)
            status = xxwidgets_widget_set_value(page->controls[i], defaults ? field->default_value : field->value);
        else if (field->kind == XXWIDGETS_FORM_EDIT)
            status = xxwidgets_widget_set_text(page->controls[i], defaults ? (field->default_text ? field->default_text : "") : field->text);
        if (status != XXWIDGETS_OK) return status;
    }
    return XXWIDGETS_OK;
}

/* Native backends: the fields one control height apart, in units; a
 * section heading starts a new group. The terminal keeps the cell rows. */
static xxwidgets_status form_page_frames(form_page *page, xxwidgets_rect bounds)
{
    xxwidgets_metrics m;
    xxwidgets_status status = xxwidgets_app_get_metrics(page->app, &m);
    size_t i;
    if (status != XXWIDGETS_OK || m.unit_is_cell) return status;
    int x = bounds.x * m.cell_width, y = bounds.y * m.cell_height, width = bounds.width * m.cell_width;
    int H = m.control_height, L = m.label_height, S = m.spacing;
    for (i = 0; i < page->count && status == XXWIDGETS_OK; ++i) {
        const xxwidgets_options_form_field *field = &page->fields[i];
        if (field->kind == XXWIDGETS_FORM_CHECKBOX) {
            status = xxwidgets_widget_set_frame(page->controls[i], (xxwidgets_rect){x, y, width, H});
            y += H + S / 2;
        } else if (field->kind == XXWIDGETS_FORM_EDIT || field->kind == XXWIDGETS_FORM_COMBOBOX) {
            status = xxwidgets_widget_set_frame(page->labels[i], (xxwidgets_rect){x, y, width, L});
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_frame(page->controls[i], (xxwidgets_rect){x, y + L + S / 2, width, H});
            y += L + S / 2 + H + S;
        } else if (field->kind == XXWIDGETS_FORM_SECTION) {
            if (i) y += S;
            status = xxwidgets_widget_set_frame(page->labels[i], (xxwidgets_rect){x, y, width, L});
            y += L + S;
        } else {
            status = xxwidgets_widget_set_frame(page->labels[i], (xxwidgets_rect){x, y, width, L});
            y += L + S;
        }
    }
    return status;
}

static xxwidgets_status form_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    const xxwidgets_form_page_values *values = (const xxwidgets_form_page_values *)user;
    form_page *page = (form_page *)calloc(1, sizeof(*page));
    xxwidgets_status status = XXWIDGETS_OK;
    int y = bounds.y;
    size_t i;
    if (!page) return XXWIDGETS_OUT_OF_MEMORY;
    page->fields = values->fields;
    page->count = values->count;
    page->app = dialog->app;
    for (i = 0; status == XXWIDGETS_OK && i < page->count; ++i) {
        const xxwidgets_options_form_field *field = &page->fields[i];
        xxwidgets_rect row = {bounds.x, y, bounds.width, 1};
        if (field->kind == XXWIDGETS_FORM_CHECKBOX) {
            status = xxwidgets_widget_create(dialog->app, dialog, XXWIDGETS_CHECKBOX, field->label, row, &page->controls[i]);
            y += 2;
        } else if (field->kind == XXWIDGETS_FORM_EDIT) {
            status = xxwidgets_widget_create(dialog->app, dialog, XXWIDGETS_LABEL, field->label, row, &page->labels[i]);
            row.y = y + 1;
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(dialog->app, dialog, XXWIDGETS_EDIT, "", row, &page->controls[i]);
            y += 3;
        } else if (field->kind == XXWIDGETS_FORM_COMBOBOX) {
            status = xxwidgets_widget_create(dialog->app, dialog, XXWIDGETS_LABEL, field->label, row, &page->labels[i]);
            row.y = y + 1;
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(dialog->app, dialog, XXWIDGETS_COMBOBOX, "", row, &page->controls[i]);
            if (status == XXWIDGETS_OK) status = xxwidgets_combobox_set_items(page->controls[i], field->items, field->item_count);
            y += 3;
        } else {
            status = xxwidgets_widget_create(dialog->app, dialog, XXWIDGETS_LABEL, field->label, row, &page->labels[i]);
            if (status == XXWIDGETS_OK && field->kind == XXWIDGETS_FORM_SECTION) status = xxwidgets_widget_set_bold(page->labels[i], 1);
            y += 2;
        }
    }
    if (status == XXWIDGETS_OK) status = form_page_frames(page, bounds);
    if (status == XXWIDGETS_OK) status = form_page_fill(page, 0);
    if (status != XXWIDGETS_OK) {
        (void)form_page_destroy(page);
        return status;
    }
    *out = page;
    return XXWIDGETS_OK;
}

static xxwidgets_status form_page_reset(void *state)
{
    return form_page_fill((form_page *)state, 1);
}

static int form_page_validate(void *state, char *error, size_t capacity)
{
    form_page *page = (form_page *)state;
    size_t i, size;
    for (i = 0; i < page->count; ++i) {
        const xxwidgets_options_form_field *field = &page->fields[i];
        if (field->kind != XXWIDGETS_FORM_EDIT) continue;
        if (xxwidgets_widget_get_text(page->controls[i], NULL, 0, &size) != XXWIDGETS_OK || size > field->capacity) {
            if (error && capacity) snprintf(error, capacity, xxwidgets_tr_check_format("%s: the text is too long.", XXW_TR(page->app, "%s: the text is too long.")), field->label);
            return 0;
        }
    }
    return 1;
}

static int form_page_apply(void *state, char *error, size_t capacity)
{
    form_page *page = (form_page *)state;
    size_t i;
    if (!form_page_validate(state, error, capacity)) return 0;
    for (i = 0; i < page->count; ++i) {
        xxwidgets_options_form_field *field = &page->fields[i];
        if (field->kind == XXWIDGETS_FORM_CHECKBOX) {
            int value = 0;
            if (xxwidgets_widget_get_value(page->controls[i], &value) != XXWIDGETS_OK) {
                copy_error(error, capacity, "Cannot read the settings.");
                return 0;
            }
            field->value = value != 0;
        } else if (field->kind == XXWIDGETS_FORM_COMBOBOX) {
            int value = -1;
            if (xxwidgets_widget_get_value(page->controls[i], &value) != XXWIDGETS_OK || value < 0 || (size_t)value >= field->item_count) {
                copy_error(error, capacity, "Cannot read the settings.");
                return 0;
            }
            field->value = value;
        } else if (field->kind == XXWIDGETS_FORM_EDIT) {
            if (xxwidgets_widget_get_text(page->controls[i], field->text, field->capacity, NULL) != XXWIDGETS_OK) {
                copy_error(error, capacity, "Cannot read the settings.");
                return 0;
            }
        }
    }
    return 1;
}

xxwidgets_status xxwidgets_options_page_form(xxwidgets_options_page *page, const char *title, xxwidgets_form_page_values *values)
{
    int height = 0;
    size_t i;
    if (!page || !title || !values || !values->fields || !values->count || values->count > XXWIDGETS_FORM_FIELDS_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < values->count; ++i) {
        const xxwidgets_options_form_field *field = &values->fields[i];
        if (!field->label || !xxwidgets_valid_utf8(field->label) || field->kind > XXWIDGETS_FORM_COMBOBOX) return XXWIDGETS_INVALID_ARGUMENT;
        if (field->kind == XXWIDGETS_FORM_COMBOBOX) {
            size_t item;
            if (!field->items || !field->item_count || field->value < 0 || (size_t)field->value >= field->item_count || field->default_value < 0 ||
                (size_t)field->default_value >= field->item_count)
                return XXWIDGETS_INVALID_ARGUMENT;
            for (item = 0; item < field->item_count; ++item)
                if (!field->items[item] || !xxwidgets_valid_utf8(field->items[item])) return XXWIDGETS_INVALID_ARGUMENT;
        }
        if (field->kind == XXWIDGETS_FORM_EDIT && (!field->text || !field->capacity || !memchr(field->text, 0, field->capacity) || !xxwidgets_valid_utf8(field->text)))
            return XXWIDGETS_INVALID_ARGUMENT;
        height += field->kind == XXWIDGETS_FORM_EDIT || field->kind == XXWIDGETS_FORM_COMBOBOX ? 3 : 2;
    }
    memset(page, 0, sizeof(*page));
    page->title = title;
    page->width = 60;
    page->height = height > 60 ? 60 : height;
    page->create = form_page_create;
    page->reset = form_page_reset;
    page->validate = form_page_validate;
    page->apply = form_page_apply;
    page->destroy = form_page_destroy;
    page->user = values;
    return XXWIDGETS_OK;
}

/* Shortcuts page. */
#define SHORTCUTS_PAGE_MAX 256
#define SHORTCUTS_PAGE_HEIGHT 18
typedef struct shortcuts_page {
    xxwidgets_shortcuts_page_values *values;
    xxwidgets_shortcut_edit *edits; /* the page's own copy until OK */
    const char **cells;
    xxwidgets_widget *table, *edit;
    int open;
} shortcuts_page;

static xxwidgets_status shortcuts_page_fill(shortcuts_page *page)
{
    size_t i;
    for (i = 0; i < page->values->count; ++i) {
        page->cells[i * 2] = page->edits[i].name;
        page->cells[i * 2 + 1] = page->edits[i].key;
    }
    return xxwidgets_table_set_rows(page->table, page->cells, page->values->count);
}

static xxwidgets_status shortcuts_page_destroy(void *state)
{
    shortcuts_page *page = (shortcuts_page *)state;
    xxwidgets_status status = XXWIDGETS_OK, second = XXWIDGETS_OK;
    if (page->table) status = xxwidgets_widget_destroy(page->table);
    if (page->edit) second = xxwidgets_widget_destroy(page->edit);
    free((void *)page->cells);
    free(page->edits);
    free(page);
    return status == XXWIDGETS_OK ? second : status;
}

/* The canonical text of a key; 0 when it is none. */
static int shortcuts_page_key(const char *text, char *key)
{
    unsigned int code = 0, modifiers = 0;
    key[0] = 0;
    return !text || (xxwidgets_shortcut_parse(text, &code, &modifiers) == XXWIDGETS_OK &&
                     xxwidgets_shortcut_format(code, modifiers, key, XXWIDGETS_SHORTCUT_TEXT_MAX) == XXWIDGETS_OK);
}

static xxwidgets_status shortcuts_page_create(xxwidgets_widget *dialog, xxwidgets_rect bounds, void *user, void **out)
{
    xxwidgets_shortcuts_page_values *values = (xxwidgets_shortcuts_page_values *)user;
    shortcuts_page *page = (shortcuts_page *)calloc(1, sizeof(*page));
    xxwidgets_app *app = dialog->app;
    const char *titles[2];
    xxwidgets_rect frame = bounds;
    xxwidgets_status status = XXWIDGETS_OUT_OF_MEMORY;
    size_t i;
    if (!page) return status;
    page->values = values;
    page->edits = (xxwidgets_shortcut_edit *)malloc(values->count * sizeof(*page->edits));
    page->cells = (const char **)calloc(values->count * 2, sizeof(*page->cells));
    if (page->edits && page->cells) {
        memcpy(page->edits, values->entries, values->count * sizeof(*page->edits));
        for (i = 0; i < values->count; ++i) (void)shortcuts_page_key(values->entries[i].key, page->edits[i].key);
        titles[0] = XXW_TR(app, XXW_N_("Name"));
        titles[1] = XXW_TR(app, XXW_N_("Shortcut"));
        frame.height = SHORTCUTS_PAGE_HEIGHT - 2;
        status = xxwidgets_table_create(dialog, frame, titles, 2, &page->table);
        frame.y += SHORTCUTS_PAGE_HEIGHT - 1;
        frame.width = 26;
        frame.height = 1;
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, dialog, XXWIDGETS_BUTTON, XXW_TR(app, XXW_N_("Change shortcuts...")), frame, &page->edit);
        if (status == XXWIDGETS_OK) status = shortcuts_page_fill(page);
    }
    if (status != XXWIDGETS_OK) {
        (void)shortcuts_page_destroy(page);
        return status;
    }
    *out = page;
    return XXWIDGETS_OK;
}

static void shortcuts_page_event(void *state, const xxwidgets_event *event)
{
    shortcuts_page *page = (shortcuts_page *)state;
    if ((event->widget == page->edit && event->type == XXWIDGETS_EVENT_CLICK) || (event->widget == page->table && event->type == XXWIDGETS_EVENT_ACTIVATE)) page->open = 1;
}

static xxwidgets_status shortcuts_page_process(void *state)
{
    shortcuts_page *page = (shortcuts_page *)state;
    int accepted = 0;
    xxwidgets_status status;
    if (!page->open) return XXWIDGETS_OK;
    page->open = 0;
    status = xxwidgets_shortcuts_editor(page->table->parent, page->edits, page->values->count, &accepted);
    return status == XXWIDGETS_OK && accepted ? shortcuts_page_fill(page) : status;
}

static xxwidgets_status shortcuts_page_reset(void *state)
{
    shortcuts_page *page = (shortcuts_page *)state;
    size_t i;
    for (i = 0; i < page->values->count; ++i) (void)shortcuts_page_key(page->edits[i].default_key, page->edits[i].key);
    return shortcuts_page_fill(page);
}

static int shortcuts_page_apply(void *state, char *error, size_t capacity)
{
    shortcuts_page *page = (shortcuts_page *)state;
    size_t i;
    (void)error;
    (void)capacity;
    for (i = 0; i < page->values->count; ++i) strcpy(page->values->entries[i].key, page->edits[i].key);
    return 1;
}

xxwidgets_status xxwidgets_options_page_shortcuts(xxwidgets_options_page *page, const char *title, xxwidgets_shortcuts_page_values *values)
{
    char key[XXWIDGETS_SHORTCUT_TEXT_MAX], other[XXWIDGETS_SHORTCUT_TEXT_MAX];
    size_t i, j;
    if (!page || !title || !values || !values->entries || !values->count || values->count > SHORTCUTS_PAGE_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < values->count; ++i) {
        const xxwidgets_shortcut_edit *entry = &values->entries[i];
        if (!entry->name || !xxwidgets_valid_utf8(entry->name) || !memchr(entry->key, 0, sizeof(entry->key)) || !shortcuts_page_key(entry->default_key, key) ||
            !shortcuts_page_key(entry->key, key))
            return XXWIDGETS_INVALID_ARGUMENT;
        for (j = 0; key[0] && j < i; ++j)
            if (shortcuts_page_key(values->entries[j].key, other) && !strcmp(key, other)) return XXWIDGETS_INVALID_ARGUMENT;
    }
    memset(page, 0, sizeof(*page));
    page->title = title;
    page->width = 60;
    page->height = SHORTCUTS_PAGE_HEIGHT;
    page->create = shortcuts_page_create;
    page->event = shortcuts_page_event;
    page->process = shortcuts_page_process;
    page->reset = shortcuts_page_reset;
    page->apply = shortcuts_page_apply;
    page->destroy = shortcuts_page_destroy;
    page->user = values;
    return XXWIDGETS_OK;
}
