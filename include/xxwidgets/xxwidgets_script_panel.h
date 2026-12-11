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

#ifndef XXWIDGETS_SCRIPT_PANEL_H
#define XXWIDGETS_SCRIPT_PANEL_H

#include "xxwidgets/xxwidgets.h"

#ifdef __cplusplus
extern "C" {
#endif

/* An advanced-run panel for script-driven tools (an unpacker's "Advanced"
 * view), from top to bottom:
 *   - an "Output directory" bar (an xxwidgets_file_name_bar with a folder
 *     Browse button and no Recent list);
 *   - "Script": a framed combobox of the scripts the application lists and,
 *     under it, the chosen script's description;
 *   - "Settings": a Name / Value / Default table of the script's options,
 *     with an edit row under it (the selected option's name, its value, Set
 *     and Default). Set (or Return in the value) stores the value; Default
 *     sets every setting to its default. A changed row's name is marked with "*".
 * Options use xxdebugscript's syntax, 'NAME=value; NAME="text";'; values
 * are shown and edited as written there (quotes included for text).
 * The panel lives in a WINDOW and is laid out with set_bounds in layout units
 * (xxwidgets_widget_set_frame). Conventions: see xxwidgets_value_field.h. */
typedef struct xxwidgets_script_panel xxwidgets_script_panel;

typedef enum xxwidgets_script_panel_control_id {
    XXWIDGETS_SCRIPT_PANEL_OUTPUT_PATH = 0, /* EDIT, the output bar's path */
    XXWIDGETS_SCRIPT_PANEL_OUTPUT_BROWSE,   /* BUTTON, the output bar's Browse */
    XXWIDGETS_SCRIPT_PANEL_SCRIPT_CAPTION,  /* LABEL "Script" */
    XXWIDGETS_SCRIPT_PANEL_SCRIPT_FRAME,    /* GROUP; NULL on a backend without GROUP */
    XXWIDGETS_SCRIPT_PANEL_SCRIPT,          /* COMBOBOX */
    XXWIDGETS_SCRIPT_PANEL_DESCRIPTION,     /* LABEL */
    XXWIDGETS_SCRIPT_PANEL_SETTINGS_CAPTION, /* LABEL "Settings" */
    XXWIDGETS_SCRIPT_PANEL_SETTINGS,        /* TABLE Name / Value / Default */
    XXWIDGETS_SCRIPT_PANEL_NAME,            /* LABEL, the selected option */
    XXWIDGETS_SCRIPT_PANEL_VALUE,           /* EDIT */
    XXWIDGETS_SCRIPT_PANEL_SET,             /* BUTTON "Set" */
    XXWIDGETS_SCRIPT_PANEL_DEFAULT,           /* BUTTON "Default" */
    XXWIDGETS_SCRIPT_PANEL_CONTROL_COUNT
} xxwidgets_script_panel_control_id;

typedef enum xxwidgets_script_panel_action {
    XXWIDGETS_SCRIPT_PANEL_ACTION_NONE = 0,  /* handled inside the panel */
    XXWIDGETS_SCRIPT_PANEL_ACTION_SCRIPT,    /* another script was chosen: show its description and settings */
    XXWIDGETS_SCRIPT_PANEL_ACTION_BROWSE,    /* Browse clicked: the application opens a folder dialog */
    XXWIDGETS_SCRIPT_PANEL_ACTION_CHANGED,   /* a setting was set or reset */
    XXWIDGETS_SCRIPT_PANEL_ACTION_INVALID    /* Set refused the value (empty, or a newline) */
} xxwidgets_script_panel_action;

#define XXWIDGETS_SCRIPT_PANEL_MAX_OPTIONS 64

XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_create(xxwidgets_widget *owner, xxwidgets_script_panel **out);
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_destroy(xxwidgets_script_panel *panel);
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_set_bounds(xxwidgets_script_panel *panel, xxwidgets_rect units);
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_get_minimum_size(xxwidgets_script_panel *panel, int *width, int *height);
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_set_visible(xxwidgets_script_panel *panel, int visible);
/* Borrowed; NULL for an id the panel does not have. */
XXWIDGETS_API xxwidgets_widget *xxwidgets_script_panel_control(const xxwidgets_script_panel *panel, xxwidgets_script_panel_control_id control);

/* The scripts (UTF-8 labels, copied); selects index (clamped) without an
 * event. count 0 clears the list, the description and the settings. */
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_set_scripts(xxwidgets_script_panel *panel, const char *const *scripts, size_t count, size_t index);
/* The chosen script's index, or -1 when the list is empty. */
XXWIDGETS_API int xxwidgets_script_panel_get_script(const xxwidgets_script_panel *panel);
/* The chosen script's description and default options (both copied; NULL
 * is empty). Every setting starts at its default. INVALID_ARGUMENT when the
 * options do not parse or have more than XXWIDGETS_SCRIPT_PANEL_MAX_OPTIONS. */
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_set_script_info(xxwidgets_script_panel *panel, const char *description, const char *default_options);
/* Settings that differ from their defaults, as 'NAME=value; ...' (all of
 * them when all is 1); "" when none. widget_get_text conventions. */
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_get_options(const xxwidgets_script_panel *panel, int all, char *buffer, size_t capacity, size_t *required);
/* Sets one setting's value as written (e.g. "0x100", "\"out.bin\""):
 * INVALID_ARGUMENT for an unknown name. */
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_set_option(xxwidgets_script_panel *panel, const char *name, const char *value);
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_reset_options(xxwidgets_script_panel *panel);
XXWIDGETS_API size_t xxwidgets_script_panel_option_count(const xxwidgets_script_panel *panel);

XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_set_output(xxwidgets_script_panel *panel, const char *path);
XXWIDGETS_API xxwidgets_status xxwidgets_script_panel_get_output(xxwidgets_script_panel *panel, char *buffer, size_t capacity, size_t *required);

/* 1 when event belongs to the panel; *action says what the application
 * should do (NONE when the panel handled it). */
XXWIDGETS_API int xxwidgets_script_panel_handle_event(xxwidgets_script_panel *panel, const xxwidgets_event *event, xxwidgets_script_panel_action *action);

#ifdef __cplusplus
}
#endif

#endif
