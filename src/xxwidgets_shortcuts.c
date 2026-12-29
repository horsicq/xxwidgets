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
#include "xxwidgets/xxwidgets_display.h"
#include "xxwidgets/xxwidgets_forms.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct xxwidgets_shortcut_binding {
    unsigned int key, modifiers;
    int action;
} shortcut_binding;

void xxwidgets_shortcuts_dispose(xxwidgets_widget *widget)
{
    free(widget->shortcuts);
    widget->shortcuts = NULL;
    widget->shortcut_count = 0;
    free(widget->viewer_shortcuts);
    widget->viewer_shortcuts = NULL;
    widget->viewer_shortcut_count = 0;
}

static unsigned int upper(unsigned int c)
{
    return c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c;
}
static int word(const char *text, const char *name)
{
    while (*text && *name && upper((unsigned char)*text) == upper((unsigned char)*name)) {
        ++text;
        ++name;
    }
    return !*text && !*name;
}
static char *trim(char *text)
{
    size_t length;
    while (*text == ' ' || *text == '\t') ++text;
    length = strlen(text);
    while (length && (text[length - 1] == ' ' || text[length - 1] == '\t')) text[--length] = 0;
    return text;
}
static unsigned int key_name(const char *name)
{
    static const struct {
        const char *name;
        unsigned int key;
    } names[] = {{"Escape", XXWIDGETS_KEY_ESCAPE},
                 {"Esc", XXWIDGETS_KEY_ESCAPE},
                 {"Enter", XXWIDGETS_KEY_ENTER},
                 {"Return", XXWIDGETS_KEY_ENTER},
                 {"Tab", XXWIDGETS_KEY_TAB},
                 {"Backspace", XXWIDGETS_KEY_BACKSPACE},
                 {"Delete", XXWIDGETS_KEY_DELETE},
                 {"Del", XXWIDGETS_KEY_DELETE},
                 {"Insert", XXWIDGETS_KEY_INSERT},
                 {"Ins", XXWIDGETS_KEY_INSERT},
                 {"Home", XXWIDGETS_KEY_HOME},
                 {"End", XXWIDGETS_KEY_END},
                 {"PageUp", XXWIDGETS_KEY_PAGEUP},
                 {"PgUp", XXWIDGETS_KEY_PAGEUP},
                 {"PageDown", XXWIDGETS_KEY_PAGEDOWN},
                 {"PgDown", XXWIDGETS_KEY_PAGEDOWN},
                 {"Up", XXWIDGETS_KEY_UP},
                 {"Down", XXWIDGETS_KEY_DOWN},
                 {"Left", XXWIDGETS_KEY_LEFT},
                 {"Right", XXWIDGETS_KEY_RIGHT},
                 {"Space", ' '},
                 {"Plus", '+'},
                 {"Minus", '-'},
                 {"Comma", ','},
                 {"Period", '.'},
                 {"Slash", '/'},
                 {"Backslash", '\\'},
                 {"Equal", '='},
                 {"Semicolon", ';'},
                 {"Apostrophe", '\''},
                 {"Grave", '`'},
                 {"Tilde", '~'},
                 {"BracketLeft", '['},
                 {"BracketRight", ']'}};
    if (name[0] && !name[1]) {
        unsigned int c = upper((unsigned char)name[0]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-.,/\\=;'`~[]", (int)c)) return c;
    }
    if (upper((unsigned char)name[0]) == 'F' && name[1]) {
        unsigned int number = 0;
        const char *digit = name + 1;
        for (; *digit; ++digit) {
            if (*digit < '0' || *digit > '9' || number > 24) return 0;
            number = number * 10 + (unsigned int)(*digit - '0');
        }
        if (number >= 1 && number <= 24) return XXWIDGETS_KEY_F1 + number - 1;
    }
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (word(name, names[i].name)) return names[i].key;
    return 0;
}

xxwidgets_status xxwidgets_shortcut_format(unsigned int key, unsigned int modifiers, char *text, size_t size)
{
    static const struct {
        unsigned int mask;
        const char *name;
    } mods[] = {{XXWIDGETS_MOD_CTRL, "Ctrl+"}, {XXWIDGETS_MOD_ALT, "Alt+"}, {XXWIDGETS_MOD_SHIFT, "Shift+"}, {XXWIDGETS_MOD_META,
#ifdef __APPLE__
                                                                                                                              "Cmd+" /* as Mac users call it; Meta+ reads the same */
#else
                                                                                                                              "Meta+"
#endif
               }};
    static const struct {
        unsigned int key;
        const char *name;
    } names[] = {{XXWIDGETS_KEY_ESCAPE, "Escape"}, {XXWIDGETS_KEY_ENTER, "Enter"}, {XXWIDGETS_KEY_TAB, "Tab"}, {XXWIDGETS_KEY_BACKSPACE, "Backspace"},
                 {XXWIDGETS_KEY_DELETE, "Delete"}, {XXWIDGETS_KEY_INSERT, "Insert"}, {XXWIDGETS_KEY_HOME, "Home"}, {XXWIDGETS_KEY_END, "End"},
                 {XXWIDGETS_KEY_PAGEUP, "PageUp"}, {XXWIDGETS_KEY_PAGEDOWN, "PageDown"}, {XXWIDGETS_KEY_UP, "Up"}, {XXWIDGETS_KEY_DOWN, "Down"},
                 {XXWIDGETS_KEY_LEFT, "Left"}, {XXWIDGETS_KEY_RIGHT, "Right"}, {' ', "Space"}, {'+', "Plus"}};
    char buffer[XXWIDGETS_SHORTCUT_TEXT_MAX] = "", single[4] = "";
    const char *name = NULL;
    if (!text || !size) return XXWIDGETS_INVALID_ARGUMENT;
    text[0] = 0;
    if (!key) return XXWIDGETS_OK;
    key = upper(key);
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (names[i].key == key) name = names[i].name;
    if (!name && key >= XXWIDGETS_KEY_F1 && key < XXWIDGETS_KEY_F1 + 24) {
        unsigned int number = key - XXWIDGETS_KEY_F1 + 1;
        size_t at = 0;
        single[at++] = 'F';
        if (number >= 10) single[at++] = (char)('0' + number / 10);
        single[at] = (char)('0' + number % 10);
        name = single;
    }
    if (!name && key < 128) {
        single[0] = (char)key;
        if (key_name(single) == key) name = single;
    }
    if (!name) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < sizeof(mods) / sizeof(mods[0]); ++i)
        if (modifiers & mods[i].mask) strcat(buffer, mods[i].name);
    strcat(buffer, name);
    if (strlen(buffer) >= size) return XXWIDGETS_INVALID_ARGUMENT;
    strcpy(text, buffer);
    return XXWIDGETS_OK;
}

static xxwidgets_status parse(const char *sequence, shortcut_binding *binding)
{
    char buffer[128], *part, *next;
    if (!sequence || strlen(sequence) >= sizeof(buffer)) return XXWIDGETS_INVALID_ARGUMENT;
    memcpy(buffer, sequence, strlen(sequence) + 1);
    binding->key = binding->modifiers = 0;
    part = trim(buffer);
    if (!part[0]) return XXWIDGETS_OK;
    while ((next = strchr(part, '+')) != NULL) {
        unsigned int modifier = 0;
        *next++ = 0;
        part = trim(part);
        if (word(part, "Ctrl") || word(part, "Control")) modifier = XXWIDGETS_MOD_CTRL;
        else if (word(part, "Alt") || word(part, "Option")) modifier = XXWIDGETS_MOD_ALT;
        else if (word(part, "Shift")) modifier = XXWIDGETS_MOD_SHIFT;
        else if (word(part, "Meta") || word(part, "Cmd") || word(part, "Command") || word(part, "Win")) modifier = XXWIDGETS_MOD_META;
        if (!modifier || (binding->modifiers & modifier)) return XXWIDGETS_INVALID_ARGUMENT;
        binding->modifiers |= modifier;
        part = trim(next);
    }
    binding->key = key_name(trim(part));
    return binding->key ? XXWIDGETS_OK : XXWIDGETS_INVALID_ARGUMENT;
}

xxwidgets_status xxwidgets_shortcut_parse(const char *sequence, unsigned int *key, unsigned int *modifiers)
{
    shortcut_binding binding;
    if (!key || !modifiers) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_status status = parse(sequence, &binding);
    if (status == XXWIDGETS_OK) {
        *key = binding.key;
        *modifiers = binding.modifiers;
    }
    return status;
}

static int table_action(int action)
{
    return action >= XXWIDGETS_VIEWER_TABLE_FOCUS;
}

static xxwidgets_status set_shortcuts(xxwidgets_widget *window, const xxwidgets_shortcut *shortcuts, size_t count, int viewers)
{
    shortcut_binding *bindings;
    size_t used = 0;
    if (!window || window->kind != XXWIDGETS_WINDOW || (!shortcuts && count) || count > SIZE_MAX / sizeof(*bindings)) return XXWIDGETS_INVALID_ARGUMENT;
    bindings = count ? (shortcut_binding *)malloc(count * sizeof(*bindings)) : NULL;
    if (count && !bindings) return XXWIDGETS_OUT_OF_MEMORY;
    for (size_t i = 0; i < count; ++i) {
        shortcut_binding binding;
        xxwidgets_status status = parse(shortcuts[i].sequence, &binding);
        binding.action = shortcuts[i].action;
        if (viewers && (binding.action < XXWIDGETS_VIEWER_HEX_REFRESH || binding.action > XXWIDGETS_VIEWER_TABLE_COPY_VISIBLE ||
                        (status == XXWIDGETS_OK && binding.key == XXWIDGETS_KEY_ESCAPE && !binding.modifiers)))
            status = XXWIDGETS_INVALID_ARGUMENT;
        if (status != XXWIDGETS_OK) {
            free(bindings);
            return status;
        }
        if (!binding.key) continue;
        for (size_t j = 0; j < used; ++j)
            if (bindings[j].key == binding.key && bindings[j].modifiers == binding.modifiers &&
                (!viewers || table_action(bindings[j].action) == table_action(binding.action))) {
                free(bindings);
                return XXWIDGETS_INVALID_ARGUMENT;
            }
        bindings[used++] = binding;
    }
    if (viewers) {
        free(window->viewer_shortcuts);
        window->viewer_shortcuts = bindings;
        window->viewer_shortcut_count = used;
    } else {
        free(window->shortcuts);
        window->shortcuts = bindings;
        window->shortcut_count = used;
    }
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_window_set_shortcuts(xxwidgets_widget *window, const xxwidgets_shortcut *shortcuts, size_t count)
{
    return set_shortcuts(window, shortcuts, count, 0);
}

xxwidgets_status xxwidgets_window_set_viewer_shortcuts(xxwidgets_widget *owner, const xxwidgets_shortcut *shortcuts, size_t count)
{
    return set_shortcuts(owner, shortcuts, count, 1);
}

/* Leave selection and clipboard keys to other controls, such as the
 * offset field, when the corresponding view does not have focus. */
static int viewer_focus(xxwidgets_widget *window, int action, void *view)
{
    (void)window;
    return action == 1 || action == XXWIDGETS_VIEWER_HEX_REFRESH || action == XXWIDGETS_VIEWER_HEX_OFFSET ||
           action == XXWIDGETS_VIEWER_TABLE_FOCUS || xxwidgets_widget_has_focus(view) != 0;
}

xxwidgets_status xxwidgets_install_viewer_shortcuts(const xxwidgets_widget *owner, xxwidgets_widget *dialog, xxwidgets_widget *view)
{
    int table = view->kind != XXWIDGETS_HEXVIEW;
    if (!owner->viewer_shortcuts) {
        static const xxwidgets_shortcut hex_keys[] = {{"Esc", 1}, {"F5", XXWIDGETS_VIEWER_HEX_REFRESH},
                                                     {"Ctrl+G", XXWIDGETS_VIEWER_HEX_OFFSET}, {"Meta+G", XXWIDGETS_VIEWER_HEX_OFFSET}};
        static const xxwidgets_shortcut table_keys[] = {{"Esc", 1}, {"Ctrl+F", XXWIDGETS_VIEWER_TABLE_FOCUS}, {"Meta+F", XXWIDGETS_VIEWER_TABLE_FOCUS}};
        return table ? xxwidgets_window_set_shortcuts(dialog, table_keys, sizeof(table_keys) / sizeof(*table_keys))
                     : xxwidgets_window_set_shortcuts(dialog, hex_keys, sizeof(hex_keys) / sizeof(*hex_keys));
    }
    /* Each modal gets a private copy and an unconditional Close binding.
     * An explicitly empty profile still suppresses the built-in keys. */
    if (owner->viewer_shortcut_count >= SIZE_MAX / sizeof(shortcut_binding)) return XXWIDGETS_OUT_OF_MEMORY;
    shortcut_binding *bindings = malloc((1 + owner->viewer_shortcut_count) * sizeof(*bindings));
    if (!bindings) return XXWIDGETS_OUT_OF_MEMORY;
    size_t count = 0;
    bindings[count++] = (shortcut_binding){XXWIDGETS_KEY_ESCAPE, 0, 1};
    for (size_t i = 0; i < owner->viewer_shortcut_count; ++i)
        if (table_action(owner->viewer_shortcuts[i].action) == table) bindings[count++] = owner->viewer_shortcuts[i];
    free(dialog->shortcuts);
    dialog->shortcuts = bindings;
    dialog->shortcut_count = count;
    if (!table) view->hex_custom_shortcuts = 1;
    return xxwidgets_window_set_shortcut_filter(dialog, viewer_focus, view);
}

xxwidgets_status xxwidgets_table_dialog_shortcut(int action, xxwidgets_widget *table, xxwidgets_widget *copy, xxwidgets_widget *visible)
{
    if (action == XXWIDGETS_VIEWER_TABLE_FOCUS) return xxwidgets_widget_focus(table);
    xxwidgets_widget *button = action == XXWIDGETS_VIEWER_TABLE_COPY ? copy : action == XXWIDGETS_VIEWER_TABLE_COPY_VISIBLE ? visible : NULL;
    if (button && xxwidgets_focusable(button)) xxwidgets_emit(button, XXWIDGETS_EVENT_CLICK, 0);
    return XXWIDGETS_OK;
}

size_t xxwidgets_window_shortcut_count(const xxwidgets_widget *window)
{
    return window && window->kind == XXWIDGETS_WINDOW ? window->shortcut_count : 0;
}

int xxwidgets_window_find_shortcut(const xxwidgets_widget *window, unsigned int key, unsigned int modifiers, int *action)
{
    if (!window || window->kind != XXWIDGETS_WINDOW || !action) return 0;
    key = upper(key);
    for (size_t i = 0; i < window->shortcut_count; ++i)
        if (window->shortcuts[i].key == key && window->shortcuts[i].modifiers == modifiers) {
            *action = window->shortcuts[i].action;
            return 1;
        }
    return 0;
}

int xxwidgets_display_shortcut_key(const xxwidgets_display_input *input, unsigned int *key, unsigned int *modifiers)
{
    static const char punctuation[] = "-=[]\\\0;'`,./"; /* HID usages 0x2d..0x38 */
    static const unsigned int navigation[] = {XXWIDGETS_KEY_INSERT, XXWIDGETS_KEY_HOME, XXWIDGETS_KEY_PAGEUP, XXWIDGETS_KEY_DELETE, XXWIDGETS_KEY_END,
                                              XXWIDGETS_KEY_PAGEDOWN, XXWIDGETS_KEY_RIGHT, XXWIDGETS_KEY_LEFT, XXWIDGETS_KEY_DOWN, XXWIDGETS_KEY_UP};
    static const unsigned int editing[] = {XXWIDGETS_KEY_ENTER, XXWIDGETS_KEY_ESCAPE, XXWIDGETS_KEY_BACKSPACE, XXWIDGETS_KEY_TAB, ' '};
    unsigned int usage, found = 0, mods = 0;
    if (!input || !key || !modifiers || input->type != XXWIDGETS_DISPLAY_KEY) return 0;
    usage = input->usage;
    if (usage >= 0x04 && usage <= 0x1d) found = 'A' + usage - 0x04;
    else if (usage >= 0x1e && usage <= 0x26) found = '1' + usage - 0x1e;
    else if (usage == 0x27) found = '0';
    else if (usage >= 0x28 && usage <= 0x2c) found = editing[usage - 0x28];
    else if (usage >= 0x2d && usage <= 0x38) found = (unsigned char)punctuation[usage - 0x2d];
    else if (usage >= 0x3a && usage <= 0x45) found = XXWIDGETS_KEY_F1 + usage - 0x3a;
    else if (usage >= 0x68 && usage <= 0x73) found = XXWIDGETS_KEY_F1 + 12 + usage - 0x68;
    else if (usage >= 0x49 && usage <= 0x52) found = navigation[usage - 0x49];
    else if (usage == 0x56) found = '-';
    else if (usage == 0x57) found = '+';
    if (!found) return 0;
    if (input->modifiers & 0x11u) mods |= XXWIDGETS_MOD_CTRL;
    if (input->modifiers & 0x22u) mods |= XXWIDGETS_MOD_SHIFT;
    if (input->modifiers & 0x44u) mods |= XXWIDGETS_MOD_ALT;
    if (input->modifiers & 0x88u) mods |= XXWIDGETS_MOD_META;
    *key = found;
    *modifiers = mods;
    return 1;
}

xxwidgets_status xxwidgets_window_set_shortcut_filter(xxwidgets_widget *window, xxwidgets_shortcut_filter_fn filter, void *user)
{
    if (!window || window->kind != XXWIDGETS_WINDOW) return XXWIDGETS_INVALID_ARGUMENT;
    window->shortcut_filter = filter;
    window->shortcut_filter_user = filter ? user : NULL;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_app_set_modal_cancel_shortcut(xxwidgets_app *app, const char *sequence, xxwidgets_modal_cancel_fn notify, void *user)
{
    unsigned int key = 0, modifiers = 0;
    if (!app) return XXWIDGETS_INVALID_ARGUMENT;
    if (notify && (!sequence || xxwidgets_shortcut_parse(sequence, &key, &modifiers) != XXWIDGETS_OK || !key))
        return XXWIDGETS_INVALID_ARGUMENT;
    app->modal_cancel_key = key;
    app->modal_cancel_modifiers = modifiers;
    app->modal_cancel = notify;
    app->modal_cancel_user = notify ? user : NULL;
    return XXWIDGETS_OK;
}

int xxwidgets_shortcut_dispatch(xxwidgets_widget *window, unsigned int key, unsigned int modifiers)
{
    if (!window || window->kind != XXWIDGETS_WINDOW || !window->visible || !window->enabled || window->app->quit || window->app->syncing ||
        (window->app->modal_window && window->app->modal_window != window))
        return 0;
    key = upper(key);
    if (window->app->shortcut_capture && window->app->modal_window == window && xxwidgets_widget_has_focus(window->app->shortcut_capture_widget) == 1 &&
        window->app->shortcut_capture(window->app->shortcut_capture_user, key, modifiers))
        return 1;
    for (size_t i = 0; i < window->shortcut_count; ++i) {
        const shortcut_binding *binding = &window->shortcuts[i];
        if (binding->key == key && binding->modifiers == modifiers) {
            int action = binding->action;
            if (window->shortcut_filter && !window->shortcut_filter(window, action, window->shortcut_filter_user)) return 0;
            xxwidgets_emit(window, XXWIDGETS_EVENT_SHORTCUT, action);
            return 1;
        }
    }
    xxwidgets_app *app = window->app;
    if (app->modal_window == window && app->modal_cancel && key == app->modal_cancel_key && modifiers == app->modal_cancel_modifiers) {
        app->modal_cancel(app->modal_cancel_user);
        if (app->modal_window == window) xxwidgets_emit(window, XXWIDGETS_EVENT_CLOSE, 0);
        return 1;
    }
    return 0;
}

static int command_contains(const char *haystack, const char *term, size_t length)
{
    if (!haystack) return 0;
    for (; *haystack; ++haystack) {
        size_t i;
        for (i = 0; i < length; ++i) {
            unsigned char a = (unsigned char)haystack[i], b = (unsigned char)term[i];
            if (!a) break;
            if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
            if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
            if (a != b) break;
        }
        if (i == length) return 1;
    }
    return 0;
}
int xxwidgets_command_matches(const xxwidgets_command_item *item, const char *filter)
{
    if (!item || !item->label || !filter) return 0;
    for (const char *term = filter; *term;) {
        while (*term == ' ' || *term == '\t') ++term;
        const char *end = term;
        while (*end && *end != ' ' && *end != '\t') ++end;
        size_t length = (size_t)(end - term);
        if (length && !command_contains(item->label, term, length) && !command_contains(item->detail, term, length) && !command_contains(item->shortcut, term, length))
            return 0;
        term = end;
    }
    return 1;
}
