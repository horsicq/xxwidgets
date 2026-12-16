/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
/* XXWIDGETS_DIE_SIGNATURE_EDIT is a code view (src/codeview) in edit mode
 * with the JavaScript highlighter and the editor's own colors. These calls
 * keep the editor's API: they accept only the DIE kind and map the code view
 * styles back to xxwidgets_die_signature_style. */
#include "xxwidgets_internal.h"
#include "xxwidgets/codeview/xxwidgets_code_javascript.h"
#include <stdint.h>
#include <stdlib.h>

static int die(const xxwidgets_widget *w)
{
    return w && w->kind == XXWIDGETS_DIE_SIGNATURE_EDIT && w->codeview;
}
/* The editor's palette: light colors, derived ones on a dark appearance. */
static void die_theme(xxwidgets_code_theme *theme)
{
    static const uint32_t colors[][2] = {{XXWIDGETS_CODE_STYLE_KEYWORD, 0x173e9c}, {XXWIDGETS_CODE_STYLE_BUILTIN, 0x842a91},
                                         {XXWIDGETS_CODE_STYLE_STRING, 0x196b36},  {XXWIDGETS_CODE_STYLE_COMMENT, 0xb44338},
                                         {XXWIDGETS_CODE_STYLE_NUMBER, 0x975c11},  {XXWIDGETS_CODE_STYLE_FUNCTION, 0x245fbd},
                                         {XXWIDGETS_CODE_STYLE_REGEX, 0x7b4e21}};
    xxwidgets_code_theme_init_plain(theme);
    for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); ++i) theme->styles[colors[i][0]].foreground = colors[i][1];
}
xxwidgets_status xxwidgets_die_edit_init(xxwidgets_widget *w)
{
    xxwidgets_code_theme *theme = malloc(sizeof(*theme));
    xxwidgets_status result;
    if (!theme) return XXWIDGETS_OUT_OF_MEMORY;
    die_theme(theme);
    result = xxwidgets_codeview_init(w, 1, xxwidgets_code_javascript_highlighter(), theme);
    free(theme);
    return result;
}
xxwidgets_status xxwidgets_die_signature_edit_set_source(xxwidgets_widget *w, const char *source)
{
    return die(w) ? xxwidgets_codeview_set_text(w, source) : XXWIDGETS_INVALID_ARGUMENT;
}
const char *xxwidgets_die_signature_edit_source(const xxwidgets_widget *w)
{
    return die(w) ? w->text : NULL;
}
xxwidgets_status xxwidgets_die_signature_edit_set_read_only(xxwidgets_widget *w, int value)
{
    return die(w) ? xxwidgets_codeview_set_editable(w, value == 0) : XXWIDGETS_INVALID_ARGUMENT;
}
int xxwidgets_die_signature_edit_read_only(const xxwidgets_widget *w)
{
    return die(w) ? !xxwidgets_codeview_editable(w) : 1;
}
int xxwidgets_die_signature_edit_modified(const xxwidgets_widget *w)
{
    return die(w) ? xxwidgets_codeview_modified(w) : 0;
}
xxwidgets_status xxwidgets_die_signature_edit_mark_saved(xxwidgets_widget *w)
{
    return die(w) ? xxwidgets_codeview_mark_saved(w) : XXWIDGETS_INVALID_ARGUMENT;
}
size_t xxwidgets_die_signature_edit_cursor(const xxwidgets_widget *w)
{
    return die(w) ? xxwidgets_codeview_cursor(w) : SIZE_MAX;
}
size_t xxwidgets_die_signature_edit_line_count(const xxwidgets_widget *w)
{
    return die(w) ? xxwidgets_codeview_line_count(w) : 0;
}
xxwidgets_status xxwidgets_die_signature_edit_position(const xxwidgets_widget *w, size_t *line, size_t *column)
{
    return die(w) ? xxwidgets_codeview_position(w, line, column) : XXWIDGETS_INVALID_ARGUMENT;
}
xxwidgets_status xxwidgets_die_signature_edit_set_selection(xxwidgets_widget *w, size_t offset, size_t length)
{
    return die(w) ? xxwidgets_codeview_set_selection(w, offset, length) : XXWIDGETS_INVALID_ARGUMENT;
}
xxwidgets_status xxwidgets_die_signature_edit_set_cursor(xxwidgets_widget *w, size_t offset)
{
    return xxwidgets_die_signature_edit_set_selection(w, offset, 0);
}
xxwidgets_status xxwidgets_die_signature_edit_get_selection(const xxwidgets_widget *w, size_t *offset, size_t *length)
{
    return die(w) ? xxwidgets_codeview_get_selection(w, offset, length) : XXWIDGETS_INVALID_ARGUMENT;
}
xxwidgets_die_signature_style xxwidgets_die_signature_edit_style_at(const xxwidgets_widget *w, size_t at)
{
    if (!die(w)) return XXWIDGETS_DIE_STYLE_TEXT;
    switch (xxwidgets_codeview_style_at(w, at)) {
        case XXWIDGETS_CODE_STYLE_KEYWORD: return XXWIDGETS_DIE_STYLE_KEYWORD;
        case XXWIDGETS_CODE_STYLE_BUILTIN: return XXWIDGETS_DIE_STYLE_BUILTIN;
        case XXWIDGETS_CODE_STYLE_STRING: return XXWIDGETS_DIE_STYLE_STRING;
        case XXWIDGETS_CODE_STYLE_COMMENT: return XXWIDGETS_DIE_STYLE_COMMENT;
        case XXWIDGETS_CODE_STYLE_NUMBER: return XXWIDGETS_DIE_STYLE_NUMBER;
        case XXWIDGETS_CODE_STYLE_FUNCTION: return XXWIDGETS_DIE_STYLE_FUNCTION;
        case XXWIDGETS_CODE_STYLE_REGEX: return XXWIDGETS_DIE_STYLE_REGEX;
        default: return XXWIDGETS_DIE_STYLE_TEXT;
    }
}
xxwidgets_status xxwidgets_die_signature_edit_insert(xxwidgets_widget *w, const char *text)
{
    return die(w) ? xxwidgets_codeview_insert(w, text) : XXWIDGETS_INVALID_ARGUMENT;
}
xxwidgets_status xxwidgets_die_signature_edit_undo(xxwidgets_widget *w)
{
    return die(w) ? xxwidgets_codeview_undo(w) : XXWIDGETS_INVALID_ARGUMENT;
}
xxwidgets_status xxwidgets_die_signature_edit_redo(xxwidgets_widget *w)
{
    return die(w) ? xxwidgets_codeview_redo(w) : XXWIDGETS_INVALID_ARGUMENT;
}
xxwidgets_status xxwidgets_die_signature_edit_find(xxwidgets_widget *w, const char *text, int match_case, int backwards)
{
    return die(w) ? xxwidgets_codeview_find(w, text, match_case, backwards) : XXWIDGETS_INVALID_ARGUMENT;
}
xxwidgets_status xxwidgets_die_signature_edit_set_debug_markers(xxwidgets_widget *w, const size_t *lines, size_t count, size_t execution_line)
{
    return die(w) ? xxwidgets_codeview_set_debug_markers(w, lines, count, execution_line) : XXWIDGETS_INVALID_ARGUMENT;
}
