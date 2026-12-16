/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
/* A line-incremental Python lexer for the code view. It never reads past the
 * line it is given (a NUL inside a line is a stray character) and allocates
 * nothing. The state carried to the next line describes an open string:
 *   bits 0-2  0 none, 1 ''' , 2 """, 3 ' or 4 " continued by a backslash
 *   bit 3     raw, bit 4 formatted (f or t prefix)
 *   bits 8-11 replacement-field depth (1 = inside the braces of a triple
 *             f-string, more for open brackets in it), bit 12 format spec */
#include "xxwidgets/codeview/xxwidgets_code_python.h"
#include <stdlib.h>
#include <string.h>

#define PY_KIND 7u
#define PY_RAW 8u
#define PY_FMT 16u
#define PY_FIELD_SHIFT 8
#define PY_FIELD_DEPTH 15u
#define PY_FIELD_SPEC 16u
#define PY_NEST_MAX 8
#define PY_DEPTH_MAX 15u

enum { PY_PREV_NONE, PY_PREV_DOT, PY_PREV_DEF, PY_PREV_CLASS, PY_PREV_OTHER };

typedef struct py_lexer {
    const unsigned char *t;
    size_t n;
    xxwidgets_code_span *spans;
    size_t capacity, count;
    int overflow, prev, first, case_line, colon; /* colon: -1 unknown */
} py_lexer;

static const char *const py_keywords[] = {"and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del", "elif", "else",
    "except", "finally", "for", "from", "global", "if", "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try",
    "while", "with", "yield"};
static const char *const py_constants[] = {"Ellipsis", "False", "None", "NotImplemented", "True", "__debug__"};
static const char *const py_types[] = {"basestring", "bool", "buffer", "bytearray", "bytes", "complex", "dict", "file", "float", "frozenset", "int",
    "list", "long", "memoryview", "object", "range", "set", "slice", "str", "tuple", "type", "unicode"};
static const char *const py_builtins[] = {"ArithmeticError", "AssertionError", "AttributeError", "BaseException", "BaseExceptionGroup",
    "BlockingIOError", "BrokenPipeError", "BufferError", "BytesWarning", "ChildProcessError", "ConnectionAbortedError", "ConnectionError",
    "ConnectionRefusedError", "ConnectionResetError", "DeprecationWarning", "EOFError", "EncodingWarning", "EnvironmentError", "Exception",
    "ExceptionGroup", "FileExistsError", "FileNotFoundError", "FloatingPointError", "FutureWarning", "GeneratorExit", "IOError", "ImportError",
    "ImportWarning", "IndentationError", "IndexError", "InterruptedError", "IsADirectoryError", "KeyError", "KeyboardInterrupt", "LookupError",
    "MemoryError", "ModuleNotFoundError", "NameError", "NotADirectoryError", "NotImplementedError", "OSError", "OverflowError",
    "PendingDeprecationWarning", "PermissionError", "ProcessLookupError", "PythonFinalizationError", "RecursionError", "ReferenceError",
    "ResourceWarning", "RuntimeError", "RuntimeWarning", "StandardError", "StopAsyncIteration", "StopIteration", "SyntaxError", "SyntaxWarning",
    "SystemError", "SystemExit", "TabError", "TimeoutError", "TypeError", "UnboundLocalError", "UnicodeDecodeError", "UnicodeEncodeError",
    "UnicodeError", "UnicodeTranslateError", "UnicodeWarning", "UserWarning", "ValueError", "Warning", "WindowsError", "ZeroDivisionError",
    "__build_class__", "__import__", "abs", "aiter", "all", "anext", "any", "apply", "ascii", "bin", "breakpoint", "callable", "chr", "classmethod",
    "cmp", "coerce", "compile", "copyright", "credits", "delattr", "dir", "divmod", "enumerate", "eval", "exec", "execfile", "exit", "filter",
    "format", "getattr", "globals", "hasattr", "hash", "help", "hex", "id", "input", "intern", "isinstance", "issubclass", "iter", "len", "license",
    "locals", "map", "max", "min", "next", "oct", "open", "ord", "pow", "print", "property", "quit", "raw_input", "reduce", "reload", "repr",
    "reversed", "round", "setattr", "sorted", "staticmethod", "sum", "super", "unichr", "vars", "xrange", "zip"};

/* Sorted by bytes; binary search. */
static int py_find(const char *const *list, size_t count, const unsigned char *word, size_t length)
{
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2, m = strlen(list[mid]);
        int order = memcmp(word, list[mid], length < m ? length : m);
        if (!order) order = length < m ? -1 : length > m ? 1 : 0;
        if (!order) return 1;
        if (order < 0) hi = mid;
        else lo = mid + 1;
    }
    return 0;
}
#define PY_FIND(list, word, length) py_find(list, sizeof(list) / sizeof(list[0]), word, length)

static int py_digit(unsigned char c)
{
    return c >= '0' && c <= '9';
}
static int py_alpha(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
static int py_ident_start(unsigned char c)
{
    return py_alpha(c) || c == '_' || c >= 0x80;
}
static int py_ident(unsigned char c)
{
    return py_ident_start(c) || py_digit(c);
}
static int py_hex(unsigned char c)
{
    return py_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
static int py_space(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\f' || c == '\v' || c == '\r';
}
static int py_operator_char(unsigned char c)
{
    switch (c) {
        case '+': case '-': case '*': case '/': case '%': case '&': case '|': case '^': case '~': case '<': case '>': case '=': case '!': case '@': return 1;
        default: return 0;
    }
}

static void py_put(py_lexer *L, size_t from, size_t to, uint32_t style)
{
    xxwidgets_code_span *last;
    if (to <= from || style == XXWIDGETS_CODE_STYLE_TEXT) return;
    last = L->count ? L->spans + L->count - 1 : NULL;
    if (last && last->style == style && last->offset + last->length == from) {
        last->length += to - from;
        return;
    }
    if (L->count == L->capacity) {
        L->overflow = 1;
        return;
    }
    L->spans[L->count].offset = from;
    L->spans[L->count].length = to - from;
    L->spans[L->count].style = style;
    ++L->count;
}

/* Length of a recognized escape at t[i] == '\\' (i + 1 < n), else 0. */
static size_t py_escape(const py_lexer *L, size_t i)
{
    const unsigned char *t = L->t;
    size_t n = L->n, j, limit;
    switch (t[i + 1]) {
        case '\\': case '\'': case '"': case 'a': case 'b': case 'f': case 'n': case 'r': case 't': case 'v': return 2;
        case 'x': limit = 2; break;
        case 'u': limit = 4; break;
        case 'U': limit = 8; break;
        case 'N':
            if (i + 2 < n && t[i + 2] == '{') {
                for (j = i + 3; j < n; ++j)
                    if (t[j] == '}') return j + 1 - i;
            }
            return 2;
        default:
            if (t[i + 1] >= '0' && t[i + 1] <= '7') {
                for (j = i + 1; j < n && j < i + 4 && t[j] >= '0' && t[j] <= '7'; ++j) {
                }
                return j - i;
            }
            return 0;
    }
    for (j = i + 2; j < n && j < i + 2 + limit && py_hex(t[j]); ++j) {
    }
    return j - i;
}

/* A string prefix: r, u, b, f, t or a pair of r with b, f or t, any case. */
static int py_prefix(const unsigned char *p, size_t n, int *raw, int *fmt)
{
    int r = 0, u = 0, b = 0, f = 0;
    if (n < 1 || n > 2) return 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)(p[i] | 0x20);
        if (c == 'r') ++r;
        else if (c == 'u') ++u;
        else if (c == 'b') ++b;
        else if (c == 'f' || c == 't') ++f;
        else return 0;
    }
    if (r > 1 || u > 1 || b > 1 || f > 1 || (u && n > 1) || (b && f)) return 0;
    *raw = r != 0;
    *fmt = f != 0;
    return 1;
}

static uint32_t py_token(py_lexer *L, size_t *pos, unsigned int *depth, int nest);

/* Code of a replacement field from *pos. *depth is 1 inside the field's own
 * braces, plus one per open bracket; *spec is set in the format spec.
 * Returns 1 after the closing brace, 0 when the line ends first. */
static int py_field(py_lexer *L, size_t *pos, unsigned int *depth, int *spec, int nest)
{
    const unsigned char *t = L->t;
    size_t i = *pos, n = L->n;
    int prev = L->prev, first = L->first, result = 0;
    L->prev = PY_PREV_NONE;
    L->first = 0;
    while (i < n) {
        unsigned char c = t[i];
        if (*spec) {
            size_t seg = i;
            while (i < n && t[i] != '{' && t[i] != '}') ++i;
            py_put(L, seg, i, XXWIDGETS_CODE_STYLE_STRING);
            if (i >= n) break;
            py_put(L, i, i + 1, XXWIDGETS_CODE_STYLE_PUNCTUATION);
            if (t[i++] == '}') {
                result = 1;
                break;
            }
            if (nest + 1 < PY_NEST_MAX) {
                unsigned int inner = 1;
                int inner_spec = 0;
                if (!py_field(L, &i, &inner, &inner_spec, nest + 1)) break;
            }
            continue;
        }
        if (*depth <= 1) {
            if (c == '}') {
                py_put(L, i, i + 1, XXWIDGETS_CODE_STYLE_PUNCTUATION);
                ++i;
                result = 1;
                break;
            }
            if (c == ':') {
                py_put(L, i, i + 1, XXWIDGETS_CODE_STYLE_PUNCTUATION);
                ++i;
                *spec = 1;
                continue;
            }
            if (c == '!' && i + 2 < n && (t[i + 1] == 'r' || t[i + 1] == 's' || t[i + 1] == 'a') && (t[i + 2] == ':' || t[i + 2] == '}')) {
                py_put(L, i, i + 2, XXWIDGETS_CODE_STYLE_STRING_ESCAPE);
                i += 2;
                continue;
            }
        }
        (void)py_token(L, &i, depth, nest + 1);
    }
    *pos = i < n ? i : n;
    L->prev = prev;
    L->first = first;
    return result;
}

/* String body from *pos (after the opening quotes). Returns 1 when the string
 * ends on this line (closed, or a one-line string left unterminated), 0 when
 * it goes on in the next line; then *field holds the replacement-field state
 * (depth | PY_FIELD_SPEC) to resume with, else 0. */
static int py_string(py_lexer *L, size_t *pos, unsigned char quote, int triple, int raw, int fmt, unsigned int *field, int nest)
{
    const unsigned char *t = L->t;
    size_t i = *pos, n = L->n, seg;
    if (*field) {
        unsigned int depth = *field & PY_FIELD_DEPTH;
        int spec = (*field & PY_FIELD_SPEC) != 0;
        if (!depth) depth = 1;
        if (!py_field(L, &i, &depth, &spec, nest)) {
            *field = depth | (spec ? PY_FIELD_SPEC : 0);
            *pos = n;
            return 0;
        }
        *field = 0;
    }
    seg = i;
    for (;;) {
        unsigned char c;
        if (i >= n) {
            py_put(L, seg, n, XXWIDGETS_CODE_STYLE_STRING);
            *pos = n;
            if (triple) {
                py_put(L, n, n + 1, XXWIDGETS_CODE_STYLE_STRING);
                return 0;
            }
            return 1;
        }
        c = t[i];
        if (c == '\\') {
            size_t length;
            if (i + 1 >= n) {
                /* A backslash before the line end continues the string. */
                py_put(L, seg, i, XXWIDGETS_CODE_STYLE_STRING);
                py_put(L, i, n + 1, raw ? XXWIDGETS_CODE_STYLE_STRING : XXWIDGETS_CODE_STYLE_STRING_ESCAPE);
                *pos = n;
                return 0;
            }
            length = raw ? 0 : py_escape(L, i);
            if (length) {
                py_put(L, seg, i, XXWIDGETS_CODE_STYLE_STRING);
                py_put(L, i, i + length, XXWIDGETS_CODE_STYLE_STRING_ESCAPE);
                i += length;
                seg = i;
            } else i += 2; /* Raw or unknown: the backslash keeps the next byte. */
            continue;
        }
        if (c == quote && (!triple || (i + 2 < n && t[i + 1] == quote && t[i + 2] == quote))) {
            i += triple ? 3 : 1;
            py_put(L, seg, i, XXWIDGETS_CODE_STYLE_STRING);
            *pos = i;
            return 1;
        }
        if (fmt && (c == '{' || c == '}')) {
            unsigned int depth = 1;
            int spec = 0;
            py_put(L, seg, i, XXWIDGETS_CODE_STYLE_STRING);
            if (i + 1 < n && t[i + 1] == c) {
                py_put(L, i, i + 2, XXWIDGETS_CODE_STYLE_STRING_ESCAPE);
                i += 2;
                seg = i;
                continue;
            }
            if (c == '}') {
                py_put(L, i, i + 1, XXWIDGETS_CODE_STYLE_ERROR);
                seg = ++i;
                continue;
            }
            py_put(L, i, i + 1, XXWIDGETS_CODE_STYLE_PUNCTUATION);
            ++i;
            if (!py_field(L, &i, &depth, &spec, nest)) {
                *pos = n;
                if (!triple) return 1;
                *field = depth | (spec ? PY_FIELD_SPEC : 0);
                return 0;
            }
            seg = i;
            continue;
        }
        ++i;
    }
}

/* A string token whose quote is at q (its prefix, if any, starts at *pos). */
static uint32_t py_string_token(py_lexer *L, size_t *pos, size_t q, int raw, int fmt, int nest)
{
    const unsigned char *t = L->t;
    unsigned char quote = t[q];
    int triple = q + 2 < L->n && t[q + 1] == quote && t[q + 2] == quote;
    unsigned int field = 0;
    size_t i = q + (triple ? 3 : 1);
    py_put(L, *pos, i, XXWIDGETS_CODE_STYLE_STRING);
    if (nest >= PY_NEST_MAX) fmt = 0;
    L->prev = PY_PREV_OTHER;
    L->first = 0;
    if (py_string(L, &i, quote, triple, raw, fmt, &field, nest)) {
        *pos = i;
        return 0;
    }
    *pos = L->n;
    if (nest) return 0; /* A string inside a field ends with the line. */
    return (uint32_t)(triple ? (quote == '\'' ? 1 : 2) : (quote == '\'' ? 3 : 4)) | (raw ? PY_RAW : 0u) | (fmt ? PY_FMT : 0u) | (field << PY_FIELD_SHIFT);
}

/* Number literal from i; *bad for a malformed one (it then takes the whole
 * alphanumeric run). */
static size_t py_number(const py_lexer *L, size_t i, int *bad)
{
    const unsigned char *t = L->t;
    size_t n = L->n, j = i;
    *bad = 0;
    if (t[j] == '0' && j + 1 < n && ((t[j + 1] | 0x20) == 'x' || (t[j + 1] | 0x20) == 'o' || (t[j + 1] | 0x20) == 'b')) {
        unsigned char kind = (unsigned char)(t[j + 1] | 0x20);
        size_t start = j += 2;
        while (j < n && (t[j] == '_' || (kind == 'x' ? py_hex(t[j]) : kind == 'o' ? (t[j] >= '0' && t[j] <= '7') : (t[j] == '0' || t[j] == '1')))) ++j;
        if (j == start) *bad = 1;
        if (j < n && (t[j] == 'l' || t[j] == 'L')) ++j;
    } else {
        while (j < n && (py_digit(t[j]) || t[j] == '_')) ++j;
        if (j < n && t[j] == '.') {
            ++j;
            while (j < n && (py_digit(t[j]) || t[j] == '_')) ++j;
        }
        if (j < n && (t[j] == 'e' || t[j] == 'E')) {
            size_t k = j + 1;
            if (k < n && (t[k] == '+' || t[k] == '-')) ++k;
            if (k < n && py_digit(t[k])) {
                j = k;
                while (j < n && (py_digit(t[j]) || t[j] == '_')) ++j;
            }
        }
        if (j < n && (t[j] == 'j' || t[j] == 'J' || t[j] == 'l' || t[j] == 'L')) ++j;
    }
    if (j < n && py_ident(t[j])) {
        *bad = 1;
        while (j < n && py_ident(t[j])) ++j;
    }
    return j;
}

/* Last significant character of the line before a comment, skipping strings:
 * a compound statement header ends with ':'. */
static int py_line_ends_colon(py_lexer *L)
{
    const unsigned char *t = L->t;
    size_t n = L->n, i = 0;
    unsigned char last = 0;
    if (L->colon >= 0) return L->colon;
    while (i < n) {
        unsigned char c = t[i];
        if (c == '#') break;
        if (c == '\'' || c == '"') {
            int triple = i + 2 < n && t[i + 1] == c && t[i + 2] == c;
            i += triple ? 3 : 1;
            while (i < n && !(t[i] == c && (!triple || (i + 2 < n && t[i + 1] == c && t[i + 2] == c)))) i += t[i] == '\\' ? 2 : 1;
            i += triple ? 3 : 1;
            last = c;
            continue;
        }
        if (!py_space(c)) last = c;
        ++i;
    }
    L->colon = last == ':';
    return L->colon;
}

/* match/case open a statement: first on the line, not followed by an
 * operator or closing punctuation, and the line ends with ':'. */
static int py_soft_statement(py_lexer *L, size_t after)
{
    const unsigned char *t = L->t;
    size_t n = L->n;
    while (after < n && py_space(t[after])) ++after;
    if (after >= n) return 0;
    switch (t[after]) {
        case '=': case '.': case ',': case ')': case ']': case '}': case ':': case ';': return 0;
        default: break;
    }
    if (py_operator_char(t[after]) && after + 1 < n && t[after + 1] == '=') return 0;
    return py_line_ends_colon(L);
}

/* type Name[params] = value */
static int py_type_alias(const py_lexer *L, size_t j)
{
    const unsigned char *t = L->t;
    size_t n = L->n;
    while (j < n && py_space(t[j])) ++j;
    if (j >= n || !py_ident_start(t[j])) return 0;
    while (j < n && py_ident(t[j])) ++j;
    while (j < n && py_space(t[j])) ++j;
    if (j < n && t[j] == '[') {
        int depth = 0;
        for (; j < n; ++j) {
            if (t[j] == '[') ++depth;
            else if (t[j] == ']' && !--depth) break;
        }
        if (j >= n) return 0;
        ++j;
        while (j < n && py_space(t[j])) ++j;
    }
    return j < n && t[j] == '=' && !(j + 1 < n && t[j + 1] == '=');
}

static uint32_t py_word(py_lexer *L, size_t begin, size_t end)
{
    const unsigned char *w = L->t + begin;
    size_t length = end - begin;
    int prev = L->prev, first = L->first;
    uint32_t style = XXWIDGETS_CODE_STYLE_TEXT;
    L->prev = PY_PREV_OTHER;
    L->first = 0;
    if (prev == PY_PREV_DOT) return style;
    if (prev == PY_PREV_DEF) return XXWIDGETS_CODE_STYLE_FUNCTION;
    if (prev == PY_PREV_CLASS) return XXWIDGETS_CODE_STYLE_CLASS;
    if (PY_FIND(py_keywords, w, length)) {
        if (length == 3 && !memcmp(w, "def", 3)) L->prev = PY_PREV_DEF;
        else if (length == 5 && !memcmp(w, "class", 5)) L->prev = PY_PREV_CLASS;
        return XXWIDGETS_CODE_STYLE_KEYWORD;
    }
    if (PY_FIND(py_constants, w, length)) return XXWIDGETS_CODE_STYLE_CONSTANT;
    if (first && ((length == 5 && !memcmp(w, "match", 5)) || (length == 4 && !memcmp(w, "case", 4))) && py_soft_statement(L, end)) {
        if (length == 4) L->case_line = 1;
        return XXWIDGETS_CODE_STYLE_KEYWORD;
    }
    if (first && length == 4 && !memcmp(w, "type", 4) && py_type_alias(L, end)) return XXWIDGETS_CODE_STYLE_KEYWORD;
    if (L->case_line && length == 1 && w[0] == '_') return XXWIDGETS_CODE_STYLE_KEYWORD;
    if (PY_FIND(py_types, w, length)) return XXWIDGETS_CODE_STYLE_TYPE;
    if (PY_FIND(py_builtins, w, length)) return XXWIDGETS_CODE_STYLE_BUILTIN;
    return style;
}

/* One token at *pos (< n). Returns the state of a top-level string left open
 * at the line end, else 0. depth: bracket depth inside a field, or NULL. */
static uint32_t py_token(py_lexer *L, size_t *pos, unsigned int *depth, int nest)
{
    const unsigned char *t = L->t;
    size_t n = L->n, i = *pos, begin = i;
    unsigned char c = t[i];
    uint32_t style;
    if (py_space(c)) {
        *pos = i + 1;
        return 0;
    }
    if (c == '#') {
        py_put(L, i, n, XXWIDGETS_CODE_STYLE_COMMENT);
        *pos = n;
        return 0;
    }
    if (py_ident_start(c)) {
        int raw, fmt;
        while (i < n && py_ident(t[i])) ++i;
        if (i < n && (t[i] == '\'' || t[i] == '"') && py_prefix(t + begin, i - begin, &raw, &fmt)) return py_string_token(L, pos, i, raw, fmt, nest);
        style = py_word(L, begin, i);
        py_put(L, begin, i, style);
        *pos = i;
        return 0;
    }
    if (c == '\'' || c == '"') return py_string_token(L, pos, i, 0, 0, nest);
    L->prev = PY_PREV_OTHER;
    if (py_digit(c) || (c == '.' && i + 1 < n && py_digit(t[i + 1]))) {
        int bad;
        i = py_number(L, i, &bad);
        py_put(L, begin, i, bad ? XXWIDGETS_CODE_STYLE_ERROR : XXWIDGETS_CODE_STYLE_NUMBER);
        L->first = 0;
        *pos = i;
        return 0;
    }
    if (c == '@' && L->first) {
        ++i;
        while (i < n && py_space(t[i])) ++i;
        while (i < n && (py_ident(t[i]) || t[i] == '.')) ++i;
        py_put(L, begin, i, XXWIDGETS_CODE_STYLE_DECORATOR);
        L->first = 0;
        *pos = i;
        return 0;
    }
    L->first = 0;
    if (py_operator_char(c)) {
        ++i;
        while (i < n && i < begin + 3 && py_operator_char(t[i])) ++i;
        style = i == begin + 1 && c == '!' ? XXWIDGETS_CODE_STYLE_ERROR : XXWIDGETS_CODE_STYLE_OPERATOR;
    } else
        switch (c) {
            case ':':
                if (i + 1 < n && t[i + 1] == '=') {
                    i += 2;
                    style = XXWIDGETS_CODE_STYLE_OPERATOR;
                } else {
                    ++i;
                    style = XXWIDGETS_CODE_STYLE_PUNCTUATION;
                }
                break;
            case '(': case '[': case '{':
                ++i;
                if (depth && *depth < PY_DEPTH_MAX) ++*depth;
                style = XXWIDGETS_CODE_STYLE_PUNCTUATION;
                break;
            case ')': case ']': case '}':
                ++i;
                if (depth && *depth > 1) --*depth;
                style = XXWIDGETS_CODE_STYLE_PUNCTUATION;
                break;
            case '.':
                if (i + 2 < n && t[i + 1] == '.' && t[i + 2] == '.') {
                    i += 3;
                    style = XXWIDGETS_CODE_STYLE_CONSTANT;
                } else {
                    ++i;
                    L->prev = PY_PREV_DOT;
                    style = XXWIDGETS_CODE_STYLE_PUNCTUATION;
                }
                break;
            case ',': case ';': case '\\':
                ++i;
                style = XXWIDGETS_CODE_STYLE_PUNCTUATION;
                break;
            case '`':
                ++i;
                style = XXWIDGETS_CODE_STYLE_OPERATOR;
                break;
            default:
                ++i;
                style = XXWIDGETS_CODE_STYLE_ERROR;
                break;
        }
    py_put(L, begin, i, style);
    *pos = i;
    return 0;
}

static int py_highlight_line(void *state, const char *line, size_t n, uint32_t in_state, uint32_t *out_state, xxwidgets_code_span *spans, size_t capacity,
                             size_t *count)
{
    py_lexer L;
    size_t i = 0;
    uint32_t next = 0, kind = in_state & PY_KIND;
    (void)state;
    if ((!line && n) || !out_state || !count || (!spans && capacity)) return 1;
    memset(&L, 0, sizeof(L));
    L.t = (const unsigned char *)(line ? line : "");
    L.n = n;
    L.spans = spans;
    L.capacity = capacity;
    L.prev = PY_PREV_NONE;
    L.first = 1;
    L.colon = -1;
    if (kind >= 1 && kind <= 4) {
        unsigned int field = (in_state >> PY_FIELD_SHIFT) & (PY_FIELD_DEPTH | PY_FIELD_SPEC);
        int raw = (in_state & PY_RAW) != 0, fmt = (in_state & PY_FMT) != 0;
        L.first = 0;
        L.prev = PY_PREV_OTHER;
        if (!fmt) field = 0;
        if (!py_string(&L, &i, kind == 1 || kind == 3 ? '\'' : '"', kind <= 2, raw, fmt, &field, 0))
            next = kind | (raw ? PY_RAW : 0u) | (fmt ? PY_FMT : 0u) | (field << PY_FIELD_SHIFT);
    }
    while (!next && i < n) next = py_token(&L, &i, NULL, 0);
    *out_state = next;
    *count = L.count;
    return L.overflow;
}

static const xxwidgets_code_highlighter py_highlighter = {
    sizeof(xxwidgets_code_highlighter), XXWIDGETS_CODE_HIGHLIGHTER_VERSION, "Python", NULL, NULL, NULL, py_highlight_line};

const xxwidgets_code_highlighter *xxwidgets_code_python_highlighter(void)
{
    return &py_highlighter;
}
