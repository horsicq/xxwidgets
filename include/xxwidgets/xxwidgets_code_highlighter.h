/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_CODE_HIGHLIGHTER_H
#define XXWIDGETS_CODE_HIGHLIGHTER_H
#include "xxwidgets.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Abstract syntax highlighting for XXWIDGETS_CODEVIEW (and the DIE signature
 * editor built on it). A highlighter lexes one line at a time: the widget
 * passes the end state of the previous line in, the highlighter returns the
 * state at its end, so multi-line constructs (triple-quoted strings, block
 * comments, template strings) carry over. The widget caches every line's end
 * state and highlights lazily, from the first changed line up to the lines
 * that are shown or queried, so a large document stays fast. */

/* Semantic styles. Ids below XXWIDGETS_CODE_STYLE_USER are fixed; a
 * highlighter may use its own ids from XXWIDGETS_CODE_STYLE_USER up to
 * XXWIDGETS_CODE_STYLE_MAX and give them colors with a theme. */
typedef enum xxwidgets_code_style {
    XXWIDGETS_CODE_STYLE_TEXT = 0,
    XXWIDGETS_CODE_STYLE_KEYWORD,
    XXWIDGETS_CODE_STYLE_BUILTIN,
    XXWIDGETS_CODE_STYLE_TYPE,
    XXWIDGETS_CODE_STYLE_FUNCTION,
    XXWIDGETS_CODE_STYLE_CLASS,
    XXWIDGETS_CODE_STYLE_DECORATOR,
    XXWIDGETS_CODE_STYLE_STRING,
    XXWIDGETS_CODE_STYLE_STRING_ESCAPE,
    XXWIDGETS_CODE_STYLE_NUMBER,
    XXWIDGETS_CODE_STYLE_COMMENT,
    XXWIDGETS_CODE_STYLE_OPERATOR,
    XXWIDGETS_CODE_STYLE_PUNCTUATION,
    XXWIDGETS_CODE_STYLE_CONSTANT,
    XXWIDGETS_CODE_STYLE_IDENTIFIER,
    XXWIDGETS_CODE_STYLE_PREPROCESSOR,
    XXWIDGETS_CODE_STYLE_ERROR,
    XXWIDGETS_CODE_STYLE_REGEX,
    XXWIDGETS_CODE_STYLE_USER = 64,
    XXWIDGETS_CODE_STYLE_MAX = 255
} xxwidgets_code_style;
#define XXWIDGETS_CODE_STYLE_COUNT 256

/* One styled byte range of a line. offset/length are bytes from the line
 * start. A span may reach offset+length == line length + 1 to style the line
 * terminator byte (never drawn; style_at reports it). Spans may come in any
 * order; a later span overrides an earlier one where they overlap; bytes no
 * span covers are TEXT; parts outside the line are ignored. */
typedef struct xxwidgets_code_span {
    size_t offset, length;
    uint32_t style; /* xxwidgets_code_style or a user id <= XXWIDGETS_CODE_STYLE_MAX */
} xxwidgets_code_span;

#define XXWIDGETS_CODE_HIGHLIGHTER_VERSION 1u
/* A highlighter is a constant table of callbacks; the widget never copies or
 * frees it. Set struct_size = sizeof(xxwidgets_code_highlighter) and version
 * = XXWIDGETS_CODE_HIGHLIGHTER_VERSION.
 *   create(user): optional; per-widget state, NULL means out of memory.
 *     Without create the state passed to the other callbacks is user.
 *   destroy(state): optional; called when the highlighter is replaced or
 *     the widget is destroyed.
 *   reset(state): optional; called before a new document is highlighted.
 *   highlight_line: required. line points at the line in the widget's UTF-8
 *     document (LF newlines, no CR). line[length] is '\n' or the document's
 *     terminating NUL; a highlighter may read on past it up to that NUL to
 *     look ahead (the widget re-highlights from the line of the last
 *     non-blank byte before any change). in_state is 0 for the first line,
 *     otherwise the previous line's *out_state. Write at most capacity spans
 *     and set *count. Return 0 on success; nonzero (an error, or more spans
 *     than capacity) shows that line as TEXT and starts the next line from
 *     state 0. No allocation is needed per line: spans is the widget's buffer.
 *   name: optional display name. */
typedef struct xxwidgets_code_highlighter {
    size_t struct_size;
    uint32_t version;
    const char *name;
    void *(*create)(void *user);
    void (*destroy)(void *state);
    void (*reset)(void *state);
    int (*highlight_line)(void *state, const char *line, size_t length, uint32_t in_state, uint32_t *out_state, xxwidgets_code_span *spans,
                          size_t capacity, size_t *count);
} xxwidgets_code_highlighter;

/* Colors are 0xRRGGBB. XXWIDGETS_CODE_COLOR_DEFAULT keeps the view's text
 * color (foreground) or line background (background). Native backends pick
 * the light or dark pair from the current appearance; the terminal maps
 * styles to its own palette (see docs). bold/italic are 0 or 1. */
#define XXWIDGETS_CODE_COLOR_DEFAULT UINT32_MAX
typedef struct xxwidgets_code_style_colors {
    uint32_t foreground, background, dark_foreground, dark_background;
    unsigned char bold, italic;
} xxwidgets_code_style_colors;
typedef struct xxwidgets_code_theme {
    xxwidgets_code_style_colors styles[XXWIDGETS_CODE_STYLE_COUNT];
} xxwidgets_code_theme;
/* The built-in theme every code view starts with. Static storage. */
XXWIDGETS_API const xxwidgets_code_theme *xxwidgets_code_theme_default(void);
/* Fills every style with default colors (no bold/italic). */
XXWIDGETS_API void xxwidgets_code_theme_init_plain(xxwidgets_code_theme *theme);
#ifdef __cplusplus
}
#endif
#endif
