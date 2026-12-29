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
#include "xxwidgets/xxwidgets_canvas.h"
#include "xxwidgets/xxwidgets_scan_panel.h"
#include "codeview/xxwidgets_codeview_internal.h"
#include "xxfclib/io/xx_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

/* Milliseconds on a monotonic clock; 0 when there is none. */
static uint64_t about_clock(void)
{
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return 0;
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
#endif
}

xxwidgets_status xxwidgets_about_dialog_create(xxwidgets_about_dialog **out_dialog)
{
    xxwidgets_about_dialog *dialog;
    size_t i;
    if (!out_dialog) return XXWIDGETS_INVALID_ARGUMENT;
    *out_dialog = NULL;
    dialog = (xxwidgets_about_dialog *)calloc(1, sizeof(*dialog));
    if (!dialog) return XXWIDGETS_OUT_OF_MEMORY;
    for (i = 0; i < XXWIDGETS_ABOUT_TEXT_COUNT; ++i) {
        const char *text = i == XXWIDGETS_ABOUT_TITLE ? "About" : i == XXWIDGETS_ABOUT_PROGRAM_NAME ? "Application" : i == XXWIDGETS_ABOUT_CLOSE_LABEL ? "Close" : "";
        dialog->texts[i] = xxwidgets_strdup(text);
        if (!dialog->texts[i]) {
            xxwidgets_about_dialog_destroy(dialog);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
    }
    *out_dialog = dialog;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_about_dialog_destroy(xxwidgets_about_dialog *dialog)
{
    size_t i;
    if (!dialog) return XXWIDGETS_INVALID_ARGUMENT;
    if (dialog->showing) return XXWIDGETS_BUSY;
    for (i = 0; i < XXWIDGETS_ABOUT_TEXT_COUNT; ++i) free(dialog->texts[i]);
    xxwidgets_about_dialog_clear_items(dialog);
    free(dialog->image);
    free(dialog);
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_about_dialog_add_item(xxwidgets_about_dialog *dialog, xxwidgets_about_item_kind kind, const char *text, const char *value, const char *link)
{
    xxwidgets_about_item item = {kind, NULL, NULL, NULL};
    int button = kind == XXWIDGETS_ABOUT_ITEM_SOCIAL || kind == XXWIDGETS_ABOUT_ITEM_SOCIAL_MEDIA;
    if (!dialog || (!button && kind != XXWIDGETS_ABOUT_ITEM_INFO && kind != XXWIDGETS_ABOUT_ITEM_LIBRARY) || !xxwidgets_valid_utf8(text) ||
        (value && !xxwidgets_valid_utf8(value)) || (link && !xxwidgets_valid_utf8(link)) || (button && (!text[0] || !link || !link[0])))
        return XXWIDGETS_INVALID_ARGUMENT;
    if (dialog->showing) return XXWIDGETS_BUSY;
    if (dialog->item_count == XXWIDGETS_ABOUT_ITEMS_MAX) return XXWIDGETS_BUFFER_TOO_SMALL;
    item.text = xxwidgets_strdup(text);
    item.value = value ? xxwidgets_strdup(value) : NULL;
    item.link = link ? xxwidgets_strdup(link) : NULL;
    if (!item.text || (value && !item.value) || (link && !item.link)) {
        free(item.text);
        free(item.value);
        free(item.link);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    dialog->items[dialog->item_count++] = item;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_about_dialog_set_poll(xxwidgets_about_dialog *dialog, xxwidgets_about_poll_fn poll, void *user)
{
    if (!dialog) return XXWIDGETS_INVALID_ARGUMENT;
    if (dialog->showing) return XXWIDGETS_BUSY;
    dialog->poll = poll;
    dialog->poll_user = poll ? user : NULL;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_about_dialog_clear_items(xxwidgets_about_dialog *dialog)
{
    size_t i;
    if (!dialog) return XXWIDGETS_INVALID_ARGUMENT;
    if (dialog->showing) return XXWIDGETS_BUSY;
    for (i = 0; i < dialog->item_count; ++i) {
        free(dialog->items[i].text);
        free(dialog->items[i].value);
        free(dialog->items[i].link);
    }
    dialog->item_count = 0;
    return XXWIDGETS_OK;
}

size_t xxwidgets_about_dialog_item_count(const xxwidgets_about_dialog *dialog)
{
    return dialog ? dialog->item_count : 0;
}

xxwidgets_status xxwidgets_about_dialog_set_text(xxwidgets_about_dialog *dialog, xxwidgets_about_text field, const char *text)
{
    char *copy;
    if (!dialog || field < 0 || field >= XXWIDGETS_ABOUT_TEXT_COUNT || !xxwidgets_valid_utf8(text) || (field == XXWIDGETS_ABOUT_CLOSE_LABEL && !text[0]))
        return XXWIDGETS_INVALID_ARGUMENT;
    if (dialog->showing) return XXWIDGETS_BUSY;
    copy = xxwidgets_strdup(text);
    if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
    free(dialog->texts[field]);
    dialog->texts[field] = copy;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_about_dialog_get_text(const xxwidgets_about_dialog *dialog, xxwidgets_about_text field, char *buffer, size_t capacity, size_t *required)
{
    size_t length, copied;
    if (!dialog || field < 0 || field >= XXWIDGETS_ABOUT_TEXT_COUNT || (!buffer && capacity)) return XXWIDGETS_INVALID_ARGUMENT;
    length = strlen(dialog->texts[field]) + 1;
    if (required) *required = length;
    if (!buffer && !capacity) return XXWIDGETS_OK;
    if (capacity) {
        copied = length < capacity ? length - 1 : capacity - 1;
        while (copied && (((unsigned char)dialog->texts[field][copied] & 0xc0) == 0x80)) --copied;
        memcpy(buffer, dialog->texts[field], copied);
        buffer[copied] = 0;
    }
    return capacity < length ? XXWIDGETS_BUFFER_TOO_SMALL : XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_about_dialog_set_image(xxwidgets_about_dialog *dialog, const void *rgba, unsigned int width, unsigned int height, size_t stride)
{
    unsigned char *copy = NULL;
    size_t row_bytes, row;
    if (!dialog) return XXWIDGETS_INVALID_ARGUMENT;
    if (dialog->showing) return XXWIDGETS_BUSY;
    if (!rgba && !width && !height && !stride) {
        free(dialog->image);
        dialog->image = NULL;
        dialog->image_width = dialog->image_height = 0;
        return XXWIDGETS_OK;
    }
    if (!rgba || !width || !height || width > 32767 || height > 32767) return XXWIDGETS_INVALID_ARGUMENT;
    row_bytes = (size_t)width * 4;
    if (stride < row_bytes || height > SIZE_MAX / row_bytes || (height > 1 && stride > (SIZE_MAX - row_bytes) / (height - 1))) return XXWIDGETS_INVALID_ARGUMENT;
    copy = (unsigned char *)malloc(row_bytes * height);
    if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
    for (row = 0; row < height; ++row) memcpy(copy + row * row_bytes, (const unsigned char *)rgba + row * stride, row_bytes);
    free(dialog->image);
    dialog->image = copy;
    dialog->image_width = width;
    dialog->image_height = height;
    return XXWIDGETS_OK;
}

/* Text-only layouts list the rich items as lines: "caption value <link>". */
static size_t about_item_line(const xxwidgets_about_item *item, char *out)
{
    const char *parts[5] = {item->text, item->value ? " " : "", item->value ? item->value : "", "", ""};
    size_t length = 0, i;
    if (item->link && (!item->value || strcmp(item->link, item->value))) {
        parts[3] = " ";
        parts[4] = item->link;
    }
    for (i = 0; i < 5; ++i) {
        size_t add = strlen(parts[i]);
        if (out) memcpy(out + length, parts[i], add);
        length += add;
    }
    return length;
}

static char *about_body(const xxwidgets_about_dialog *dialog)
{
    size_t field, length = 1, used = 0, i;
    char *body;
    for (field = XXWIDGETS_ABOUT_PROGRAM_NAME; field <= XXWIDGETS_ABOUT_CREDITS; ++field) {
        size_t add = strlen(dialog->texts[field]);
        if (add > SIZE_MAX - 2 || length > SIZE_MAX - add - 2) return NULL;
        length += add + 2;
    }
    /* Items are bounded: 64 entries of copied, validated strings. */
    for (i = 0; i < dialog->item_count; ++i) length += about_item_line(&dialog->items[i], NULL) + 2;
    body = (char *)malloc(length);
    if (!body) return NULL;
    /* Name and version, then the rich items (what the native layout shows
     * first), then the longer description, license and credits. */
    for (field = XXWIDGETS_ABOUT_PROGRAM_NAME; field <= XXWIDGETS_ABOUT_CREDITS; ++field) {
        size_t add = strlen(dialog->texts[field]);
        if (field == XXWIDGETS_ABOUT_DESCRIPTION)
            for (i = 0; i < dialog->item_count; ++i) {
                if (used) {
                    body[used++] = '\n';
                    if (!i) body[used++] = '\n';
                }
                used += about_item_line(&dialog->items[i], body + used);
            }
        if (!add) continue;
        if (used) {
            body[used++] = '\n';
            body[used++] = '\n';
        }
        memcpy(body + used, dialog->texts[field], add);
        used += add;
    }
    body[used] = 0;
    return body;
}

/* "Copied" (or "Copy failed") goes back to "Copy all" this long after the
 * last click, ready to report the next one. */
#define ABOUT_RELABEL_MS 1500

typedef struct about_state {
    xxwidgets_widget *window, *close, *copy;
    const char *body;
    xxwidgets_widget *view, *wrap, *save, *message;
    const char *save_name; /* Named text exports must leave existing files intact. */
    int pending_save;
    int done;
    int relabeled;      /* The copy button reports a click. */
    uint64_t copied_at; /* about_clock() of that click. */
    /* The measured layout (about_portable_content): link buttons and the
     * URL each opens, the URL clicked last, and where Close goes. */
    xxwidgets_widget *links[XXWIDGETS_ABOUT_ITEMS_MAX + 2];
    const char *urls[XXWIDGETS_ABOUT_ITEMS_MAX + 2];
    size_t link_count;
    const char *pending_url;
    int portable;
    xxwidgets_rect close_frame;
    /* The tabs of the measured layout: each tab's button and the controls on
     * its page, shown only while it is the current tab. */
    xxwidgets_widget *tabs[3];
    xxwidgets_widget *page[3][XXWIDGETS_ABOUT_ITEMS_MAX * 2 + 8];
    size_t page_count[3];
    int tab_count, current_tab;
} about_state;

static void about_show_tab(about_state *state, int tab)
{
    for (int t = 0; t < state->tab_count; ++t) {
        for (size_t i = 0; i < state->page_count[t]; ++i) (void)xxwidgets_widget_set_visible(state->page[t][i], t == tab);
        (void)xxwidgets_widget_set_bold(state->tabs[t], t == tab);
    }
    state->current_tab = tab;
}

/* Only reflow the read-only preview. Copy and Save use the original UTF-8
 * bytes, including their line endings, even while wrapping is enabled. */
static xxwidgets_status report_wrap(about_state *state, int enabled)
{
    size_t length = strlen(state->body), column = 0, used = 0;
    xxwidgets_codeview_view view;
    size_t width;
    char *preview;
    xxwidgets_status status;
    const size_t limit = XXWIDGETS_CODEVIEW_LIMIT;
    if (!enabled && length <= limit) return xxwidgets_codeview_set_text(state->view, state->body);
    xxwidgets_codeview_view_get(state->view, &view);
    /* Leave a cell for the caret. Before the first paint only the
     * nominal widget width is available. */
    width = view.page_columns > 4 ? view.page_columns - 1 : (size_t)state->view->rect.width - 6;
    /* Leave room for one final UTF-8 scalar and a display break. Even
     * an oversized report must open so it can be saved in full. */
    preview = malloc(length > limit / 2 ? limit + 6 : length * 2 + 1);
    if (!preview) return XXWIDGETS_OUT_OF_MEMORY;
    for (const char *p = state->body; *p;) {
        if (*p == '\n' || *p == '\r') {
            column = 0;
        } else {
            size_t advance = *p == '\t' ? 4 - column % 4 : (unsigned char)*p >= 0xe1 ? 2 : 1;
            if (enabled && column + advance > width) {
                preview[used++] = '\n';
                column = 0;
                if (*p == '\t') advance = 4;
            }
            column += advance;
        }
        do {
            preview[used++] = *p++;
        } while (((unsigned char)*p & 0xc0) == 0x80);
        if (used > limit) {
            used = limit - 6;
            while (((unsigned char)preview[used] & 0xc0) == 0x80) --used;
            memcpy(preview + used, "\n[...]", 6);
            used += 6;
            (void)xxwidgets_widget_set_text(state->message, XXW_TR(state->window->app, "Preview shortened. Save for full report."));
            break;
        }
    }
    preview[used] = 0;
    status = xxwidgets_codeview_set_text(state->view, preview);
    free(preview);
    return status;
}

static void report_save(about_state *state)
{
    xxwidgets_app *app = state->window->app;
    char *path = NULL;
    int accepted = 0;
    const char *title = state->save_name ? XXW_TR(app, "Save") : XXW_TR(app, "Save report");
    const char *initial = state->save_name ? state->save_name : "report.txt";
    xxwidgets_status status = xxwidgets_file_dialog(state->window, XXWIDGETS_FILE_DIALOG_SAVE, title, initial, &path, &accepted);
    const char *message = "";
    if (status != XXWIDGETS_OK) message = XXW_TR(app, "Save failed");
    else if (accepted && state->save_name && xx_io_file_exists_a(path)) message = XXW_TR(app, "File exists. Choose another name.");
    else if (accepted) message = xxwidgets_write_text_file(app, path, state->body, !state->save_name) ? XXW_TR(app, "Saved") : XXW_TR(app, "Save failed");
    free(path);
    (void)xxwidgets_widget_set_text(state->message, message);
}

static xxwidgets_status report_content(about_state *state)
{
    xxwidgets_widget *window = state->window;
    xxwidgets_app *app = window->app;
    xxwidgets_rect rect = {2, 1, window->rect.width - 4, 15};
    xxwidgets_status status = xxwidgets_widget_create(app, window, XXWIDGETS_CODEVIEW, "", rect, &state->view);
    if (status == XXWIDGETS_OK) status = xxwidgets_codeview_set_line_numbers(state->view, 0);
    rect.y = 16;
    rect.height = 1;
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, window, XXWIDGETS_CHECKBOX, XXW_TR(app, "Wrap long lines"), rect, &state->wrap);
    rect.y = 17;
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, window, XXWIDGETS_LABEL, "", rect, &state->message);
    if (status == XXWIDGETS_OK) status = report_wrap(state, 0);
    return status;
}

static void about_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    about_state *state = (about_state *)user;
    if (state->save && event->widget == state->save && event->type == XXWIDGETS_EVENT_CLICK) state->pending_save = 1;
    if (state->wrap && event->widget == state->wrap && event->type == XXWIDGETS_EVENT_CHANGE) {
        int enabled = state->wrap->value;
        (void)xxwidgets_widget_set_text(state->message, "");
        if (report_wrap(state, enabled) != XXWIDGETS_OK) {
            (void)xxwidgets_widget_set_value(state->wrap, !enabled);
            (void)xxwidgets_widget_set_text(state->message, XXW_TR(app, "Cannot change wrapping"));
        }
    }
    if ((event->widget == state->window && event->type == XXWIDGETS_EVENT_CLOSE) || (event->widget == state->close && event->type == XXWIDGETS_EVENT_CLICK))
        state->done = 1;
    else if (event->type == XXWIDGETS_EVENT_CLICK && state->tab_count) {
        for (int t = 0; t < state->tab_count; ++t)
            if (event->widget == state->tabs[t]) about_show_tab(state, t);
    }
    if (event->type == XXWIDGETS_EVENT_CLICK && state->link_count) {
        size_t i;
        for (i = 0; i < state->link_count; ++i)
            if (event->widget == state->links[i]) state->pending_url = state->urls[i];
    }
    if (event->widget == state->copy && event->type == XXWIDGETS_EVENT_CLICK) {
        xxwidgets_status status = app->ops->copy_text(state->window, state->body);
        if (xxwidgets_widget_set_text(state->copy, status == XXWIDGETS_OK ? XXW_TR(app, "Copied") : XXW_TR(app, "Copy failed")) == XXWIDGETS_OK) {
            state->relabeled = 1;
            state->copied_at = about_clock();
        }
    }
}

const xxwidgets_widget *xxwidgets_scan_report_view(const xxwidgets_app *app)
{
    /* Only show_content installs this private handler and its about_state.
     * Named text previews are separate from scan reports. */
    if (!app || app->on_event != about_event || !app->modal_window) return NULL;
    const about_state *state = app->user_data;
    return state && !state->save_name && state->window == app->modal_window ? state->view : NULL;
}

/* Wrap to fit the terminal's scrolling text list after the row marker: at the last space that fits, or within a longer word at a Unicode
 * scalar boundary. A scalar from U+1000 on is taken as two columns (East
 * Asian wide ones are). */
static xxwidgets_status about_text_content(xxwidgets_widget *window, const char *body)
{
    xxwidgets_widget *list;
    xxwidgets_rect bounds = {2, 1, window->rect.width - 4, 17};
    size_t available = (size_t)(bounds.width - 2);
    xxwidgets_status status = xxwidgets_widget_create(window->app, window, XXWIDGETS_LISTBOX, XXW_TR(window->app, "About text"), bounds, &list);
    const char *cursor = body;
    if (status != XXWIDGETS_OK) return status;
    while (*cursor) {
        const char *start = cursor, *space = NULL, *end;
        size_t columns = 0, bytes;
        char *line;
        while (*cursor && *cursor != '\n') {
            size_t width = (unsigned char)*cursor >= 0xe1 ? 2 : 1;
            if (columns + width > available) break;
            if (*cursor == ' ' && cursor > start) space = cursor;
            ++cursor;
            while (((unsigned char)*cursor & 0xc0) == 0x80) ++cursor;
            columns += width;
        }
        end = cursor;
        if (*cursor == ' ') ++cursor;
        else if (*cursor && *cursor != '\n' && space) {
            end = space;
            cursor = space + 1;
        }
        bytes = (size_t)(end - start);
        line = (char *)malloc(bytes + 1);
        if (!line) return XXWIDGETS_OUT_OF_MEMORY;
        memcpy(line, start, bytes);
        line[bytes] = 0;
        status = xxwidgets_listbox_add(list, line);
        free(line);
        if (status != XXWIDGETS_OK) return status;
        if (*cursor == '\n') ++cursor;
    }
    return XXWIDGETS_OK;
}

/* The Detect It Easy About layout (XAboutWidget) from common controls, for
 * backends without their own (about_rich_content), placed in units
 * (xxwidgets_widget_set_frame):
 *
 *   +---------+      [Info] [Libraries] [Social Media]
 *   |         |   +-------------------------------------+
 *   |  image  |   | +- Follow me ---------------------+ |
 *   |         |   | | [GitHub]   [X]      [YouTube]   | |
 *   |         |   | +---------------------------------+ |
 *   |         |   |        Name vVersion                |
 *   |         |   |      Caption: [value link]          |
 *   |         |   | [Thanks]                 build date |
 *   +---------+   +-------------------------------------+
 *                                                  [OK]
 *
 * Libraries: a centred line each. Social Media: a group of buttons. The tab
 * buttons switch the page; the current one is bold. Close is created
 * afterwards; state->close_frame is its place. */
static xxwidgets_status about_place(about_state *state, xxwidgets_kind kind, const char *text, xxwidgets_rect frame, xxwidgets_widget **out)
{
    xxwidgets_widget *widget = NULL;
    xxwidgets_status status = xxwidgets_widget_create(state->window->app, state->window, kind, text ? text : "", (xxwidgets_rect){1, 1, 1, 1}, &widget);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_frame(widget, frame);
    if (status == XXWIDGETS_OK && out) *out = widget;
    return status;
}

static int about_text_width(xxwidgets_widget *measure, const char *text)
{
    int width = 0, height = 0;
    if (!text || !text[0] || xxwidgets_widget_measure_text(measure, text, &width, &height) != XXWIDGETS_OK) return 0;
    return width;
}

static xxwidgets_status about_link(about_state *state, const char *text, const char *url, xxwidgets_rect frame)
{
    xxwidgets_widget *button = NULL;
    xxwidgets_status status = about_place(state, XXWIDGETS_BUTTON, text, frame, &button);
    if (status == XXWIDGETS_OK && url && url[0]) status = xxwidgets_widget_set_tooltip(button, url);
    if (status == XXWIDGETS_OK && state->link_count < sizeof(state->links) / sizeof(*state->links)) {
        state->links[state->link_count] = button;
        state->urls[state->link_count++] = url;
    }
    return status;
}

static xxwidgets_status about_on_page(about_state *state, int tab, xxwidgets_widget *widget)
{
    if (!widget) return XXWIDGETS_OK;
    if (state->page_count[tab] >= sizeof(state->page[tab]) / sizeof(state->page[tab][0])) return XXWIDGETS_BUFFER_TOO_SMALL;
    state->page[tab][state->page_count[tab]++] = widget;
    return XXWIDGETS_OK;
}

/* A control on a tab page. */
static xxwidgets_status about_page_place(about_state *state, int tab, xxwidgets_kind kind, const char *text, xxwidgets_rect frame, xxwidgets_widget **out)
{
    xxwidgets_widget *widget = NULL;
    xxwidgets_status status = about_place(state, kind, text, frame, &widget);
    if (status == XXWIDGETS_OK) status = about_on_page(state, tab, widget);
    if (status == XXWIDGETS_OK && out) *out = widget;
    return status;
}

static xxwidgets_status about_page_link(about_state *state, int tab, const char *text, const char *url, xxwidgets_rect frame)
{
    size_t before = state->link_count;
    xxwidgets_status status = about_link(state, text, url, frame);
    if (status == XXWIDGETS_OK && state->link_count > before) status = about_on_page(state, tab, state->links[state->link_count - 1]);
    return status;
}

/* The width a centred line needs: a bold caption, then its value, a link
 * button when it has a link. */
static int about_line_width(xxwidgets_widget *measure, xxwidgets_widget *bold, const xxwidgets_about_item *item, int pad, int gap)
{
    const char *value = item->value && item->value[0] ? item->value : item->link;
    int width = about_text_width(bold, item->text);
    if (value && value[0]) width += gap + about_text_width(measure, value) + (item->link && item->link[0] ? 2 * pad : 0);
    return width;
}

/* One centred line at y on a page: the caption bold, the value plain or as
 * a link button. Returns the line's height. */
static xxwidgets_status about_line(about_state *state, int tab, xxwidgets_widget *measure, xxwidgets_widget *bold, const xxwidgets_about_item *item, int x,
                                   int width, int y, int pad, int gap, int H, int L)
{
    const char *value = item->value && item->value[0] ? item->value : item->link;
    int has_link = item->link && item->link[0];
    int caption = about_text_width(bold, item->text) + (value && value[0] ? 0 : 2);
    int line = about_line_width(measure, bold, item, pad, gap);
    int left = x + (width > line ? (width - line) / 2 : 0);
    xxwidgets_widget *label = NULL;
    xxwidgets_status status = XXWIDGETS_OK;
    if (item->text && item->text[0]) {
        status = about_page_place(state, tab, XXWIDGETS_LABEL, item->text, (xxwidgets_rect){left, y + (H - L) / 2, caption + 2, L}, &label);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_bold(label, 1);
        left += caption + gap;
    }
    if (status != XXWIDGETS_OK || !value || !value[0]) return status;
    int value_width = about_text_width(measure, value) + (has_link ? 2 * pad : 2);
    if (has_link) return about_page_link(state, tab, value, item->link, (xxwidgets_rect){left, y, value_width, H});
    return about_page_place(state, tab, XXWIDGETS_LABEL, value, (xxwidgets_rect){left, y + (H - L) / 2, value_width, L}, NULL);
}

/* A titled group of equal buttons across the page (Follow me, Social Media). */
static xxwidgets_status about_button_group(about_state *state, int tab, const xxwidgets_about_dialog *dialog, xxwidgets_about_item_kind kind, const char *title,
                                           int x, int y, int width, int height, int S, int H, int L)
{
    xxwidgets_widget *group = NULL, *caption = NULL;
    int count = 0, i;
    /* The title is a label inside the frame's top-left corner: not every
     * backend draws a GROUP's own title. */
    xxwidgets_status status = about_page_place(state, tab, XXWIDGETS_GROUP, "", (xxwidgets_rect){x, y, width, height}, &group);
    if (status == XXWIDGETS_OK) status = about_page_place(state, tab, XXWIDGETS_LABEL, title, (xxwidgets_rect){x + 2 * S, y + S, width - 4 * S, L}, &caption);
    for (i = 0; i < (int)dialog->item_count; ++i) count += dialog->items[i].kind == kind;
    if (status != XXWIDGETS_OK || !count) return status;
    int inner = width - 4 * S, bx = x + 2 * S, by = y + S + L + S;
    int each = (inner - (count - 1) * S) / count;
    for (i = 0; status == XXWIDGETS_OK && i < (int)dialog->item_count; ++i) {
        const xxwidgets_about_item *item = &dialog->items[i];
        if (item->kind != kind) continue;
        status = about_page_link(state, tab, item->text, item->link, (xxwidgets_rect){bx, by, each, H});
        bx += each + S;
    }
    return status;
}

static xxwidgets_status about_portable_content(about_state *state, const xxwidgets_about_dialog *dialog)
{
    xxwidgets_app *app = state->window->app;
    xxwidgets_metrics m;
    xxwidgets_widget *measure = NULL, *bold = NULL;
    xxwidgets_status status = xxwidgets_app_get_metrics(app, &m);
    size_t i;
    if (status != XXWIDGETS_OK) return status;
    int H = m.control_height, L = m.label_height, S = m.spacing, M = m.margin, cw = m.cell_width;
    int pad = 3 * cw, gap = cw;
    status = about_place(state, XXWIDGETS_LABEL, "", (xxwidgets_rect){0, 0, 1, 1}, &measure);
    if (status == XXWIDGETS_OK) status = about_place(state, XXWIDGETS_LABEL, "", (xxwidgets_rect){0, 0, 1, 1}, &bold);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_bold(bold, 1);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(measure, 0);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(bold, 0);
    if (status != XXWIDGETS_OK) return status;

    /* What each page holds, and the widest line. */
    int infos = 0, libraries = 0, socials = 0, media = 0, content = 40 * cw, follow = 0, social_width = 0;
    for (i = 0; i < dialog->item_count; ++i) {
        const xxwidgets_about_item *item = &dialog->items[i];
        int width = 0;
        if (item->kind == XXWIDGETS_ABOUT_ITEM_INFO) {
            width = about_line_width(measure, bold, item, pad, gap);
            ++infos;
        } else if (item->kind == XXWIDGETS_ABOUT_ITEM_LIBRARY) {
            width = about_line_width(measure, bold, item, pad, gap);
            ++libraries;
        } else {
            int button = about_text_width(measure, item->text) + 2 * pad;
            if (item->kind == XXWIDGETS_ABOUT_ITEM_SOCIAL) {
                if (button > follow) follow = button;
                ++socials;
            } else {
                if (button > social_width) social_width = button;
                ++media;
            }
        }
        if (width > content) content = width;
    }
    if (socials && socials * follow + (socials + 3) * S > content) content = socials * follow + (socials + 3) * S;
    if (media && media * social_width + (media + 3) * S > content) content = media * social_width + (media + 3) * S;
    const char *thanks_url = dialog->texts[XXWIDGETS_ABOUT_THANKS_URL], *updates_url = dialog->texts[XXWIDGETS_ABOUT_UPDATES_URL];
    const char *date = dialog->texts[XXWIDGETS_ABOUT_BUILD_DATE];
    int thanks_width = thanks_url[0] ? about_text_width(measure, XXW_TR(app, "Thanks")) + 2 * pad : 0;
    int updates_width = updates_url[0] ? about_text_width(measure, XXW_TR(app, "Check for updates")) + 2 * pad : 0;
    int date_width = about_text_width(measure, date) + cw;
    if (thanks_width + updates_width + date_width + 3 * S > content) content = thanks_width + updates_width + date_width + 3 * S;

    /* Page heights: Info is the follow group, the lines and the Thanks row;
     * Libraries a line each; Social Media its group. */
    int group = S + L + S + H + 2 * S;
    int info_height = (socials ? group + 2 * S : 0) + infos * (H + S / 2) + ((thanks_width || updates_width || date[0]) ? 2 * S + H : 0);
    int library_height = libraries * (H + S / 2);
    int media_height = media ? group : 0;
    int body = info_height;
    if (library_height > body) body = library_height;
    if (media_height > body) body = media_height;
    if (body < 12 * L) body = 12 * L;

    /* Tab buttons over the page frame. */
    const char *names[3] = {XXW_TR(app, "Info"), XXW_TR(app, "Libraries"), XXW_TR(app, "Social Media")};
    int has[3] = {1, libraries > 0, media > 0};
    int tabs_width = 0;
    for (int t = 0; t < 3; ++t)
        if (has[t]) tabs_width += about_text_width(bold, names[t]) + 2 * pad;
    int page_inner = content + 4 * S;
    if (tabs_width + 4 * S > page_inner) page_inner = tabs_width + 4 * S;
    int page_height = H / 2 + S + body + 2 * S;
    int dialog_height = H / 2 + page_height + S + H; /* tabs, page, OK */

    /* The picture keeps its aspect ratio, as tall as the tabs and OK. */
    int image_width = 0, x = M, y = M;
    if (dialog->image && dialog->image_width && dialog->image_height) {
        xxwidgets_widget *picture = NULL;
        size_t n = (size_t)dialog->image_width * dialog->image_height;
        uint32_t *pixels = (uint32_t *)malloc(n * sizeof(uint32_t));
        if (!pixels) return XXWIDGETS_OUT_OF_MEMORY;
        for (i = 0; i < n; ++i) {
            const unsigned char *p = dialog->image + i * 4;
            pixels[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
        }
        image_width = (int)((long long)dialog_height * dialog->image_width / dialog->image_height);
        status = about_place(state, XXWIDGETS_CANVAS, "", (xxwidgets_rect){x, y, image_width, dialog_height}, &picture);
        if (status == XXWIDGETS_OK) status = xxwidgets_canvas_set_picture(picture, 1);
        if (status == XXWIDGETS_OK) status = xxwidgets_canvas_set_pixels(picture, dialog->image_width, dialog->image_height, pixels);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(picture, 0);
        free(pixels);
        if (status != XXWIDGETS_OK) return status;
        x += image_width + 3 * S;
    }

    /* The page frame first, so the tab buttons sit on its top edge. */
    int page_y = y + H / 2;
    status = about_place(state, XXWIDGETS_GROUP, "", (xxwidgets_rect){x, page_y, page_inner, page_height}, NULL);
    int tx = x + (page_inner - tabs_width) / 2;
    state->tab_count = 0;
    for (int t = 0; status == XXWIDGETS_OK && t < 3; ++t) {
        if (!has[t]) continue;
        int width = about_text_width(bold, names[t]) + 2 * pad;
        status = about_place(state, XXWIDGETS_BUTTON, names[t], (xxwidgets_rect){tx, y, width, H}, &state->tabs[state->tab_count]);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_tooltip(state->tabs[state->tab_count], names[t]);
        ++state->tab_count;
        tx += width;
    }
    int cx = x + 2 * S, cwidth = page_inner - 4 * S, top = page_y + H / 2 + S;

    /* Info: Follow me, the centred lines, Thanks and the build date. */
    int iy = top;
    if (status == XXWIDGETS_OK && socials) {
        status = about_button_group(state, 0, dialog, XXWIDGETS_ABOUT_ITEM_SOCIAL, XXW_TR(app, "Follow me"), cx, iy, cwidth, group, S, H, L);
        iy += group + 2 * S;
    }
    for (i = 0; status == XXWIDGETS_OK && i < dialog->item_count; ++i) {
        if (dialog->items[i].kind != XXWIDGETS_ABOUT_ITEM_INFO) continue;
        status = about_line(state, 0, measure, bold, &dialog->items[i], cx, cwidth, iy, pad, gap, H, L);
        iy += H + S / 2;
    }
    if (status == XXWIDGETS_OK && (thanks_width || updates_width || date[0])) {
        int ry = page_y + page_height - 2 * S - H, rx = cx;
        if (thanks_width) {
            status = about_page_link(state, 0, XXW_TR(app, "Thanks"), thanks_url, (xxwidgets_rect){rx, ry, thanks_width, H});
            rx += thanks_width + S;
        }
        if (status == XXWIDGETS_OK && updates_width) {
            status = about_page_link(state, 0, XXW_TR(app, "Check for updates"), updates_url, (xxwidgets_rect){cx + cwidth - updates_width, ry, updates_width, H});
        }
        if (status == XXWIDGETS_OK && date[0]) {
            xxwidgets_widget *label = NULL;
            int right = cx + cwidth - (updates_width ? updates_width + S : 0);
            status = about_page_place(state, 0, XXWIDGETS_LABEL, date, (xxwidgets_rect){rx, ry + (H - L) / 2, right - rx, L}, &label);
            if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_alignment(label, XXWIDGETS_ALIGN_RIGHT);
        }
    }

    /* Libraries: a centred line each, in the middle of the page. */
    int ly = top + (body - library_height) / 2;
    for (i = 0; status == XXWIDGETS_OK && i < dialog->item_count; ++i) {
        if (dialog->items[i].kind != XXWIDGETS_ABOUT_ITEM_LIBRARY) continue;
        status = about_line(state, 1, measure, bold, &dialog->items[i], cx, cwidth, ly, pad, gap, H, L);
        ly += H + S / 2;
    }

    /* Social Media: its group of buttons at the top. */
    if (status == XXWIDGETS_OK && media)
        status = about_button_group(state, 2, dialog, XXWIDGETS_ABOUT_ITEM_SOCIAL_MEDIA, XXW_TR(app, "Social Media"), cx, top, cwidth, group, S, H, L);

    /* The Libraries and Social Media pages sit at tab indices 1 and 2; with
     * one of them absent the next one moves down. */
    if (status == XXWIDGETS_OK && !libraries && media) {
        for (i = 0; i < state->page_count[2]; ++i) state->page[1][i] = state->page[2][i];
        state->page_count[1] = state->page_count[2];
        state->page_count[2] = 0;
    }
    if (status != XXWIDGETS_OK) return status;
    about_show_tab(state, 0);

    int close_width = about_text_width(measure, dialog->texts[XXWIDGETS_ABOUT_CLOSE_LABEL]) + 2 * pad;
    if (close_width < 12 * cw) close_width = 12 * cw;
    int close_y = page_y + page_height + S;
    state->close_frame = (xxwidgets_rect){x + page_inner - close_width, close_y, close_width, H};
    return xxwidgets_widget_set_frame(state->window, (xxwidgets_rect){0, 0, x + page_inner + M, close_y + H + M});
}

static xxwidgets_status show_content(xxwidgets_about_dialog *dialog, xxwidgets_widget *owner, int copyable, int report, const char *save_name)
{
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    xxwidgets_widget *previous_focus = NULL, *widget;
    xxwidgets_widget *previous_modal, *previous_default;
    xxwidgets_rect bounds;
    about_state state = {0};
    xxwidgets_status status, cleanup;
    char *body;
    int create_hidden, rich;
    if (!dialog || !owner || owner->kind != XXWIDGETS_WINDOW) return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (dialog->showing || app->dispatch_depth || app->polling || app->syncing || (app->modal_window && !(copyable && app->modal_window == owner)) || app->quit)
        return XXWIDGETS_BUSY;
    body = about_body(dialog);
    if (!body) return XXWIDGETS_OUT_OF_MEMORY;
    state.body = body;
    state.save_name = save_name;
    dialog->showing = 1;
    previous_modal = app->modal_window;
    previous_default = app->modal_default;
    previous_event = app->on_event;
    previous_user = app->user_data;
    /* Focus goes back to the control that had it, else the first one. */
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->parent == owner && xxwidgets_focusable(widget)) {
            if (!previous_focus) previous_focus = widget;
            if (xxwidgets_widget_has_focus(widget) == 1) {
                previous_focus = widget;
                break;
            }
        }
    app->on_event = about_event;
    app->user_data = &state;
    bounds.x = owner->rect.x < 32765 ? owner->rect.x + 2 : owner->rect.x;
    bounds.y = owner->rect.y < 32765 ? owner->rect.y + 2 : owner->rect.y;
    rich = !copyable && dialog->item_count && app->ops->about_rich_content;
    /* Without the backend's own layout, native windows get the measured one. */
    if (!copyable && dialog->item_count && !rich) {
        xxwidgets_metrics metrics;
        state.portable = xxwidgets_app_get_metrics(app, &metrics) == XXWIDGETS_OK && !metrics.unit_is_cell;
    }
    bounds.width = rich ? XXWIDGETS_ABOUT_RICH_WIDTH : 72;
    bounds.height = rich ? XXWIDGETS_ABOUT_RICH_HEIGHT : 22;
    if (app->backend == XXWIDGETS_BACKEND_TUI) {
        if (!rich && owner->rect.width < bounds.width) bounds.width = owner->rect.width < 36 ? 36 : owner->rect.width;
        bounds.x = owner->rect.x + (owner->rect.width > bounds.width ? (owner->rect.width - bounds.width) / 2 : 0);
        bounds.y = owner->rect.y;
    }
    create_hidden = app->create_hidden;
    app->create_hidden = 1;
    status = xxwidgets_widget_create(app, NULL, XXWIDGETS_WINDOW, dialog->texts[XXWIDGETS_ABOUT_TITLE], bounds, &state.window);
    app->create_hidden = create_hidden;
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = state.window;
    status = xxwidgets_widget_set_visible(state.window, 0);
    if (status != XXWIDGETS_OK) goto finish;
    if (report) {
        status = report_content(&state);
    } else if (rich) {
        ++app->syncing;
        status = app->ops->about_rich_content(state.window, dialog);
        --app->syncing;
    } else if (state.portable) {
        status = about_portable_content(&state, dialog);
    } else if (app->ops->about_content) {
        ++app->syncing;
        status = app->ops->about_content(state.window, dialog, body);
        --app->syncing;
    } else status = about_text_content(state.window, body);
    if (status != XXWIDGETS_OK) goto finish;
    bounds.x = bounds.width - 14;
    bounds.y = rich ? XXWIDGETS_ABOUT_RICH_HEIGHT - 3 : 19;
    bounds.width = 12;
    if (report) {
        bounds.width = (state.window->rect.width - 6) / 3;
        bounds.x = state.window->rect.width - bounds.width - 2;
    }
    bounds.height = 2;
    status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, dialog->texts[XXWIDGETS_ABOUT_CLOSE_LABEL], bounds, &state.close);
    if (status == XXWIDGETS_OK && state.portable) status = xxwidgets_widget_set_frame(state.close, state.close_frame);
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_default = state.close;
    if (report) {
        bounds.x = bounds.width + 3;
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, XXW_TR(app, "Save"), bounds, &state.save);
        if (status == XXWIDGETS_OK && !xxwidgets_file_dialog_available(app)) status = xxwidgets_widget_set_enabled(state.save, 0);
        if (status != XXWIDGETS_OK) goto finish;
    }
    if (copyable && app->ops->copy_text) {
        bounds.x = 2;
        if (!report) bounds.width = 18;
        status = xxwidgets_widget_create(app, state.window, XXWIDGETS_BUTTON, XXW_TR(app, "Copy all"), bounds, &state.copy);
        if (status != XXWIDGETS_OK) goto finish;
    }
    status = xxwidgets_window_set_modality(state.window, owner, XXWIDGETS_APPLICATION_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    status = xxwidgets_widget_set_visible(state.window, 1);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_focus(state.close);
    if (status == XXWIDGETS_OK && dialog->poll && dialog->poll(state.window, dialog->poll_user)) state.done = 1;
    while (status == XXWIDGETS_OK && !state.done && !app->quit) {
        status = xxwidgets_app_poll(app, 30);
        if (status == XXWIDGETS_OK && !state.done && dialog->poll && dialog->poll(state.window, dialog->poll_user)) state.done = 1;
        if (status == XXWIDGETS_OK && state.pending_save && !state.done && !app->quit) {
            state.pending_save = 0;
            report_save(&state);
        }
        if (status == XXWIDGETS_OK && state.pending_url) {
            /* A web or mail link opens; anything else is copied. A link that
             * cannot open leaves the dialog as it is. */
            const char *url = state.pending_url;
            state.pending_url = NULL;
            if (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8) || !strncmp(url, "mailto:", 7))
                (void)xxwidgets_open_url(state.window, url);
            else if (app->ops->copy_text)
                (void)app->ops->copy_text(state.window, url);
        }
        if (status == XXWIDGETS_OK && state.relabeled && !state.done && about_clock() - state.copied_at >= ABOUT_RELABEL_MS) {
            state.relabeled = 0;
            status = xxwidgets_widget_set_text(state.copy, XXW_TR(app, "Copy all"));
        }
    }
finish:
    state.view = NULL;
    if (state.window) {
        cleanup = xxwidgets_widget_set_visible(state.window, 0);
        if (status == XXWIDGETS_OK) status = cleanup;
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
    dialog->showing = 0;
    free(body);
    if (previous_focus) xxwidgets_widget_focus(previous_focus);
    return status;
}

xxwidgets_status xxwidgets_about_dialog_show(xxwidgets_about_dialog *dialog, xxwidgets_widget *owner)
{
    return show_content(dialog, owner, 0, 0, NULL);
}

static xxwidgets_status text_dialog(xxwidgets_widget *owner, const char *title, const char *text, int report, const char *save_name)
{
    xxwidgets_about_dialog *content = NULL;
    xxwidgets_status status;
    if (!owner || !xxwidgets_valid_utf8(title) || !xxwidgets_valid_utf8(text)) return XXWIDGETS_INVALID_ARGUMENT;
    status = xxwidgets_about_dialog_create(&content);
    if (status == XXWIDGETS_OK) status = xxwidgets_about_dialog_set_text(content, XXWIDGETS_ABOUT_TITLE, title);
    if (status == XXWIDGETS_OK) status = xxwidgets_about_dialog_set_text(content, XXWIDGETS_ABOUT_PROGRAM_NAME, "");
    if (status == XXWIDGETS_OK) status = xxwidgets_about_dialog_set_text(content, XXWIDGETS_ABOUT_DESCRIPTION, text);
    if (status == XXWIDGETS_OK) status = xxwidgets_about_dialog_set_text(content, XXWIDGETS_ABOUT_CLOSE_LABEL, XXW_TR(owner->app, "Close"));
    if (status == XXWIDGETS_OK) status = show_content(content, owner, 1, report, save_name);
    if (content) xxwidgets_about_dialog_destroy(content);
    return status;
}

xxwidgets_status xxwidgets_text_dialog(xxwidgets_widget *owner, const char *title, const char *text)
{
    return text_dialog(owner, title, text, 0, NULL);
}

xxwidgets_status xxwidgets_text_file_dialog(xxwidgets_widget *owner, const char *title, const char *text, const char *suggested_name)
{
    if (!suggested_name || !*suggested_name || !xxwidgets_valid_utf8(suggested_name)) return XXWIDGETS_INVALID_ARGUMENT;
    return text_dialog(owner, title, text, 1, suggested_name);
}

xxwidgets_status xxwidgets_scan_report_dialog(xxwidgets_widget *owner, const char *text)
{
    return owner ? text_dialog(owner, XXW_TR(owner->app, "Scan report"), text, 1, NULL) : XXWIDGETS_INVALID_ARGUMENT;
}
