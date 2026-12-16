/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_CODEVIEW_H
#define XXWIDGETS_CODEVIEW_H
#include "xxwidgets.h"
#include "xxwidgets_code_highlighter.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Create with XXWIDGETS_CODEVIEW (check xxwidgets_app_supports_kind: the
 * Win32, GTK, Cocoa and terminal backends have it). A monospace source view:
 * UTF-8 text (CRLF/CR normalized to LF, at most 8 MiB, invalid UTF-8
 * rejected), a line-number gutter, no wrapping, vertical and horizontal
 * scrolling, caret and selection by keyboard and mouse, Ctrl+C copy and
 * Ctrl+A select all. It is read-only unless set_editable turns on editing.
 * Byte offsets must be Unicode scalar boundaries; lines are one-based.
 * Setters emit no events. User caret/selection moves emit SELECT with the
 * caret byte offset as value; user edits emit CHANGE. The initial text is the
 * text given to xxwidgets_widget_create; xxwidgets_widget_set_text equals
 * xxwidgets_codeview_set_text. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_text(xxwidgets_widget *, const char *utf8);
/* Normalized text, borrowed until the next text change or destruction. */
XXWIDGETS_API const char *xxwidgets_codeview_text(const xxwidgets_widget *);
XXWIDGETS_API size_t xxwidgets_codeview_line_count(const xxwidgets_widget *);
/* Byte range of a one-based line without its LF. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_line_range(const xxwidgets_widget *, size_t line, size_t *offset, size_t *length);

/* NULL = plain text. user goes to the highlighter's create (or is its state
 * when it has no create). The previous highlighter state is destroyed. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_highlighter(xxwidgets_widget *, const xxwidgets_code_highlighter *, void *user);
XXWIDGETS_API const xxwidgets_code_highlighter *xxwidgets_codeview_highlighter(const xxwidgets_widget *);
/* Copied. NULL restores xxwidgets_code_theme_default(). */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_theme(xxwidgets_widget *, const xxwidgets_code_theme *);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_get_theme(const xxwidgets_widget *, xxwidgets_code_theme *);
/* Style of a byte (the LF ending a line included); TEXT past the end. */
XXWIDGETS_API uint32_t xxwidgets_codeview_style_at(const xxwidgets_widget *, size_t byte_offset);

/* Display options. Tab stops every tab_width columns (1..16, default 4). */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_line_numbers(xxwidgets_widget *, int visible);
XXWIDGETS_API int xxwidgets_codeview_line_numbers(const xxwidgets_widget *);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_tab_width(xxwidgets_widget *, unsigned int columns);
XXWIDGETS_API unsigned int xxwidgets_codeview_tab_width(const xxwidgets_widget *);

/* Caret and selection. The selection runs from the anchor to the caret. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_selection(xxwidgets_widget *, size_t offset, size_t length);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_get_selection(const xxwidgets_widget *, size_t *offset, size_t *length);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_cursor(xxwidgets_widget *, size_t byte_offset);
XXWIDGETS_API size_t xxwidgets_codeview_cursor(const xxwidgets_widget *);
/* One-based caret line and expanded display column. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_position(const xxwidgets_widget *, size_t *line, size_t *column);
XXWIDGETS_API size_t xxwidgets_codeview_current_line(const xxwidgets_widget *);
/* Copies the selection to the clipboard: UNAVAILABLE without a selection or
 * a backend clipboard. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_copy(xxwidgets_widget *);
/* ASCII case-insensitive matching is optional; UTF-8 matching otherwise
 * exact. Searching starts after the selection (backwards: before it), wraps
 * once and selects the match. UNAVAILABLE: no match, nothing changes. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_find(xxwidgets_widget *, const char *text, int match_case, int backwards);

/* Scrolling. go_to_line puts the caret at the line start and shows the line;
 * ensure_line_visible scrolls the least amount that shows it. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_go_to_line(xxwidgets_widget *, size_t line);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_ensure_line_visible(xxwidgets_widget *, size_t line);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_first_visible_line(xxwidgets_widget *, size_t line);
XXWIDGETS_API size_t xxwidgets_codeview_first_visible_line(const xxwidgets_widget *);

/* Line markers: background colors over one-based inclusive line ranges, e.g.
 * the lines of the selected function. Copied; up to 65536; ranges may
 * overlap (a later one wins). The current marker is drawn over all of them.
 * Colors as in xxwidgets_code_style_colors; DEFAULT dark color derives one.
 * Every text change clears the markers, the current marker and the debug
 * markers. */
typedef struct xxwidgets_code_marker {
    size_t first_line, last_line;
    uint32_t background, dark_background;
} xxwidgets_code_marker;
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_markers(xxwidgets_widget *, const xxwidgets_code_marker *markers, size_t count);
XXWIDGETS_API size_t xxwidgets_codeview_marker_count(const xxwidgets_widget *);
/* NULL clears it. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_current_marker(xxwidgets_widget *, const xxwidgets_code_marker *marker);
/* Debug overlay: breakpoint dots in the gutter on copied, unique one-based
 * lines (up to 4096) and an execution arrow/background on execution_line (0:
 * none). */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_debug_markers(xxwidgets_widget *, const size_t *breakpoint_lines, size_t count, size_t execution_line);
/* Background color drawn on a one-based line (marker, current marker or
 * execution line) for a light (dark=0) or dark appearance;
 * XXWIDGETS_CODE_COLOR_DEFAULT when the line has none. */
XXWIDGETS_API uint32_t xxwidgets_codeview_line_background(const xxwidgets_widget *, size_t line, int dark);

/* Editing (off by default): typing inserts, Tab inserts spaces to the next
 * tab stop, Enter keeps the line's indentation, Backspace/Delete, Ctrl+X/V
 * and a bounded undo/redo history. Setting text resets the history and the
 * savepoint. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_editable(xxwidgets_widget *, int editable);
XXWIDGETS_API int xxwidgets_codeview_editable(const xxwidgets_widget *);
/* Replaces the selection (UNAVAILABLE when not editable). */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_insert(xxwidgets_widget *, const char *utf8);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_undo(xxwidgets_widget *);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_redo(xxwidgets_widget *);
XXWIDGETS_API int xxwidgets_codeview_modified(const xxwidgets_widget *);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_mark_saved(xxwidgets_widget *);
#ifdef __cplusplus
}
#endif
#endif
