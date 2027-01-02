/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_CODEVIEW_INTERNAL_H
#define XXWIDGETS_CODEVIEW_INTERNAL_H
#define XXWIDGETS_CODEVIEW_LIMIT (8u * 1024u * 1024u)
#include "xxwidgets/xxwidgets_codeview.h"
/* The shared code view engine behind XXWIDGETS_CODEVIEW and
 * XXWIDGETS_DIE_SIGNATURE_EDIT (a code view in edit mode with the JavaScript
 * highlighter and the DIE color theme). Backends draw and feed both kinds
 * through these calls only. */
typedef struct xxwidgets_codeview_view {
    size_t caret, anchor, first_line, first_column, line_count, max_columns, execution_line, page_columns;
    uint64_t revision; /* Changes when the model installs new text. */
    unsigned int gutter_columns; /* 0 when line numbers are hidden */
    int read_only, modified;
} xxwidgets_codeview_view;
typedef struct xxwidgets_codeview_cell {
    uint32_t scalar;
    uint32_t style; /* xxwidgets_code_style */
    int selected, caret;
    int highlight; /* 0, 1 a token of the highlighted id, 2 its definition (see xxwidgets_codeview_highlight_color) */
} xxwidgets_codeview_cell;
/* Nonzero for XXWIDGETS_CODEVIEW and XXWIDGETS_DIE_SIGNATURE_EDIT. */
int xxwidgets_codeview_kind(const xxwidgets_widget *);
/* editable/highlighter/theme select the initial mode: the DIE kind passes 1,
 * the JavaScript highlighter and the DIE theme. */
xxwidgets_status xxwidgets_codeview_init(xxwidgets_widget *, int editable, const xxwidgets_code_highlighter *, const xxwidgets_code_theme *);
void xxwidgets_codeview_dispose(xxwidgets_widget *);
/* Model uses one cell per Unicode scalar, tabs expand to tab-width stops.
 * Render each line in a single pass. Background current-line highlighting is
 * suppressed in read-only mode. The gutter contains one-based line numbers. */
void xxwidgets_codeview_view_get(const xxwidgets_widget *, xxwidgets_codeview_view *);
void xxwidgets_codeview_page(xxwidgets_widget *, size_t rows, size_t columns);
void xxwidgets_codeview_render_line(const xxwidgets_widget *, size_t line, size_t first_column, xxwidgets_codeview_cell *, size_t count);
size_t xxwidgets_codeview_caret_line(const xxwidgets_widget *);
/* Input consumes shared XXWIDGETS_KEY_* / XXWIDGETS_MOD_* values. Returns 1 if
 * handled, 0 for application shortcut/focus navigation. Ctrl/Meta+A/C/X/V/Z/Y
 * use model selection/history and the backend's text clipboard API. Escape
 * and Ctrl+Tab are left to the application. */
int xxwidgets_codeview_key(xxwidgets_widget *, int key, unsigned int modifiers);
/* Probe for byte commands without committing unhandled printable text. */
int xxwidgets_codeview_byte_key(xxwidgets_widget *, int key, unsigned int modifiers);
xxwidgets_status xxwidgets_codeview_input(xxwidgets_widget *, const char *utf8);
void xxwidgets_codeview_point(xxwidgets_widget *, size_t line, size_t column, int extend, int activate);
void xxwidgets_codeview_context_point(xxwidgets_widget *, size_t line, size_t column);
void xxwidgets_codeview_scroll(xxwidgets_widget *, int lines, int columns);
/* Zero-based line. background: XXWIDGETS_CODE_COLOR_DEFAULT or the marker
 * color for the given appearance; execution lines keep their own color. */
void xxwidgets_codeview_line_marker(const xxwidgets_widget *, size_t zero_based_line, int dark, int *breakpoint, int *execution, uint32_t *background);
/* Theme colors of a style; foreground/background DEFAULT = the view's own. */
void xxwidgets_codeview_style_colors(const xxwidgets_widget *, uint32_t style, int dark, uint32_t *foreground, uint32_t *background, int *bold, int *italic);
size_t xxwidgets_codeview_encode(uint32_t scalar, char out[5]);
#endif
