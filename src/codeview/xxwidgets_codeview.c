/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
/* Code view model shared by XXWIDGETS_CODEVIEW and the DIE signature editor:
 * text, line index, caret/selection, scrolling, find, markers, editing with
 * bounded undo/redo, and lazy line-incremental highlighting through
 * xxwidgets_code_highlighter. */
#include "xxwidgets_internal.h"
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define CODE_LIMIT XXWIDGETS_CODEVIEW_LIMIT
#define CODE_HISTORY_COUNT 64
#define CODE_HISTORY_BYTES (16u * 1024u * 1024u)
#define CODE_SPAN_LIMIT 262144u
#define CODE_MARKER_LIMIT 65536u
#define CODE_TOKEN_LIMIT 4194304u
#define CODE_BREAKPOINT_LIMIT 4096u
#define CODE_EXECUTION_LIGHT 0xffe8a3u
#define CODE_EXECUTION_DARK 0x4a3e17u
typedef struct code_snapshot {
    char *text;
    size_t caret, anchor, bytes;
} code_snapshot;
struct xxwidgets_codeview_state {
    size_t length, *lines, line_count, max_columns;
    size_t *breakpoint_lines, breakpoint_count, execution_line;
    xxwidgets_code_marker *markers, current;
    size_t marker_count;
    /* Tokens (application-defined ranges with ids, e.g. the names of a
     * source) and the id whose tokens are drawn highlighted. */
    xxwidgets_code_token *tokens;
    size_t token_count;
    size_t *byte_offsets, byte_count;
    xxwidgets_byte_command_fn byte_command;
    void *byte_command_user;
    uint64_t highlight_id;
    int context_events;
    int has_current;
    /* Styles per byte (line terminators included), valid for lines below
     * highlighted; line_states[i] is the highlighter state after line i. */
    unsigned char *styles;
    uint32_t *line_states;
    size_t highlighted;
    xxwidgets_code_span *spans; /* Scratch buffer handed to the highlighter. */
    size_t span_capacity;
    const xxwidgets_code_highlighter *highlighter;
    void *highlighter_state;
    int owns_highlighter_state;
    xxwidgets_code_theme *theme;
    unsigned int tab_width;
    int line_numbers;
    size_t caret, anchor, first_line, first_column, page_rows, page_columns, desired_column;
    int read_only, vertical, modified;
    uint64_t revision;
    char *saved;
    code_snapshot undo[CODE_HISTORY_COUNT], redo[CODE_HISTORY_COUNT];
    size_t undo_count, redo_count, undo_bytes, redo_bytes;
};
typedef struct xxwidgets_codeview_state code_state;

int xxwidgets_codeview_kind(const xxwidgets_widget *w)
{
    return w && (w->kind == XXWIDGETS_CODEVIEW || w->kind == XXWIDGETS_DIE_SIGNATURE_EDIT);
}
static size_t token_index_from(const code_state *s, size_t p);
static code_state *state(const xxwidgets_widget *w)
{
    return xxwidgets_codeview_kind(w) ? w->codeview : NULL;
}

/* ---- Themes ---------------------------------------------------------- */

static const xxwidgets_code_theme *default_theme(void)
{
    static xxwidgets_code_theme theme;
    static int ready;
    /* Plain data computed the same way by every caller; a race only writes
     * identical bytes. */
    if (!ready) {
        static const struct {
            uint32_t style, light, dark;
            unsigned char bold, italic;
        } colors[] = {{XXWIDGETS_CODE_STYLE_KEYWORD, 0x0000c8, 0x569cd6, 0, 0},       {XXWIDGETS_CODE_STYLE_BUILTIN, 0x795e26, 0xdcdcaa, 0, 0},
                      {XXWIDGETS_CODE_STYLE_TYPE, 0x267f99, 0x4ec9b0, 0, 0},          {XXWIDGETS_CODE_STYLE_FUNCTION, 0x795e26, 0xdcdcaa, 0, 0},
                      {XXWIDGETS_CODE_STYLE_CLASS, 0x267f99, 0x4ec9b0, 1, 0},         {XXWIDGETS_CODE_STYLE_DECORATOR, 0xaf00db, 0xc586c0, 0, 0},
                      {XXWIDGETS_CODE_STYLE_STRING, 0xa31515, 0xce9178, 0, 0},        {XXWIDGETS_CODE_STYLE_STRING_ESCAPE, 0xee0000, 0xd7ba7d, 0, 0},
                      {XXWIDGETS_CODE_STYLE_NUMBER, 0x098658, 0xb5cea8, 0, 0},        {XXWIDGETS_CODE_STYLE_COMMENT, 0x008000, 0x6a9955, 0, 1},
                      {XXWIDGETS_CODE_STYLE_CONSTANT, 0x0000ff, 0x569cd6, 0, 0},      {XXWIDGETS_CODE_STYLE_IDENTIFIER, 0x001080, 0x9cdcfe, 0, 0},
                      {XXWIDGETS_CODE_STYLE_PREPROCESSOR, 0xaf00db, 0xc586c0, 0, 0}, {XXWIDGETS_CODE_STYLE_ERROR, 0xe00000, 0xf44747, 0, 0},
                      {XXWIDGETS_CODE_STYLE_REGEX, 0x811f3f, 0xd16969, 0, 0}};
        xxwidgets_code_theme_init_plain(&theme);
        for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); ++i) {
            theme.styles[colors[i].style].foreground = colors[i].light;
            theme.styles[colors[i].style].dark_foreground = colors[i].dark;
            theme.styles[colors[i].style].bold = colors[i].bold;
            theme.styles[colors[i].style].italic = colors[i].italic;
        }
        ready = 1;
    }
    return &theme;
}
const xxwidgets_code_theme *xxwidgets_code_theme_default(void)
{
    return default_theme();
}
void xxwidgets_code_theme_init_plain(xxwidgets_code_theme *theme)
{
    if (!theme) return;
    for (size_t i = 0; i < XXWIDGETS_CODE_STYLE_COUNT; ++i) {
        xxwidgets_code_style_colors *c = theme->styles + i;
        c->foreground = c->background = c->dark_foreground = c->dark_background = XXWIDGETS_CODE_COLOR_DEFAULT;
        c->bold = c->italic = 0;
    }
}
/* A light-theme foreground made readable on a dark background: less
 * saturated and at least 85% bright (HSB), as the macOS editor did. */
static uint32_t derive_dark_foreground(uint32_t rgb)
{
    double r = ((rgb >> 16) & 255) / 255.0, g = ((rgb >> 8) & 255) / 255.0, b = (rgb & 255) / 255.0;
    double max = r > g ? (r > b ? r : b) : (g > b ? g : b), min = r < g ? (r < b ? r : b) : (g < b ? g : b);
    double h = 0, s = max > 0 ? (max - min) / max : 0, v = max, c, x, m, rr, gg, bb;
    if (max > min) {
        if (max == r) h = (g - b) / (max - min);
        else if (max == g) h = 2 + (b - r) / (max - min);
        else h = 4 + (r - g) / (max - min);
        h *= 60;
        if (h < 0) h += 360;
    }
    s *= 0.65;
    if (v < 0.85) v = 0.85;
    c = v * s;
    {
        double hh = h / 60, f = hh - 2 * (double)(int)(hh / 2);
        x = c * (1 - (f - 1 < 0 ? 1 - f : f - 1));
    }
    m = v - c;
    if (h < 60) rr = c, gg = x, bb = 0;
    else if (h < 120) rr = x, gg = c, bb = 0;
    else if (h < 180) rr = 0, gg = c, bb = x;
    else if (h < 240) rr = 0, gg = x, bb = c;
    else if (h < 300) rr = x, gg = 0, bb = c;
    else rr = c, gg = 0, bb = x;
    return ((uint32_t)((rr + m) * 255 + 0.5) << 16) | ((uint32_t)((gg + m) * 255 + 0.5) << 8) | (uint32_t)((bb + m) * 255 + 0.5);
}
/* A light background color as a dim tint for a dark appearance. */
static uint32_t derive_dark_background(uint32_t rgb)
{
    uint32_t r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    return ((r * 3 / 10) << 16) | ((g * 3 / 10) << 8) | (b * 3 / 10);
}
void xxwidgets_codeview_style_colors(const xxwidgets_widget *w, uint32_t style, int dark, uint32_t *foreground, uint32_t *background, int *bold, int *italic)
{
    code_state *s = state(w);
    const xxwidgets_code_style_colors *c;
    uint32_t fg, bg;
    c = (s ? s->theme : default_theme())->styles + (style < XXWIDGETS_CODE_STYLE_COUNT ? style : 0);
    fg = dark ? c->dark_foreground : c->foreground;
    if (dark && fg == XXWIDGETS_CODE_COLOR_DEFAULT && c->foreground != XXWIDGETS_CODE_COLOR_DEFAULT) fg = derive_dark_foreground(c->foreground);
    bg = dark ? c->dark_background : c->background;
    if (dark && bg == XXWIDGETS_CODE_COLOR_DEFAULT && c->background != XXWIDGETS_CODE_COLOR_DEFAULT) bg = derive_dark_background(c->background);
    if (foreground) *foreground = fg;
    if (background) *background = bg;
    if (bold) *bold = c->bold != 0;
    if (italic) *italic = c->italic != 0;
}

/* ---- Text geometry ----------------------------------------------------- */

static size_t next_byte(const char *s, size_t at)
{
    if (!s[at]) return at;
    do {
        ++at;
    } while (((unsigned char)s[at] & 0xc0) == 0x80);
    return at;
}
static size_t previous_byte(const char *s, size_t at)
{
    if (!at) return 0;
    do {
        --at;
    } while (at && ((unsigned char)s[at] & 0xc0) == 0x80);
    return at;
}
static int boundary(const char *s, size_t at)
{
    return ((unsigned char)s[at] & 0xc0) != 0x80;
}
static size_t line_of(const code_state *s, size_t at)
{
    size_t lo = 0, hi = s->line_count;
    while (lo + 1 < hi) {
        size_t m = lo + (hi - lo) / 2;
        if (s->lines[m] <= at) lo = m;
        else hi = m;
    }
    return lo;
}
static size_t line_end(const code_state *s, size_t line)
{
    return line + 1 < s->line_count ? s->lines[line + 1] - 1 : s->length;
}
static size_t tab_stop(const code_state *s, size_t col)
{
    return s->tab_width - col % s->tab_width;
}
static size_t column_at(const xxwidgets_widget *w, size_t at)
{
    const code_state *s = state(w);
    size_t p = s->lines[line_of(s, at)], col = 0;
    while (p < at) {
        col += w->text[p] == '\t' ? tab_stop(s, col) : 1;
        p = next_byte(w->text, p);
    }
    return col;
}
static size_t position_at(const xxwidgets_widget *w, size_t line, size_t column)
{
    const code_state *s = state(w);
    size_t p, end, col = 0;
    if (line >= s->line_count) line = s->line_count - 1;
    p = s->lines[line];
    end = line_end(s, line);
    while (p < end) {
        size_t width = w->text[p] == '\t' ? tab_stop(s, col) : 1;
        if (col + width > column) break;
        col += width;
        p = next_byte(w->text, p);
    }
    return p;
}
static size_t widest_line(const char *text, size_t n, unsigned int tab_width)
{
    size_t col = 0, max = 0;
    for (size_t i = 0; i < n;) {
        if (text[i] == '\n') {
            if (col > max) max = col;
            col = 0;
            ++i;
        } else {
            col += text[i] == '\t' ? tab_width - col % tab_width : 1;
            i = next_byte(text, i);
        }
    }
    return col > max ? col : max;
}
static void clamp_view(code_state *s)
{
    size_t rows = s->line_count > s->page_rows ? s->line_count - s->page_rows : 0,
           columns = s->max_columns + 1 > s->page_columns ? s->max_columns + 1 - s->page_columns : 0;
    if (s->first_line > rows) s->first_line = rows;
    if (s->first_column > columns) s->first_column = columns;
}
static void reveal(xxwidgets_widget *w)
{
    code_state *s = state(w);
    size_t line = line_of(s, s->caret), col = column_at(w, s->caret);
    if (line < s->first_line) s->first_line = line;
    else if (line - s->first_line >= s->page_rows) s->first_line = line - s->page_rows + 1;
    if (col < s->first_column) s->first_column = col;
    else if (col - s->first_column >= s->page_columns) s->first_column = col - s->page_columns + 1;
    clamp_view(s);
}
static xxwidgets_status sync_view(xxwidgets_widget *w)
{
    xxwidgets_status result;
    ++w->app->syncing;
    result = w->app->ops->sync(w);
    --w->app->syncing;
    return result;
}
static void emit_select(xxwidgets_widget *w)
{
    code_state *s = state(w);
    /* The DIE editor has always reported 0; the code view reports the caret. */
    xxwidgets_emit(w, XXWIDGETS_EVENT_SELECT, w->kind == XXWIDGETS_CODEVIEW && s ? (int)s->caret : 0);
}

/* ---- Highlighting ------------------------------------------------------ */

static void highlight_line(code_state *s, const char *text, size_t line)
{
    size_t start = s->lines[line], end = line_end(s, line), length = end - start;
    size_t styled = (line + 1 < s->line_count ? end + 1 : end) - start, count = 0, need;
    uint32_t in = line ? s->line_states[line - 1] : 0, out = 0;
    memset(s->styles + start, XXWIDGETS_CODE_STYLE_TEXT, styled);
    s->line_states[line] = 0;
    if (!s->highlighter) return;
    need = length + 2 < CODE_SPAN_LIMIT ? length + 2 : CODE_SPAN_LIMIT;
    if (s->span_capacity < need) {
        size_t capacity = need < 256 ? 256 : need;
        xxwidgets_code_span *spans = realloc(s->spans, capacity * sizeof(*spans));
        if (!spans) return; /* Shown as text; the next line starts afresh. */
        s->spans = spans;
        s->span_capacity = capacity;
    }
    if (s->highlighter->highlight_line(s->highlighter_state, text + start, length, in, &out, s->spans, s->span_capacity, &count) || count > s->span_capacity)
        return;
    for (size_t i = 0; i < count; ++i) {
        const xxwidgets_code_span *span = s->spans + i;
        size_t n;
        if (span->offset >= styled || !span->length || span->style > XXWIDGETS_CODE_STYLE_MAX) continue;
        n = span->length < styled - span->offset ? span->length : styled - span->offset;
        memset(s->styles + start + span->offset, (int)span->style, n);
    }
    s->line_states[line] = out;
}
static void ensure_highlighted(const xxwidgets_widget *w, size_t line)
{
    code_state *s = state(w);
    if (!s) return;
    if (line >= s->line_count) line = s->line_count - 1;
    while (s->highlighted <= line) highlight_line(s, w->text, s->highlighted++);
}
static void rehighlight(code_state *s)
{
    s->highlighted = 0;
    if (s->highlighter && s->highlighter->reset) s->highlighter->reset(s->highlighter_state);
}

/* ---- Document replacement ---------------------------------------------- */

static xxwidgets_status prepare(const char *input, unsigned int tab_width, char **text, unsigned char **styles, uint32_t **states, size_t **lines, size_t *length,
                                size_t *count, size_t *max_columns)
{
    size_t n = 0, j = 0, k = 1;
    char *copy;
    unsigned char *colors;
    uint32_t *ends;
    size_t *starts;
    if (!input) return XXWIDGETS_INVALID_ARGUMENT;
    while (n <= CODE_LIMIT && input[n]) ++n;
    if (n > CODE_LIMIT || !xxwidgets_valid_utf8(input)) return XXWIDGETS_INVALID_ARGUMENT;
    copy = malloc(n + 1);
    if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
    for (size_t i = 0; i < n; ++i) {
        if (input[i] == '\r') {
            copy[j++] = '\n';
            if (i + 1 < n && input[i + 1] == '\n') ++i;
        } else copy[j++] = input[i];
    }
    copy[j] = 0;
    n = j;
    for (size_t i = 0; i < n; ++i)
        if (copy[i] == '\n') ++k;
    colors = calloc(n ? n : 1, 1);
    starts = malloc(k * sizeof(*starts));
    ends = calloc(k, sizeof(*ends));
    if (!colors || !starts || !ends) {
        free(colors);
        free(starts);
        free(ends);
        free(copy);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    starts[0] = 0;
    j = 1;
    for (size_t i = 0; i < n; ++i)
        if (copy[i] == '\n') starts[j++] = i + 1;
    *text = copy;
    *styles = colors;
    *states = ends;
    *lines = starts;
    *length = n;
    *count = k;
    *max_columns = widest_line(copy, n, tab_width);
    return XXWIDGETS_OK;
}
static void clear_stack(code_snapshot *stack, size_t *count, size_t *bytes)
{
    for (size_t i = 0; i < *count; ++i) free(stack[i].text);
    *count = *bytes = 0;
}
static void push(code_snapshot *stack, size_t *count, size_t *bytes, char *text, size_t caret, size_t anchor)
{
    size_t n = strlen(text) + 1;
    while (*count && (*count >= CODE_HISTORY_COUNT || n > CODE_HISTORY_BYTES - *bytes)) {
        *bytes -= stack[0].bytes;
        free(stack[0].text);
        memmove(stack, stack + 1, (--*count) * sizeof(*stack));
    }
    if (n > CODE_HISTORY_BYTES) {
        free(text);
        return;
    }
    stack[*count] = (code_snapshot){text, caret, anchor, n};
    ++*count;
    *bytes += n;
}
/* Lines whose styles stay valid when old_text becomes text: those before the
 * line of the last non-blank byte ahead of the first difference (a
 * highlighter may look ahead over white space to the next token). */
static size_t unchanged_lines(const code_state *old, const char *old_text, const char *text)
{
    size_t p = 0, keep;
    while (old_text[p] && old_text[p] == text[p]) ++p;
    while (p && isspace((unsigned char)old_text[p - 1])) --p;
    if (!p) return 0;
    keep = line_of(old, p - 1);
    return keep < old->highlighted ? keep : old->highlighted;
}
/* All allocations and line-index work finish before publishing. Backend sync
 * failure restores the entire old document, caret, history and savepoint. */
static xxwidgets_status install(xxwidgets_widget *w, const char *text, size_t caret, size_t anchor, int clean, char **old_text)
{
    code_state *old = state(w), *next;
    xxwidgets_status result;
    char *source = NULL, *saved = NULL;
    unsigned char *styles = NULL;
    uint32_t *states = NULL;
    size_t *lines = NULL, n = 0, count = 0, max = 0, keep;
    result = prepare(text, old->tab_width, &source, &styles, &states, &lines, &n, &count, &max);
    if (result != XXWIDGETS_OK) return result;
    if (clean) {
        saved = xxwidgets_strdup(source);
        if (!saved) {
            free(source);
            free(styles);
            free(states);
            free(lines);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
    }
    next = malloc(sizeof(*next));
    if (!next) {
        free(source);
        free(styles);
        free(states);
        free(lines);
        free(saved);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    *next = *old;
    next->breakpoint_lines = NULL;
    next->breakpoint_count = next->execution_line = 0;
    next->markers = NULL;
    next->marker_count = 0;
    next->tokens = NULL;
    next->token_count = 0;
    next->byte_offsets = NULL;
    next->byte_count = 0;
    next->has_current = 0;
    next->length = n;
    next->lines = lines;
    next->line_count = count;
    next->max_columns = max;
    next->styles = styles;
    next->line_states = states;
    if (clean) rehighlight(next);
    else {
        keep = unchanged_lines(old, w->text, source);
        if (keep >= count) keep = count - 1;
        if (keep) {
            memcpy(styles, old->styles, lines[keep]);
            memcpy(states, old->line_states, keep * sizeof(*states));
        }
        next->highlighted = keep;
    }
    next->caret = caret <= n ? caret : n;
    next->anchor = anchor <= n ? anchor : n;
    while (next->caret && !boundary(source, next->caret)) --next->caret;
    while (next->anchor && !boundary(source, next->anchor)) --next->anchor;
    next->vertical = 0;
    if (clean) {
        next->saved = saved;
        next->first_line = next->first_column = 0;
    }
    next->modified = strcmp(source, next->saved) != 0;
    next->revision = old->revision + 1;
    *old_text = w->text;
    w->text = source;
    w->codeview = next;
    reveal(w);
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        /* The scratch span buffer may have grown while syncing. */
        old->spans = next->spans;
        old->span_capacity = next->span_capacity;
        w->text = *old_text;
        w->codeview = old;
        (void)sync_view(w);
        free(source);
        free(styles);
        free(states);
        free(lines);
        free(saved);
        free(next);
        *old_text = NULL;
        return result;
    }
    free(old->breakpoint_lines);
    free(old->markers);
    free(old->tokens);
    free(old->byte_offsets);
    free(old->styles);
    free(old->line_states);
    free(old->lines);
    if (clean) {
        free(old->saved);
        clear_stack(next->undo, &next->undo_count, &next->undo_bytes);
        clear_stack(next->redo, &next->redo_count, &next->redo_bytes);
    }
    free(old);
    return XXWIDGETS_OK;
}
static xxwidgets_status bind_highlighter(code_state *s, const xxwidgets_code_highlighter *h, void *user)
{
    void *hs = user;
    int owns = 0;
    if (h && (h->struct_size < sizeof(*h) || h->version != XXWIDGETS_CODE_HIGHLIGHTER_VERSION || !h->highlight_line)) return XXWIDGETS_INVALID_ARGUMENT;
    if (h && h->create) {
        hs = h->create(user);
        if (!hs) return XXWIDGETS_OUT_OF_MEMORY;
        owns = 1;
    }
    if (s->highlighter && s->owns_highlighter_state && s->highlighter->destroy) s->highlighter->destroy(s->highlighter_state);
    s->highlighter = h;
    s->highlighter_state = hs;
    s->owns_highlighter_state = owns;
    rehighlight(s);
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_codeview_init(xxwidgets_widget *w, int editable, const xxwidgets_code_highlighter *highlighter, const xxwidgets_code_theme *theme)
{
    code_state *s = calloc(1, sizeof(*s));
    xxwidgets_status result;
    char *text = NULL;
    if (!s) return XXWIDGETS_OUT_OF_MEMORY;
    s->tab_width = 4;
    s->line_numbers = 1;
    s->read_only = !editable;
    s->theme = malloc(sizeof(*s->theme));
    if (!s->theme) {
        free(s);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    memcpy(s->theme, theme ? theme : default_theme(), sizeof(*s->theme));
    result = prepare(w->text, s->tab_width, &text, &s->styles, &s->line_states, &s->lines, &s->length, &s->line_count, &s->max_columns);
    if (result == XXWIDGETS_OK) {
        s->saved = xxwidgets_strdup(text);
        if (!s->saved) result = XXWIDGETS_OUT_OF_MEMORY;
    }
    if (result == XXWIDGETS_OK && highlighter) result = bind_highlighter(s, highlighter, NULL);
    if (result != XXWIDGETS_OK) {
        free(text);
        free(s->saved);
        free(s->styles);
        free(s->line_states);
        free(s->lines);
        free(s->theme);
        free(s);
        return result;
    }
    s->page_rows = 1;
    s->page_columns = 1;
    free(w->text);
    w->text = text;
    w->codeview = s;
    return XXWIDGETS_OK;
}
void xxwidgets_codeview_dispose(xxwidgets_widget *w)
{
    code_state *s = state(w);
    if (!s) return;
    if (s->highlighter && s->owns_highlighter_state && s->highlighter->destroy) s->highlighter->destroy(s->highlighter_state);
    clear_stack(s->undo, &s->undo_count, &s->undo_bytes);
    clear_stack(s->redo, &s->redo_count, &s->redo_bytes);
    free(s->saved);
    free(s->styles);
    free(s->line_states);
    free(s->spans);
    free(s->lines);
    free(s->breakpoint_lines);
    free(s->markers);
    free(s->tokens);
    free(s->byte_offsets);
    free(s->theme);
    free(s);
    w->codeview = NULL;
}

/* ---- Public API ---------------------------------------------------------- */

xxwidgets_status xxwidgets_codeview_set_text(xxwidgets_widget *w, const char *text)
{
    char *old = NULL;
    xxwidgets_status result;
    if (!state(w)) return XXWIDGETS_INVALID_ARGUMENT;
    result = install(w, text, 0, 0, 1, &old);
    free(old);
    return result;
}
const char *xxwidgets_codeview_text(const xxwidgets_widget *w)
{
    return state(w) ? w->text : NULL;
}
size_t xxwidgets_codeview_line_count(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->line_count : 0;
}
xxwidgets_status xxwidgets_codeview_line_range(const xxwidgets_widget *w, size_t line, size_t *offset, size_t *length)
{
    code_state *s = state(w);
    if (!s || !line || line > s->line_count || !offset || !length) return XXWIDGETS_INVALID_ARGUMENT;
    *offset = s->lines[line - 1];
    *length = line_end(s, line - 1) - *offset;
    return XXWIDGETS_OK;
}
/* Restores the old view state when the backend cannot show the new one. */
static xxwidgets_status sync_or_restore(xxwidgets_widget *w, code_state *s, const code_state *before)
{
    xxwidgets_status result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->caret = before->caret;
        s->anchor = before->anchor;
        s->first_line = before->first_line;
        s->first_column = before->first_column;
        s->read_only = before->read_only;
        s->line_numbers = before->line_numbers;
        (void)sync_view(w);
    }
    return result;
}
xxwidgets_status xxwidgets_codeview_set_highlighter(xxwidgets_widget *w, const xxwidgets_code_highlighter *h, void *user)
{
    code_state *s = state(w);
    xxwidgets_status result;
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    result = bind_highlighter(s, h, user);
    if (result == XXWIDGETS_OK) (void)sync_view(w);
    return result;
}
const xxwidgets_code_highlighter *xxwidgets_codeview_highlighter(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->highlighter : NULL;
}
xxwidgets_status xxwidgets_codeview_set_theme(xxwidgets_widget *w, const xxwidgets_code_theme *theme)
{
    code_state *s = state(w);
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    memcpy(s->theme, theme ? theme : default_theme(), sizeof(*s->theme));
    (void)sync_view(w);
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_codeview_get_theme(const xxwidgets_widget *w, xxwidgets_code_theme *theme)
{
    code_state *s = state(w);
    if (!s || !theme) return XXWIDGETS_INVALID_ARGUMENT;
    memcpy(theme, s->theme, sizeof(*theme));
    return XXWIDGETS_OK;
}
uint32_t xxwidgets_codeview_style_at(const xxwidgets_widget *w, size_t at)
{
    code_state *s = state(w);
    if (!s || at >= s->length) return XXWIDGETS_CODE_STYLE_TEXT;
    ensure_highlighted(w, line_of(s, at));
    return s->styles[at];
}
xxwidgets_status xxwidgets_codeview_set_line_numbers(xxwidgets_widget *w, int visible)
{
    code_state *s = state(w), before;
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    before = *s;
    s->line_numbers = visible != 0;
    return sync_or_restore(w, s, &before);
}
int xxwidgets_codeview_line_numbers(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->line_numbers : 0;
}
xxwidgets_status xxwidgets_codeview_set_tab_width(xxwidgets_widget *w, unsigned int columns)
{
    code_state *s = state(w);
    unsigned int old;
    size_t old_max, fl, fc;
    xxwidgets_status result;
    if (!s || columns < 1 || columns > 16) return XXWIDGETS_INVALID_ARGUMENT;
    old = s->tab_width;
    old_max = s->max_columns;
    fl = s->first_line;
    fc = s->first_column;
    s->tab_width = columns;
    s->max_columns = widest_line(w->text, s->length, columns);
    clamp_view(s);
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->tab_width = old;
        s->max_columns = old_max;
        s->first_line = fl;
        s->first_column = fc;
        (void)sync_view(w);
    }
    return result;
}
unsigned int xxwidgets_codeview_tab_width(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->tab_width : 0;
}
xxwidgets_status xxwidgets_codeview_set_editable(xxwidgets_widget *w, int editable)
{
    code_state *s = state(w);
    int old;
    xxwidgets_status result;
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    old = s->read_only;
    s->read_only = editable == 0;
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->read_only = old;
        (void)sync_view(w);
    } else if (editable) {
        free(s->byte_offsets);
        s->byte_offsets = NULL;
        s->byte_count = 0;
    }
    return result;
}
int xxwidgets_codeview_editable(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? !s->read_only : 0;
}
int xxwidgets_codeview_modified(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->modified : 0;
}
xxwidgets_status xxwidgets_codeview_mark_saved(xxwidgets_widget *w)
{
    code_state *s = state(w);
    char *copy;
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    copy = xxwidgets_strdup(w->text);
    if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
    free(s->saved);
    s->saved = copy;
    s->modified = 0;
    return XXWIDGETS_OK;
}
size_t xxwidgets_codeview_cursor(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->caret : SIZE_MAX;
}
size_t xxwidgets_codeview_current_line(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? line_of(s, s->caret) + 1 : 0;
}
xxwidgets_status xxwidgets_codeview_position(const xxwidgets_widget *w, size_t *line, size_t *column)
{
    code_state *s = state(w);
    if (!s || !line || !column) return XXWIDGETS_INVALID_ARGUMENT;
    *line = line_of(s, s->caret) + 1;
    *column = column_at(w, s->caret) + 1;
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_codeview_set_selection(xxwidgets_widget *w, size_t offset, size_t length)
{
    code_state *s = state(w);
    size_t old, anchor, fl, fc;
    xxwidgets_status result;
    if (!s || offset > s->length || length > s->length - offset || !boundary(w->text, offset) || !boundary(w->text, offset + length)) return XXWIDGETS_INVALID_ARGUMENT;
    old = s->caret;
    anchor = s->anchor;
    fl = s->first_line;
    fc = s->first_column;
    s->anchor = offset;
    s->caret = offset + length;
    s->vertical = 0;
    reveal(w);
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->caret = old;
        s->anchor = anchor;
        s->first_line = fl;
        s->first_column = fc;
        (void)sync_view(w);
    }
    return result;
}
xxwidgets_status xxwidgets_codeview_set_cursor(xxwidgets_widget *w, size_t offset)
{
    return xxwidgets_codeview_set_selection(w, offset, 0);
}
xxwidgets_status xxwidgets_codeview_get_selection(const xxwidgets_widget *w, size_t *offset, size_t *length)
{
    code_state *s = state(w);
    if (!s || !offset || !length) return XXWIDGETS_INVALID_ARGUMENT;
    *offset = s->caret < s->anchor ? s->caret : s->anchor;
    *length = s->caret < s->anchor ? s->anchor - s->caret : s->caret - s->anchor;
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_codeview_set_byte_spans(xxwidgets_widget *w, const size_t *offsets, size_t count)
{
    code_state *s = state(w);
    size_t *copy = NULL, *old, old_count;
    xxwidgets_status result;
    if (!s || w->kind != XXWIDGETS_CODEVIEW || count > s->length / 2 || (count && (!s->read_only || !offsets)))
        return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; ++i) {
        size_t p = offsets[i];
        if (p > s->length - 2 || (i && p < offsets[i - 1] + 2) ||
            !isxdigit((unsigned char)w->text[p]) || !isxdigit((unsigned char)w->text[p + 1]))
            return XXWIDGETS_INVALID_ARGUMENT;
    }
    if (count) {
        copy = malloc(count * sizeof(*copy));
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        memcpy(copy, offsets, count * sizeof(*copy));
    }
    old = s->byte_offsets;
    old_count = s->byte_count;
    s->byte_offsets = copy;
    s->byte_count = count;
    result = sync_view(w);
    if (result == XXWIDGETS_OK) free(old);
    else {
        s->byte_offsets = old;
        s->byte_count = old_count;
        free(copy);
        (void)sync_view(w);
    }
    return result;
}

/* Find the first byte whose second digit is at or after p. */
static size_t byte_index_from(const code_state *s, size_t p)
{
    size_t lo = 0, hi = s->byte_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (s->byte_offsets[mid] + 2 <= p) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

int xxwidgets_codeview_byte_selection(const xxwidgets_widget *w, size_t *first, size_t *count)
{
    const code_state *s = state(w);
    if (!first || !count) return 0;
    *first = *count = 0;
    if (!s || !s->byte_count) return 0;
    size_t from = s->caret < s->anchor ? s->caret : s->anchor;
    size_t to = s->caret > s->anchor ? s->caret : s->anchor;
    if (from == to) ++to;
    size_t start = byte_index_from(s, from);
    /* A pair starting at 'to' is the first one wholly past the range. */
    size_t end = byte_index_from(s, to + 1);
    if (start == end) return 0;
    *first = start;
    *count = end - start;
    return 1;
}

xxwidgets_status xxwidgets_codeview_set_byte_command(xxwidgets_widget *w, xxwidgets_byte_command_fn callback, void *userdata)
{
    code_state *s = state(w);
    if (!s || w->kind != XXWIDGETS_CODEVIEW) return XXWIDGETS_INVALID_ARGUMENT;
    s->byte_command = callback;
    s->byte_command_user = callback ? userdata : NULL;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_codeview_copy(xxwidgets_widget *w)
{
    code_state *s = state(w);
    size_t from, to;
    char *copy;
    xxwidgets_status result;
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    from = s->caret < s->anchor ? s->caret : s->anchor;
    to = s->caret > s->anchor ? s->caret : s->anchor;
    if ((!s->byte_count && from == to) || !w->app->ops->copy_text) return XXWIDGETS_UNAVAILABLE;
    if (s->byte_count) {
        size_t first, count, n = 0;
        if (!xxwidgets_codeview_byte_selection(w, &first, &count)) return XXWIDGETS_UNAVAILABLE;
        copy = malloc(count * 3);
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        for (size_t i = first; i < first + count; ++i) {
            size_t p = s->byte_offsets[i];
            if (n) copy[n++] = ' ';
            copy[n++] = (char)toupper((unsigned char)w->text[p]);
            copy[n++] = (char)toupper((unsigned char)w->text[p + 1]);
        }
        copy[n] = 0;
    } else {
        copy = malloc(to - from + 1);
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        memcpy(copy, w->text + from, to - from);
        copy[to - from] = 0;
    }
    result = w->app->ops->copy_text(w->parent, copy);
    free(copy);
    return result;
}
xxwidgets_status xxwidgets_codeview_go_to_line(xxwidgets_widget *w, size_t line)
{
    code_state *s = state(w);
    if (!s || !line || line > s->line_count) return XXWIDGETS_INVALID_ARGUMENT;
    return xxwidgets_codeview_set_cursor(w, s->lines[line - 1]);
}
xxwidgets_status xxwidgets_codeview_set_first_visible_line(xxwidgets_widget *w, size_t line)
{
    code_state *s = state(w);
    size_t fl;
    xxwidgets_status result;
    if (!s || !line || line > s->line_count) return XXWIDGETS_INVALID_ARGUMENT;
    fl = s->first_line;
    s->first_line = line - 1;
    clamp_view(s);
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->first_line = fl;
        (void)sync_view(w);
    }
    return result;
}
size_t xxwidgets_codeview_first_visible_line(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->first_line + 1 : 0;
}
xxwidgets_status xxwidgets_codeview_ensure_line_visible(xxwidgets_widget *w, size_t line)
{
    code_state *s = state(w);
    size_t first;
    if (!s || !line || line > s->line_count) return XXWIDGETS_INVALID_ARGUMENT;
    first = s->first_line;
    if (line - 1 < first) first = line - 1;
    else if (line - 1 - first >= s->page_rows) first = line - s->page_rows;
    return first == s->first_line ? XXWIDGETS_OK : xxwidgets_codeview_set_first_visible_line(w, first + 1);
}
xxwidgets_status xxwidgets_codeview_insert(xxwidgets_widget *w, const char *text)
{
    code_state *s = state(w);
    char *insert = NULL, *combined, *old = NULL;
    unsigned char *colors = NULL;
    uint32_t *ends = NULL;
    size_t *lines = NULL, n = 0, count = 0, max = 0, from, to;
    xxwidgets_status result;
    if (!s || !text) return XXWIDGETS_INVALID_ARGUMENT;
    if (s->read_only) return XXWIDGETS_UNAVAILABLE;
    result = prepare(text, s->tab_width, &insert, &colors, &ends, &lines, &n, &count, &max);
    free(colors);
    free(ends);
    free(lines);
    if (result != XXWIDGETS_OK) return result;
    from = s->caret < s->anchor ? s->caret : s->anchor;
    to = s->caret > s->anchor ? s->caret : s->anchor;
    if (n > CODE_LIMIT - (s->length - (to - from))) {
        free(insert);
        return XXWIDGETS_INVALID_ARGUMENT;
    }
    if (n == to - from && !memcmp(w->text + from, insert, n)) {
        free(insert);
        return xxwidgets_codeview_set_cursor(w, from + n);
    }
    combined = malloc(s->length - (to - from) + n + 1);
    if (!combined) {
        free(insert);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    memcpy(combined, w->text, from);
    memcpy(combined + from, insert, n);
    memcpy(combined + from + n, w->text + to, s->length - to + 1);
    free(insert);
    {
        size_t caret = s->caret, anchor = s->anchor;
        result = install(w, combined, from + n, from + n, 0, &old);
        if (result == XXWIDGETS_OK) {
            s = state(w);
            clear_stack(s->redo, &s->redo_count, &s->redo_bytes);
            push(s->undo, &s->undo_count, &s->undo_bytes, old, caret, anchor);
        }
    }
    free(combined);
    return result;
}
static xxwidgets_status replay(xxwidgets_widget *w, int redo)
{
    code_state *s = state(w);
    code_snapshot item;
    size_t caret, anchor;
    char *old = NULL;
    xxwidgets_status result;
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    if (s->read_only) return XXWIDGETS_UNAVAILABLE;
    if (!(redo ? s->redo_count : s->undo_count)) return XXWIDGETS_UNAVAILABLE;
    item = redo ? s->redo[s->redo_count - 1] : s->undo[s->undo_count - 1];
    caret = s->caret;
    anchor = s->anchor;
    result = install(w, item.text, item.caret, item.anchor, 0, &old);
    if (result != XXWIDGETS_OK) return result;
    s = state(w);
    if (redo) {
        --s->redo_count;
        s->redo_bytes -= item.bytes;
        push(s->undo, &s->undo_count, &s->undo_bytes, old, caret, anchor);
    } else {
        --s->undo_count;
        s->undo_bytes -= item.bytes;
        push(s->redo, &s->redo_count, &s->redo_bytes, old, caret, anchor);
    }
    free(item.text);
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_codeview_undo(xxwidgets_widget *w)
{
    return replay(w, 0);
}
xxwidgets_status xxwidgets_codeview_redo(xxwidgets_widget *w)
{
    return replay(w, 1);
}
static unsigned char folded(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 'a' - 'A') : c;
}
xxwidgets_status xxwidgets_codeview_find(xxwidgets_widget *w, const char *text, int match_case, int backwards)
{
    code_state *s = state(w);
    size_t n, from, to, *prefix, j = 0, first = SIZE_MAX, last = SIZE_MAX, preferred = SIZE_MAX;
    if (!s || !text || !xxwidgets_valid_utf8(text) || !(n = strlen(text))) return XXWIDGETS_INVALID_ARGUMENT;
    if (n > s->length) return XXWIDGETS_UNAVAILABLE;
    prefix = malloc(n * sizeof(*prefix));
    if (!prefix) return XXWIDGETS_OUT_OF_MEMORY;
    prefix[0] = 0;
    /* Prefix matching keeps repeated-prefix searches linear in the document
     * and query sizes; no case-folded document allocation is needed. */
    for (size_t i = 1; i < n; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (!match_case) c = folded(c);
        while (j && c != (match_case ? (unsigned char)text[j] : folded((unsigned char)text[j]))) j = prefix[j - 1];
        if (c == (match_case ? (unsigned char)text[j] : folded((unsigned char)text[j]))) ++j;
        prefix[i] = j;
    }
    from = s->caret < s->anchor ? s->caret : s->anchor;
    to = s->caret > s->anchor ? s->caret : s->anchor;
    j = 0;
    for (size_t i = 0; i < s->length; ++i) {
        unsigned char c = (unsigned char)w->text[i];
        if (!match_case) c = folded(c);
        while (j && c != (match_case ? (unsigned char)text[j] : folded((unsigned char)text[j]))) j = prefix[j - 1];
        if (c == (match_case ? (unsigned char)text[j] : folded((unsigned char)text[j]))) ++j;
        if (j == n) {
            size_t at = i + 1 - n;
            if (boundary(w->text, at) && boundary(w->text, i + 1)) {
                if (first == SIZE_MAX) first = at;
                last = at;
                if (backwards) {
                    if (at < from) preferred = at;
                } else if (preferred == SIZE_MAX && at >= to) preferred = at;
            }
            j = prefix[j - 1];
        }
    }
    free(prefix);
    if (preferred == SIZE_MAX) preferred = backwards ? last : first;
    return preferred == SIZE_MAX ? XXWIDGETS_UNAVAILABLE : xxwidgets_codeview_set_selection(w, preferred, n);
}

/* ---- Markers -------------------------------------------------------------- */

static int line_compare(const void *a, const void *b)
{
    size_t x = *(const size_t *)a, y = *(const size_t *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}
xxwidgets_status xxwidgets_codeview_set_debug_markers(xxwidgets_widget *w, const size_t *lines, size_t count, size_t execution_line)
{
    code_state *s = state(w);
    size_t *copy = NULL, *previous, previous_count, previous_execution;
    xxwidgets_status result;
    if (!s || count > CODE_BREAKPOINT_LIMIT || (count && !lines) || execution_line > s->line_count) return XXWIDGETS_INVALID_ARGUMENT;
    if (count) {
        copy = malloc(count * sizeof(*copy));
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        memcpy(copy, lines, count * sizeof(*copy));
        qsort(copy, count, sizeof(*copy), line_compare);
        for (size_t i = 0; i < count; ++i)
            if (!copy[i] || copy[i] > s->line_count || (i && copy[i] == copy[i - 1])) {
                free(copy);
                return XXWIDGETS_INVALID_ARGUMENT;
            }
    }
    previous = s->breakpoint_lines;
    previous_count = s->breakpoint_count;
    previous_execution = s->execution_line;
    s->breakpoint_lines = copy;
    s->breakpoint_count = count;
    s->execution_line = execution_line;
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->breakpoint_lines = previous;
        s->breakpoint_count = previous_count;
        s->execution_line = previous_execution;
        (void)sync_view(w);
        free(copy);
    } else free(previous);
    return result;
}
static int marker_valid(const code_state *s, const xxwidgets_code_marker *m)
{
    return m->first_line && m->first_line <= m->last_line && m->last_line <= s->line_count && m->background <= 0xffffff &&
           (m->dark_background <= 0xffffff || m->dark_background == XXWIDGETS_CODE_COLOR_DEFAULT);
}
xxwidgets_status xxwidgets_codeview_set_markers(xxwidgets_widget *w, const xxwidgets_code_marker *markers, size_t count)
{
    code_state *s = state(w);
    xxwidgets_code_marker *copy = NULL, *previous;
    size_t previous_count;
    xxwidgets_status result;
    if (!s || count > CODE_MARKER_LIMIT || (count && !markers)) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; ++i)
        if (!marker_valid(s, markers + i)) return XXWIDGETS_INVALID_ARGUMENT;
    if (count) {
        copy = malloc(count * sizeof(*copy));
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        memcpy(copy, markers, count * sizeof(*copy));
    }
    previous = s->markers;
    previous_count = s->marker_count;
    s->markers = copy;
    s->marker_count = count;
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->markers = previous;
        s->marker_count = previous_count;
        (void)sync_view(w);
        free(copy);
    } else free(previous);
    return result;
}
size_t xxwidgets_codeview_marker_count(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->marker_count : 0;
}
xxwidgets_status xxwidgets_codeview_set_current_marker(xxwidgets_widget *w, const xxwidgets_code_marker *marker)
{
    code_state *s = state(w);
    xxwidgets_code_marker previous;
    int had;
    xxwidgets_status result;
    if (!s || (marker && !marker_valid(s, marker))) return XXWIDGETS_INVALID_ARGUMENT;
    previous = s->current;
    had = s->has_current;
    s->has_current = marker != NULL;
    if (marker) s->current = *marker;
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->current = previous;
        s->has_current = had;
        (void)sync_view(w);
    }
    return result;
}
/* ---- Tokens ---------------------------------------------------------------- */

/* index of the first token ending after byte p */
static size_t token_index_from(const code_state *s, size_t p)
{
    size_t lo = 0, hi = s->token_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (s->tokens[mid].offset + s->tokens[mid].length <= p) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}
xxwidgets_status xxwidgets_codeview_set_tokens(xxwidgets_widget *w, const xxwidgets_code_token *tokens, size_t count)
{
    code_state *s = state(w);
    xxwidgets_code_token *copy = NULL, *previous;
    size_t previous_count;
    xxwidgets_status result;
    if (!s || count > CODE_TOKEN_LIMIT || (count && !tokens)) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; ++i) {
        const xxwidgets_code_token *t = tokens + i;
        if (!t->length || !t->id || t->offset > s->length || t->length > s->length - t->offset || !boundary(w->text, t->offset) ||
            !boundary(w->text, t->offset + t->length) || (i && t->offset < tokens[i - 1].offset + tokens[i - 1].length))
            return XXWIDGETS_INVALID_ARGUMENT;
    }
    if (count) {
        copy = malloc(count * sizeof(*copy));
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        memcpy(copy, tokens, count * sizeof(*copy));
    }
    previous = s->tokens;
    previous_count = s->token_count;
    s->tokens = copy;
    s->token_count = count;
    result = sync_view(w);
    if (result != XXWIDGETS_OK) {
        s->tokens = previous;
        s->token_count = previous_count;
        (void)sync_view(w);
        free(copy);
    } else free(previous);
    return result;
}
size_t xxwidgets_codeview_token_count(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->token_count : 0;
}
xxwidgets_status xxwidgets_codeview_token_at(const xxwidgets_widget *w, size_t byte_offset, xxwidgets_code_token *token)
{
    code_state *s = state(w);
    size_t i;
    if (!s || !token) return XXWIDGETS_INVALID_ARGUMENT;
    i = token_index_from(s, byte_offset);
    if (i < s->token_count && s->tokens[i].offset <= byte_offset) {
        *token = s->tokens[i];
        return XXWIDGETS_OK;
    }
    /* just after a token (a caret at the end of a name) */
    if (i && s->tokens[i - 1].offset + s->tokens[i - 1].length == byte_offset) {
        *token = s->tokens[i - 1];
        return XXWIDGETS_OK;
    }
    return XXWIDGETS_UNAVAILABLE;
}
xxwidgets_status xxwidgets_codeview_set_highlight(xxwidgets_widget *w, uint64_t id)
{
    code_state *s = state(w);
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    if (s->highlight_id == id) return XXWIDGETS_OK;
    s->highlight_id = id;
    return sync_view(w);
}
uint64_t xxwidgets_codeview_highlight(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->highlight_id : 0;
}
size_t xxwidgets_codeview_highlight_count(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    size_t i, n = 0;
    if (!s || !s->highlight_id) return 0;
    for (i = 0; i < s->token_count; ++i)
        if (s->tokens[i].id == s->highlight_id) ++n;
    return n;
}
xxwidgets_status xxwidgets_codeview_set_context_events(xxwidgets_widget *w, int enabled)
{
    code_state *s = state(w);
    if (!s) return XXWIDGETS_INVALID_ARGUMENT;
    s->context_events = enabled != 0;
    return XXWIDGETS_OK;
}
int xxwidgets_codeview_context_events(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? s->context_events : 0;
}
uint32_t xxwidgets_codeview_highlight_color(int kind, int dark)
{
    if (kind == 2) return dark ? 0x22507Au : 0xC9E2FFu; /* definition */
    return dark ? 0x5A4A18u : 0xFFE79Au;                /* reference */
}

static uint32_t marker_color(const xxwidgets_code_marker *m, int dark)
{
    if (!dark) return m->background;
    return m->dark_background != XXWIDGETS_CODE_COLOR_DEFAULT ? m->dark_background : derive_dark_background(m->background);
}
void xxwidgets_codeview_line_marker(const xxwidgets_widget *w, size_t line, int dark, int *breakpoint, int *execution, uint32_t *background)
{
    code_state *s = state(w);
    size_t lo = 0, hi = s ? s->breakpoint_count : 0;
    if (breakpoint) *breakpoint = 0;
    if (execution) *execution = s && s->execution_line == line + 1;
    if (background) *background = XXWIDGETS_CODE_COLOR_DEFAULT;
    if (!s) return;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (s->breakpoint_lines[mid] < line + 1) lo = mid + 1;
        else hi = mid;
    }
    if (breakpoint) *breakpoint = lo < s->breakpoint_count && s->breakpoint_lines[lo] == line + 1;
    if (!background) return;
    if (s->has_current && line + 1 >= s->current.first_line && line + 1 <= s->current.last_line) {
        *background = marker_color(&s->current, dark);
        return;
    }
    for (size_t i = s->marker_count; i-- > 0;)
        if (line + 1 >= s->markers[i].first_line && line + 1 <= s->markers[i].last_line) {
            *background = marker_color(s->markers + i, dark);
            return;
        }
}
uint32_t xxwidgets_codeview_line_background(const xxwidgets_widget *w, size_t line, int dark)
{
    int execution = 0;
    uint32_t background = XXWIDGETS_CODE_COLOR_DEFAULT;
    if (!state(w) || !line) return background;
    xxwidgets_codeview_line_marker(w, line - 1, dark, NULL, &execution, &background);
    return execution ? (dark ? CODE_EXECUTION_DARK : CODE_EXECUTION_LIGHT) : background;
}

/* ---- Rendering and input (backends) ------------------------------------- */

void xxwidgets_codeview_view_get(const xxwidgets_widget *w, xxwidgets_codeview_view *view)
{
    code_state *s = state(w);
    size_t n;
    if (!view) return;
    memset(view, 0, sizeof(*view));
    if (!s) return;
    view->revision = s->revision;
    view->caret = s->caret;
    view->anchor = s->anchor;
    view->first_line = s->first_line;
    view->first_column = s->first_column;
    view->line_count = s->line_count;
    view->max_columns = s->max_columns;
    view->page_columns = s->page_columns;
    view->execution_line = s->execution_line;
    view->read_only = s->read_only;
    view->modified = s->modified;
    if (!s->line_numbers) return;
    n = s->line_count;
    view->gutter_columns = 3;
    do {
        ++view->gutter_columns;
        n /= 10;
    } while (n);
    if (view->gutter_columns < 6) view->gutter_columns = 6;
}
void xxwidgets_codeview_page(xxwidgets_widget *w, size_t rows, size_t columns)
{
    code_state *s = state(w);
    if (!s) return;
    if (!rows) rows = 1;
    if (!columns) columns = 1;
    if (s->page_rows != rows || s->page_columns != columns) {
        s->page_rows = rows;
        s->page_columns = columns;
        reveal(w);
    }
}
size_t xxwidgets_codeview_caret_line(const xxwidgets_widget *w)
{
    code_state *s = state(w);
    return s ? line_of(s, s->caret) : 0;
}
size_t xxwidgets_codeview_encode(uint32_t cp, char out[5])
{
    size_t n;
    if (cp < 128) {
        out[0] = (char)cp;
        n = 1;
    } else if (cp < 2048) {
        out[0] = (char)(0xc0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 63));
        n = 2;
    } else if (cp < 65536) {
        out[0] = (char)(0xe0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 63));
        out[2] = (char)(0x80 | (cp & 63));
        n = 3;
    } else {
        out[0] = (char)(0xf0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 63));
        out[2] = (char)(0x80 | ((cp >> 6) & 63));
        out[3] = (char)(0x80 | (cp & 63));
        n = 4;
    }
    out[n] = 0;
    return n;
}
static uint32_t decode(const char *t, size_t p, size_t end)
{
    uint32_t cp = (unsigned char)t[p++];
    if (cp < 128) return cp;
    if (cp < 224) cp &= 31;
    else if (cp < 240) cp &= 15;
    else cp &= 7;
    while (p < end) cp = (cp << 6) | ((unsigned char)t[p++] & 63);
    return cp;
}
void xxwidgets_codeview_render_line(const xxwidgets_widget *w, size_t line, size_t first, xxwidgets_codeview_cell *cells, size_t count)
{
    code_state *s = state(w);
    size_t p, end, col = 0, lo, hi;
    if (!cells) return;
    for (size_t i = 0; i < count; ++i) cells[i] = (xxwidgets_codeview_cell){' ', XXWIDGETS_CODE_STYLE_TEXT, 0, 0, 0};
    if (!s || line >= s->line_count) return;
    ensure_highlighted(w, line);
    p = s->lines[line];
    end = line_end(s, line);
    lo = s->caret < s->anchor ? s->caret : s->anchor;
    hi = s->caret > s->anchor ? s->caret : s->anchor;
    {
        /* first token that may touch the line */
        size_t t = s->highlight_id ? token_index_from(s, p) : s->token_count;
        size_t b = s->byte_count && lo < hi ? byte_index_from(s, p) : s->byte_count;
        while (p < end && col < first + count) {
            size_t next = next_byte(w->text, p), width = w->text[p] == '\t' ? tab_stop(s, col) : 1;
            uint32_t cp = decode(w->text, p, next);
            int mark = 0;
            int selected = p >= lo && p < hi;
            if (s->byte_count) {
                while (b < s->byte_count && s->byte_offsets[b] + 2 <= p) ++b;
                selected = b < s->byte_count && s->byte_offsets[b] <= p && s->byte_offsets[b] < hi && s->byte_offsets[b] + 2 > lo;
            }
            if (cp < 32 || cp == 127) cp = ' ';
            while (t < s->token_count && s->tokens[t].offset + s->tokens[t].length <= p) ++t;
            if (t < s->token_count && s->tokens[t].offset <= p && s->tokens[t].id == s->highlight_id)
                mark = (s->tokens[t].flags & XXWIDGETS_CODE_TOKEN_DEFINITION) ? 2 : 1;
            for (size_t j = 0; j < width; ++j)
                if (col + j >= first && col + j - first < count)
                    cells[col + j - first] = (xxwidgets_codeview_cell){cp, s->styles[p], selected, s->caret == p && j == 0, mark};
            col += width;
            p = next;
        }
    }
    if (p == end && col >= first && col - first < count) {
        cells[col - first].selected = !s->byte_count && end >= lo && end < hi;
        cells[col - first].caret = s->caret == end;
    }
}
void xxwidgets_codeview_scroll(xxwidgets_widget *w, int lines, int columns)
{
    code_state *s = state(w);
    size_t max;
    if (!s) return;
    clamp_view(s);
    max = s->line_count > s->page_rows ? s->line_count - s->page_rows : 0;
    if (lines < 0) s->first_line = (size_t)(-(int64_t)lines) > s->first_line ? 0 : s->first_line - (size_t)(-(int64_t)lines);
    else s->first_line = (size_t)lines > max - s->first_line ? max : s->first_line + (size_t)lines;
    max = s->max_columns + 1 > s->page_columns ? s->max_columns + 1 - s->page_columns : 0;
    if (columns < 0) s->first_column = (size_t)(-(int64_t)columns) > s->first_column ? 0 : s->first_column - (size_t)(-(int64_t)columns);
    else s->first_column = (size_t)columns > max - s->first_column ? max : s->first_column + (size_t)columns;
    (void)sync_view(w);
}
static int activate_token(xxwidgets_widget *w, const code_state *s)
{
    xxwidgets_code_token token;
    if (!s->read_only || !s->token_count || xxwidgets_codeview_token_at(w, s->caret, &token) != XXWIDGETS_OK) return 0;
    xxwidgets_emit(w, XXWIDGETS_EVENT_ACTIVATE, (int)s->caret);
    return 1;
}
void xxwidgets_codeview_point(xxwidgets_widget *w, size_t line, size_t column, int extend, int activate)
{
    code_state *s = state(w);
    if (!s || !xxwidgets_focusable(w)) return;
    s->caret = position_at(w, line, column);
    if (!extend) s->anchor = s->caret;
    s->vertical = 0;
    reveal(w);
    if (sync_view(w) == XXWIDGETS_OK && !(activate && activate_token(w, s))) emit_select(w);
}
void xxwidgets_codeview_context_point(xxwidgets_widget *w, size_t line, size_t column)
{
    const code_state *s = state(w);
    if (s && s->byte_count && s->anchor != s->caret) {
        size_t p = position_at(w, line, column), index = byte_index_from(s, p), first, count;
        if (index < s->byte_count && s->byte_offsets[index] <= p && xxwidgets_codeview_byte_selection(w, &first, &count) &&
            index >= first && index - first < count) return;
    }
    xxwidgets_codeview_point(w, line, column, 0, 0);
}
xxwidgets_status xxwidgets_codeview_input(xxwidgets_widget *w, const char *text)
{
    xxwidgets_status r;
    code_state *s = state(w);
    uint64_t revision;
    if (!s || !xxwidgets_focusable(w)) return XXWIDGETS_UNAVAILABLE;
    revision = s->revision;
    r = xxwidgets_codeview_insert(w, text);
    if (r == XXWIDGETS_OK && state(w)->revision != revision) xxwidgets_emit(w, XXWIDGETS_EVENT_CHANGE, 0);
    return r;
}
static int clipboard(xxwidgets_widget *w, int key)
{
    code_state *s = state(w);
    size_t from, to, n = 0;
    uint64_t revision = s->revision;
    size_t caret = s->caret, anchor = s->anchor;
    char *copy;
    xxwidgets_status result;
    from = s->caret < s->anchor ? s->caret : s->anchor;
    to = s->caret > s->anchor ? s->caret : s->anchor;
    if (key == 'v') {
        if (s->read_only || !w->app->ops->paste_text) return 1;
        result = w->app->ops->paste_text(w->parent, NULL, 0, &n);
        if ((result != XXWIDGETS_OK && result != XXWIDGETS_BUFFER_TOO_SMALL) || !n || n > CODE_LIMIT + 1) return 1;
        copy = malloc(n);
        if (!copy) return 1;
        result = w->app->ops->paste_text(w->parent, copy, n, &n);
        if (result == XXWIDGETS_OK) (void)xxwidgets_codeview_input(w, copy);
        free(copy);
        return 1;
    }
    if ((!s->byte_count && from == to) || !w->app->ops->copy_text || (key == 'x' && s->read_only)) return 1;
    result = xxwidgets_codeview_copy(w);
    if (result == XXWIDGETS_OK && key == 'x' && state(w)->revision == revision && state(w)->caret == caret && state(w)->anchor == anchor)
        (void)xxwidgets_codeview_input(w, "");
    return 1;
}
int xxwidgets_codeview_byte_key(xxwidgets_widget *w, int key, unsigned mods)
{
    code_state *s = state(w);
    if (!s || !s->byte_command || !s->byte_count || (mods && mods != XXWIDGETS_MOD_SHIFT) ||
        (key != 'd' && key != 'D' && key != ';') || !xxwidgets_focusable(w)) return 0;
    s->byte_command(s->byte_command_user, key == ';' ? 3 : mods == XXWIDGETS_MOD_SHIFT ? 2 : 1);
    return 1;
}
int xxwidgets_codeview_key(xxwidgets_widget *w, int key, unsigned mods)
{
    code_state *s = state(w);
    size_t at, line, old, anchor;
    int ctrl = (mods & (XXWIDGETS_MOD_CTRL | XXWIDGETS_MOD_META)) != 0, shift = (mods & XXWIDGETS_MOD_SHIFT) != 0;
    xxwidgets_status result;
    if (!s || !xxwidgets_focusable(w)) return 0;
    if (key == XXWIDGETS_KEY_ESCAPE || key == 27) return 0;
    if (xxwidgets_codeview_byte_key(w, key, mods)) return 1;
    /* Leave history shortcuts to the window when navigation tokens are active. */
    if (s->read_only && s->token_count && mods == XXWIDGETS_MOD_ALT && (key == XXWIDGETS_KEY_LEFT || key == XXWIDGETS_KEY_RIGHT)) return 0;
    if (key == XXWIDGETS_KEY_CONTEXT || (key == XXWIDGETS_KEY_F1 + 9 && shift)) {
        /* the menu key or Shift+F10: a context menu at the caret, anchored at
         * its cell (column past the gutter, row in the view) */
        size_t line = line_of(s, s->caret), column = column_at(w, s->caret);
        xxwidgets_codeview_view view;
        int x, y;
        xxwidgets_codeview_view_get(w, &view);
        x = (int)(column >= s->first_column ? column - s->first_column : 0) + (int)view.gutter_columns;
        y = (int)(line >= s->first_line ? line - s->first_line : 0);
        xxwidgets_emit_context(w, (int)(s->caret > 0x7fffffff ? 0x7fffffff : s->caret), x, y);
        return 1;
    }
    if (key == XXWIDGETS_KEY_TAB || key == 9) {
        if (ctrl) return 0;
        if (!s->read_only) {
            char spaces[17];
            size_t width = tab_stop(s, column_at(w, s->caret));
            memset(spaces, ' ', width);
            spaces[width] = 0;
            (void)xxwidgets_codeview_input(w, spaces);
        }
        return 1;
    }
    if (ctrl) {
        int c = key >= 1 && key <= 26 ? key + 'a' - 1 : key;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c == 'a') {
            if (xxwidgets_codeview_set_selection(w, 0, s->length) == XXWIDGETS_OK) emit_select(w);
            return 1;
        }
        /* Ctrl+Shift+C/X/V is the application's when it has that shortcut */
        if (shift && (c == 'c' || c == 'x' || c == 'v') && xxwidgets_shortcut_dispatch(w->parent, (unsigned)c, mods)) return 1;
        if (c == 'c' || c == 'x' || c == 'v') return clipboard(w, c);
        if (c == 'z' || c == 'y') {
            result = (c == 'y' || shift) ? xxwidgets_codeview_redo(w) : xxwidgets_codeview_undo(w);
            if (result == XXWIDGETS_OK) xxwidgets_emit(w, XXWIDGETS_EVENT_CHANGE, 0);
            return 1;
        }
        if (key < XXWIDGETS_KEY_F1) return 0;
    }
    if (key == XXWIDGETS_KEY_ENTER || key == 10 || key == 13) {
        if (s->read_only) (void)activate_token(w, s);
        else {
            size_t start = s->lines[line_of(s, s->caret)], n = 0;
            char *indent;
            while (start + n < s->caret && (w->text[start + n] == ' ' || w->text[start + n] == '\t')) ++n;
            indent = malloc(n + 2);
            if (indent) {
                indent[0] = '\n';
                memcpy(indent + 1, w->text + start, n);
                indent[n + 1] = 0;
                (void)xxwidgets_codeview_input(w, indent);
                free(indent);
            }
        }
        return 1;
    }
    if (key == XXWIDGETS_KEY_BACKSPACE || key == 8 || key == 127 || key == XXWIDGETS_KEY_DELETE) {
        if (s->read_only) return 1;
        old = s->caret;
        anchor = s->anchor;
        if (s->caret == s->anchor) {
            if (key == XXWIDGETS_KEY_DELETE) s->caret = next_byte(w->text, s->caret);
            else s->anchor = previous_byte(w->text, s->caret);
        }
        result = xxwidgets_codeview_input(w, "");
        if (result != XXWIDGETS_OK) {
            s = state(w);
            s->caret = old;
            s->anchor = anchor;
            (void)sync_view(w);
        }
        return 1;
    }
    old = s->caret;
    anchor = s->anchor;
    at = old;
    line = line_of(s, at);
    switch (key) {
        case XXWIDGETS_KEY_LEFT: at = !shift && s->anchor != at ? (s->anchor < at ? s->anchor : at) : previous_byte(w->text, at); break;
        case XXWIDGETS_KEY_RIGHT: at = !shift && s->anchor != at ? (s->anchor > at ? s->anchor : at) : next_byte(w->text, at); break;
        case XXWIDGETS_KEY_HOME: at = ctrl ? 0 : s->lines[line]; break;
        case XXWIDGETS_KEY_END: at = ctrl ? s->length : line_end(s, line); break;
        case XXWIDGETS_KEY_UP:
        case XXWIDGETS_KEY_DOWN:
        case XXWIDGETS_KEY_PAGEUP:
        case XXWIDGETS_KEY_PAGEDOWN: {
            size_t delta = key == XXWIDGETS_KEY_PAGEUP || key == XXWIDGETS_KEY_PAGEDOWN ? s->page_rows : 1;
            if (!s->vertical) s->desired_column = column_at(w, at);
            if (key == XXWIDGETS_KEY_UP || key == XXWIDGETS_KEY_PAGEUP) line = delta > line ? 0 : line - delta;
            else line = delta > s->line_count - 1 - line ? s->line_count - 1 : line + delta;
            at = position_at(w, line, s->desired_column);
            s->vertical = 1;
            break;
        }
        default:
            if (!ctrl && !(mods & XXWIDGETS_MOD_ALT) && key >= 32 && key < 0x110000) {
                char text[5];
                xxwidgets_codeview_encode((uint32_t)key, text);
                (void)xxwidgets_codeview_input(w, text);
                return 1;
            }
            return 0;
    }
    if (key != XXWIDGETS_KEY_UP && key != XXWIDGETS_KEY_DOWN && key != XXWIDGETS_KEY_PAGEUP && key != XXWIDGETS_KEY_PAGEDOWN) s->vertical = 0;
    s->caret = at;
    if (!shift) s->anchor = at;
    reveal(w);
    if (sync_view(w) == XXWIDGETS_OK && (old != s->caret || anchor != s->anchor)) emit_select(w);
    return 1;
}
