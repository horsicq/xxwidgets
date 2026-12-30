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

#ifndef XXWIDGETS_SCAN_PANEL_H
#define XXWIDGETS_SCAN_PANEL_H

#include "xxwidgets/xxwidgets.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xxwidgets_scan_panel xxwidgets_scan_panel;

typedef enum xxwidgets_scan_panel_control_id {
    XXWIDGETS_SCAN_PANEL_FLAGS = 0,
    XXWIDGETS_SCAN_PANEL_DATABASES,
    XXWIDGETS_SCAN_PANEL_SCAN,
    XXWIDGETS_SCAN_PANEL_REPORT,
    XXWIDGETS_SCAN_PANEL_RESULTS,
    XXWIDGETS_SCAN_PANEL_FLAGS_LABEL,
    XXWIDGETS_SCAN_PANEL_DATABASES_LABEL,
    XXWIDGETS_SCAN_PANEL_FILE_TYPE,
    XXWIDGETS_SCAN_PANEL_FILE_TYPE_LABEL,
    XXWIDGETS_SCAN_PANEL_INCLUDE_TAGS,
    XXWIDGETS_SCAN_PANEL_EXCLUDE_TAGS,
    XXWIDGETS_SCAN_PANEL_INCLUDE_TAGS_LABEL,
    XXWIDGETS_SCAN_PANEL_EXCLUDE_TAGS_LABEL,
    XXWIDGETS_SCAN_PANEL_SIGNATURES,
    XXWIDGETS_SCAN_PANEL_DIRECTORY,
    XXWIDGETS_SCAN_PANEL_LOG,
    XXWIDGETS_SCAN_PANEL_ELAPSED,
    XXWIDGETS_SCAN_PANEL_ENDIANNESS_LABEL,
    XXWIDGETS_SCAN_PANEL_ENDIANNESS,
    XXWIDGETS_SCAN_PANEL_MODE_LABEL,
    XXWIDGETS_SCAN_PANEL_MODE,
    XXWIDGETS_SCAN_PANEL_ARCHITECTURE_LABEL,
    XXWIDGETS_SCAN_PANEL_ARCHITECTURE,
    XXWIDGETS_SCAN_PANEL_TYPE_LABEL,
    XXWIDGETS_SCAN_PANEL_TYPE,
    /* Row E (XXWIDGETS_SCAN_PANEL_ENGINE_ROW); hidden with options 0. */
    XXWIDGETS_SCAN_PANEL_ENGINE,
    XXWIDGETS_SCAN_PANEL_ENGINE_LABEL,
    XXWIDGETS_SCAN_PANEL_CONTROL_COUNT
} xxwidgets_scan_panel_control_id;

enum {
    XXWIDGETS_SCAN_DEEP = 1u << 0,
    XXWIDGETS_SCAN_HEURISTIC = 1u << 1,
    XXWIDGETS_SCAN_VERBOSE = 1u << 2,
    XXWIDGETS_SCAN_AGGRESSIVE = 1u << 3,
    XXWIDGETS_SCAN_HIDE_UNKNOWN = 1u << 4,
    XXWIDGETS_SCAN_FORMAT = 1u << 5,
    /* Deprecated: there is no extra database any more. Setters accept this
     * bit and ignore it; getters never return it. */
    XXWIDGETS_SCAN_DATABASE_EXTRA = 1u << 0,
    XXWIDGETS_SCAN_DATABASE_CUSTOM = 1u << 1
};

/* Complete scan UI laid out like Detect It Easy's: the file type ("Scan")
 * with the file's Endianness, Mode, Architecture and Type on top, the result
 * tree, then Signatures, Flags, Database, the include/exclude tag filters and
 * a tall Scan button, and below them Directory, Log, the report (">") and the
 * scan time. The Flags, Database and tag labels exist but stay hidden: their
 * combo boxes name themselves. The application supplies the scan engine.
 * Bounds use text cells, require width >= 44 and height >= 14. Children belong
 * to the owner WINDOW and events use its app callback. Destroy the panel before
 * its owner/app; borrowed control handles must not be destroyed separately.
 * BUTTON clicks are handled by the application; call show_report after polling.
 */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_create(xxwidgets_widget *owner, xxwidgets_rect bounds, xxwidgets_scan_panel **out_panel);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_destroy(xxwidgets_scan_panel *panel);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_rect(xxwidgets_scan_panel *panel, xxwidgets_rect bounds);
/* Shows or hides every control; the labels DIE does without stay hidden. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_visible(xxwidgets_scan_panel *panel, int visible);
/* Borrowed handles also allow an application to place controls using pixels.
 * FILE_TYPE is a normal COMBOBOX initially containing selected "Automatic"
 * with UINT64 value 0. Replace its records using xxwidgets_combobox_set_records
 * and handle its SELECT event in the application to rescan the current file.
 * Labels and values use the regular combo ownership and selection contract. */
XXWIDGETS_API xxwidgets_widget *xxwidgets_scan_panel_control(const xxwidgets_scan_panel *panel, xxwidgets_scan_panel_control_id control);

/* Flags use the six bits above. The Database check selects Custom; the main
 * database is always used. Setters emit no input events. Defaults are
 * Deep/Heuristic/Verbose and Custom. Invalid bits are rejected; the deprecated
 * EXTRA bit is accepted and ignored, and get_databases never returns it.
 */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_flags(xxwidgets_scan_panel *panel, unsigned int flags);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_get_flags(const xxwidgets_scan_panel *panel, unsigned int *flags);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_databases(xxwidgets_scan_panel *panel, unsigned int databases);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_get_databases(const xxwidgets_scan_panel *panel, unsigned int *databases);

/* Populates the include/exclude checkbox combo boxes from a semicolon-separated
 * UTF-8 tag catalog. A successful replacement updates both controls atomically
 * and clears both selections. An empty catalog disables both controls; a
 * nonempty catalog enables them. The getters join checked tags with semicolons;
 * required includes the terminating NUL. A NULL buffer with zero capacity
 * queries the required size. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_available_tags(xxwidgets_scan_panel *panel, const char *tags);
/* Checks the records named by the two semicolon-separated lists. Unknown
 * names are ignored; NULL is empty. Call after set_available_tags. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_tag_filters(xxwidgets_scan_panel *panel, const char *include_tags, const char *exclude_tags);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_get_include_tags(const xxwidgets_scan_panel *panel, char *buffer, size_t capacity, size_t *required);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_get_exclude_tags(const xxwidgets_scan_panel *panel, char *buffer, size_t capacity, size_t *required);

/* Compact format root -> Type: Name (Version) [Info] leaves. file_label is
 * the detected format, e.g. PE32. NULL fields are empty. For nested scans use
 * set_tree with explicit parent indexes; the full text report stays separate. */
/* Uses xxfclib's XScanEngine color rules; accepts presentation heuristic prefixes. */
XXWIDGETS_API xxwidgets_tree_color xxwidgets_scan_result_color(const char *type);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_tree(xxwidgets_scan_panel *panel, const xxwidgets_tree_node *nodes, const xxwidgets_tree_color *colors,
                                                             size_t node_count, size_t detection_count, const char *report);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_results(xxwidgets_scan_panel *panel, const char *file_label, const xxwidgets_scan_result *results, size_t count,
                                                                const char *report);
/* What the format parser says about the scanned file, shown above the
 * results; NULL or "" leaves a field empty. Cleared with the results. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_file_info(xxwidgets_scan_panel *panel, const char *endianness, const char *mode, const char *architecture,
                                                                  const char *type);
/* ELAPSED is a Timings button in both layouts. A negative value clears the
 * duration. The application opens the details after polling returns. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_elapsed(xxwidgets_scan_panel *panel, long long msec);
typedef struct xxwidgets_scan_timing {
    const char *script;
    long long duration_ms;
} xxwidgets_scan_timing;
/* Read-only list ordered by descending duration. Copy row (Ctrl/Meta+C) or
 * Copy visible sends tab-separated values to the clipboard. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_timings_dialog(xxwidgets_widget *owner, const xxwidgets_scan_timing *rows, size_t count);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_clear(xxwidgets_scan_panel *panel);
XXWIDGETS_API size_t xxwidgets_scan_panel_count(const xxwidgets_scan_panel *panel);
/* required includes NUL; short output remains valid UTF-8. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_get_report(const xxwidgets_scan_panel *panel, char *buffer, size_t capacity, size_t *required);
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_show_report(xxwidgets_scan_panel *panel);
/* Borrowed read-only preview while the app's scan report dialog is active.
 * NULL for other dialogs. Do not retain across event loop iterations. */
XXWIDGETS_API const xxwidgets_widget *xxwidgets_scan_report_view(const xxwidgets_app *app);

/* Main-window options, for xxwidgets_die_main_panel. Options 0 (the default)
 * keep the cell layout above unchanged: ENGINE and ENGINE_LABEL exist but stay
 * hidden. ENGINE is a COMBOBOX "Automatic" (record value 0) / "Detect It Easy
 * (DiE)" (1), tooltip "Scan engine"; its SELECT is the application's to
 * handle (xxwidgets_widget_set_value selects without an event). ENGINE_LABEL
 * is its caption "Scan".
 * With ENGINE_ROW on a backend with XXWIDGETS_VALUE, ENDIANNESS, MODE,
 * ARCHITECTURE and TYPE (tooltip = caption) return VALUE controls
 * instead of the LABELs options 0 shows (without VALUE the LABELs are
 * centred); set_file_info fills both, so a handle taken
 * before set_options keeps its text. Every captioned box of row
 * E gets a GROUP frame where the backend has GROUP. set_rect (cells) places
 * only what options 0 shows; use set_bounds with other options. */
enum {
    /* Row E: the Scan engine combo, then Endianness, Mode, Architecture and
     * Type as captioned VALUE boxes. */
    XXWIDGETS_SCAN_PANEL_ENGINE_ROW = 1u << 0,
    /* FILE_TYPE and its label stay hidden (the file header shows File type). */
    XXWIDGETS_SCAN_PANEL_HIDE_FILE_TYPE = 1u << 1,
    /* Flags and Database always read "Flags" and "Database"
     * (xxwidgets_checkcombobox_set_fixed_caption). */
    XXWIDGETS_SCAN_PANEL_FIXED_CAPTIONS = 1u << 2,
    /* The include/exclude tag filters stay hidden. */
    XXWIDGETS_SCAN_PANEL_HIDE_TAG_FILTERS = 1u << 3,
    /* With ENGINE_ROW, the Scan engine box stays hidden and Endianness, Mode,
     * Architecture and Type share row E (for a program with one engine). */
    XXWIDGETS_SCAN_PANEL_HIDE_ENGINE = 1u << 4,
    /* The Signatures button stays hidden; Flags starts the scan bar. */
    XXWIDGETS_SCAN_PANEL_HIDE_SIGNATURES = 1u << 5,
    /* The Directory button stays hidden; Log starts the second bar row. */
    XXWIDGETS_SCAN_PANEL_HIDE_DIRECTORY = 1u << 6
};
/* Shows, hides and restyles controls for options; emits no events. Unknown
 * bits: INVALID_ARGUMENT. Lay out again (set_bounds) after a change. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_options(xxwidgets_scan_panel *panel, unsigned int options);
XXWIDGETS_API unsigned int xxwidgets_scan_panel_get_options(const xxwidgets_scan_panel *panel);
/* Frame mode: lays rows E (with ENGINE_ROW; without it the File type and
 * file-info captions and LABELs, unframed), F (the tree, which takes every
 * extra unit of height) and G (the scan bar, bottom-aligned) out within
 * units through xxwidgets_widget_set_frame. A size below the minimum is laid
 * out at the minimum. On failure the controls keep their previous frames.
 * set_rect keeps the cell layout. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_set_bounds(xxwidgets_scan_panel *panel, xxwidgets_rect units);
/* Smallest size of the frame-mode layout for the current options. */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_get_minimum_size(xxwidgets_scan_panel *panel, int *width, int *height);
/* Size at which every frame-mode control has its preferred (Qt) width; the
 * height is the minimum height (the tree takes any extra). */
XXWIDGETS_API xxwidgets_status xxwidgets_scan_panel_get_preferred_size(xxwidgets_scan_panel *panel, int *width, int *height);

#ifdef __cplusplus
}
#endif
#endif
