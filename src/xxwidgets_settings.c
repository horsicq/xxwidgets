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

#include "xxwidgets/xxwidgets_settings.h"
#include "xxwidgets/xxwidgets_tr.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

xxwidgets_status xxwidgets_settings_install_shortcuts(xxwidgets_widget *window, const xx_shortcuts *shortcuts, const xxwidgets_shortcut_action *actions, size_t count)
{
    xxwidgets_shortcut *bindings;
    size_t length = xx_shortcuts_count(shortcuts), used = 0;
    xxwidgets_status status;
    if (!shortcuts || (!actions && count) || length > SIZE_MAX / sizeof(*bindings)) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; ++i) {
        if (!actions[i].name || !actions[i].name[0]) return XXWIDGETS_INVALID_ARGUMENT;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(actions[i].name, actions[j].name)) return XXWIDGETS_INVALID_ARGUMENT;
    }
    bindings = length ? (xxwidgets_shortcut *)malloc(length * sizeof(*bindings)) : NULL;
    if (length && !bindings) return XXWIDGETS_OUT_OF_MEMORY;
    for (size_t i = 0; i < length; ++i) {
        const xx_shortcut *item = xx_shortcuts_at(shortcuts, i);
        for (size_t j = 0; j < count; ++j)
            if (!strcmp(item->action, actions[j].name)) {
                bindings[used].sequence = item->sequence;
                bindings[used++].action = actions[j].action;
                break;
            }
    }
    status = xxwidgets_window_set_shortcuts(window, bindings, used);
    free(bindings);
    return status;
}

static xxwidgets_status settings_status(xxfc_status_t status)
{
    if (status == XXFC_OK) return XXWIDGETS_OK;
    if (status == XXFC_ERR_OUT_OF_MEMORY) return XXWIDGETS_OUT_OF_MEMORY;
    if (status == XXFC_ERR_INVALID_ARG || status == XXFC_ERR_NULL_PARAM) return XXWIDGETS_INVALID_ARGUMENT;
    return XXWIDGETS_PLATFORM_ERROR;
}

int xxwidgets_settings_get_bool(const xx_settings *settings, const char *key, int default_value)
{
    const xx_settings_value *value = xx_settings_get(settings, key);
    return value && value->type == XX_SETTINGS_VALUE_BOOL ? value->data.boolean : !!default_value;
}

/* Deep-copy previous values before displaying or changing anything. Setting
 * a default in the scratch store also validates each key through xxfclib. */
static xxwidgets_status snapshot_options(xx_settings *settings, const xxwidgets_setting_option *options, size_t count, xx_settings **out)
{
    xx_settings *previous;
    size_t i, j;
    xxfc_status_t status = XXFC_OK;
    *out = NULL;
    if (!settings || (!options && count) || count > 16) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < count; ++i) {
        if (!options[i].label || !options[i].key || (options[i].default_value != 0 && options[i].default_value != 1)) return XXWIDGETS_INVALID_ARGUMENT;
        for (j = 0; j < i; ++j)
            if (!strcmp(options[i].key, options[j].key)) return XXWIDGETS_INVALID_ARGUMENT;
    }
    previous = xx_settings_create_memory();
    if (!previous) return XXWIDGETS_OUT_OF_MEMORY;
    for (i = 0; i < count && status == XXFC_OK; ++i) {
        const xx_settings_value *value = xx_settings_get(settings, options[i].key);
        xx_settings_value fallback = {0};
        fallback.type = XX_SETTINGS_VALUE_BOOL;
        fallback.data.boolean = options[i].default_value != 0;
        status = xx_settings_set(previous, options[i].key, value ? value : &fallback);
        if (status == XXFC_OK && !value) status = xx_settings_remove(previous, options[i].key);
    }
    if (status != XXFC_OK) {
        xx_settings_destroy(previous);
        return settings_status(status);
    }
    *out = previous;
    return XXWIDGETS_OK;
}

static xxwidgets_status save_options(xx_settings *settings, xx_settings *previous, const xxwidgets_setting_option *options, const xxwidgets_option *values, size_t count)
{
    size_t i;
    unsigned int changed = 0;
    xxfc_status_t status = XXFC_OK;
    for (i = 0; i < count; ++i) {
        const xx_settings_value *old = xx_settings_get(settings, options[i].key);
        xx_settings_value value = {0};
        value.type = XX_SETTINGS_VALUE_BOOL;
        value.data.boolean = values[i].value != 0;
        if (old && old->type == XX_SETTINGS_VALUE_BOOL && old->data.boolean == value.data.boolean) continue;
        status = xx_settings_set(settings, options[i].key, &value);
        if (status != XXFC_OK) break;
        changed |= 1u << i;
    }
    if (status == XXFC_OK && count) status = xx_settings_save(settings);
    if (status != XXFC_OK) {
        for (i = 0; i < count; ++i) {
            const xx_settings_value *old = xx_settings_get(previous, options[i].key);
            if (!(changed & (1u << i))) continue;
            if (old) xx_settings_set(settings, options[i].key, old);
            else xx_settings_remove(settings, options[i].key);
        }
    }
    return settings_status(status);
}

xxwidgets_status xxwidgets_settings_set_bool(xx_settings *settings, const char *key, int value)
{
    const xxwidgets_setting_option option = {"", key, 0};
    const xxwidgets_option current = {"", value};
    xx_settings *previous = NULL;
    xxwidgets_status status;
    if (value != 0 && value != 1) return XXWIDGETS_INVALID_ARGUMENT;
    status = snapshot_options(settings, &option, 1, &previous);
    if (status == XXWIDGETS_OK) status = save_options(settings, previous, &option, &current, 1);
    xx_settings_destroy(previous);
    return status;
}

xxwidgets_status xxwidgets_settings_options_dialog(xxwidgets_widget *owner, const char *title, xx_settings *settings, const xxwidgets_setting_option *options,
                                                   size_t count, int *accepted)
{
    xxwidgets_option values[16];
    xx_settings *previous = NULL;
    xxwidgets_status status;
    size_t i;
    int chosen = 0;
    if (!accepted) return XXWIDGETS_INVALID_ARGUMENT;
    *accepted = 0;
    status = snapshot_options(settings, options, count, &previous);
    if (status != XXWIDGETS_OK) return status;
    for (i = 0; i < count; ++i) {
        values[i].label = options[i].label;
        values[i].value = xxwidgets_settings_get_bool(settings, options[i].key, options[i].default_value);
    }
    status = xxwidgets_options_dialog(owner, title, values, count, &chosen);
    if (status == XXWIDGETS_OK && chosen) {
        status = save_options(settings, previous, options, values, count);
        if (status == XXWIDGETS_OK) *accepted = 1;
    }
    xx_settings_destroy(previous);
    return status;
}

int xxwidgets_settings_get_text(const xx_settings *settings, const char *key, char *text, size_t capacity)
{
    const xx_settings_value *value = settings && key ? xx_settings_get(settings, key) : NULL;
    if (!text || !capacity) return 0;
    text[0] = 0;
    if (!value || value->type != XX_SETTINGS_VALUE_STRING || !value->data.buffer.data || value->data.buffer.size >= capacity ||
        memchr(value->data.buffer.data, 0, value->data.buffer.size))
        return 0;
    memcpy(text, value->data.buffer.data, value->data.buffer.size);
    text[value->data.buffer.size] = 0;
    return 1;
}

/* Change the store in memory; *changed says whether it needs saving. */
static xxfc_status_t put_text(xx_settings *settings, const char *key, const char *text, int *changed)
{
    const xx_settings_value *old = xx_settings_get(settings, key);
    xx_settings_value value = {0};
    xxfc_status_t status;
    size_t size = strlen(text);
    if (!size) {
        if (!old) return XXFC_OK;
        status = xx_settings_remove(settings, key);
    } else {
        if (old && old->type == XX_SETTINGS_VALUE_STRING && old->data.buffer.size == size && !memcmp(old->data.buffer.data, text, size)) return XXFC_OK;
        value.type = XX_SETTINGS_VALUE_STRING;
        value.data.buffer.data = text;
        value.data.buffer.size = size;
        status = xx_settings_set(settings, key, &value);
    }
    if (status == XXFC_OK) *changed = 1;
    return status;
}

xxwidgets_status xxwidgets_settings_set_text(xx_settings *settings, const char *key, const char *text)
{
    int changed = 0;
    xxfc_status_t status;
    if (!settings || !key || !text) return XXWIDGETS_INVALID_ARGUMENT;
    status = put_text(settings, key, text, &changed);
    if (status == XXFC_OK && changed) status = xx_settings_save(settings);
    return settings_status(status);
}

static const char *const font_keys[XXWIDGETS_FONT_ROLE_COUNT] = {"Controls", "Tables", "Trees", "Text", "Hex", "Disasm"};

void xxwidgets_settings_get_fonts(const xx_settings *settings, const char *prefix, xxwidgets_font_options *fonts)
{
    size_t i;
    if (!fonts || xxwidgets_font_options_init(fonts) != XXWIDGETS_OK || !prefix) return;
    for (i = 0; i < XXWIDGETS_FONT_ROLE_COUNT; ++i) {
        char key[128], text[192];
        xxwidgets_font *font = &fonts->fonts[i];
        unsigned int size = 0;
        int bold = 0, italic = 0, used = 0;
        if (snprintf(key, sizeof(key), "%s%s", prefix, font_keys[i]) >= (int)sizeof(key)) return;
        if (!xxwidgets_settings_get_text(settings, key, text, sizeof(text)) || sscanf(text, "%4u,%1d,%1d,%n", &size, &bold, &italic, &used) != 3 || !used) continue;
        if (strlen(text + used) >= sizeof(font->family) || (size && (size < 4 || size > 96)) || bold < 0 || bold > 1 || italic < 0 || italic > 1) continue;
        strcpy(font->family, text + used);
        font->point_size = size;
        font->bold = bold;
        font->italic = italic;
    }
}

xxwidgets_status xxwidgets_settings_set_fonts(xx_settings *settings, const char *prefix, const xxwidgets_font_options *fonts)
{
    xxwidgets_font_options defaults;
    xxfc_status_t status = XXFC_OK;
    int changed = 0;
    size_t i;
    if (!settings || !prefix || !fonts || xxwidgets_font_options_init(&defaults) != XXWIDGETS_OK) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; status == XXFC_OK && i < XXWIDGETS_FONT_ROLE_COUNT; ++i) {
        const xxwidgets_font *font = &fonts->fonts[i], *usual = &defaults.fonts[i];
        char key[128], text[192] = "";
        if (snprintf(key, sizeof(key), "%s%s", prefix, font_keys[i]) >= (int)sizeof(key)) return XXWIDGETS_INVALID_ARGUMENT;
        if (strcmp(font->family, usual->family) || font->point_size != usual->point_size || !font->bold != !usual->bold || !font->italic != !usual->italic) {
            if (snprintf(text, sizeof(text), "%u,%d,%d,%s", font->point_size, font->bold != 0, font->italic != 0, font->family) >= (int)sizeof(text))
                return XXWIDGETS_INVALID_ARGUMENT;
        }
        status = put_text(settings, key, text, &changed);
    }
    if (status == XXFC_OK && changed) status = xx_settings_save(settings);
    return settings_status(status);
}

int xxwidgets_settings_get_size(const xx_settings *settings, const char *key, int *width, int *height)
{
    char text[32];
    int w = 0, h = 0, used = 0;
    if (!width || !height || !xxwidgets_settings_get_text(settings, key, text, sizeof(text)) || sscanf(text, "%5d,%5d%n", &w, &h, &used) != 2 || text[used] || w <= 0 ||
        h <= 0)
        return 0;
    *width = w;
    *height = h;
    return 1;
}

xxwidgets_status xxwidgets_settings_set_size(xx_settings *settings, const char *key, int width, int height)
{
    char text[32];
    if (width <= 0 || height <= 0 || width > 99999 || height > 99999) return XXWIDGETS_INVALID_ARGUMENT;
    snprintf(text, sizeof(text), "%d,%d", width, height);
    return xxwidgets_settings_set_text(settings, key, text);
}

/* A command left without a key: "" would mean the standard one. */
#define SHORTCUT_NONE "None"

/* A sequence as the editor writes it; 0 when it is none. */
static int shortcut_text(const char *sequence, char *text)
{
    unsigned int key = 0, modifiers = 0;
    text[0] = 0;
    return xxwidgets_shortcut_parse(sequence, &key, &modifiers) == XXWIDGETS_OK && xxwidgets_shortcut_format(key, modifiers, text, XXWIDGETS_SHORTCUT_TEXT_MAX) == XXWIDGETS_OK;
}

static int shortcut_taken(const xxwidgets_shortcut_set *set, size_t count, const char *key)
{
    size_t i;
    for (i = 0; key[0] && i < count; ++i)
        if (!strcmp(set->keys[i], key)) return 1;
    return 0;
}

static int shortcut_store_key(char *text, size_t capacity, const char *prefix, const char *id)
{
    int length = snprintf(text, capacity, "%s%s", prefix, id);
    return length > 0 && (size_t)length < capacity;
}

xxwidgets_status xxwidgets_shortcut_set_load(xxwidgets_shortcut_set *set, const xxwidgets_shortcut_command *commands, size_t count, const xx_settings *settings,
                                             const char *prefix)
{
    char standard[XXWIDGETS_SHORTCUT_TEXT_MAX];
    unsigned char chosen[XXWIDGETS_SHORTCUT_COMMANDS_MAX] = {0};
    size_t i, j;
    if (!set || !commands || !count || count > XXWIDGETS_SHORTCUT_COMMANDS_MAX || (settings && !prefix)) return XXWIDGETS_INVALID_ARGUMENT;
    memset(set, 0, sizeof(*set));
    for (i = 0; i < count; ++i) {
        if (!commands[i].id || !commands[i].id[0] || strchr(commands[i].id, '/') || !commands[i].name || !commands[i].sequence ||
            !shortcut_text(commands[i].sequence, set->keys[i]) || shortcut_taken(set, i, set->keys[i]))
            return XXWIDGETS_INVALID_ARGUMENT;
        for (j = 0; j < i; ++j)
            if (!strcmp(commands[i].id, commands[j].id)) return XXWIDGETS_INVALID_ARGUMENT;
    }
    set->commands = commands;
    set->count = count;
    memset(set->keys, 0, sizeof(set->keys));
    /* The user's keys first, then the standard ones that are still free. */
    for (i = 0; settings && i < count; ++i) {
        char name[160], text[64], key[XXWIDGETS_SHORTCUT_TEXT_MAX];
        if (!shortcut_store_key(name, sizeof(name), prefix, commands[i].id) || !xxwidgets_settings_get_text(settings, name, text, sizeof(text)) || !text[0]) continue;
        if (!strcmp(text, SHORTCUT_NONE)) chosen[i] = 1;
        else if (shortcut_text(text, key) && key[0] && !shortcut_taken(set, count, key)) {
            strcpy(set->keys[i], key);
            chosen[i] = 1;
        }
    }
    for (i = 0; i < count; ++i)
        if (!chosen[i] && shortcut_text(commands[i].sequence, standard) && !shortcut_taken(set, count, standard)) strcpy(set->keys[i], standard);
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_shortcut_set_save(const xxwidgets_shortcut_set *set, xx_settings *settings, const char *prefix)
{
    xxfc_status_t status = XXFC_OK;
    int changed = 0;
    size_t i;
    if (!set || !set->commands || !settings || !prefix) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; status == XXFC_OK && i < set->count; ++i) {
        char name[160], standard[XXWIDGETS_SHORTCUT_TEXT_MAX];
        if (!shortcut_store_key(name, sizeof(name), prefix, set->commands[i].id)) return XXWIDGETS_INVALID_ARGUMENT;
        (void)shortcut_text(set->commands[i].sequence, standard);
        status = put_text(settings, name, !strcmp(set->keys[i], standard) ? "" : set->keys[i][0] ? set->keys[i] : SHORTCUT_NONE, &changed);
    }
    if (status == XXFC_OK && changed) status = xx_settings_save(settings);
    return settings_status(status);
}

xxwidgets_status xxwidgets_shortcut_set_install(const xxwidgets_shortcut_set *set, xxwidgets_widget *window, const xxwidgets_shortcut *fixed, size_t fixed_count)
{
    xxwidgets_shortcut *bindings;
    xxwidgets_status status;
    size_t i;
    if (!set || !set->commands || (!fixed && fixed_count) || fixed_count > 4096) return XXWIDGETS_INVALID_ARGUMENT;
    bindings = (xxwidgets_shortcut *)malloc((set->count + fixed_count) * sizeof(*bindings));
    if (!bindings) return XXWIDGETS_OUT_OF_MEMORY;
    for (i = 0; i < set->count; ++i) {
        bindings[i].sequence = set->keys[i];
        bindings[i].action = set->commands[i].action;
    }
    for (i = 0; i < fixed_count; ++i) bindings[set->count + i] = fixed[i];
    status = xxwidgets_window_set_shortcuts(window, bindings, set->count + fixed_count);
    free(bindings);
    return status;
}

const char *xxwidgets_shortcut_set_key(const xxwidgets_shortcut_set *set, int action)
{
    size_t i;
    for (i = 0; set && i < set->count; ++i)
        if (set->commands[i].action == action) return set->keys[i];
    return "";
}

void xxwidgets_shortcut_set_get_edits(const xxwidgets_shortcut_set *set, xxwidgets_shortcut_edit *edits)
{
    size_t i;
    for (i = 0; i < set->count; ++i) {
        edits[i].name = xxwidgets_tr(set->commands[i].name);
        edits[i].default_key = set->commands[i].sequence;
        strcpy(edits[i].key, set->keys[i]);
    }
}

int xxwidgets_shortcut_set_set_edits(xxwidgets_shortcut_set *set, const xxwidgets_shortcut_edit *edits)
{
    int changed = 0;
    size_t i;
    for (i = 0; i < set->count; ++i) {
        if (!strcmp(set->keys[i], edits[i].key)) continue;
        strcpy(set->keys[i], edits[i].key);
        changed = 1;
    }
    return changed;
}

xxwidgets_status xxwidgets_shortcut_set_edit(xxwidgets_shortcut_set *set, xxwidgets_widget *owner, xx_settings *settings, const char *prefix, int *accepted)
{
    xxwidgets_shortcut_edit *edits;
    xxwidgets_status status;
    if (!set || !set->commands || !accepted || (settings && !prefix)) return XXWIDGETS_INVALID_ARGUMENT;
    *accepted = 0;
    edits = (xxwidgets_shortcut_edit *)calloc(set->count, sizeof(*edits));
    if (!edits) return XXWIDGETS_OUT_OF_MEMORY;
    xxwidgets_shortcut_set_get_edits(set, edits);
    status = xxwidgets_shortcuts_editor(owner, edits, set->count, accepted);
    if (status == XXWIDGETS_OK && *accepted) {
        (void)xxwidgets_shortcut_set_set_edits(set, edits);
        if (settings) status = xxwidgets_shortcut_set_save(set, settings, prefix);
    }
    free(edits);
    return status;
}

void xxwidgets_shortcut_set_caption(const xxwidgets_shortcut_set *set, int action, const char *text, char *caption, size_t capacity)
{
    const char *standard = NULL, *current = xxwidgets_shortcut_set_key(set, action), *at, *rest;
    size_t i, before;
    if (!caption || !capacity) return;
    for (i = 0; set && i < set->count; ++i)
        if (set->commands[i].action == action) standard = set->commands[i].sequence;
    at = standard && standard[0] ? strstr(text, standard) : NULL;
    if (!at) {
        snprintf(caption, capacity, "%s", text);
        return;
    }
    before = (size_t)(at - text);
    rest = at + strlen(standard);
    if (!current[0]) {
        while (before && strchr(" (/", text[before - 1])) --before;
        if (*rest == ')') ++rest;
    }
    snprintf(caption, capacity, "%.*s%s%s", (int)before, text, current, rest);
}
