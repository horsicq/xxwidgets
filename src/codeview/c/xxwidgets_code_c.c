/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
/* A table-driven highlighter for C and languages with C-like tokens, lexed one
 * line at a time. The state between lines is the open token: a block comment,
 * a string continued by a backslash, or a directive continued by one. */
#include "xxwidgets/codeview/xxwidgets_code_c.h"
#include <ctype.h>
#include <string.h>

enum { C_NORMAL = 0, C_COMMENT, C_STRING, C_CHARACTER, C_DIRECTIVE };

typedef struct c_out {
    xxwidgets_code_span *spans;
    size_t capacity, count;
    int overflow;
} c_out;

static const xxwidgets_code_c_rules cpp_rules = {
    "alignas alignof and and_eq asm bitand bitor auto break case catch class compl concept const const_cast consteval constexpr constinit co_await co_return co_yield continue decltype default delete do dynamic_cast else enum explicit export extern final for friend "
    "goto if inline mutable namespace new noexcept not not_eq operator or or_eq override private protected public register reinterpret_cast requires return sizeof static static_assert static_cast struct "
    "switch template this thread_local throw try typedef typeid typename union using virtual volatile while xor xor_eq __cdecl __thiscall __stdcall __fastcall __vectorcall __forceinline __declspec __restrict",
    "void bool char short int long signed unsigned float double wchar_t char8_t char16_t char32_t __int8 __int16 __int32 __int64 BYTE WORD DWORD QWORD BOOL HANDLE HRESULT int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t size_t ptrdiff_t intptr_t uintptr_t",
    "true false nullptr NULL", "//", "/*", "*/", 1, 0};

static const xxwidgets_code_c_rules csharp_rules = {
    "abstract as base break case catch checked class const continue default delegate do else enum event explicit extern finally fixed for foreach goto if implicit in interface "
    "internal is lock namespace new operator out override params private protected public readonly ref return sealed sizeof stackalloc static struct switch this throw try "
    "typeof unchecked unsafe using virtual volatile while var get set",
    "void bool byte sbyte char short ushort int uint long ulong float double decimal string object", "true false null", "//", "/*", "*/", 1, 0};

static const xxwidgets_code_c_rules c_rules = {
    "auto break case const continue default do else enum extern for goto if inline register restrict return sizeof static struct switch typedef union volatile while "
    "_Alignas _Alignof _Atomic _Generic _Noreturn _Static_assert _Thread_local __cdecl __stdcall __fastcall __vectorcall __forceinline __declspec __restrict",
    "void char short int long float double signed unsigned _Bool bool _Complex __int8 __int16 __int32 __int64 __m64 __m128 __m128d __m128i __m256 __m256d __m256i "
    "BYTE WORD DWORD QWORD BOOL HANDLE HRESULT",
    "NULL true false TRUE FALSE INFINITY NAN",
    "//",
    "/*",
    "*/",
    1,
    0};

static void c_put(c_out *o, size_t from, size_t to, uint32_t style)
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
static int c_word(unsigned char c)
{
    return isalnum(c) || c == '_' || c == '$' || c >= 128;
}
static int c_same(const char *a, const char *b, size_t n, int ignore_case)
{
    size_t i;
    if (!ignore_case) return !memcmp(a, b, n);
    for (i = 0; i < n; ++i)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
    return 1;
}
static int c_in(const char *text, size_t n, const char *list, int ignore_case)
{
    const char *p = list;
    while (p && *p) {
        const char *end = strchr(p, ' ');
        size_t m = end ? (size_t)(end - p) : strlen(p);
        if (m == n && c_same(text, p, n, ignore_case)) return 1;
        if (!end) break;
        p = end + 1;
    }
    return 0;
}
static int c_starts(const char *t, size_t n, size_t i, const char *what)
{
    size_t m = what ? strlen(what) : 0;
    return m && m <= n - i && !memcmp(t + i, what, m);
}
/* After the opening of a block comment: its end, or the line's with *open. */
static size_t c_comment(const char *t, size_t n, size_t i, const char *close, int *open)
{
    size_t m = close ? strlen(close) : 0;
    *open = 0;
    if (!m) return n;
    for (; i + m <= n; ++i)
        if (!memcmp(t + i, close, m)) return i + m;
    *open = 1;
    return n;
}
/* After an opening quote: its end, or the line's; *open when a backslash
 * escapes the line's end. */
static size_t c_quote(const char *t, size_t n, size_t i, char quote, int *open)
{
    *open = 0;
    while (i < n) {
        if (t[i] == '\\') {
            if (i + 1 == n) {
                *open = t[n] == '\n';
                return n;
            }
            i += 2;
            continue;
        }
        if (t[i++] == quote) return i;
    }
    return n;
}
static int c_highlight_line(void *state, const char *t, size_t n, uint32_t in_state, uint32_t *out_state, xxwidgets_code_span *spans, size_t capacity,
                            size_t *count)
{
    const xxwidgets_code_c_rules *rules = state ? (const xxwidgets_code_c_rules *)state : &c_rules;
    c_out o;
    size_t i = 0, first = 0;
    uint32_t next = C_NORMAL;
    int open = 0, directive = 0;
    if (!t || !out_state || !count || (!spans && capacity)) return 1;
    o.spans = spans;
    o.capacity = capacity;
    o.count = 0;
    o.overflow = 0;
    if (in_state == C_COMMENT) {
        i = c_comment(t, n, 0, rules->block_close, &open);
        c_put(&o, 0, i, XXWIDGETS_CODE_STYLE_COMMENT);
        if (open) next = C_COMMENT;
    } else if (in_state == C_STRING || in_state == C_CHARACTER) {
        i = c_quote(t, n, 0, in_state == C_STRING ? '"' : '\'', &open);
        c_put(&o, 0, i, XXWIDGETS_CODE_STYLE_STRING);
        if (open) next = in_state;
    } else {
        while (first < n && isspace((unsigned char)t[first])) ++first;
        directive = in_state == C_DIRECTIVE || (rules->preprocessor && first < n && t[first] == '#');
    }
    while (!open && i < n) {
        size_t begin = i;
        unsigned char c = (unsigned char)t[i];
        uint32_t style = directive ? XXWIDGETS_CODE_STYLE_PREPROCESSOR : XXWIDGETS_CODE_STYLE_TEXT;
        if (c_starts(t, n, i, rules->line_comment)) {
            i = n;
            style = XXWIDGETS_CODE_STYLE_COMMENT;
        } else if (c_starts(t, n, i, rules->block_open)) {
            i = c_comment(t, n, i + strlen(rules->block_open), rules->block_close, &open);
            if (open) next = C_COMMENT;
            style = XXWIDGETS_CODE_STYLE_COMMENT;
        } else if (c == '"' || c == '\'') {
            i = c_quote(t, n, i + 1, (char)c, &open);
            if (open) next = c == '"' ? C_STRING : C_CHARACTER;
            style = XXWIDGETS_CODE_STYLE_STRING;
        } else if (isdigit(c) || (c == '.' && i + 1 < n && isdigit((unsigned char)t[i + 1]))) {
            int hex = c == '0' && i + 1 < n && (t[i + 1] == 'x' || t[i + 1] == 'X');
            ++i;
            while (i < n && (isalnum((unsigned char)t[i]) || t[i] == '.' || t[i] == '_' ||
                             ((t[i] == '+' || t[i] == '-') && (hex ? t[i - 1] == 'p' || t[i - 1] == 'P' : t[i - 1] == 'e' || t[i - 1] == 'E'))))
                ++i;
            if (!directive) style = XXWIDGETS_CODE_STYLE_NUMBER;
        } else if (c_word(c)) {
            size_t after, length;
            while (i < n && c_word((unsigned char)t[i])) ++i;
            length = i - begin;
            after = i;
            while (after < n && isspace((unsigned char)t[after])) ++after;
            if (directive) style = XXWIDGETS_CODE_STYLE_PREPROCESSOR;
            else if (c_in(t + begin, length, rules->keywords, rules->ignore_case)) style = XXWIDGETS_CODE_STYLE_KEYWORD;
            else if (c_in(t + begin, length, rules->types, rules->ignore_case) || (length > 2 && t[i - 2] == '_' && t[i - 1] == 't')) style = XXWIDGETS_CODE_STYLE_TYPE;
            else if (c_in(t + begin, length, rules->constants, rules->ignore_case)) style = XXWIDGETS_CODE_STYLE_CONSTANT;
            else if (after < n && t[after] == '(') style = XXWIDGETS_CODE_STYLE_FUNCTION;
        } else ++i;
        c_put(&o, begin, i, style);
    }
    if (directive && !open && n && t[n - 1] == '\\' && t[n] == '\n') next = C_DIRECTIVE;
    *out_state = next;
    *count = o.count;
    return o.overflow;
}

static int cpp_highlight_line(void *state, const char *t, size_t n, uint32_t in_state, uint32_t *out_state, xxwidgets_code_span *spans,
                              size_t capacity, size_t *count)
{
    return c_highlight_line(state ? state : (void *)&cpp_rules, t, n, in_state, out_state, spans, capacity, count);
}

const xxwidgets_code_highlighter *xxwidgets_code_cpp_highlighter(void)
{
    static const xxwidgets_code_highlighter highlighter = {
        sizeof(xxwidgets_code_highlighter), XXWIDGETS_CODE_HIGHLIGHTER_VERSION, "C++", NULL, NULL, NULL, cpp_highlight_line};
    return &highlighter;
}

static int csharp_highlight_line(void *state, const char *t, size_t n, uint32_t in_state, uint32_t *out_state, xxwidgets_code_span *spans,
                              size_t capacity, size_t *count)
{
    return c_highlight_line(state ? state : (void *)&csharp_rules, t, n, in_state, out_state, spans, capacity, count);
}

const xxwidgets_code_highlighter *xxwidgets_code_csharp_highlighter(void)
{
    static const xxwidgets_code_highlighter highlighter = {
        sizeof(xxwidgets_code_highlighter), XXWIDGETS_CODE_HIGHLIGHTER_VERSION, "C#", NULL, NULL, NULL, csharp_highlight_line};
    return &highlighter;
}

static const xxwidgets_code_highlighter c_highlighter = {
    sizeof(xxwidgets_code_highlighter), XXWIDGETS_CODE_HIGHLIGHTER_VERSION, "C", NULL, NULL, NULL, c_highlight_line};

const xxwidgets_code_highlighter *xxwidgets_code_c_highlighter(void)
{
    return &c_highlighter;
}
const xxwidgets_code_c_rules *xxwidgets_code_c_rules_c(void)
{
    return &c_rules;
}
