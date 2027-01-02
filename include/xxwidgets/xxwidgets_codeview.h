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
/* Read-only CODEVIEW byte listings. Pass increasing non-overlapping offsets
 * into the normalized UTF-8 text, each pointing to two ASCII hex digits.
 * The offsets are copied. Any pair touched by a nonempty selection is
 * highlighted in full and copied as uppercase hex, separated by spaces.
 * With an empty selection, Copy uses the byte under the caret. Other text
 * is excluded. get_selection still reports the raw text range.
 * Set count to zero, replace the text or enable editing to clear the map. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_byte_spans(xxwidgets_widget *, const size_t *offsets, size_t count);
/* Indices in the byte map, not text offsets. With no selection, return the
 * byte under the caret. Zero means no byte is selected or under the caret. */
XXWIDGETS_API int xxwidgets_codeview_byte_selection(const xxwidgets_widget *, size_t *first, size_t *count);
/* Commands on a focused byte listing: D = 1, Shift+D = 2, semicolon = 3.
 * Register NULL to detach. The callback survives text changes and is active
 * only while a byte map is installed. */
typedef void (*xxwidgets_byte_command_fn)(void *userdata, int command);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_byte_command(xxwidgets_widget *, xxwidgets_byte_command_fn callback, void *userdata);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_cursor(xxwidgets_widget *, size_t byte_offset);
XXWIDGETS_API size_t xxwidgets_codeview_cursor(const xxwidgets_widget *);
/* One-based caret line and expanded display column. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_position(const xxwidgets_widget *, size_t *line, size_t *column);
XXWIDGETS_API size_t xxwidgets_codeview_current_line(const xxwidgets_widget *);
/* Copies the selection (or byte under the caret in byte mode) to the
 * clipboard. UNAVAILABLE without copyable text or a backend clipboard. */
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

/* Tokens: application-defined byte ranges with ids (for example every
 * name of a source and the element it refers to). Copied; sorted by offset,
 * non-overlapping, on scalar boundaries, nonzero id and length; up to 4M.
 * Every text change clears them. The tokens whose id is the highlight id
 * are drawn with a background (references and, with the DEFINITION flag,
 * the definition); 0 highlights nothing and is kept over text changes.
 * On a read-only view, Enter or a double click on a token emits
 * XXWIDGETS_EVENT_ACTIVATE with the caret byte position as value.
 * The menu key or Shift+F10 emits XXWIDGETS_EVENT_CONTEXT_MENU with the
 * caret byte offset as value and the caret cell (column after the gutter,
 * row in the view) as x, y; native backends also emit it for a right click
 * after moving the caret to the clicked place, with x, y in pixels. */
enum { XXWIDGETS_CODE_TOKEN_DEFINITION = 1 };
typedef struct xxwidgets_code_token {
    size_t offset, length;
    uint64_t id;
    uint32_t flags;
} xxwidgets_code_token;
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_tokens(xxwidgets_widget *, const xxwidgets_code_token *tokens, size_t count);
XXWIDGETS_API size_t xxwidgets_codeview_token_count(const xxwidgets_widget *);
/* The token covering a byte, or the one ending exactly there; UNAVAILABLE none. */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_token_at(const xxwidgets_widget *, size_t byte_offset, xxwidgets_code_token *token);
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_highlight(xxwidgets_widget *, uint64_t id);
XXWIDGETS_API uint64_t xxwidgets_codeview_highlight(const xxwidgets_widget *);
/* Number of tokens with the highlight id. */
XXWIDGETS_API size_t xxwidgets_codeview_highlight_count(const xxwidgets_widget *);
/* Off by default: a right click shows the backend's own edit menu. On: a
 * right click moves the caret to the clicked place (preserving the selection
 * if a selected byte pair was clicked) and emits CONTEXT_MENU
 * (the application shows its menu, see xxwidgets_popup_menu). */
XXWIDGETS_API xxwidgets_status xxwidgets_codeview_set_context_events(xxwidgets_widget *, int enabled);
XXWIDGETS_API int xxwidgets_codeview_context_events(const xxwidgets_widget *);
/* Background of a highlighted token: kind 1 reference, 2 definition. */
XXWIDGETS_API uint32_t xxwidgets_codeview_highlight_color(int kind, int dark);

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
