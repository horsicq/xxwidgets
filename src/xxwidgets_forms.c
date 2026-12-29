/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_internal.h"
#include "xxwidgets/xxwidgets_forms.h"
#include "xxwidgets/xxwidgets_codeview.h"
#include "xxwidgets/xxwidgets_hex_options.h"

#include <limits.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct form_modal {
    xxwidgets_app *app;
    xxwidgets_widget *owner, *window, *ok, *cancel, *list, *focus, *previous_default, *plot, *previous_modal;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    int done, pending, enabled, disabled, attached;
    xxwidgets_widget *filter;
    int filter_changed;
    xxwidgets_status failure;
    const xxwidgets_canvas_region *canvas_regions;
    size_t canvas_region_count;
    xxwidgets_widget *canvas_status;
    xxwidgets_widget *hex_choose, *hex_default;
} form_modal;

static int owner_valid(xxwidgets_widget *owner, const char *title, int height)
{
    return owner && owner->kind == XXWIDGETS_WINDOW && title && xxwidgets_valid_utf8(title) && owner->rect.x <= INT_MAX - 74 && owner->rect.y <= INT_MAX - height;
}

/* ENTROPY_PLOT has an internal selected sample, rather than the generic
 * checkbox/progress/list value API. Keep redraws silent and transactional. */
static xxwidgets_status form_plot_select(form_modal *modal, int value)
{
    xxwidgets_widget *plot = modal->plot;
    if (!plot || value < -1 || (value >= 0 && (size_t)value >= plot->entropy_plot_count)) return XXWIDGETS_INVALID_ARGUMENT;
    int previous = plot->value;
    plot->value = value;
    ++plot->app->syncing;
    xxwidgets_status status = plot->app->ops->sync(plot);
    --plot->app->syncing;
    if (status != XXWIDGETS_OK) {
        plot->value = previous;
        ++plot->app->syncing;
        (void)plot->app->ops->sync(plot);
        --plot->app->syncing;
    }
    return status;
}

static void form_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    form_modal *modal = (form_modal *)user;
    (void)app;
    if (event->widget == modal->window && event->type == XXWIDGETS_EVENT_CLOSE) modal->done = 1;
    else if (event->widget == modal->filter && event->type == XXWIDGETS_EVENT_CHANGE) modal->filter_changed = 1;
    else if (event->widget == modal->filter && event->type == XXWIDGETS_EVENT_ACTIVATE) modal->pending = 1;
    else if (event->widget == modal->list && event->type == XXWIDGETS_EVENT_ACTIVATE) modal->pending = 1;
    else if (modal->plot && modal->plot->kind == XXWIDGETS_CANVAS && event->type == XXWIDGETS_EVENT_SELECT &&
             (event->widget == modal->plot || event->widget == modal->list)) {
        if (event->widget == modal->plot) {
            size_t region = SIZE_MAX;
            for (size_t i = 0; i < modal->canvas_region_count; ++i) {
                const xxwidgets_canvas_region *r = modal->canvas_regions + i;
                if ((unsigned)event->x >= r->x && (unsigned)event->x - r->x < r->width && (unsigned)event->y >= r->y && (unsigned)event->y - r->y < r->height) {
                    region = i;
                    break;
                }
            }
            if (region != SIZE_MAX) xxwidgets_widget_set_value(modal->list, (int)region);
            char text[128];
            snprintf(text, sizeof(text), "Pixel %d,%d | index %d | Enter selects; Tab changes focus", event->x, event->y, event->value);
            xxwidgets_widget_set_text(modal->canvas_status, text);
        } else if (event->value >= 0 && (size_t)event->value < modal->canvas_region_count) {
            const xxwidgets_canvas_region *r = modal->canvas_regions + event->value;
            xxwidgets_canvas_select(modal->plot, r->x + r->width / 2, r->y + r->height / 2);
            xxwidgets_widget_set_text(modal->canvas_status, r->label);
        }
    } else if (modal->plot && modal->plot->kind == XXWIDGETS_CANVAS && event->widget == modal->plot && event->type == XXWIDGETS_EVENT_ACTIVATE) modal->pending = 1;
    else if (modal->plot && event->type == XXWIDGETS_EVENT_SELECT) {
        xxwidgets_status status = XXWIDGETS_OK;
        if (event->widget == modal->plot) status = xxwidgets_widget_set_value(modal->list, event->value);
        if (status == XXWIDGETS_OK && (event->widget == modal->plot || event->widget == modal->list)) status = form_plot_select(modal, event->value);
        if (status != XXWIDGETS_OK) {
            modal->failure = status;
            modal->done = 1;
        }
    } else if (event->type == XXWIDGETS_EVENT_CLICK) {
        if (event->widget == modal->ok) modal->pending = 1;
        else if (event->widget == modal->cancel) modal->done = 1;
        else if (event->widget == modal->hex_choose) modal->pending = 2;
        else if (event->widget == modal->hex_default) modal->pending = 3;
    }
}

static int form_width(const xxwidgets_widget *owner)
{
    if (owner->app->backend != XXWIDGETS_BACKEND_TUI || owner->rect.width >= 74) return 74;
    return owner->rect.width < 40 ? 40 : owner->rect.width;
}

static xxwidgets_status modal_begin(form_modal *modal, xxwidgets_widget *owner, const char *title, int width, int height)
{
    xxwidgets_widget *widget;
    xxwidgets_app *app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || (app->modal_window && app->modal_window != owner) || app->quit) return XXWIDGETS_BUSY;
    modal->app = app;
    modal->previous_modal = app->modal_window;
    modal->owner = owner;
    modal->enabled = owner->enabled;
    modal->previous_event = app->on_event;
    modal->previous_user = app->user_data;
    modal->previous_default = app->modal_default;
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->parent == owner && xxwidgets_focusable(widget) && (!modal->focus || xxwidgets_widget_has_focus(widget) == 1)) modal->focus = widget;
    app->on_event = form_event;
    app->user_data = modal;
    xxwidgets_status status = xxwidgets_modal_create_window(owner, title, width, height, &modal->window);
    if (status != XXWIDGETS_OK) return status;
    app->modal_window = modal->window;
    return XXWIDGETS_OK;
}

static xxwidgets_status modal_show(form_modal *modal, xxwidgets_widget *focus)
{
    xxwidgets_status status;
    modal->app->modal_default = modal->ok ? modal->ok : modal->cancel;
    status = xxwidgets_widget_set_enabled(modal->owner, 0);
    if (status != XXWIDGETS_OK) return status;
    modal->disabled = 1;
    status = xxwidgets_window_set_modality(modal->window, modal->owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) return status;
    modal->attached = 1;
    return xxwidgets_modal_present(modal->window, focus);
}

static xxwidgets_status modal_finish(form_modal *modal, xxwidgets_status status)
{
    xxwidgets_status cleanup;
    if (!modal->app) return status;
    if (modal->disabled) {
        cleanup = xxwidgets_widget_set_enabled(modal->owner, modal->enabled);
        if (cleanup != XXWIDGETS_OK) {
            modal->owner->enabled = modal->enabled;
            ++modal->app->syncing;
            modal->app->ops->sync(modal->owner);
            --modal->app->syncing;
        }
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal->attached) {
        cleanup = xxwidgets_window_set_modality(modal->window, NULL, XXWIDGETS_MODELESS);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal->window) {
        cleanup = xxwidgets_widget_destroy(modal->window);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    modal->app->modal_window = modal->previous_modal;
    modal->app->modal_default = modal->previous_default;
    modal->app->on_event = modal->previous_event;
    modal->app->user_data = modal->previous_user;
    if (modal->focus) xxwidgets_widget_focus(modal->focus);
    return status;
}

xxwidgets_status xxwidgets_hex_options_dialog(xxwidgets_widget *owner, const char *title, xxwidgets_hex_options *options, int show_editable, int *accepted)
{
    form_modal modal = {0};
    xxwidgets_hex_options_widget *form = NULL;
    xxwidgets_widget *error = NULL;
    xxwidgets_hex_options result;
    xxwidgets_status status;
    int commit = 0;
    if (accepted) *accepted = 0;
    if (!accepted || !options || !owner_valid(owner, title, 12) || (show_editable != 0 && show_editable != 1) ||
        (options->bytes_per_row != 8 && options->bytes_per_row != 16 && options->bytes_per_row != 24 && options->bytes_per_row != 32 && options->bytes_per_row != 48 &&
         options->bytes_per_row != 64) ||
        (options->editable != 0 && options->editable != 1) || (options->bold_nonzero != 0 && options->bold_nonzero != 1) || !xxwidgets_font_valid(&options->font))
        return XXWIDGETS_INVALID_ARGUMENT;
    status = modal_begin(&modal, owner, title, 74, 12);
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_hex_options_widget_create(modal.window, (xxwidgets_rect){2, 1, 70, 5}, &form);
    if (status == XXWIDGETS_OK) status = xxwidgets_hex_options_widget_set(form, options);
    if (status == XXWIDGETS_OK && !show_editable) status = xxwidgets_widget_set_visible(xxwidgets_hex_options_widget_control(form, XXWIDGETS_HEX_OPTIONS_EDITABLE), 0);
    if (status == XXWIDGETS_OK && xxwidgets_app_backend(modal.app) == XXWIDGETS_BACKEND_TUI) {
        xxwidgets_widget *hint = NULL;
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, XXW_TR(modal.app, "TUI uses the terminal font; this preference is saved for GUI."),
                                         (xxwidgets_rect){2, 6, 70, 1}, &hint);
    }
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Choose"), (xxwidgets_rect){17, 7, 12, 1}, &modal.hex_choose);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Default"), (xxwidgets_rect){31, 7, 12, 1}, &modal.hex_default);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, "", (xxwidgets_rect){2, 8, 70, 1}, &error);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "OK"), (xxwidgets_rect){48, 10, 10, 1}, &modal.ok);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Cancel"), (xxwidgets_rect){60, 10, 12, 1}, &modal.cancel);
    if (status != XXWIDGETS_OK) goto finish;
    status = modal_show(&modal, xxwidgets_hex_options_widget_control(form, XXWIDGETS_HEX_OPTIONS_BYTES_PER_ROW));
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) {
        status = xxwidgets_app_poll(modal.app, 30);
        if (status != XXWIDGETS_OK || modal.done || modal.app->quit || !modal.pending) continue;
        int pending = modal.pending;
        modal.pending = 0;
        if (pending == 3) {
            status = xxwidgets_widget_set_text(xxwidgets_hex_options_widget_control(form, XXWIDGETS_HEX_OPTIONS_FONT_FAMILY), "monospace");
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(xxwidgets_hex_options_widget_control(form, XXWIDGETS_HEX_OPTIONS_FONT_SIZE), "0");
            if (status == XXWIDGETS_OK) status = xxwidgets_hex_options_widget_get(form, &result);
            if (status == XXWIDGETS_OK) {
                result.font.bold = result.font.italic = 0;
                status = xxwidgets_hex_options_widget_set(form, &result);
            }
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(error, XXW_TR(modal.app, "Monospace font, automatic size."));
            continue;
        }
        status = xxwidgets_hex_options_widget_get(form, &result);
        if (status == XXWIDGETS_INVALID_ARGUMENT || status == XXWIDGETS_BUFFER_TOO_SMALL) {
            status = xxwidgets_widget_set_text(error, XXW_TR(modal.app, "Font family: up to 127 UTF-8 bytes. Size: 4..96, or 0 for automatic."));
            continue;
        }
        if (status != XXWIDGETS_OK) continue;
        if (pending == 2) {
            int chosen = 0;
            status = xxwidgets_font_choose_dialog(modal.window, XXWIDGETS_FONT_HEX_VIEWS, &result.font, &chosen);
            if (status == XXWIDGETS_UNAVAILABLE) {
                status = xxwidgets_widget_set_text(error, XXW_TR(modal.app, "Edit the font family and point size above; 0 selects automatic size."));
                if (status == XXWIDGETS_OK) status = xxwidgets_widget_focus(xxwidgets_hex_options_widget_control(form, XXWIDGETS_HEX_OPTIONS_FONT_FAMILY));
            } else if (status == XXWIDGETS_OK && chosen) {
                status = xxwidgets_hex_options_widget_set(form, &result);
                if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(error, "");
            }
        } else {
            commit = 1;
            modal.done = 1;
        }
    }
    if (modal.app->quit) commit = 0;
finish:
    if (form) {
        xxwidgets_status cleanup = xxwidgets_hex_options_widget_destroy(form);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    status = modal_finish(&modal, status);
    if (status == XXWIDGETS_OK && commit) {
        if (!show_editable) result.editable = options->editable;
        *options = result;
        *accepted = 1;
    }
    return status;
}

static int fields_valid(const xxwidgets_form_field *fields, size_t count)
{
    size_t i, j;
    if ((!fields && count) || count > XXWIDGETS_FORM_MAX_FIELDS) return 0;
    for (i = 0; i < count; ++i) {
        const xxwidgets_form_field *field = &fields[i];
        if (!field->label || !xxwidgets_valid_utf8(field->label) || (field->checkbox != 0 && field->checkbox != 1)) return 0;
        if (field->checkbox) {
            if (field->checked != 0 && field->checked != 1) return 0;
        } else {
            uintptr_t begin = (uintptr_t)field->value;
            if (!field->value || !field->capacity || field->capacity > XXWIDGETS_FORM_MAX_CAPACITY || begin > UINTPTR_MAX - field->capacity ||
                !memchr(field->value, 0, field->capacity) || !xxwidgets_valid_utf8(field->value))
                return 0;
            for (j = 0; j < i; ++j) {
                uintptr_t other;
                if (fields[j].checkbox) continue;
                other = (uintptr_t)fields[j].value;
                if (begin < other + fields[j].capacity && other < begin + field->capacity) return 0;
            }
        }
    }
    return 1;
}

xxwidgets_status xxwidgets_form_dialog(xxwidgets_widget *owner, const char *title, xxwidgets_form_field *fields, size_t count, int *accepted)
{
    form_modal modal = {0};
    xxwidgets_widget *controls[XXWIDGETS_FORM_MAX_FIELDS] = {0}, *error = NULL;
    char *results[XXWIDGETS_FORM_MAX_FIELDS] = {0};
    int checked[XXWIDGETS_FORM_MAX_FIELDS] = {0};
    xxwidgets_status status = XXWIDGETS_OK;
    size_t i;
    int commit = 0, height;
    if (accepted) *accepted = 0;
    if (!accepted || !fields_valid(fields, count)) return XXWIDGETS_INVALID_ARGUMENT;
    height = (int)count + 7;
    if (!owner_valid(owner, title, height)) return XXWIDGETS_INVALID_ARGUMENT;
    int width = form_width(owner);
    status = modal_begin(&modal, owner, title, width, height);
    if (status != XXWIDGETS_OK) goto finish;
    for (i = 0; i < count; ++i) {
        const xxwidgets_form_field *field = &fields[i];
        int row = 1 + (int)i;
        if (field->checkbox) {
            status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_CHECKBOX, field->label, (xxwidgets_rect){2, row, width - 4, 1}, &controls[i]);
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(controls[i], field->checked);
        } else {
            xxwidgets_widget *label;
            results[i] = (char *)malloc(field->capacity);
            if (!results[i]) {
                status = XXWIDGETS_OUT_OF_MEMORY;
                goto finish;
            }
            status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, field->label, (xxwidgets_rect){2, row, 22, 1}, &label);
            if (status == XXWIDGETS_OK)
                status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_EDIT, field->value, (xxwidgets_rect){25, row, width - 27, 1}, &controls[i]);
        }
        if (status != XXWIDGETS_OK) goto finish;
    }
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, "", (xxwidgets_rect){2, (int)count + 2, width - 4, 1}, &error);
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "OK"), (xxwidgets_rect){width - 26, (int)count + 4, 10, 1}, &modal.ok);
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Cancel"), (xxwidgets_rect){width - 14, (int)count + 4, 12, 1}, &modal.cancel);
    if (status != XXWIDGETS_OK) goto finish;
    status = modal_show(&modal, count ? controls[0] : modal.ok);
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) {
        status = xxwidgets_app_poll(modal.app, 30);
        if (status != XXWIDGETS_OK || modal.done || modal.app->quit || !modal.pending) continue;
        modal.pending = 0;
        for (i = 0; i < count; ++i) {
            status =
                fields[i].checkbox ? xxwidgets_widget_get_value(controls[i], &checked[i]) : xxwidgets_widget_get_text(controls[i], results[i], fields[i].capacity, NULL);
            if (status != XXWIDGETS_OK) break;
        }
        if (status == XXWIDGETS_BUFFER_TOO_SMALL)
            status = xxwidgets_widget_set_text(error, XXW_TR(modal.app, "One of the values is too long. Shorten it and choose OK."));
        else if (status == XXWIDGETS_OK) {
            commit = 1;
            modal.done = 1;
        }
    }
    if (modal.app->quit) commit = 0;
finish:
    status = modal_finish(&modal, status);
    if (status == XXWIDGETS_OK && commit) {
        for (i = 0; i < count; ++i) {
            if (fields[i].checkbox) fields[i].checked = checked[i];
            else memcpy(fields[i].value, results[i], strlen(results[i]) + 1);
        }
        *accepted = 1;
    }
    for (i = 0; i < count; ++i) free(results[i]);
    return status;
}

xxwidgets_status xxwidgets_choice_dialog(xxwidgets_widget *owner, const char *title, const char *const *items, size_t count, size_t *selection, int *accepted)
{
    form_modal modal = {0};
    xxwidgets_tree_node *nodes = NULL;
    xxwidgets_widget *error = NULL;
    xxwidgets_status status;
    size_t i, selected = SIZE_MAX;
    int commit = 0;
    if (accepted) *accepted = 0;
    if (!owner_valid(owner, title, 22) || !selection || !accepted || (!items && count) || count > INT_MAX || count > SIZE_MAX / sizeof(*nodes) ||
        (count && *selection != SIZE_MAX && *selection >= count))
        return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < count; ++i)
        if (!items[i] || !xxwidgets_valid_utf8(items[i])) return XXWIDGETS_INVALID_ARGUMENT;
    int width = form_width(owner);
    status = modal_begin(&modal, owner, title, width, 22);
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_TREEVIEW, "", (xxwidgets_rect){2, 1, width - 4, 16}, &modal.list);
    if (status != XXWIDGETS_OK) goto finish;
    if (count) {
        nodes = (xxwidgets_tree_node *)calloc(count, sizeof(*nodes));
        if (!nodes) {
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto finish;
        }
        for (i = 0; i < count; ++i) {
            nodes[i].parent = SIZE_MAX;
            nodes[i].text = items[i];
        }
        status = xxwidgets_treeview_set_nodes(modal.list, nodes, count);
        if (status != XXWIDGETS_OK) goto finish;
        status = xxwidgets_widget_set_value(modal.list, *selection == SIZE_MAX ? -1 : (int)*selection);
        if (status != XXWIDGETS_OK) goto finish;
    }
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, count ? "" : XXW_TR(modal.app, "No items."), (xxwidgets_rect){2, 18, width - 4, 1}, &error);
    if (status != XXWIDGETS_OK) goto finish;
    if (count) {
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "OK"), (xxwidgets_rect){width - 26, 20, 10, 1}, &modal.ok);
        if (status != XXWIDGETS_OK) goto finish;
    }
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, count ? XXW_TR(modal.app, "Cancel") : XXW_TR(modal.app, "Close"),
                                     (xxwidgets_rect){width - 14, 20, 12, 1}, &modal.cancel);
    if (status != XXWIDGETS_OK) goto finish;
    status = modal_show(&modal, count ? modal.list : modal.cancel);
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) {
        xxwidgets_tree_node node;
        status = xxwidgets_app_poll(modal.app, 30);
        if (status != XXWIDGETS_OK || modal.done || modal.app->quit || !modal.pending) continue;
        modal.pending = 0;
        status = xxwidgets_treeview_get_selection(modal.list, &selected, &node);
        if (status == XXWIDGETS_OK && selected >= count) status = xxwidgets_widget_set_text(error, XXW_TR(modal.app, "Select an item, then choose OK."));
        else if (status == XXWIDGETS_OK) {
            commit = 1;
            modal.done = 1;
        }
    }
    if (modal.app->quit) commit = 0;
finish:
    free(nodes);
    status = modal_finish(&modal, status);
    if (status == XXWIDGETS_OK && commit) {
        *selection = selected;
        *accepted = 1;
    }
    return status;
}

xxwidgets_status xxwidgets_archivebrowser_dialog(xxwidgets_widget *owner, const char *title, const char *archive, const xxwidgets_archive_browser_entry *entries,
                                                 size_t count)
{
    form_modal modal = {0};
    xxwidgets_status status;
    int width;
    if (!owner_valid(owner, title, 22) || !archive || (!entries && count)) return XXWIDGETS_INVALID_ARGUMENT;
    width = form_width(owner);
    status = modal_begin(&modal, owner, title, width, 22);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_ARCHIVEBROWSER, "", (xxwidgets_rect){2, 1, width - 4, 17}, &modal.list);
    if (status == XXWIDGETS_OK) status = xxwidgets_archivebrowser_set_archive(modal.list, archive);
    if (status == XXWIDGETS_OK) status = xxwidgets_archivebrowser_set_entries(modal.list, entries, count);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Close"), (xxwidgets_rect){width - 14, 20, 12, 1}, &modal.cancel);
    if (status == XXWIDGETS_OK) status = modal_show(&modal, modal.list);
    /* Let Enter reach the focused browser instead of clicking Close. */
    if (status == XXWIDGETS_OK) modal.app->modal_default = NULL;
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) status = xxwidgets_app_poll(modal.app, 30);
    return modal_finish(&modal, status);
}

xxwidgets_status xxwidgets_archive_details_dialog(xxwidgets_widget *owner, const char *title, const xxwidgets_tree_node *nodes, size_t count,
                                                  xxwidgets_archive_details_fn fill, void *user)
{
    form_modal modal = {0};
    xxwidgets_widget *label, *inspector, *strings;
    xxwidgets_status status;
    const char *columns[2];
    int width, height, split, right, middle, current = 0;
    if (!owner_valid(owner, title, 30) || owner->rect.x > INT_MAX - 108 || !nodes || !count || !fill) return XXWIDGETS_INVALID_ARGUMENT;
    width = owner->app->backend == XXWIDGETS_BACKEND_TUI ? form_width(owner) : 108;
    height = owner->app->backend == XXWIDGETS_BACKEND_TUI ? 22 : 30;
    split = width / 3;
    right = width - split - 2;
    middle = height / 2;
    columns[0] = XXW_TR(owner->app, "Field");
    columns[1] = XXW_TR(owner->app, "Value");
    status = modal_begin(&modal, owner, title, width, height);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_TREEVIEW, "", (xxwidgets_rect){2, 1, split - 3, height - 5}, &modal.list);
    if (status == XXWIDGETS_OK) status = xxwidgets_treeview_set_nodes(modal.list, nodes, count);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, XXW_TR(modal.app, "Inspector"), (xxwidgets_rect){split, 1, right, 1}, &label);
    if (status == XXWIDGETS_OK) status = xxwidgets_table_create(modal.window, (xxwidgets_rect){split, 2, right, middle - 3}, columns, 2, &inspector);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, XXW_TR(modal.app, "Strings"), (xxwidgets_rect){split, middle, right, 1}, &label);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_CODEVIEW, "", (xxwidgets_rect){split, middle + 1, right, height - middle - 5}, &strings);
    if (status == XXWIDGETS_OK) status = xxwidgets_codeview_set_line_numbers(strings, 0);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Close"),
                                         (xxwidgets_rect){width - 14, height - 3, 12, 2}, &modal.cancel);
    if (status == XXWIDGETS_OK) status = fill(user, 0, inspector, strings);
    if (status == XXWIDGETS_OK) status = modal_show(&modal, modal.list);
    if (status == XXWIDGETS_OK) modal.app->modal_default = NULL;
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) {
        int selected;
        status = xxwidgets_app_poll(modal.app, 30);
        if (status != XXWIDGETS_OK || modal.done || modal.app->quit) break;
        status = xxwidgets_widget_get_value(modal.list, &selected);
        if (status == XXWIDGETS_OK && selected >= 0 && selected != current && (size_t)selected < count) {
            current = selected;
            status = fill(user, (size_t)current, inspector, strings);
        }
    }
    return modal_finish(&modal, status);
}

xxwidgets_status xxwidgets_structure_dialog(xxwidgets_widget *owner, const char *title, const xxwidgets_data_struct_field *fields, size_t count, size_t *selection,
                                            int *accepted)
{
    form_modal modal = {0};
    xxwidgets_status status;
    size_t selected = SIZE_MAX;
    int commit = 0;
    if (accepted) *accepted = 0;
    if (!owner_valid(owner, title, 22) || !selection || !accepted || (!fields && count) || count > 4096 || (count && *selection != SIZE_MAX && *selection >= count))
        return XXWIDGETS_INVALID_ARGUMENT;
    status = modal_begin(&modal, owner, title, 74, 22);
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_DATA_STRUCT_TABLE, "", (xxwidgets_rect){2, 1, 70, 17}, &modal.list);
    if (status == XXWIDGETS_OK) status = xxwidgets_data_struct_table_set_fields(modal.list, fields, count);
    if (status == XXWIDGETS_OK && count) status = xxwidgets_widget_set_value(modal.list, *selection == SIZE_MAX ? 0 : (int)*selection);
    if (status == XXWIDGETS_OK && count)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Select bytes"), (xxwidgets_rect){43, 20, 15, 1}, &modal.ok);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, count ? XXW_TR(modal.app, "Cancel") : XXW_TR(modal.app, "Close"),
                                         (xxwidgets_rect){60, 20, 12, 1}, &modal.cancel);
    if (status == XXWIDGETS_OK) status = modal_show(&modal, count ? modal.list : modal.cancel);
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) {
        xxwidgets_data_struct_field field;
        status = xxwidgets_app_poll(modal.app, 30);
        if (status != XXWIDGETS_OK || modal.done || modal.app->quit || !modal.pending) continue;
        modal.pending = 0;
        status = xxwidgets_data_struct_table_get_selection(modal.list, &selected, &field);
        if (status == XXWIDGETS_OK && selected < count) {
            commit = 1;
            modal.done = 1;
        }
    }
    if (modal.app->quit) commit = 0;
finish:
    status = modal_finish(&modal, status);
    if (status == XXWIDGETS_OK && commit) {
        *selection = selected;
        *accepted = 1;
    }
    return status;
}

xxwidgets_status xxwidgets_entropy_samples_dialog(xxwidgets_widget *owner, const char *title, const xxwidgets_entropy_sample *samples, size_t count, uint64_t base,
                                                  uint64_t size, size_t *selection, int *accepted)
{
    form_modal modal = {0};
    xxwidgets_status status;
    xxwidgets_tree_node *nodes = NULL;
    char(*labels)[128] = NULL;
    size_t selected = SIZE_MAX;
    int commit = 0;
    if (accepted) *accepted = 0;
    if (!owner_valid(owner, title, 22) || !selection || !accepted || (!samples && count) || count > 4096 || (count && *selection != SIZE_MAX && *selection >= count))
        return XXWIDGETS_INVALID_ARGUMENT;
    status = modal_begin(&modal, owner, title, 74, 22);
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_ENTROPY_PLOT, "", (xxwidgets_rect){2, 0, 70, 11}, &modal.plot);
    if (status == XXWIDGETS_OK) status = xxwidgets_entropy_plot_set_samples(modal.plot, samples, count, base, size);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_TREEVIEW, "", (xxwidgets_rect){2, 12, 70, 6}, &modal.list);
    if (status != XXWIDGETS_OK) goto finish;
    if (count) {
        labels = calloc(count, sizeof(*labels));
        nodes = calloc(count, sizeof(*nodes));
        if (!labels || !nodes) {
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto finish;
        }
        for (size_t i = 0; i < count; ++i) {
            snprintf(labels[i], sizeof(labels[i]), "0x%" PRIX64 " | %" PRIu64 " bytes | %.5f bits/byte%s", samples[i].offset, samples[i].size, samples[i].entropy,
                     samples[i].entropy >= 6.5 ? " | packed" : "");
            nodes[i].parent = SIZE_MAX;
            nodes[i].text = labels[i];
        }
        status = xxwidgets_treeview_set_nodes(modal.list, nodes, count);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(modal.list, *selection == SIZE_MAX ? 0 : (int)*selection);
        if (status == XXWIDGETS_OK) status = form_plot_select(&modal, *selection == SIZE_MAX ? 0 : (int)*selection);
        if (status == XXWIDGETS_OK)
            status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Select block"), (xxwidgets_rect){43, 20, 15, 1}, &modal.ok);
    }
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, count ? XXW_TR(modal.app, "Cancel") : XXW_TR(modal.app, "Close"),
                                         (xxwidgets_rect){60, 20, 12, 1}, &modal.cancel);
    if (status == XXWIDGETS_OK) status = modal_show(&modal, count ? modal.list : modal.cancel);
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) {
        xxwidgets_tree_node node;
        status = xxwidgets_app_poll(modal.app, 30);
        if (status != XXWIDGETS_OK || modal.done || modal.app->quit || !modal.pending) continue;
        modal.pending = 0;
        status = xxwidgets_treeview_get_selection(modal.list, &selected, &node);
        if (status == XXWIDGETS_OK && selected < count) {
            commit = 1;
            modal.done = 1;
        }
    }
    if (modal.app->quit) commit = 0;
finish:
    free(labels);
    free(nodes);
    if (status == XXWIDGETS_OK && modal.failure != XXWIDGETS_OK) status = modal.failure;
    status = modal_finish(&modal, status);
    if (status == XXWIDGETS_OK && commit) {
        *selection = selected;
        *accepted = 1;
    }
    return status;
}

/* Prefer a typed command name over incidental matches in keywords.
 * Keep ordinary data lists in their original order. */
static int command_label_rank(const char *label, const char *filter)
{
    filter += strspn(filter, " \t");
    if (!*filter) return 0;
    while (*filter) {
        if (*filter == ' ' || *filter == '\t') {
            filter += strspn(filter, " \t");
            if (!*filter) break;
            size_t gap = strspn(label, " \t");
            if (!gap) return 0;
            label += gap;
            continue;
        }
        unsigned char a = (unsigned char)*label++, b = (unsigned char)*filter++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return *label ? 1 : 2;
}

static xxwidgets_status searchable_dialog(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *items, size_t count, int *action, int *accepted,
                                            int commands, xxwidgets_search_state *state, xxwidgets_list_match_fn match, void *user)
{
    form_modal modal = {0};
    xxwidgets_status status;
    xxwidgets_tree_node *nodes = NULL;
    xxwidgets_widget *summary = NULL;
    char(*labels)[512] = NULL;
    size_t *mapping = NULL, visible = 0;
    char filter[sizeof(state->filter)] = "";
    size_t selected_index = 0;
    int restore = state != NULL;
    int selected_action = 0, commit = 0;
    if (accepted) *accepted = 0;
    if (!accepted || !action || (!items && count) || count > 4096 || !owner_valid(owner, title, 22)) return XXWIDGETS_INVALID_ARGUMENT;
    if (state && (!memchr(state->filter, 0, sizeof(state->filter)) || !xxwidgets_valid_utf8(state->filter))) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; ++i)
        if (!items[i].label || !xxwidgets_valid_utf8(items[i].label) || (items[i].detail && !xxwidgets_valid_utf8(items[i].detail)) ||
            (items[i].shortcut && !xxwidgets_valid_utf8(items[i].shortcut)))
            return XXWIDGETS_INVALID_ARGUMENT;
    nodes = calloc(count ? count : 1, sizeof(*nodes));
    labels = calloc(count ? count : 1, sizeof(*labels));
    mapping = calloc(count ? count : 1, sizeof(*mapping));
    if (!nodes || !labels || !mapping) {
        status = XXWIDGETS_OUT_OF_MEMORY;
        goto finish;
    }
    int width = form_width(owner);
    status = modal_begin(&modal, owner, title, width, 22);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_EDIT, state ? state->filter : "", (xxwidgets_rect){2, 1, width - 4, 1}, &modal.filter);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_TREEVIEW, "", (xxwidgets_rect){2, 3, width - 4, 15}, &modal.list);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, commands ? XXW_TR(modal.app, "Run") : XXW_TR(modal.app, "OK"), (xxwidgets_rect){width - 26, 20, 10, 1}, &modal.ok);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Cancel"), (xxwidgets_rect){width - 14, 20, 12, 1}, &modal.cancel);
    if (status == XXWIDGETS_OK && modal.app->backend == XXWIDGETS_BACKEND_TUI)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, "", (xxwidgets_rect){2, 18, width - 4, 1}, &summary);
    if (status == XXWIDGETS_OK) status = modal_show(&modal, modal.filter);
    modal.filter_changed = 1;
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) {
        if (modal.filter_changed) {
            int initial = 0;
            modal.filter_changed = 0;
            status = xxwidgets_widget_get_text(modal.filter, filter, sizeof(filter), NULL);
            /* A prefix may match an unrelated action. Never commit a truncated query. */
            int too_long = status == XXWIDGETS_BUFFER_TOO_SMALL;
            if (too_long) status = XXWIDGETS_OK;
            if (status != XXWIDGETS_OK) break;
            visible = 0;
            size_t best = 0;
            int priority = 0;
            for (size_t i = 0; !too_long && i < count; ++i) {
                int include = match ? match(&items[i], filter, user) : xxwidgets_command_matches(&items[i], filter);
                if (!include) continue;
                if (commands && *filter) {
                    int rank = command_label_rank(items[i].label, filter);
                    if (rank > priority) {
                        best = visible;
                        priority = rank;
                    }
                }
                mapping[visible++] = i;
            }
            if (best) {
                size_t first = mapping[best];
                memmove(mapping + 1, mapping, best * sizeof(*mapping));
                mapping[0] = first;
            }
            for (size_t row = 0; row < visible; ++row) {
                size_t i = mapping[row];
                nodes[row].parent = SIZE_MAX;
                nodes[row].text = items[i].label;
                if (items[i].shortcut && *items[i].shortcut) {
                    snprintf(labels[row], sizeof(labels[row]), "%s  |  %s", items[i].label, items[i].shortcut);
                    nodes[row].text = labels[row];
                }
                if (restore && i == state->index) initial = (int)row;
            }
            restore = 0;
            status = xxwidgets_treeview_set_nodes(modal.list, nodes, visible);
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(modal.list, visible ? initial : -1);
            if (status == XXWIDGETS_OK && summary) {
                char text[256];
                if (visible) snprintf(text, sizeof(text), "%zu / %zu", visible, count);
                else snprintf(text, sizeof(text), "0 / %zu  |  %s", count, too_long ? XXW_TR(modal.app, "Filter too long") : XXW_TR(modal.app, "No matches"));
                status = xxwidgets_widget_set_text(summary, text);
            }
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(modal.ok, visible != 0);
            if (status != XXWIDGETS_OK) break;
        }
        /* After rebuilding for a queued Enter, commit before reading any
         * text intended for the next dialog. */
        if (!modal.pending) status = xxwidgets_app_poll(modal.app, 30);
        /* A terminal/native poll may deliver an entire filter plus Enter.
         * Rebuild the filtered mapping before accepting that queued Run. */
        if (status == XXWIDGETS_OK && modal.filter_changed && !modal.done && !modal.app->quit) continue;
        if (status == XXWIDGETS_OK && modal.pending && !modal.done && !modal.app->quit) {
            int value = -1;
            modal.pending = 0;
            status = xxwidgets_widget_get_value(modal.list, &value);
            if (status == XXWIDGETS_OK && value >= 0 && (size_t)value < visible) {
                selected_index = mapping[value];
                selected_action = items[selected_index].action;
                commit = 1;
                modal.done = 1;
            }
        }
    }
finish:
    status = modal_finish(&modal, status);
    free(nodes);
    free(labels);
    free(mapping);
    if (status == XXWIDGETS_OK && commit) {
        if (state) {
            strcpy(state->filter, filter);
            state->index = selected_index;
        }
        *action = selected_action;
        *accepted = 1;
    }
    return status;
}

xxwidgets_status xxwidgets_command_palette(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *items, size_t count, int *action, int *accepted)
{
    return searchable_dialog(owner, title, items, count, action, accepted, 1, NULL, NULL, NULL);
}

xxwidgets_status xxwidgets_searchable_list(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *items, size_t count, int *action, int *accepted)
{
    return searchable_dialog(owner, title, items, count, action, accepted, 0, NULL, NULL, NULL);
}

xxwidgets_status xxwidgets_searchable_list_ex(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *items, size_t count,
                                                int *action, int *accepted, xxwidgets_search_state *state)
{
    return searchable_dialog(owner, title, items, count, action, accepted, 0, state, NULL, NULL);
}

xxwidgets_status xxwidgets_searchable_list_filtered(xxwidgets_widget *owner, const char *title, const xxwidgets_command_item *items,
                                                     size_t count, int *action, int *accepted, xxwidgets_search_state *state,
                                                     xxwidgets_list_match_fn match, void *user)
{
    return searchable_dialog(owner, title, items, count, action, accepted, 0, state, match, user);
}

xxwidgets_status xxwidgets_canvas_dialog(xxwidgets_widget *owner, const char *title, const uint32_t *pixels, unsigned width, unsigned height,
                                         const xxwidgets_canvas_label *labels, size_t label_count, const xxwidgets_canvas_region *regions, size_t count,
                                         size_t *selection, int *accepted)
{
    form_modal modal = {0};
    xxwidgets_status status;
    int commit = 0;
    size_t selected = SIZE_MAX;
    xxwidgets_tree_node *nodes = NULL;
    if (accepted) *accepted = 0;
    if (!owner_valid(owner, title, 22) || !selection || !accepted || !width || !height || width > 4096 || height > 4096 || !pixels || count > 4096 ||
        (count && !regions) || (*selection != SIZE_MAX && *selection >= (count ? count : (size_t)width * height)))
        return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; ++i) {
        const xxwidgets_canvas_region *r = regions + i;
        if (!r->label || !xxwidgets_valid_utf8(r->label) || !r->width || !r->height || r->x >= width || r->y >= height || r->width > width - r->x ||
            r->height > height - r->y)
            return XXWIDGETS_INVALID_ARGUMENT;
    }
    status = modal_begin(&modal, owner, title, 74, 22);
    if (status != XXWIDGETS_OK) goto finish;
    modal.canvas_regions = regions;
    modal.canvas_region_count = count;
    status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_CANVAS, "", (xxwidgets_rect){2, 1, count ? 47 : 70, 17}, &modal.plot);
    if (status == XXWIDGETS_OK) status = xxwidgets_canvas_set_pixels(modal.plot, width, height, pixels);
    if (status == XXWIDGETS_OK) status = xxwidgets_canvas_set_labels(modal.plot, labels, label_count);
    if (status != XXWIDGETS_OK) goto finish;
    if (count) {
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_TREEVIEW, "", (xxwidgets_rect){50, 1, 22, 17}, &modal.list);
        if (status != XXWIDGETS_OK) goto finish;
        nodes = calloc(count, sizeof(*nodes));
        if (!nodes) {
            status = XXWIDGETS_OUT_OF_MEMORY;
            goto finish;
        }
        for (size_t i = 0; i < count; ++i) {
            nodes[i].parent = SIZE_MAX;
            nodes[i].text = regions[i].label;
        }
        status = xxwidgets_treeview_set_nodes(modal.list, nodes, count);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(modal.list, *selection == SIZE_MAX ? 0 : (int)*selection);
        size_t initial = *selection == SIZE_MAX ? 0 : *selection;
        const xxwidgets_canvas_region *r = regions + initial;
        if (status == XXWIDGETS_OK) status = xxwidgets_canvas_select(modal.plot, r->x + r->width / 2, r->y + r->height / 2);
    } else {
        size_t initial = *selection == SIZE_MAX ? 0 : *selection;
        status = xxwidgets_canvas_select(modal.plot, (unsigned)(initial % width), (unsigned)(initial / width));
    }
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_LABEL, XXW_TR(modal.app, "Arrow keys move; Enter selects; Tab changes focus"),
                                         (xxwidgets_rect){2, 18, 70, 1}, &modal.canvas_status);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Select bytes"), (xxwidgets_rect){43, 20, 15, 1}, &modal.ok);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(modal.app, modal.window, XXWIDGETS_BUTTON, XXW_TR(modal.app, "Cancel"), (xxwidgets_rect){60, 20, 12, 1}, &modal.cancel);
    if (status == XXWIDGETS_OK) status = modal_show(&modal, count ? modal.list : modal.plot);
    while (status == XXWIDGETS_OK && !modal.done && !modal.app->quit) {
        status = xxwidgets_app_poll(modal.app, 30);
        if (status != XXWIDGETS_OK || modal.done || modal.app->quit || !modal.pending) continue;
        modal.pending = 0;
        if (count) {
            xxwidgets_tree_node node;
            status = xxwidgets_treeview_get_selection(modal.list, &selected, &node);
        } else selected = modal.plot->value < 0 ? SIZE_MAX : (size_t)modal.plot->value;
        if (status == XXWIDGETS_OK && selected < (count ? count : (size_t)width * height)) {
            commit = 1;
            modal.done = 1;
        }
    }
    if (modal.app && modal.app->quit) commit = 0;
finish:
    free(nodes);
    status = modal_finish(&modal, status);
    if (status == XXWIDGETS_OK && commit) {
        *selection = selected;
        *accepted = 1;
    }
    return status;
}

xxwidgets_status xxwidgets_popup_menu(xxwidgets_widget *widget, int x, int y, const char *const *items, size_t count, int *selected)
{
    const char **shown;
    int *index;
    size_t i, n = 0, choice = SIZE_MAX;
    int accepted = 0;
    xxwidgets_widget *owner;
    xxwidgets_status status;
    if (selected) *selected = -1;
    if (!widget || !selected || (!items && count) || count > INT_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < count; ++i)
        if (!items[i] || !xxwidgets_valid_utf8(items[i])) return XXWIDGETS_INVALID_ARGUMENT;
    if (!count) return XXWIDGETS_OK;
    if (widget->app->ops->popup_menu) return widget->app->ops->popup_menu(widget, x, y, items, count, selected);
    for (owner = widget; owner && owner->kind != XXWIDGETS_WINDOW; owner = owner->parent) {
    }
    if (!owner) return XXWIDGETS_INVALID_ARGUMENT;
    shown = (const char **)calloc(count, sizeof(*shown));
    index = (int *)calloc(count, sizeof(*index));
    if (!shown || !index) {
        free(shown);
        free(index);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    for (i = 0; i < count; ++i)
        if (strcmp(items[i], "-") && items[i][0] != '~') {
            shown[n] = items[i];
            index[n++] = (int)i;
        }
    if (n) choice = 0;
    status = n ? xxwidgets_choice_dialog(owner, XXW_TR(widget->app, "Actions"), shown, n, &choice, &accepted) : XXWIDGETS_OK;
    if (status == XXWIDGETS_OK && accepted && choice < n) *selected = index[choice];
    free(shown);
    free(index);
    (void)x;
    (void)y;
    return status;
}
