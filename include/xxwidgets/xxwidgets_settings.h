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

#ifndef XXWIDGETS_SETTINGS_H
#define XXWIDGETS_SETTINGS_H

#include "xxwidgets.h"
#include "xxwidgets_font_options.h"
#include "xxwidgets_shortcuts_dialog.h"
#include "xxfclib/settings/xx_settings.h"
#include "xxfclib/settings/xx_shortcuts.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xxwidgets_setting_option {
    const char *label; /* UTF-8 checkbox label. */
    const char *key;   /* xxfclib slash-separated settings key. */
    int default_value; /* 0 or 1, used for missing or non-boolean values. */
} xxwidgets_setting_option;

typedef struct xxwidgets_shortcut_action {
    const char *name;
    int action;
} xxwidgets_shortcut_action;

/* Install a loaded named shortcut list using the application's action map.
 * Unknown names are ignored. Empty sequences disable actions. Installation
 * has the same validation/transactional behavior as window_set_shortcuts. */
xxwidgets_status xxwidgets_settings_install_shortcuts(xxwidgets_widget *window, const xx_shortcuts *shortcuts, const xxwidgets_shortcut_action *actions, size_t count);

/* Optional xxwidgets::settings adapter. The caller owns and loads the store.
 * Reads typed booleans; missing/non-boolean values use default_value. */
int xxwidgets_settings_get_bool(const xx_settings *settings, const char *key, int default_value);
/* Set a typed boolean and save immediately. Invalid keys/values are rejected.
 * On failure, the previous in-memory value is restored when possible. Native
 * stores may report an I/O error after writing some keys. */
xxwidgets_status xxwidgets_settings_set_bool(xx_settings *settings, const char *key, int value);
/* Common modal options form backed by xxfclib settings. Supports 0..16 unique
 * keys. OK writes typed booleans and saves; accepted is 1 only after success.
 * Cancel/Escape/close never modifies the store. Failure restores previous
 * in-memory values when possible. Same UI-thread rules as options_dialog. */
xxwidgets_status xxwidgets_settings_options_dialog(xxwidgets_widget *owner, const char *title, xx_settings *settings, const xxwidgets_setting_option *options,
                                                   size_t count, int *accepted);

/* Texts. get returns 1 and the stored string, or 0 and "" when there is none
 * or it does not fit. set saves at once and leaves the store alone when
 * nothing changes; "" removes the key: the default again. */
int xxwidgets_settings_get_text(const xx_settings *settings, const char *key, char *text, size_t capacity);
xxwidgets_status xxwidgets_settings_set_text(xx_settings *settings, const char *key, const char *text);

/* The program's fonts, one key per role: prefix followed by Controls, Tables,
 * Trees, Text, Hex or Disasm, as "size,bold,italic,family". Only fonts that
 * differ from the defaults are stored; damaged ones are read as the default. */
void xxwidgets_settings_get_fonts(const xx_settings *settings, const char *prefix, xxwidgets_font_options *fonts);
xxwidgets_status xxwidgets_settings_set_fonts(xx_settings *settings, const char *prefix, const xxwidgets_font_options *fonts);

/* A window's size, "width,height" in the caller's units. get returns 0 for a
 * missing or damaged one and leaves width and height alone. */
int xxwidgets_settings_get_size(const xx_settings *settings, const char *key, int *width, int *height);
xxwidgets_status xxwidgets_settings_set_size(xx_settings *settings, const char *key, int width, int height);

/* Keyboard shortcuts the user can change.
 *
 * A program lists its commands once and keeps an xxwidgets_shortcut_set:
 *
 *     static const xxwidgets_shortcut_command commands[] = {
 *         {"open", XXTR_NOOP("Open"), "Ctrl+O", ACTION_OPEN}, ...};
 *     xxwidgets_shortcut_set_load(&set, commands, count, settings, "Shortcuts/");
 *     xxwidgets_shortcut_set_install(&set, window, NULL, 0);
 *     ... xxwidgets_shortcut_set_edit(&set, window, settings, "Shortcuts/", &accepted);
 *
 * The store holds only what differs from the standard keys (prefix + id;
 * "None" for a command without one), so a later standard key still reaches
 * the user. commands and their strings are borrowed for the set's lifetime. */
#define XXWIDGETS_SHORTCUT_COMMANDS_MAX 64
typedef struct xxwidgets_shortcut_command {
    const char *id;       /* names it in the store: unique, without '/' */
    const char *name;     /* shown in the editor, through xxwidgets_tr */
    const char *sequence; /* the standard key; "" for none */
    int action;           /* the value of its XXWIDGETS_EVENT_SHORTCUT */
} xxwidgets_shortcut_command;
typedef struct xxwidgets_shortcut_set {
    const xxwidgets_shortcut_command *commands;
    size_t count;
    char keys[XXWIDGETS_SHORTCUT_COMMANDS_MAX][XXWIDGETS_SHORTCUT_TEXT_MAX]; /* in use, as xxwidgets_shortcut_format writes them */
} xxwidgets_shortcut_set;

/* The standard keys with the user's over them. The user's win: a standard key
 * the user gave to another command is dropped. Damaged entries are ignored.
 * settings may be NULL. INVALID_ARGUMENT for a bad or repeated standard key. */
xxwidgets_status xxwidgets_shortcut_set_load(xxwidgets_shortcut_set *set, const xxwidgets_shortcut_command *commands, size_t count, const xx_settings *settings,
                                             const char *prefix);
xxwidgets_status xxwidgets_shortcut_set_save(const xxwidgets_shortcut_set *set, xx_settings *settings, const char *prefix);
/* Bind the set, and fixed keys the user cannot change (such as Tab), to window. */
xxwidgets_status xxwidgets_shortcut_set_install(const xxwidgets_shortcut_set *set, xxwidgets_widget *window, const xxwidgets_shortcut *fixed, size_t fixed_count);
/* The key of action in use, "" for none. */
const char *xxwidgets_shortcut_set_key(const xxwidgets_shortcut_set *set, int action);
/* The Shortcuts Editor for the set. OK changes and saves it (settings may be
 * NULL); the caller then installs it. A failed save keeps the new keys for
 * this run and returns its status with *accepted 1. */
xxwidgets_status xxwidgets_shortcut_set_edit(xxwidgets_shortcut_set *set, xxwidgets_widget *owner, xx_settings *settings, const char *prefix, int *accepted);
/* The same through an options dialog: get_edits fills set->count entries for
 * xxwidgets_options_page_shortcuts, set_edits takes them back (it saves
 * nothing) and returns whether a key changed. */
void xxwidgets_shortcut_set_get_edits(const xxwidgets_shortcut_set *set, xxwidgets_shortcut_edit *edits);
int xxwidgets_shortcut_set_set_edits(xxwidgets_shortcut_set *set, const xxwidgets_shortcut_edit *edits);
/* A caption that names a command's standard key, "Scan (Ctrl+R)" or
 * "Reset / Ctrl+R", with the key in use instead; without a key the brackets
 * or the slash go too. text is already translated. */
void xxwidgets_shortcut_set_caption(const xxwidgets_shortcut_set *set, int action, const char *text, char *caption, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
