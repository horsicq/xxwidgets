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

#ifndef XXWIDGETS_SHORTCUTS_DIALOG_H
#define XXWIDGETS_SHORTCUTS_DIALOG_H

#include "xxwidgets/xxwidgets.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One row of the read-only Shortcuts dialog. */
typedef struct xxwidgets_shortcut_entry {
    const char *name; /* action name, already translated, UTF-8 */
    const char *key;  /* key sequence as shown, e.g. "Ctrl+O" ("" for none) */
} xxwidgets_shortcut_entry;

/* Modal "Shortcuts" dialog: a "Filter" box over a Name | Shortcut table (the
 * TABLE kind) and Close. Typing in Filter keeps the rows whose name or key
 * contains it (case-insensitive). Read-only; see xxwidgets_shortcuts_editor.
 * Entries are borrowed for the call; 0..4096 of them, valid UTF-8. Owner,
 * modality and reentrancy rules are those of xxwidgets_text_dialog. */
XXWIDGETS_API xxwidgets_status xxwidgets_shortcuts_dialog(xxwidgets_widget *owner, const xxwidgets_shortcut_entry *entries, size_t count);

/* One action of the Shortcuts Editor. */
typedef struct xxwidgets_shortcut_edit {
    const char *name;        /* action name, already translated, UTF-8 */
    const char *default_key; /* its standard sequence; NULL or "" for none */
    char key[XXWIDGETS_SHORTCUT_TEXT_MAX]; /* in: the current sequence; out: the chosen one; "" for none */
} xxwidgets_shortcut_edit;

/* Modal "Shortcuts Editor": the same filtered table, and a Shortcut field for
 * the selected row. A combination pressed in the field (Ctrl, Alt or Meta with
 * a key, or a function key) is taken at once, Backspace or Delete clears it,
 * and "Clear", "Default" and "Reset All" do what they say. A combination that
 * another action has is refused and the action named, so the list never holds
 * duplicates. OK stores the keys in entries and sets *accepted to 1; Cancel,
 * Escape and closing leave entries alone (*accepted 0). The host installs and
 * saves the result (xxwidgets_window_set_shortcuts, xx_shortcuts_save).
 * Every key must parse and be unique, else INVALID_ARGUMENT. Other rules are
 * those of xxwidgets_shortcuts_dialog. */
XXWIDGETS_API xxwidgets_status xxwidgets_shortcuts_editor(xxwidgets_widget *owner, xxwidgets_shortcut_edit *entries, size_t count, int *accepted);

/* Optional symmetric predicate for actions in mutually exclusive focus scopes.
 * Indices refer to the original entries, independent of the current filter.
 * NULL keeps the ordinary editor's global uniqueness rule. */
typedef int (*xxwidgets_shortcut_share_fn)(size_t first, size_t second);
XXWIDGETS_API xxwidgets_status xxwidgets_shortcuts_editor_scoped(xxwidgets_widget *owner, xxwidgets_shortcut_edit *entries, size_t count, int *accepted, xxwidgets_shortcut_share_fn can_share);

#ifdef __cplusplus
}
#endif
#endif
