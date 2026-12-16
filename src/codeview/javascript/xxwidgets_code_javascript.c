/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
/* The DIE signature editor's JavaScript rules, lexed one line at a time. A
 * whole-document scan gave the same styles: tokens that cross a line (block
 * comments, templates, strings and regexes continued by a backslash before
 * the LF) carry their state to the next line, and the two rules that looked
 * further (a name followed by "(" after any white space, and whether a regex
 * that crosses lines is ever closed) read on past the line. */
#include "xxwidgets/codeview/xxwidgets_code_javascript.h"
#include <ctype.h>
#include <string.h>

enum { JS_NORMAL = 0, JS_COMMENT, JS_TEMPLATE, JS_SINGLE, JS_DOUBLE, JS_REGEX };
#define JS_MODE 7u
#define JS_NO_REGEX 8u
#define JS_CLASS 16u

typedef struct js_out {
    xxwidgets_code_span *spans;
    size_t capacity, count;
    int overflow;
} js_out;

static void js_put(js_out *o, size_t from, size_t to, uint32_t style)
{
    if (to <= from || style == XXWIDGETS_CODE_STYLE_TEXT) return;
    if (o->count == o->capacity) {
        o->overflow = 1;
        return;
    }
    o->spans[o->count].offset = from;
    o->spans[o->count].length = to - from;
    o->spans[o->count].style = style;
    ++o->count;
}
static int js_word(unsigned char c)
{
    return isalnum(c) || c == '_' || c == '$' || c >= 128;
}
static int js_in_words(const char *text, size_t n, const char *list)
{
    const char *p = list;
    while (*p) {
        const char *end = strchr(p, ' ');
        size_t m = end ? (size_t)(end - p) : strlen(p);
        if (m == n && !memcmp(text, p, n)) return 1;
        if (!end) break;
        p = end + 1;
    }
    return 0;
}
/* '' and "" end at their quote or include an unescaped LF and end there; ``
 * goes on over LFs. A backslash skips the next byte, the LF too. Returns the
 * end offset; n + 1 when the token includes the line terminator. */
static size_t js_quote(const char *t, size_t n, size_t j, char c, int *open)
{
    *open = 0;
    while (j < n) {
        if (t[j] == '\\') {
            if (j + 1 < n) {
                j += 2;
                continue;
            }
            if (t[n] == '\n') {
                *open = 1;
                return n + 1;
            }
            return n;
        }
        if (t[j++] == c) return j;
    }
    if (t[n] == '\n') {
        if (c == '`') *open = 1;
        return n + 1;
    }
    return n;
}
static size_t js_comment(const char *t, size_t n, size_t j, int *open)
{
    *open = 0;
    while (j + 1 < n && !(t[j] == '*' && t[j + 1] == '/')) ++j;
    if (j + 1 < n) return j + 2;
    if (t[n] == '\n') {
        *open = 1;
        return n + 1;
    }
    return n;
}
/* Regex body from j through the rest of the document. 1: closed, *end after
 * the closing slash; 0: an unescaped LF or the document end at *end.
 * *line_class: the class flag when the scan escapes this line's LF, else -1. */
static int js_regex(const char *t, size_t n, size_t j, int in_class, size_t *end, int *line_class)
{
    *line_class = -1;
    for (;;) {
        if (!t[j] || t[j] == '\n') {
            *end = j;
            return 0;
        }
        if (t[j] == '\\') {
            if (!t[j + 1]) {
                ++j;
                continue;
            }
            if (j + 1 == n && *line_class < 0) *line_class = in_class;
            j += 2;
            continue;
        }
        if (t[j] == '[') in_class = 1;
        else if (t[j] == ']') in_class = 0;
        else if (t[j] == '/' && !in_class) {
            *end = j + 1;
            return 1;
        }
        ++j;
    }
}
static int js_highlight_line(void *state, const char *t, size_t n, uint32_t in_state, uint32_t *out_state, xxwidgets_code_span *spans, size_t capacity,
                             size_t *count)
{
    js_out o;
    unsigned int mode = in_state & JS_MODE, next_mode = JS_NORMAL;
    int regex_allowed = !(in_state & JS_NO_REGEX), next_class = 0, open = 0;
    size_t i = 0;
    (void)state;
    if (!t || !out_state || !count || (!spans && capacity)) return 1;
    o.spans = spans;
    o.capacity = capacity;
    o.count = 0;
    o.overflow = 0;
    switch (mode) {
        case JS_COMMENT:
            i = js_comment(t, n, 0, &open);
            js_put(&o, 0, i, XXWIDGETS_CODE_STYLE_COMMENT);
            if (open) next_mode = JS_COMMENT;
            break;
        case JS_TEMPLATE:
        case JS_SINGLE:
        case JS_DOUBLE:
            i = js_quote(t, n, 0, mode == JS_TEMPLATE ? '`' : mode == JS_SINGLE ? '\'' : '"', &open);
            js_put(&o, 0, i, XXWIDGETS_CODE_STYLE_STRING);
            regex_allowed = 0;
            if (open) next_mode = mode;
            break;
        case JS_REGEX: {
            size_t end;
            int line_class;
            if (js_regex(t, n, 0, (in_state & JS_CLASS) != 0, &end, &line_class)) {
                if (end <= n) {
                    i = end;
                    while (i < n && isalpha((unsigned char)t[i])) ++i;
                } else {
                    i = n + 1;
                    open = 1;
                    next_mode = JS_REGEX;
                    next_class = line_class > 0;
                }
                regex_allowed = 0;
            } else {
                /* Only after an edit that the earlier line has not seen. */
                i = end < n ? end : n;
                regex_allowed = 1;
            }
            js_put(&o, 0, i, XXWIDGETS_CODE_STYLE_REGEX);
            break;
        }
        default: break;
    }
    while (!open && i < n) {
        size_t begin = i;
        unsigned char c = (unsigned char)t[i];
        uint32_t style = XXWIDGETS_CODE_STYLE_TEXT;
        if (c == '/' && i + 1 < n && t[i + 1] == '/') {
            i = n;
            style = XXWIDGETS_CODE_STYLE_COMMENT;
        } else if (c == '/' && i + 1 < n && t[i + 1] == '*') {
            i = js_comment(t, n, i + 2, &open);
            if (open) next_mode = JS_COMMENT;
            style = XXWIDGETS_CODE_STYLE_COMMENT;
        } else if (c == '\'' || c == '"' || c == '`') {
            i = js_quote(t, n, i + 1, (char)c, &open);
            if (open) next_mode = c == '`' ? JS_TEMPLATE : c == '\'' ? JS_SINGLE : JS_DOUBLE;
            style = XXWIDGETS_CODE_STYLE_STRING;
            regex_allowed = 0;
        } else if (isdigit(c) || (c == '.' && i + 1 < n && isdigit((unsigned char)t[i + 1]))) {
            ++i;
            while (i < n && (isalnum((unsigned char)t[i]) || t[i] == '.' || t[i] == '_' || ((t[i] == '+' || t[i] == '-') && (t[i - 1] == 'e' || t[i - 1] == 'E')))) ++i;
            style = XXWIDGETS_CODE_STYLE_NUMBER;
            regex_allowed = 0;
        } else if (js_word(c)) {
            size_t after;
            ++i;
            while (i < n && js_word((unsigned char)t[i])) ++i;
            after = i;
            /* White space of the following lines counts, as in one scan. */
            while (t[after] && isspace((unsigned char)t[after])) ++after;
            if (js_in_words(t + begin, i - begin,
                            "break case catch class const continue debugger default delete do else export extends false finally for function if import in instanceof let "
                            "new null return super switch this throw true try typeof undefined var void while with yield async await of"))
                style = XXWIDGETS_CODE_STYLE_KEYWORD;
            else if (js_in_words(t + begin, i - begin,
                                 "Binary PE ELF MachO MACH DOS MSDOS NE LE LX DEX APK ZIP Archive Image Document Text File Java SevenZip bShowType bShowVersion bShowInfo "
                                 "bShowOptions sVersion sOptions sName bDetected includeScript isStop _log _init _setResult _getResult"))
                style = XXWIDGETS_CODE_STYLE_BUILTIN;
            else if (t[after] == '(')
                style = XXWIDGETS_CODE_STYLE_FUNCTION;
            regex_allowed = js_in_words(t + begin, i - begin, "return throw case delete typeof void new in of yield await");
        } else if (c == '/' && regex_allowed) {
            size_t end;
            int line_class;
            if (js_regex(t, n, i + 1, 0, &end, &line_class)) {
                if (end <= n) {
                    i = end;
                    while (i < n && isalpha((unsigned char)t[i])) ++i;
                } else {
                    i = n + 1;
                    open = 1;
                    next_mode = JS_REGEX;
                    next_class = line_class > 0;
                }
                style = XXWIDGETS_CODE_STYLE_REGEX;
                regex_allowed = 0;
            } else {
                i = begin + 1;
                regex_allowed = 1;
            }
        } else {
            ++i;
            if (!isspace(c)) regex_allowed = strchr("(=:[,!&|?;{}+-*%~^<>\\", c) != NULL;
        }
        js_put(&o, begin, i, style);
    }
    *out_state = next_mode | (regex_allowed ? 0u : JS_NO_REGEX) | (next_class ? JS_CLASS : 0u);
    *count = o.count;
    return o.overflow;
}

static const xxwidgets_code_highlighter js_highlighter = {
    sizeof(xxwidgets_code_highlighter), XXWIDGETS_CODE_HIGHLIGHTER_VERSION, "JavaScript", NULL, NULL, NULL, js_highlight_line};

const xxwidgets_code_highlighter *xxwidgets_code_javascript_highlighter(void)
{
    return &js_highlighter;
}
