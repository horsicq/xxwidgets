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
#include "xxwidgets_filter_text.h"
#include "xxwidgets/xxwidgets_shortcuts_dialog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHORTCUTS_MAX_ENTRIES 4096

typedef struct shortcuts_state {
    xxwidgets_widget *window, *filter, *table, *close;
    const xxwidgets_shortcut_entry *entries; /* the read-only dialog's rows */
    size_t count;
    const char **cells; /* 2 * count cell pointers, borrowed from entries or edits */
    /* The editor: a working copy of the caller's list. */
    xxwidgets_shortcut_edit *edits;
    xxwidgets_shortcut_share_fn can_share;
    size_t *rows; /* the entry of each table row */
    size_t row_count;
    xxwidgets_widget *key_label, *key, *clear, *standard, *reset, *ok, *note;
    unsigned int pressed_key, pressed_modifiers; /* taken by the field, applied after the poll */
    int pressed, typed, moved, clear_clicked, standard_clicked, reset_clicked, accepted;
    xxwidgets_status error;
    int done;
} shortcuts_state;

static const char *row_name(const shortcuts_state *state, size_t i)
{
    return state->edits ? state->edits[i].name : state->entries[i].name;
}

static const char *row_key(const shortcuts_state *state, size_t i)
{
    if (state->edits) return state->edits[i].key;
    return state->entries[i].key ? state->entries[i].key : "";
}

/* The rows whose name or key contains the filter text. */
static xxwidgets_status fill_rows(shortcuts_state *state)
{
    const char *needle = state->filter->text ? state->filter->text : "";
    size_t i, rows = 0;
#ifdef XXWIDGETS_FILTER_GLIB
    char *folded = *needle ? fold_filter_text(needle) : NULL;
#else
    const char *folded = NULL;
#endif
    for (i = 0; i < state->count; ++i) {
        const char *name = row_name(state, i), *key = row_key(state, i);
        if (!filter_contains(name, needle, folded) && !filter_contains(key, needle, folded)) continue;
        state->cells[rows * 2] = name;
        state->cells[rows * 2 + 1] = key;
        if (state->rows) state->rows[rows] = i;
        ++rows;
    }
#ifdef XXWIDGETS_FILTER_GLIB
    g_free(folded);
#endif
    state->row_count = rows;
    return xxwidgets_table_set_rows(state->table, state->cells, rows);
}

static xxwidgets_status shortcuts_layout(shortcuts_state *state);

static void shortcuts_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    shortcuts_state *state = (shortcuts_state *)user;
    (void)app;
    if (event->widget == state->window && event->type == XXWIDGETS_EVENT_CLOSE) state->done = 1;
    else if (event->widget == state->window && event->type == XXWIDGETS_EVENT_RESIZE && state->close && state->error == XXWIDGETS_OK)
        state->error = shortcuts_layout(state);
    else if (event->widget == state->close && event->type == XXWIDGETS_EVENT_CLICK) state->done = 1;
    else if (event->widget == state->filter && event->type == XXWIDGETS_EVENT_CHANGE) {
        xxwidgets_status status = fill_rows(state);
        if (status != XXWIDGETS_OK && state->error == XXWIDGETS_OK) state->error = status;
        state->moved = 1;
    } else if (!state->edits) return;
    else if (event->widget == state->table && event->type == XXWIDGETS_EVENT_SELECT) state->moved = 1;
    else if (event->widget == state->key && event->type == XXWIDGETS_EVENT_CHANGE) state->typed = 1;
    else if (event->type == XXWIDGETS_EVENT_CLICK) {
        if (event->widget == state->clear) state->clear_clicked = 1;
        if (event->widget == state->standard) state->standard_clicked = 1;
        if (event->widget == state->reset) state->reset_clicked = 1;
        if (event->widget == state->ok) state->accepted = state->done = 1;
    }
}

/* The field's key hook. Combinations are recorded for editor_step; keys that
 * move through the dialog or end it are left alone. */
static int capture_key(void *user, unsigned int key, unsigned int modifiers)
{
    shortcuts_state *state = (shortcuts_state *)user;
    char text[XXWIDGETS_SHORTCUT_TEXT_MAX];
    int function = key >= XXWIDGETS_KEY_F1 && key < XXWIDGETS_KEY_F1 + 24;
    if (!(modifiers & (XXWIDGETS_MOD_CTRL | XXWIDGETS_MOD_ALT | XXWIDGETS_MOD_META)) && !function) {
        if (key == XXWIDGETS_KEY_TAB || key == XXWIDGETS_KEY_ENTER || key == XXWIDGETS_KEY_ESCAPE) return 0;
        /* A key that types would be lost to the program below: not a shortcut. */
        state->pressed_key = state->pressed_modifiers = 0;
        state->pressed = key == XXWIDGETS_KEY_BACKSPACE || key == XXWIDGETS_KEY_DELETE ? 1 : -1;
        return 1;
    }
    if (xxwidgets_shortcut_format(key, modifiers, text, sizeof(text)) != XXWIDGETS_OK) return 0;
    state->pressed_key = key;
    state->pressed_modifiers = modifiers;
    state->pressed = 1;
    return 1;
}

/* The entry of the selected row, or count. */
static size_t selected_entry(const shortcuts_state *state)
{
    int row = -1;
    if (xxwidgets_widget_get_value(state->table, &row) != XXWIDGETS_OK || row < 0 || (size_t)row >= state->row_count) return state->count;
    return state->rows[row];
}

static size_t find_key(const shortcuts_state *state, size_t entry, const char *key)
{
    size_t i = 0;
    if (!key[0] || entry >= state->count) return state->count;
    for (; i < state->count; ++i)
        if (i != entry && !strcmp(state->edits[i].key, key) &&
            (!state->can_share || !state->can_share(entry, i))) break;
    return i;
}

static xxwidgets_status set_note(shortcuts_state *state, const char *format, const char *key, const char *name)
{
    char *text;
    size_t size = strlen(format) + strlen(key) + strlen(name) + 1;
    xxwidgets_status status;
    text = (char *)malloc(size);
    if (!text) return XXWIDGETS_OUT_OF_MEMORY;
    snprintf(text, size, format, key, name);
    status = xxwidgets_widget_set_text(state->note, text);
    free(text);
    return status;
}

/* Bring the field and the buttons in line with the selected row. */
static xxwidgets_status show_selected(shortcuts_state *state)
{
    size_t entry = selected_entry(state);
    int enabled = entry < state->count;
    xxwidgets_status status = xxwidgets_widget_set_text(state->key, enabled ? state->edits[entry].key : "");
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->key, enabled);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->clear, enabled);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->standard, enabled);
    if (status == XXWIDGETS_OK && !state->ok->enabled) status = xxwidgets_widget_set_enabled(state->ok, 1);
    return status;
}

/* Rebuild the rows, keeping the entry selected while the filter shows it. */
static xxwidgets_status refill(shortcuts_state *state, size_t entry)
{
    size_t row;
    xxwidgets_status status = fill_rows(state);
    for (row = 0; status == XXWIDGETS_OK && row < state->row_count; ++row)
        if (state->rows[row] == entry) {
            status = xxwidgets_widget_set_value(state->table, (int)row);
            break;
        }
    return status == XXWIDGETS_OK ? show_selected(state) : status;
}

/* Give the selected action a key ("" for none) unless another one has it. */
static xxwidgets_status assign(shortcuts_state *state, const char *key)
{
    size_t entry = selected_entry(state), other = find_key(state, entry, key);
    xxwidgets_status status;
    if (entry == state->count) return XXWIDGETS_OK;
    if (other < state->count && other != entry) {
        status = set_note(state, XXW_TR(state->window->app, XXW_N_("%s is already used by \"%s\".")), key, state->edits[other].name);
        return status == XXWIDGETS_OK ? show_selected(state) : status;
    }
    strcpy(state->edits[entry].key, key);
    status = xxwidgets_widget_set_text(state->note, "");
    return status == XXWIDGETS_OK ? refill(state, entry) : status;
}

/* Copy a sequence in its canonical form; 0 when it is not a shortcut. */
static int normalize(const char *text, char *key)
{
    unsigned int code = 0, modifiers = 0;
    key[0] = 0;
    if (!text) return 1;
    return xxwidgets_shortcut_parse(text, &code, &modifiers) == XXWIDGETS_OK &&
           xxwidgets_shortcut_format(code, modifiers, key, XXWIDGETS_SHORTCUT_TEXT_MAX) == XXWIDGETS_OK;
}

static xxwidgets_status shortcut_hint(shortcuts_state *state)
{
#ifdef __APPLE__
    return xxwidgets_widget_set_text(state->note, XXW_TR(state->window->app, XXW_N_("Press Cmd, Ctrl or Option with a key, or a function key.")));
#else
    return xxwidgets_widget_set_text(state->note, XXW_TR(state->window->app, XXW_N_("Press Ctrl, Alt or Meta with a key, or a function key.")));
#endif
}

/* Act on what the last poll recorded; the event handlers only take notes. */
static xxwidgets_status editor_step(shortcuts_state *state)
{
    char key[XXWIDGETS_SHORTCUT_TEXT_MAX];
    xxwidgets_status status = XXWIDGETS_OK;
    if (state->moved) {
        state->moved = 0;
        /* A conflict or input hint belongs to the previous selection. */
        status = xxwidgets_widget_set_text(state->note, "");
        if (status == XXWIDGETS_OK) status = show_selected(state);
    }
    if (status == XXWIDGETS_OK && state->pressed) {
        int taken = state->pressed > 0;
        state->pressed = state->typed = 0;
        if (!taken) status = shortcut_hint(state);
        else if (xxwidgets_shortcut_format(state->pressed_key, state->pressed_modifiers, key, sizeof(key)) == XXWIDGETS_OK) status = assign(state, key);
    }
    if (status == XXWIDGETS_OK && state->typed) {
        /* Pasted, or typed where the backend sends no key events: taken as
         * soon as it reads as a shortcut. */
        size_t entry = selected_entry(state);
        unsigned int code = 0, modifiers = 0;
        const char *text = state->key->text ? state->key->text : "";
        state->typed = 0;
        if (entry < state->count) {
            if (xxwidgets_shortcut_parse(text, &code, &modifiers) != XXWIDGETS_OK ||
                (code && !(modifiers & (XXWIDGETS_MOD_CTRL | XXWIDGETS_MOD_ALT | XXWIDGETS_MOD_META)) &&
                 !(code >= XXWIDGETS_KEY_F1 && code < XXWIDGETS_KEY_F1 + 24)) ||
                xxwidgets_shortcut_format(code, modifiers, key, sizeof(key)) != XXWIDGETS_OK) {
                /* Keep incomplete text editable without accepting the old binding. */
                status = shortcut_hint(state);
                if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->ok, 0);
            } else if (strcmp(key, state->edits[entry].key)) {
                status = assign(state, key);
            } else if (!state->ok->enabled) {
                status = xxwidgets_widget_set_text(state->note, "");
                if (status == XXWIDGETS_OK) status = show_selected(state);
            }
        }
    }
    if (status == XXWIDGETS_OK && state->clear_clicked) status = assign(state, "");
    if (status == XXWIDGETS_OK && state->standard_clicked) {
        size_t entry = selected_entry(state);
        if (entry < state->count && normalize(state->edits[entry].default_key, key)) status = assign(state, key);
    }
    if (status == XXWIDGETS_OK && state->reset_clicked) {
        size_t entry = selected_entry(state), i;
        for (i = 0; i < state->count; ++i) (void)normalize(state->edits[i].default_key, state->edits[i].key);
        status = xxwidgets_widget_set_text(state->note, "");
        if (status == XXWIDGETS_OK) status = refill(state, entry);
    }
    /* A paste and the default action can arrive in the same poll. */
    if (state->accepted && !state->ok->enabled) state->done = state->accepted = 0;
    state->clear_clicked = state->standard_clicked = state->reset_clicked = 0;
    return status;
}

static xxwidgets_status add(shortcuts_state *state, xxwidgets_kind kind, const char *text, int x, int y, int width, xxwidgets_widget **out)
{
    xxwidgets_rect bounds;
    bounds.x = x;
    bounds.y = y;
    bounds.width = width;
    bounds.height = 1;
    return xxwidgets_widget_create(state->window->app, state->window, kind, text, bounds, out);
}

/* The width in cells a button needs for its text, at least minimum. */
static xxwidgets_status button_cells(xxwidgets_widget *button, int minimum, int *cells)
{
    xxwidgets_metrics metrics;
    int width = 0, height = 0;
    xxwidgets_status status = xxwidgets_app_get_metrics(button->app, &metrics);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_preferred_size(button, &width, &height);
    if (status != XXWIDGETS_OK) return status;
    *cells = metrics.cell_width > 0 ? (width + metrics.cell_width - 1) / metrics.cell_width : minimum;
    if (*cells < minimum) *cells = minimum;
    return status;
}

/* Anchor the actions to the bottom and give the remaining space to the
 * table. Some backends can report sizes smaller than the requested minimum. */
static xxwidgets_status shortcuts_layout(shortcuts_state *state)
{
    xxwidgets_rect bounds;
    int clear = 11, standard = 11, reset = 14, ok = 12, cancel = 12;
    xxwidgets_status status = xxwidgets_widget_get_rect(state->window, &bounds);
    if (status != XXWIDGETS_OK) return status;
    int w = bounds.width < state->window->min_columns ? state->window->min_columns : bounds.width;
    int h = bounds.height < state->window->min_rows ? state->window->min_rows : bounds.height;
    int bottom = h - 3;
    status = button_cells(state->close, 12, &cancel);
    if (state->edits) {
        if (status == XXWIDGETS_OK) status = button_cells(state->clear, 11, &clear);
        if (status == XXWIDGETS_OK) status = button_cells(state->standard, 11, &standard);
        if (status == XXWIDGETS_OK) status = button_cells(state->reset, 14, &reset);
        if (status == XXWIDGETS_OK) status = button_cells(state->ok, 12, &ok);
        if (clear + standard > w - 27) clear = standard = 11;
        if (reset + ok + cancel > w - 6) {
            reset = 14;
            ok = cancel = 12;
        }
    }
    if (status != XXWIDGETS_OK) return status;
    if (cancel > w - 4) cancel = w - 4;
#define PLACE(member, x, y, width, height) \
    do { \
        status = xxwidgets_widget_set_rect(state->member, (xxwidgets_rect){x, y, width, height}); \
        if (status != XXWIDGETS_OK) return status; \
    } while (0)
    PLACE(filter, 13, 1, w - 15, 1);
    PLACE(table, 2, 3, w - 4, h - (state->edits ? 12 : 7));
    PLACE(close, w - 2 - cancel, bottom, cancel, 1);
    if (state->edits) {
        PLACE(key_label, 2, bottom - 5, 10, 1);
        PLACE(key, 13, bottom - 5, w - 17 - clear - standard, 1);
        PLACE(clear, w - 3 - standard - clear, bottom - 5, clear, 1);
        PLACE(standard, w - 2 - standard, bottom - 5, standard, 1);
        PLACE(note, 2, bottom - 3, w - 4, 3);
        PLACE(reset, 2, bottom, reset, 1);
        PLACE(ok, w - 3 - cancel - ok, bottom, ok, 1);
    }
#undef PLACE
    return status;
}

static xxwidgets_status build_editor(shortcuts_state *state)
{
    xxwidgets_app *app = state->window->app;
    xxwidgets_status status = add(state, XXWIDGETS_LABEL, XXW_TR(app, XXW_N_("Shortcut")), 2, 17, 10, &state->key_label);
    if (status == XXWIDGETS_OK) status = add(state, XXWIDGETS_EDIT, "", 13, 17, 25, &state->key);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_tooltip(state->key, XXW_TR(app, XXW_N_("Press the new shortcut")));
    if (status == XXWIDGETS_OK) status = add(state, XXWIDGETS_BUTTON, XXW_TR(app, XXW_N_("Clear")), 39, 17, 11, &state->clear);
    if (status == XXWIDGETS_OK) status = add(state, XXWIDGETS_BUTTON, XXW_TR(app, XXW_N_("Default")), 51, 17, 11, &state->standard);
    if (status == XXWIDGETS_OK) status = add(state, XXWIDGETS_LABEL, "", 2, 19, 60, &state->note);
    if (status == XXWIDGETS_OK) status = add(state, XXWIDGETS_BUTTON, XXW_TR(app, XXW_N_("Reset All")), 2, 21, 14, &state->reset);
    if (status == XXWIDGETS_OK) status = add(state, XXWIDGETS_BUTTON, XXW_TR(app, "OK"), 37, 21, 12, &state->ok);
    if (status == XXWIDGETS_OK) status = add(state, XXWIDGETS_BUTTON, XXW_TR(app, XXW_N_("Cancel")), 50, 21, 12, &state->close);
    return status == XXWIDGETS_OK ? show_selected(state) : status;
}

/* Both dialogs. edits, when not NULL, makes it the editor; it is changed only
 * after OK. */
static xxwidgets_status run_dialog(xxwidgets_widget *owner, const xxwidgets_shortcut_entry *entries, xxwidgets_shortcut_edit *edits, size_t count, int *accepted, xxwidgets_shortcut_share_fn can_share)
{
    xxwidgets_widget *previous_focus = NULL, *widget, *previous_modal, *previous_default, *label;
    int owner_enabled, owner_disabled = 0, modal_attached = 0;
    xxwidgets_rect bounds;
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    shortcuts_state state;
    xxwidgets_status status = XXWIDGETS_OK, cleanup;
    const char *titles[2];
    size_t i;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || count > SHORTCUTS_MAX_ENTRIES) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; entries && i < count; ++i)
        if (!entries[i].name || !xxwidgets_valid_utf8(entries[i].name) || (entries[i].key && !xxwidgets_valid_utf8(entries[i].key))) return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || (app->modal_window && app->modal_window != owner) || app->quit) return XXWIDGETS_BUSY;
    memset(&state, 0, sizeof(state));
    state.entries = entries;
    state.can_share = can_share;
    state.count = count;
    state.cells = (const char **)calloc(count ? count * 2 : 1, sizeof(*state.cells));
    if (!state.cells) return XXWIDGETS_OUT_OF_MEMORY;
    if (edits) {
        state.edits = (xxwidgets_shortcut_edit *)malloc((count ? count : 1) * sizeof(*state.edits));
        state.rows = (size_t *)calloc(count ? count : 1, sizeof(*state.rows));
        if (!state.edits || !state.rows) {
            free(state.edits);
            free(state.rows);
            free((void *)state.cells);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
        if (count) memcpy(state.edits, edits, count * sizeof(*edits));
        for (i = 0; i < count; ++i) (void)normalize(edits[i].key, state.edits[i].key);
    }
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
    app->on_event = shortcuts_event;
    app->user_data = &state;
    bounds.x = owner->rect.x + 2;
    bounds.y = owner->rect.y + 2;
    bounds.width = 64;
    bounds.height = edits ? 24 : 22;
    status = xxwidgets_modal_create_at(owner, edits ? XXW_TR(app, XXW_N_("Shortcuts Editor")) : XXW_TR(app, XXW_N_("Shortcuts")), bounds, &state.window);
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = state.window;
    status = xxwidgets_window_set_minimum_size(state.window, edits ? 54 : 36, edits ? 16 : 12);
    if (status != XXWIDGETS_OK) goto finish;
    bounds.x = 2;
    bounds.y = 1;
    bounds.width = 10;
    bounds.height = 1;
    status = xxwidgets_widget_create(app, state.window, XXWIDGETS_LABEL, XXW_TR(app, XXW_N_("Filter")), bounds, &label);
    if (status != XXWIDGETS_OK) goto finish;
    bounds.x = 13;
    bounds.width = 49;
    status = xxwidgets_widget_create(app, state.window, XXWIDGETS_EDIT, "", bounds, &state.filter);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_tooltip(state.filter, XXW_TR(app, XXW_N_("Filter")));
    if (status != XXWIDGETS_OK) goto finish;
    titles[0] = XXW_TR(app, XXW_N_("Name"));
    titles[1] = XXW_TR(app, XXW_N_("Shortcut"));
    bounds.x = 2;
    bounds.y = 3;
    bounds.width = 60;
    bounds.height = edits ? 13 : 15;
    status = xxwidgets_table_create(state.window, bounds, titles, 2, &state.table);
    if (status == XXWIDGETS_OK) status = fill_rows(&state);
    if (status != XXWIDGETS_OK) goto finish;
    status = edits ? build_editor(&state) : add(&state, XXWIDGETS_BUTTON, XXW_TR(app, XXW_N_("Close")), 50, 19, 12, &state.close);
    if (status != XXWIDGETS_OK) goto finish;
    status = shortcuts_layout(&state);
    if (status != XXWIDGETS_OK) goto finish;
    /* Enter: the read-only dialog's only button, or OK. */
    app->modal_default = edits ? state.ok : state.close;
    if (edits) {
        app->shortcut_capture = capture_key;
        app->shortcut_capture_user = &state;
        app->shortcut_capture_widget = state.key;
    }
    status = xxwidgets_widget_set_enabled(owner, 0);
    if (status != XXWIDGETS_OK) goto finish;
    owner_disabled = 1;
    status = xxwidgets_window_set_modality(state.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    modal_attached = 1;
    status = xxwidgets_modal_present(state.window, state.filter);
    while (status == XXWIDGETS_OK && state.error == XXWIDGETS_OK && !state.done && !app->quit) {
        status = xxwidgets_app_poll(app, 30);
        if (status == XXWIDGETS_OK && edits) status = editor_step(&state);
    }
    if (status == XXWIDGETS_OK) status = state.error;
finish:
    app->shortcut_capture = NULL;
    app->shortcut_capture_user = NULL;
    app->shortcut_capture_widget = NULL;
    if (owner_disabled) {
        cleanup = xxwidgets_widget_set_enabled(owner, owner_enabled);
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
    free((void *)state.cells);
    if (edits && status == XXWIDGETS_OK && state.accepted) {
        for (i = 0; i < count; ++i) strcpy(edits[i].key, state.edits[i].key);
        *accepted = 1;
    }
    free(state.edits);
    free(state.rows);
    return status;
}

xxwidgets_status xxwidgets_shortcuts_dialog(xxwidgets_widget *owner, const xxwidgets_shortcut_entry *entries, size_t count)
{
    if (!entries && count) return XXWIDGETS_INVALID_ARGUMENT;
    return run_dialog(owner, entries, NULL, count, NULL, NULL);
}

xxwidgets_status xxwidgets_shortcuts_editor(xxwidgets_widget *owner, xxwidgets_shortcut_edit *entries, size_t count, int *accepted)
{
    return xxwidgets_shortcuts_editor_scoped(owner, entries, count, accepted, NULL);
}

xxwidgets_status xxwidgets_shortcuts_editor_scoped(xxwidgets_widget *owner, xxwidgets_shortcut_edit *entries, size_t count, int *accepted, xxwidgets_shortcut_share_fn can_share)
{
    char key[XXWIDGETS_SHORTCUT_TEXT_MAX], other[XXWIDGETS_SHORTCUT_TEXT_MAX];
    size_t i, j;
    if (accepted) *accepted = 0;
    if (!accepted || !entries || count > SHORTCUTS_MAX_ENTRIES) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < count; ++i) {
        if (!entries[i].name || !xxwidgets_valid_utf8(entries[i].name) || !memchr(entries[i].key, 0, sizeof(entries[i].key)) ||
            !normalize(entries[i].key, key) || !normalize(entries[i].default_key, other))
            return XXWIDGETS_INVALID_ARGUMENT;
        for (j = 0; j < i; ++j) {
            (void)normalize(entries[j].key, other);
            if (key[0] && !strcmp(key, other) && (!can_share || !can_share(i, j))) return XXWIDGETS_INVALID_ARGUMENT;
        }
    }
    return run_dialog(owner, NULL, entries, count, accepted, can_share);
}
