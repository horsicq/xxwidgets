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

#include "xxwidgets_components_internal.h"
#include "xxwidgets/xxwidgets_script_panel.h"
#include "xxwidgets/xxwidgets_file_name_bar.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct script_option {
    char *name, *value, *fallback; /* value and default as written */
} script_option;

struct xxwidgets_script_panel {
    xxwidgets_widget *owner;
    xxwidgets_file_name_bar *output;
    xxwidgets_widget *controls[XXWIDGETS_SCRIPT_PANEL_CONTROL_COUNT];
    script_option options[XXWIDGETS_SCRIPT_PANEL_MAX_OPTIONS];
    size_t count, script_count;
    int selected; /* settings row in the edit row, or -1 */
    int visible;
};

static const char *const script_text = XXW_N_("Script");
static const char *const settings_text = XXW_N_("Settings");
static const char *const output_text = XXW_N_("Output directory");

static void clear_options(xxwidgets_script_panel *panel)
{
    for (size_t i = 0; i < panel->count; ++i) {
        free(panel->options[i].name);
        free(panel->options[i].value);
        free(panel->options[i].fallback);
    }
    memset(panel->options, 0, sizeof(panel->options));
    panel->count = 0;
    panel->selected = -1;
}

static char *copy_range(const char *start, const char *end)
{
    while (start < end && isspace((unsigned char)*start)) ++start;
    while (end > start && isspace((unsigned char)end[-1])) --end;
    char *text = (char *)malloc((size_t)(end - start) + 1);
    if (!text) return NULL;
    memcpy(text, start, (size_t)(end - start));
    text[end - start] = 0;
    return text;
}

/* 'NAME=value; NAME="text; with semicolon";' into options; 1 on success. */
static int parse_options(xxwidgets_script_panel *panel, const char *text)
{
    const char *p = text ? text : "";
    while (*p) {
        while (isspace((unsigned char)*p) || *p == ';') ++p;
        if (!*p) break;
        const char *name = p;
        if (!(isalpha((unsigned char)*p) || *p == '_')) return 0;
        while (isalnum((unsigned char)*p) || *p == '_') ++p;
        const char *name_end = p;
        while (isspace((unsigned char)*p)) ++p;
        if (*p++ != '=') return 0;
        const char *value = p;
        char quote = 0;
        while (*p && (quote || *p != ';')) {
            if (quote && *p == '\\' && p[1]) ++p;
            else if (*p == '"' || *p == '\'') quote = quote == *p ? 0 : (quote ? quote : *p);
            ++p;
        }
        if (quote || panel->count == XXWIDGETS_SCRIPT_PANEL_MAX_OPTIONS) return 0;
        script_option *option = &panel->options[panel->count];
        option->name = copy_range(name, name_end);
        option->value = copy_range(value, p);
        option->fallback = copy_range(value, p);
        ++panel->count;
        if (!option->name || !option->value || !option->fallback || !*option->value) return 0;
    }
    return 1;
}

static int changed(const script_option *option)
{
    return strcmp(option->value, option->fallback) != 0;
}

static xxwidgets_status show_options(xxwidgets_script_panel *panel)
{
    const char *cells[3 * XXWIDGETS_SCRIPT_PANEL_MAX_OPTIONS];
    char names[XXWIDGETS_SCRIPT_PANEL_MAX_OPTIONS][80];
    for (size_t i = 0; i < panel->count; ++i) {
        snprintf(names[i], sizeof(names[i]), "%s%s", panel->options[i].name, changed(&panel->options[i]) ? " *" : "");
        cells[3 * i] = names[i];
        cells[3 * i + 1] = panel->options[i].value;
        cells[3 * i + 2] = panel->options[i].fallback;
    }
    xxwidgets_status status = xxwidgets_table_set_rows(panel->controls[XXWIDGETS_SCRIPT_PANEL_SETTINGS], cells, panel->count);
    int row = panel->selected >= 0 && (size_t)panel->selected < panel->count ? panel->selected : (panel->count ? 0 : -1);
    if (status == XXWIDGETS_OK && row >= 0) status = xxwidgets_widget_set_value(panel->controls[XXWIDGETS_SCRIPT_PANEL_SETTINGS], row);
    panel->selected = row;
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_set_text(panel->controls[XXWIDGETS_SCRIPT_PANEL_NAME], row >= 0 ? panel->options[row].name : "");
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_set_text(panel->controls[XXWIDGETS_SCRIPT_PANEL_VALUE], row >= 0 ? panel->options[row].value : "");
    for (int id = XXWIDGETS_SCRIPT_PANEL_VALUE; status == XXWIDGETS_OK && id <= XXWIDGETS_SCRIPT_PANEL_DEFAULT; ++id)
        status = xxwidgets_widget_set_enabled(panel->controls[id], panel->count != 0);
    return status;
}

xxwidgets_status xxwidgets_script_panel_create(xxwidgets_widget *owner, xxwidgets_script_panel **out)
{
    static const xxwidgets_rect start = {0, 0, 1, 1};
    static const char *const titles[] = {XXW_N_("Name"), XXW_N_("Value"), XXW_N_("Default")};
    if (!out) return XXWIDGETS_INVALID_ARGUMENT;
    *out = NULL;
    if (!owner || owner->kind != XXWIDGETS_WINDOW) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_app *app = owner->app;
    if (xxwidgets_component_busy(app)) return XXWIDGETS_BUSY;
    xxwidgets_script_panel *panel = (xxwidgets_script_panel *)calloc(1, sizeof(*panel));
    if (!panel) return XXWIDGETS_OUT_OF_MEMORY;
    panel->owner = owner;
    panel->selected = -1;
    panel->visible = 1;
    const char *translated[3] = {XXW_TR(app, titles[0]), XXW_TR(app, titles[1]), XXW_TR(app, titles[2])};
    xxwidgets_status status = xxwidgets_file_name_bar_create(owner, XXWIDGETS_FILE_NAME_BAR_NO_RECENT | XXWIDGETS_FILE_NAME_BAR_FOLDER, &panel->output);
    if (status == XXWIDGETS_OK) status = xxwidgets_file_name_bar_set_caption(panel->output, output_text);
    if (status == XXWIDGETS_OK) {
        panel->controls[XXWIDGETS_SCRIPT_PANEL_OUTPUT_PATH] = xxwidgets_file_name_bar_control(panel->output, XXWIDGETS_FILE_NAME_BAR_PATH);
        panel->controls[XXWIDGETS_SCRIPT_PANEL_OUTPUT_BROWSE] = xxwidgets_file_name_bar_control(panel->output, XXWIDGETS_FILE_NAME_BAR_BROWSE);
    }
    /* Creation (Tab) order: script, settings, the edit row. */
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, owner, XXWIDGETS_LABEL, XXW_TR(app, script_text), start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT_CAPTION]);
    if (status == XXWIDGETS_OK && xxwidgets_app_supports_kind(app, XXWIDGETS_GROUP))
        status = xxwidgets_widget_create(app, owner, XXWIDGETS_GROUP, "", start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT_FRAME]);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, owner, XXWIDGETS_COMBOBOX, "", start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT]);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, owner, XXWIDGETS_LABEL, "", start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_DESCRIPTION]);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, owner, XXWIDGETS_LABEL, XXW_TR(app, settings_text), start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_SETTINGS_CAPTION]);
    if (status == XXWIDGETS_OK) status = xxwidgets_table_create(owner, start, translated, 3, &panel->controls[XXWIDGETS_SCRIPT_PANEL_SETTINGS]);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, owner, XXWIDGETS_LABEL, "", start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_NAME]);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, owner, XXWIDGETS_EDIT, "", start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_VALUE]);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, owner, XXWIDGETS_BUTTON, XXW_TR(app, XXW_N_("Set")), start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_SET]);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_create(app, owner, XXWIDGETS_BUTTON, XXW_TR(app, XXW_N_("Default")), start, &panel->controls[XXWIDGETS_SCRIPT_PANEL_DEFAULT]);
    if (status == XXWIDGETS_OK) {
        (void)xxwidgets_widget_set_bold(panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT_CAPTION], 1);
        (void)xxwidgets_widget_set_bold(panel->controls[XXWIDGETS_SCRIPT_PANEL_SETTINGS_CAPTION], 1);
        (void)xxwidgets_widget_set_tooltip(panel->controls[XXWIDGETS_SCRIPT_PANEL_SET], XXW_TR(app, XXW_N_("Store this value (Return)")));
        (void)xxwidgets_widget_set_tooltip(panel->controls[XXWIDGETS_SCRIPT_PANEL_DEFAULT], XXW_TR(app, XXW_N_("Set every setting to its default")));
        status = show_options(panel);
    }
    if (status != XXWIDGETS_OK) {
        xxwidgets_script_panel_destroy(panel);
        return status;
    }
    *out = panel;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_script_panel_destroy(xxwidgets_script_panel *panel)
{
    if (!panel) return XXWIDGETS_INVALID_ARGUMENT;
    if (xxwidgets_component_busy(panel->owner->app)) return XXWIDGETS_BUSY;
    for (size_t i = XXWIDGETS_SCRIPT_PANEL_CONTROL_COUNT; i-- > XXWIDGETS_SCRIPT_PANEL_SCRIPT_CAPTION;) {
        if (!panel->controls[i]) continue;
        xxwidgets_status status = xxwidgets_widget_destroy(panel->controls[i]);
        if (status != XXWIDGETS_OK) return status;
        panel->controls[i] = NULL;
    }
    if (panel->output) {
        xxwidgets_status status = xxwidgets_file_name_bar_destroy(panel->output);
        if (status != XXWIDGETS_OK) return status;
    }
    clear_options(panel);
    free(panel);
    return XXWIDGETS_OK;
}

xxwidgets_widget *xxwidgets_script_panel_control(const xxwidgets_script_panel *panel, xxwidgets_script_panel_control_id control)
{
    return panel && control >= 0 && control < XXWIDGETS_SCRIPT_PANEL_CONTROL_COUNT ? panel->controls[control] : NULL;
}

typedef struct panel_sizes {
    xxwidgets_metrics m;
    int bar, name, set, reset, caption;
} panel_sizes;

static xxwidgets_status sizes(xxwidgets_script_panel *panel, panel_sizes *s)
{
    int h;
    xxwidgets_status status = xxwidgets_app_get_metrics(panel->owner->app, &s->m);
    if (status == XXWIDGETS_OK) status = xxwidgets_file_name_bar_get_preferred_height(panel->output, &s->bar);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_measure_text(panel->controls[XXWIDGETS_SCRIPT_PANEL_NAME], "MAX_HEADER_WRITES", &s->name, &h);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_preferred_size(panel->controls[XXWIDGETS_SCRIPT_PANEL_SET], &s->set, &h);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_preferred_size(panel->controls[XXWIDGETS_SCRIPT_PANEL_DEFAULT], &s->reset, &h);
    if (status != XXWIDGETS_OK) return status;
    s->caption = s->m.label_height + s->m.caption_gap;
    if (!s->m.unit_is_cell) {
        /* Buttons sized like a dialog's, at least about Qt's 72 units. */
        int least = xxwidgets_component_qt(&s->m, 72);
        s->set = xxwidgets_component_max(s->set + 2 * s->m.cell_width, least);
        s->reset = xxwidgets_component_max(s->reset + 2 * s->m.cell_width, least);
        if (s->set < s->reset) s->set = s->reset;
        s->reset = s->set;
    }
    return XXWIDGETS_OK;
}

/* Fixed heights: the output bar, the Script box (combobox, two description
 * lines) and the edit row; the table takes the rest, at least five rows. */
static int script_box(const panel_sizes *s)
{
    return 2 * s->m.panel_inset + s->m.control_height + s->m.spacing + 2 * s->m.label_height;
}

xxwidgets_status xxwidgets_script_panel_get_minimum_size(xxwidgets_script_panel *panel, int *width, int *height)
{
    panel_sizes s;
    int bar_width;
    if (!panel || !width || !height) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_status status = sizes(panel, &s);
    if (status == XXWIDGETS_OK) status = xxwidgets_file_name_bar_get_minimum_width(panel->output, &bar_width);
    if (status != XXWIDGETS_OK) return status;
    int row = s.name + s.set + s.reset + 3 * s.m.spacing + xxwidgets_component_qt(&s.m, 120);
    *width = xxwidgets_component_max(bar_width, row);
    *height = s.bar + s.m.spacing + s.caption + script_box(&s) + s.m.spacing + s.caption + 6 * s.m.control_height + s.m.spacing + s.m.control_height;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_script_panel_set_bounds(xxwidgets_script_panel *panel, xxwidgets_rect units)
{
    panel_sizes s;
    if (!panel || units.x < 0 || units.y < 0 || units.width < 1 || units.height < 1) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_status status = sizes(panel, &s);
    if (status != XXWIDGETS_OK) return status;
    int x = units.x, y = units.y, w = units.width, gap = s.m.spacing, in = s.m.panel_inset, H = s.m.control_height;
    status = xxwidgets_file_name_bar_set_bounds(panel->output, xxwidgets_layout_rect(x, y, w, s.bar));
    y += s.bar + gap;
    if (status == XXWIDGETS_OK) status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT_CAPTION], xxwidgets_layout_rect(x, y, w, s.m.label_height));
    y += s.caption;
    int box = script_box(&s);
    if (status == XXWIDGETS_OK) status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT_FRAME], xxwidgets_layout_rect(x, y, w, box));
    if (status == XXWIDGETS_OK) status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT], xxwidgets_layout_rect(x + in, y + in, w - 2 * in, H));
    if (status == XXWIDGETS_OK)
        status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_DESCRIPTION],
                                        xxwidgets_layout_rect(x + in, y + in + H + gap, w - 2 * in, 2 * s.m.label_height));
    y += box + gap;
    int bottom = units.y + units.height;
    int edit_y = bottom - H;
    if (status == XXWIDGETS_OK) status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_SETTINGS_CAPTION], xxwidgets_layout_rect(x, y, w, s.m.label_height));
    y += s.caption;
    if (status == XXWIDGETS_OK) status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_SETTINGS], xxwidgets_layout_rect(x, y, w, edit_y - gap - y));
    int value_x = x + s.name + gap, value_w = w - s.name - s.set - s.reset - 3 * gap;
    int label_y = edit_y + (H - s.m.label_height) / 2;
    if (status == XXWIDGETS_OK) status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_NAME], xxwidgets_layout_rect(x, label_y, s.name, s.m.label_height));
    if (status == XXWIDGETS_OK) status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_VALUE], xxwidgets_layout_rect(value_x, edit_y, value_w, H));
    if (status == XXWIDGETS_OK)
        status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_SET], xxwidgets_layout_rect(value_x + value_w + gap, edit_y, s.set, H));
    if (status == XXWIDGETS_OK)
        status = xxwidgets_layout_place(panel->controls[XXWIDGETS_SCRIPT_PANEL_DEFAULT], xxwidgets_layout_rect(x + w - s.reset, edit_y, s.reset, H));
    return status;
}

xxwidgets_status xxwidgets_script_panel_set_visible(xxwidgets_script_panel *panel, int visible)
{
    if (!panel || (visible != 0 && visible != 1)) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_status status = xxwidgets_file_name_bar_set_visible(panel->output, visible);
    for (size_t i = XXWIDGETS_SCRIPT_PANEL_SCRIPT_CAPTION; status == XXWIDGETS_OK && i < XXWIDGETS_SCRIPT_PANEL_CONTROL_COUNT; ++i)
        if (panel->controls[i]) status = xxwidgets_widget_set_visible(panel->controls[i], visible);
    if (status == XXWIDGETS_OK) panel->visible = visible;
    return status;
}

xxwidgets_status xxwidgets_script_panel_set_scripts(xxwidgets_script_panel *panel, const char *const *scripts, size_t count, size_t index)
{
    if (!panel || (count && !scripts)) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_status status = xxwidgets_combobox_set_items(panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT], scripts, count);
    if (status != XXWIDGETS_OK) return status;
    panel->script_count = count;
    if (count) return xxwidgets_widget_set_value(panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT], (int)(index < count ? index : count - 1));
    return xxwidgets_script_panel_set_script_info(panel, NULL, NULL);
}

int xxwidgets_script_panel_get_script(const xxwidgets_script_panel *panel)
{
    int value = -1;
    if (!panel || !panel->script_count) return -1;
    if (xxwidgets_widget_get_value(panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT], &value) != XXWIDGETS_OK) return -1;
    return value >= 0 && (size_t)value < panel->script_count ? value : -1;
}

xxwidgets_status xxwidgets_script_panel_set_script_info(xxwidgets_script_panel *panel, const char *description, const char *default_options)
{
    if (!panel || (description && !xxwidgets_valid_utf8(description)) || (default_options && !xxwidgets_valid_utf8(default_options))) return XXWIDGETS_INVALID_ARGUMENT;
    clear_options(panel);
    int ok = parse_options(panel, default_options);
    if (!ok) clear_options(panel);
    xxwidgets_status status = xxwidgets_widget_set_text(panel->controls[XXWIDGETS_SCRIPT_PANEL_DESCRIPTION], description ? description : "");
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_set_tooltip(panel->controls[XXWIDGETS_SCRIPT_PANEL_DESCRIPTION], description && *description ? description : NULL);
    if (status == XXWIDGETS_OK) status = show_options(panel);
    return status == XXWIDGETS_OK && !ok ? XXWIDGETS_INVALID_ARGUMENT : status;
}

xxwidgets_status xxwidgets_script_panel_get_options(const xxwidgets_script_panel *panel, int all, char *buffer, size_t capacity, size_t *required)
{
    size_t length = 1, used = 0;
    if (!panel || (!buffer && capacity)) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < panel->count; ++i)
        if (all || changed(&panel->options[i])) length += strlen(panel->options[i].name) + strlen(panel->options[i].value) + 3;
    if (required) *required = length;
    if (!capacity) return XXWIDGETS_OK;
    if (capacity < length) {
        buffer[0] = 0;
        return XXWIDGETS_BUFFER_TOO_SMALL;
    }
    buffer[0] = 0;
    for (size_t i = 0; i < panel->count; ++i)
        if (all || changed(&panel->options[i]))
            used += (size_t)snprintf(buffer + used, capacity - used, "%s=%s; ", panel->options[i].name, panel->options[i].value);
    if (used) buffer[used - 1] = 0; /* no trailing space */
    return XXWIDGETS_OK;
}

static int valid_value(const char *value)
{
    if (!value || !*value || !xxwidgets_valid_utf8(value)) return 0;
    for (const char *p = value; *p; ++p)
        if (*p == '\n' || *p == '\r') return 0;
    while (isspace((unsigned char)*value)) ++value;
    return *value != 0;
}

xxwidgets_status xxwidgets_script_panel_set_option(xxwidgets_script_panel *panel, const char *name, const char *value)
{
    if (!panel || !name || !valid_value(value)) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < panel->count; ++i) {
        if (strcmp(panel->options[i].name, name)) continue;
        char *copy = copy_range(value, value + strlen(value));
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        free(panel->options[i].value);
        panel->options[i].value = copy;
        panel->selected = (int)i;
        return show_options(panel);
    }
    return XXWIDGETS_INVALID_ARGUMENT;
}

xxwidgets_status xxwidgets_script_panel_reset_options(xxwidgets_script_panel *panel)
{
    if (!panel) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < panel->count; ++i) {
        char *copy = xxwidgets_strdup(panel->options[i].fallback);
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        free(panel->options[i].value);
        panel->options[i].value = copy;
    }
    return show_options(panel);
}

size_t xxwidgets_script_panel_option_count(const xxwidgets_script_panel *panel)
{
    return panel ? panel->count : 0;
}

xxwidgets_status xxwidgets_script_panel_set_output(xxwidgets_script_panel *panel, const char *path)
{
    return panel ? xxwidgets_file_name_bar_set_path(panel->output, path) : XXWIDGETS_INVALID_ARGUMENT;
}

xxwidgets_status xxwidgets_script_panel_get_output(xxwidgets_script_panel *panel, char *buffer, size_t capacity, size_t *required)
{
    return panel ? xxwidgets_file_name_bar_get_path(panel->output, buffer, capacity, required) : XXWIDGETS_INVALID_ARGUMENT;
}

static xxwidgets_script_panel_action store_value(xxwidgets_script_panel *panel)
{
    char value[4096];
    if (panel->selected < 0 || (size_t)panel->selected >= panel->count) return XXWIDGETS_SCRIPT_PANEL_ACTION_NONE;
    if (xxwidgets_widget_get_text(panel->controls[XXWIDGETS_SCRIPT_PANEL_VALUE], value, sizeof(value), NULL) != XXWIDGETS_OK || !valid_value(value))
        return XXWIDGETS_SCRIPT_PANEL_ACTION_INVALID;
    return xxwidgets_script_panel_set_option(panel, panel->options[panel->selected].name, value) == XXWIDGETS_OK ? XXWIDGETS_SCRIPT_PANEL_ACTION_CHANGED
                                                                                                               : XXWIDGETS_SCRIPT_PANEL_ACTION_INVALID;
}

int xxwidgets_script_panel_handle_event(xxwidgets_script_panel *panel, const xxwidgets_event *event, xxwidgets_script_panel_action *action)
{
    xxwidgets_script_panel_action result = XXWIDGETS_SCRIPT_PANEL_ACTION_NONE;
    xxwidgets_file_name_bar_action bar_action;
    if (!panel || !event || !event->widget) return 0;
    xxwidgets_widget *widget = event->widget;
    if (xxwidgets_file_name_bar_handle_event(panel->output, event, &bar_action)) {
        if (bar_action == XXWIDGETS_FILE_NAME_BAR_ACTION_BROWSE) result = XXWIDGETS_SCRIPT_PANEL_ACTION_BROWSE;
    } else if (widget == panel->controls[XXWIDGETS_SCRIPT_PANEL_SCRIPT]) {
        if (event->type == XXWIDGETS_EVENT_SELECT && xxwidgets_component_live(widget)) result = XXWIDGETS_SCRIPT_PANEL_ACTION_SCRIPT;
    } else if (widget == panel->controls[XXWIDGETS_SCRIPT_PANEL_SETTINGS]) {
        if (event->type == XXWIDGETS_EVENT_SELECT && event->value >= 0 && (size_t)event->value < panel->count) {
            panel->selected = event->value;
            (void)xxwidgets_widget_set_text(panel->controls[XXWIDGETS_SCRIPT_PANEL_NAME], panel->options[event->value].name);
            (void)xxwidgets_widget_set_text(panel->controls[XXWIDGETS_SCRIPT_PANEL_VALUE], panel->options[event->value].value);
        } else if (event->type == XXWIDGETS_EVENT_ACTIVATE)
            (void)xxwidgets_widget_focus(panel->controls[XXWIDGETS_SCRIPT_PANEL_VALUE]);
    } else if (widget == panel->controls[XXWIDGETS_SCRIPT_PANEL_VALUE]) {
        if (event->type == XXWIDGETS_EVENT_ACTIVATE) result = store_value(panel);
    } else if (widget == panel->controls[XXWIDGETS_SCRIPT_PANEL_SET]) {
        if (event->type == XXWIDGETS_EVENT_CLICK) result = store_value(panel);
    } else if (widget == panel->controls[XXWIDGETS_SCRIPT_PANEL_DEFAULT]) {
        if (event->type == XXWIDGETS_EVENT_CLICK && xxwidgets_script_panel_reset_options(panel) == XXWIDGETS_OK) result = XXWIDGETS_SCRIPT_PANEL_ACTION_CHANGED;
    } else {
        int ours = 0;
        for (size_t i = 0; i < XXWIDGETS_SCRIPT_PANEL_CONTROL_COUNT; ++i) ours |= widget == panel->controls[i];
        if (!ours) return 0;
    }
    if (action) *action = result;
    return 1;
}
