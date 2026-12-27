/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "../xxwidgets_internal.h"
#include "xxwidgets/die_engine/xxwidgets_die_signature_debugger.h"
#include "xxwidgets/xxwidgets_forms.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEBUG_MAX_BREAKPOINTS 256
#define DEBUG_MAX_WATCHES 128
struct xxwidgets_die_signature_debugger {
    xxwidgets_widget *owner, *controls[XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT];
    xxwidgets_die_signature_debug_session *session;
    xxwidgets_die_signature_debug_source_fn resolver;
    void *resolver_user;
    char *primary_source, *primary_name, *displayed_name;
    xxwidgets_die_signature_debug_breakpoint *breakpoints;
    size_t breakpoint_count;
    char **watches;
    size_t watch_count;
    uint64_t revision;
    xxwidgets_die_signature_debug_state state;
    size_t last_line, last_column, last_frame;
    int pending, pending_value, refreshing, source_available;
    size_t shown_hits;
};
static int outside(const xxwidgets_die_signature_debugger *view)
{
    return !view->owner->app->dispatch_depth && !view->owner->app->polling && !view->owner->app->syncing;
}
static int active(xxwidgets_die_signature_debug_state s)
{
    return s == XXWIDGETS_DIE_DEBUG_RUNNING || s == XXWIDGETS_DIE_DEBUG_PAUSED || s == XXWIDGETS_DIE_DEBUG_STOPPING;
}
static int valid_bounds(xxwidgets_rect b)
{
    return b.x >= 0 && b.y >= 0 && b.width >= 100 && b.height >= 32 && b.width <= 32767 && b.height <= 32767 && b.x <= 32767 - b.width && b.y <= 32767 - b.height;
}
static void rects(xxwidgets_rect b, xxwidgets_rect *r)
{
    int x = b.x, y = b.y, w = b.width, h = b.height, left = (w - 1) * 63 / 100, right = w - left - 1, body = h - 9;
    int stack = body / 4, locals = body / 3, watch = body - stack - locals;
    static const int widths[] = {13, 7, 7, 7, 7, 7, 11, 10};
    int offset = 0;
    for (int i = 0; i < 8; ++i) {
        r[i] = (xxwidgets_rect){x + offset, y, widths[i], 2};
        offset += widths[i] + 1;
    }
    r[XXWIDGETS_DIE_DEBUGGER_SOURCE_NAME] = (xxwidgets_rect){x, y + 2, w, 1};
    r[XXWIDGETS_DIE_DEBUGGER_SOURCE] = (xxwidgets_rect){x, y + 3, left, body};
    r[XXWIDGETS_DIE_DEBUGGER_STACK_LABEL] = (xxwidgets_rect){x + left + 1, y + 3, right, 1};
    r[XXWIDGETS_DIE_DEBUGGER_STACK] = (xxwidgets_rect){x + left + 1, y + 4, right, stack - 1};
    r[XXWIDGETS_DIE_DEBUGGER_LOCALS_LABEL] = (xxwidgets_rect){x + left + 1, y + 3 + stack, right, 1};
    r[XXWIDGETS_DIE_DEBUGGER_LOCALS] = (xxwidgets_rect){x + left + 1, y + 4 + stack, right, locals - 1};
    r[XXWIDGETS_DIE_DEBUGGER_WATCH_LABEL] = (xxwidgets_rect){x + left + 1, y + 3 + stack + locals, right, 1};
    r[XXWIDGETS_DIE_DEBUGGER_WATCHES] = (xxwidgets_rect){x + left + 1, y + 4 + stack + locals, right, watch - 3};
    r[XXWIDGETS_DIE_DEBUGGER_WATCH_INPUT] = (xxwidgets_rect){x + left + 1, y + body + 1, right - 18, 2};
    r[XXWIDGETS_DIE_DEBUGGER_EVALUATE] = (xxwidgets_rect){x + w - 17, y + body + 1, 5, 2};
    r[XXWIDGETS_DIE_DEBUGGER_ADD_WATCH] = (xxwidgets_rect){x + w - 11, y + body + 1, 5, 2};
    r[XXWIDGETS_DIE_DEBUGGER_REMOVE_WATCH] = (xxwidgets_rect){x + w - 5, y + body + 1, 5, 2};
    r[XXWIDGETS_DIE_DEBUGGER_BREAKPOINTS] = (xxwidgets_rect){x, y + body + 3, left, 4};
    r[XXWIDGETS_DIE_DEBUGGER_OUTPUT] = (xxwidgets_rect){x + left + 1, y + body + 3, right, 4};
    r[XXWIDGETS_DIE_DEBUGGER_STATUS] = (xxwidgets_rect){x, y + h - 1, w - 31, 1};
    r[XXWIDGETS_DIE_DEBUGGER_EXCEPTIONS] = (xxwidgets_rect){x + w - 30, y + h - 1, 30, 1};
    r[XXWIDGETS_DIE_DEBUGGER_RUN_TO] = (xxwidgets_rect){x + offset, y, 8, 2};
    r[XXWIDGETS_DIE_DEBUGGER_CONDITION] = (xxwidgets_rect){x + offset + 9, y, 11, 2};
}
static char *label_escape(const char *text)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t n = strlen(text ? text : "");
    char *out = malloc(n * 4 + 1), *p = out;
    if (!out) return NULL;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 32 || c >= 127) {
            *p++ = '\\';
            *p++ = 'x';
            *p++ = hex[c >> 4];
            *p++ = hex[c & 15];
        } else *p++ = (char)c;
    }
    *p = 0;
    return out;
}
static const char *state_name(xxwidgets_die_signature_debug_state s)
{
    static const char *const names[] = {XXW_N_("Ready"),    XXW_N_("Running"), XXW_N_("Paused"), XXW_N_("Stopping"),
                                         XXW_N_("Finished"), XXW_N_("Error"),   XXW_N_("Stopped")};
    return s >= XXWIDGETS_DIE_DEBUG_IDLE && s <= XXWIDGETS_DIE_DEBUG_STOPPED ? names[s] : "Unknown";
}
static xxwidgets_status notice(xxwidgets_die_signature_debugger *v, const char *text)
{
    return xxwidgets_widget_set_text(v->controls[XXWIDGETS_DIE_DEBUGGER_STATUS], text);
}
static xxwidgets_status update_enabled(xxwidgets_die_signature_debugger *v, xxwidgets_die_signature_debug_state s)
{
    xxwidgets_status r = XXWIDGETS_OK, t;
    int paused = s == XXWIDGETS_DIE_DEBUG_PAUSED, running = s == XXWIDGETS_DIE_DEBUG_RUNNING;
    for (int i = 0; i < 8; ++i) {
        int enabled = i == 0 ? (!active(s) || paused) : i == 1 ? running : i == 2 ? active(s) : i < 6 ? paused : i == 6 ? v->source_available : 1;
        t = xxwidgets_widget_set_enabled(v->controls[i], enabled);
        if (r == XXWIDGETS_OK) r = t;
    }
    t = xxwidgets_widget_set_enabled(v->controls[XXWIDGETS_DIE_DEBUGGER_RUN_TO], paused && v->source_available);
    if (r == XXWIDGETS_OK) r = t;
    t = xxwidgets_widget_set_enabled(v->controls[XXWIDGETS_DIE_DEBUGGER_CONDITION], v->source_available);
    if (r == XXWIDGETS_OK) r = t;
    t = xxwidgets_widget_set_enabled(v->controls[XXWIDGETS_DIE_DEBUGGER_EVALUATE], paused);
    if (r == XXWIDGETS_OK) r = t;
    t = xxwidgets_widget_set_enabled(v->controls[XXWIDGETS_DIE_DEBUGGER_STACK], paused);
    if (r == XXWIDGETS_OK) r = t;
    t = xxwidgets_widget_set_enabled(v->controls[XXWIDGETS_DIE_DEBUGGER_LOCALS], paused);
    if (r == XXWIDGETS_OK) r = t;
    return r;
}
static void free_breakpoints(xxwidgets_die_signature_debug_breakpoint *bp, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        free((char *)bp[i].source_name);
        free((char *)bp[i].condition);
    }
    free(bp);
}
static void free_watches(char **w, size_t n)
{
    for (size_t i = 0; i < n; ++i) free(w[i]);
    free(w);
}
static xxwidgets_status render_markers(xxwidgets_die_signature_debugger *v, size_t execution)
{
    size_t lines[DEBUG_MAX_BREAKPOINTS], n = 0, max = xxwidgets_die_signature_edit_line_count(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE]);
    for (size_t i = 0; i < v->breakpoint_count; ++i) {
        const char *name = v->breakpoints[i].source_name;
        if (!*name) name = v->primary_name;
        if (v->source_available && !strcmp(name, v->displayed_name) && v->breakpoints[i].line <= max) {
            size_t j;
            for (j = 0; j < n; ++j)
                if (lines[j] == v->breakpoints[i].line) break;
            if (j == n) lines[n++] = v->breakpoints[i].line;
        }
    }
    return xxwidgets_die_signature_edit_set_debug_markers(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE], lines, n, v->source_available && execution <= max ? execution : 0);
}
static xxwidgets_status render_breakpoints(xxwidgets_die_signature_debugger *v)
{
    xxwidgets_widget *list = v->controls[XXWIDGETS_DIE_DEBUGGER_BREAKPOINTS];
    xxwidgets_status r = xxwidgets_listbox_clear(list);
    for (size_t i = 0; i < v->breakpoint_count && r == XXWIDGETS_OK; ++i) {
        char line[2400];
        size_t hits = xxwidgets_die_signature_debug_session_breakpoint_hits(v->session, i), used;
        char *condition = label_escape(v->breakpoints[i].condition);
        char *name = label_escape(*v->breakpoints[i].source_name ? v->breakpoints[i].source_name : v->primary_name);
        if (!name || !condition) {
            free(name);
            free(condition);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
        snprintf(line, sizeof(line), "BP %.900s:%zu%s%.900s", name, v->breakpoints[i].line, *condition ? " if " : "", condition);
        free(name);
        free(condition);
        used = strlen(line);
        if (v->breakpoints[i].ignore_count) used += (size_t)snprintf(line + used, sizeof(line) - used, ", skip %zu", v->breakpoints[i].ignore_count);
        if (hits) snprintf(line + used, sizeof(line) - used, ", hits %zu", hits);
        r = xxwidgets_listbox_add(list, line);
    }
    return r;
}
static xxwidgets_status display_source(xxwidgets_die_signature_debugger *v, const char *name, int *changed)
{
    char *source = NULL, *copy;
    xxwidgets_status r;
    if (!name) name = "";
    *changed = 0;
    if (!strcmp(name, v->displayed_name) && v->source_available) return XXWIDGETS_OK;
    copy = xxwidgets_strdup(name);
    if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
    if (!strcmp(name, v->primary_name)) {
        source = xxwidgets_strdup(v->primary_source);
        r = source ? XXWIDGETS_OK : XXWIDGETS_OUT_OF_MEMORY;
    } else r = xxwidgets_die_signature_debug_session_source(v->session, name, &source);
    if (r == XXWIDGETS_UNAVAILABLE && v->resolver) r = v->resolver(name, &source, v->resolver_user);
    if (r != XXWIDGETS_OK && r != XXWIDGETS_UNAVAILABLE) {
        free(source);
        free(copy);
        return r;
    }
    if (r == XXWIDGETS_OK && !source) {
        free(copy);
        return XXWIDGETS_INVALID_ARGUMENT;
    }
    {
        int available = r == XXWIDGETS_OK;
        r = xxwidgets_die_signature_edit_set_source(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE], available ? source : "");
        if (r == XXWIDGETS_INVALID_ARGUMENT || r == XXWIDGETS_UNAVAILABLE) {
            available = 0;
            r = xxwidgets_die_signature_edit_set_source(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE], "");
        }
        if (r == XXWIDGETS_OK) {
            free(v->displayed_name);
            v->displayed_name = copy;
            copy = NULL;
            v->source_available = available;
            *changed = 1;
        }
    }
    free(source);
    free(copy);
    return r;
}
static void reveal_location(xxwidgets_die_signature_debugger *v, size_t line, size_t column)
{
    const char *source = xxwidgets_die_signature_edit_source(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE]);
    size_t at = 0;
    if (!v->source_available || !source || !line) return;
    for (size_t n = 1; n < line && source[at]; ++n) {
        while (source[at] && source[at] != '\n') ++at;
        if (source[at]) ++at;
    }
    for (size_t n = 1; n < column && source[at] && source[at] != '\n'; ++n) ++at;
    while (at && ((unsigned char)source[at] & 0xc0) == 0x80) --at;
    (void)xxwidgets_die_signature_edit_set_cursor(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE], at);
}
static xxwidgets_status render_values(xxwidgets_widget *list, const xxwidgets_die_signature_debug_value *values, size_t count)
{
    xxwidgets_status r = xxwidgets_listbox_clear(list);
    for (size_t i = 0; i < count && r == XXWIDGETS_OK; ++i) {
        char *name = label_escape(values[i].name), *value = label_escape(values[i].value);
        char *line;
        size_t n;
        if (!name || !value) {
            free(name);
            free(value);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
        n = strlen(name) + strlen(value) + 32;
        line = malloc(n);
        if (!line) {
            free(name);
            free(value);
            return XXWIDGETS_OUT_OF_MEMORY;
        }
        snprintf(line, n, "%s = %s%s", name, values[i].available ? "" : "<unavailable> ", value);
        r = xxwidgets_listbox_add(list, line);
        free(name);
        free(value);
        free(line);
    }
    return r;
}
static xxwidgets_status refresh(xxwidgets_die_signature_debugger *v, int force)
{
    xxwidgets_die_signature_debug_snapshot snap = {0};
    xxwidgets_status r;
    const char *name;
    size_t line, column;
    int changed = 0;
    xxwidgets_die_signature_debug_state previous = v->state;
    r = xxwidgets_die_signature_debug_session_snapshot(v->session, &snap);
    if (r != XXWIDGETS_OK) return r;
    if (!force && v->revision == snap.revision) {
        xxwidgets_die_signature_debug_snapshot_free(&snap);
        return XXWIDGETS_OK;
    }
    v->refreshing = 1;
    v->state = snap.state;
    r = update_enabled(v, snap.state);
    name = snap.source_name ? snap.source_name : v->primary_name;
    line = snap.line;
    column = snap.column;
    if (snap.state == XXWIDGETS_DIE_DEBUG_PAUSED && snap.selected_frame < snap.frame_count) {
        name = snap.frames[snap.selected_frame].source_name;
        line = snap.frames[snap.selected_frame].line;
        column = snap.frames[snap.selected_frame].column;
    }
    if (!name || !*name) name = v->primary_name;
    if (r == XXWIDGETS_OK && (snap.state == XXWIDGETS_DIE_DEBUG_PAUSED || force)) r = display_source(v, name, &changed);
    if (r == XXWIDGETS_OK && snap.state == XXWIDGETS_DIE_DEBUG_PAUSED &&
        (changed || previous != snap.state || v->last_line != line || v->last_column != column || v->last_frame != snap.selected_frame))
        reveal_location(v, line, column);
    if (r == XXWIDGETS_OK) r = render_markers(v, snap.state == XXWIDGETS_DIE_DEBUG_PAUSED ? line : 0);
    if (r == XXWIDGETS_OK) {
        char *safe = label_escape(v->displayed_name);
        char title[1400];
        if (!safe) r = XXWIDGETS_OUT_OF_MEMORY;
        else {
            snprintf(title, sizeof(title), "%s: %s%s%s%s", XXW_TR(v->owner->app, "Source"), safe, v->source_available ? "" : " (",
                     v->source_available ? "" : XXW_TR(v->owner->app, "source unavailable"), v->source_available ? "" : ")");
            r = xxwidgets_widget_set_text(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE_NAME], title);
            free(safe);
        }
    }
    if (r == XXWIDGETS_OK) r = xxwidgets_listbox_clear(v->controls[XXWIDGETS_DIE_DEBUGGER_STACK]);
    for (size_t i = 0; snap.state == XXWIDGETS_DIE_DEBUG_PAUSED && i < snap.frame_count && r == XXWIDGETS_OK; ++i) {
        char text[1800];
        char *source = label_escape(snap.frames[i].source_name), *function = label_escape(snap.frames[i].function_name);
        if (!source || !function) {
            free(source);
            free(function);
            r = XXWIDGETS_OUT_OF_MEMORY;
            break;
        }
        snprintf(text, sizeof(text), "#%zu %s at %s:%zu:%zu%s", i, function, source, snap.frames[i].line, snap.frames[i].column,
                 snap.frames[i].native ? " [native]" : "");
        free(source);
        free(function);
        r = xxwidgets_listbox_add(v->controls[XXWIDGETS_DIE_DEBUGGER_STACK], text);
    }
    if (r == XXWIDGETS_OK && snap.state == XXWIDGETS_DIE_DEBUG_PAUSED && snap.selected_frame < snap.frame_count)
        r = xxwidgets_widget_set_value(v->controls[XXWIDGETS_DIE_DEBUGGER_STACK], (int)snap.selected_frame);
    if (r == XXWIDGETS_OK) r = render_values(v->controls[XXWIDGETS_DIE_DEBUGGER_LOCALS], snap.locals, snap.state == XXWIDGETS_DIE_DEBUG_PAUSED ? snap.local_count : 0);
    if (r == XXWIDGETS_OK) {
        xxwidgets_die_signature_debug_value values[DEBUG_MAX_WATCHES];
        memset(values, 0, sizeof(values));
        for (size_t i = 0; i < v->watch_count; ++i) {
            values[i].name = v->watches[i];
            values[i].value = "";
            if (snap.state == XXWIDGETS_DIE_DEBUG_PAUSED)
                for (size_t j = 0; j < snap.watch_count; ++j)
                    if (!strcmp(v->watches[i], snap.watches[j].name)) {
                        values[i] = snap.watches[j];
                        break;
                    }
        }
        r = render_values(v->controls[XXWIDGETS_DIE_DEBUGGER_WATCHES], values, v->watch_count);
    }
    if (r == XXWIDGETS_OK) {
        const char *log = snap.log ? snap.log : "", *error = snap.error ? snap.error : "", *result = snap.result ? snap.result : "";
        size_t n = strlen(log) + strlen(error) + strlen(result) + 80;
        char *text = malloc(n);
        if (!text) r = XXWIDGETS_OUT_OF_MEMORY;
        else {
            snprintf(text, n, "%s%s%s%s%s", log, *error ? "\nError: " : "", error, *result ? "\nResult: " : "", result);
            if (strcmp(text, xxwidgets_die_signature_edit_source(v->controls[XXWIDGETS_DIE_DEBUGGER_OUTPUT]))) {
                r = xxwidgets_die_signature_edit_set_source(v->controls[XXWIDGETS_DIE_DEBUGGER_OUTPUT], text);
                if (r == XXWIDGETS_OK) r = xxwidgets_die_signature_edit_set_cursor(v->controls[XXWIDGETS_DIE_DEBUGGER_OUTPUT], strlen(text));
            }
            free(text);
        }
    }
    if (r == XXWIDGETS_OK) r = update_enabled(v, snap.state);
    if (r == XXWIDGETS_OK) {
        char text[400];
        xxwidgets_app *app = v->owner->app;
        const char *state = XXW_TR(app, state_name(snap.state));
        if (snap.state == XXWIDGETS_DIE_DEBUG_PAUSED)
            snprintf(text, sizeof(text), "%s%s%s | %s %zu:%zu | %s: %zu%s%s", state, snap.exception ? ": " : "",
                     snap.exception ? XXW_TR(app, "exception") : "", XXW_TR(app, "Line"), line, column, XXW_TR(app, "Breakpoints"), v->breakpoint_count,
                     snap.truncated ? " | " : "", snap.truncated ? XXW_TR(app, "Display truncated") : "");
        else snprintf(text, sizeof(text), "%s | %s: %zu%s%s", state, XXW_TR(app, "Breakpoints"), v->breakpoint_count, snap.truncated ? " | " : "",
                      snap.truncated ? XXW_TR(app, "Display truncated") : "");
        r = notice(v, text);
    }
    if (r == XXWIDGETS_OK) {
        size_t hits = 0;
        for (size_t i = 0; i < v->breakpoint_count; ++i) hits += xxwidgets_die_signature_debug_session_breakpoint_hits(v->session, i);
        if (hits != v->shown_hits) r = render_breakpoints(v);
        v->shown_hits = hits;
    }
    if (r == XXWIDGETS_OK) {
        v->revision = snap.revision;
        v->state = snap.state;
        v->last_line = line;
        v->last_column = column;
        v->last_frame = snap.selected_frame;
    }
    v->refreshing = 0;
    xxwidgets_die_signature_debug_snapshot_free(&snap);
    return r;
}
xxwidgets_widget *xxwidgets_die_signature_debugger_control(const xxwidgets_die_signature_debugger *v, xxwidgets_die_signature_debugger_control_id id)
{
    return v && id >= 0 && id < XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT ? v->controls[id] : NULL;
}
xxwidgets_status xxwidgets_die_signature_debugger_create(xxwidgets_widget *owner, xxwidgets_rect bounds, xxwidgets_die_signature_debug_session *session,
                                                         xxwidgets_die_signature_debugger **out)
{
    static const xxwidgets_kind kinds[] = {XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_LABEL,
                                           XXWIDGETS_DIE_SIGNATURE_EDIT,
                                           XXWIDGETS_LABEL,
                                           XXWIDGETS_LISTBOX,
                                           XXWIDGETS_LABEL,
                                           XXWIDGETS_LISTBOX,
                                           XXWIDGETS_LABEL,
                                           XXWIDGETS_LISTBOX,
                                           XXWIDGETS_EDIT,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_LISTBOX,
                                           XXWIDGETS_DIE_SIGNATURE_EDIT,
                                           XXWIDGETS_LABEL,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_BUTTON,
                                           XXWIDGETS_CHECKBOX};
    static const char *const labels[] = {XXW_N_("Start/Continue"),
                                         XXW_N_("Pause"),
                                         XXW_N_("Stop"),
                                         XXW_N_("Into"),
                                         XXW_N_("Over"),
                                         XXW_N_("Out"),
                                         XXW_N_("Toggle BP"),
                                         XXW_N_("Clear BPs"),
                                         XXW_N_("Source"),
                                         "",
                                         XXW_N_("Call stack"),
                                         "",
                                         XXW_N_("Locals"),
                                         "",
                                         XXW_N_("Watches"),
                                         "",
                                         "",
                                         "+",
                                         "-",
                                         "",
                                         "",
                                         XXW_N_("Ready"),
                                         XXW_N_("Run to"),
                                         XXW_N_("Condition"),
                                         "=",
                                         XXW_N_("Pause on exceptions")};
    xxwidgets_die_signature_debugger *v;
    xxwidgets_rect r[XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT];
    xxwidgets_status result;
    if (!out) return XXWIDGETS_INVALID_ARGUMENT;
    *out = NULL;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !session || !valid_bounds(bounds)) return XXWIDGETS_INVALID_ARGUMENT;
    if (owner->app->dispatch_depth || owner->app->polling || owner->app->syncing) return XXWIDGETS_BUSY;
    v = calloc(1, sizeof(*v));
    if (!v) return XXWIDGETS_OUT_OF_MEMORY;
    v->owner = owner;
    v->session = session;
    v->revision = UINT64_MAX;
    v->primary_source = xxwidgets_strdup("");
    v->primary_name = xxwidgets_strdup("");
    v->displayed_name = xxwidgets_strdup("");
    if (!v->primary_source || !v->primary_name || !v->displayed_name) {
        result = XXWIDGETS_OUT_OF_MEMORY;
        goto failed;
    }
    rects(bounds, r);
    for (int i = 0; i < XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT; ++i) {
        result = xxwidgets_widget_create(owner->app, owner, kinds[i], XXW_TR(owner->app, labels[i]), r[i], &v->controls[i]);
        if (result != XXWIDGETS_OK) goto failed;
    }
    result = xxwidgets_die_signature_edit_set_read_only(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE], 1);
    if (result != XXWIDGETS_OK) goto failed;
    result = xxwidgets_die_signature_edit_set_read_only(v->controls[XXWIDGETS_DIE_DEBUGGER_OUTPUT], 1);
    if (result != XXWIDGETS_OK) goto failed;
    result = xxwidgets_widget_set_value(v->controls[XXWIDGETS_DIE_DEBUGGER_EXCEPTIONS], 1);
    if (result == XXWIDGETS_OK) result = xxwidgets_die_signature_debug_session_set_pause_on_exception(session, 1);
    if (result == XXWIDGETS_OK) result = refresh(v, 1);
    if (result != XXWIDGETS_OK) goto failed;
    *out = v;
    return XXWIDGETS_OK;
failed:
    (void)xxwidgets_die_signature_debugger_destroy(v);
    return result;
}
xxwidgets_status xxwidgets_die_signature_debugger_destroy(xxwidgets_die_signature_debugger *v)
{
    xxwidgets_status r;
    if (!v) return XXWIDGETS_INVALID_ARGUMENT;
    if (!outside(v)) return XXWIDGETS_BUSY;
    for (int i = 0; i < XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT; ++i)
        if (v->controls[i]) {
            r = xxwidgets_widget_destroy(v->controls[i]);
            if (r != XXWIDGETS_OK) return r;
            v->controls[i] = NULL;
        }
    free_breakpoints(v->breakpoints, v->breakpoint_count);
    free_watches(v->watches, v->watch_count);
    free(v->primary_source);
    free(v->primary_name);
    free(v->displayed_name);
    free(v);
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_die_signature_debugger_set_rect(xxwidgets_die_signature_debugger *v, xxwidgets_rect bounds)
{
    xxwidgets_rect r[XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT], old[XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT];
    xxwidgets_status result;
    if (!v || !valid_bounds(bounds)) return XXWIDGETS_INVALID_ARGUMENT;
    rects(bounds, r);
    for (int i = 0; i < XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT; ++i) old[i] = v->controls[i]->rect;
    for (int i = 0; i < XXWIDGETS_DIE_DEBUGGER_CONTROL_COUNT; ++i) {
        result = xxwidgets_widget_set_rect(v->controls[i], r[i]);
        if (result != XXWIDGETS_OK) {
            for (int j = 0; j < i; ++j) (void)xxwidgets_widget_set_rect(v->controls[j], old[j]);
            return result;
        }
    }
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_die_signature_debugger_set_source(xxwidgets_die_signature_debugger *v, const char *source, const char *name)
{
    char *copy, *label;
    xxwidgets_status r;
    if (!v || !source || !name || !xxwidgets_valid_utf8(source) || !xxwidgets_valid_utf8(name)) return XXWIDGETS_INVALID_ARGUMENT;
    if (!outside(v)) return XXWIDGETS_BUSY;
    if (!*name) name = "<signature>";
    copy = xxwidgets_strdup(source);
    label = xxwidgets_strdup(name);
    if (!copy || !label) {
        free(copy);
        free(label);
        return XXWIDGETS_OUT_OF_MEMORY;
    }
    r = xxwidgets_die_signature_debug_session_set_source(v->session, source, name);
    if (r != XXWIDGETS_OK) {
        free(copy);
        free(label);
        return r;
    }
    free(v->primary_source);
    free(v->primary_name);
    v->primary_source = copy;
    v->primary_name = label;
    v->source_available = 0;
    v->revision = UINT64_MAX;
    return refresh(v, 1);
}
xxwidgets_status xxwidgets_die_signature_debugger_set_source_resolver(xxwidgets_die_signature_debugger *v, xxwidgets_die_signature_debug_source_fn resolver, void *user)
{
    if (!v) return XXWIDGETS_INVALID_ARGUMENT;
    v->resolver = resolver;
    v->resolver_user = resolver ? user : NULL;
    v->revision = UINT64_MAX;
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_die_signature_debugger_set_breakpoints(xxwidgets_die_signature_debugger *v, const xxwidgets_die_signature_debug_breakpoint *breakpoints,
                                                                  size_t count)
{
    xxwidgets_die_signature_debug_breakpoint *copy = NULL;
    xxwidgets_status r;
    if (!v || count > DEBUG_MAX_BREAKPOINTS || (count && !breakpoints)) return XXWIDGETS_INVALID_ARGUMENT;
    if (count) {
        copy = calloc(count, sizeof(*copy));
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        for (size_t i = 0; i < count; ++i) {
            if (!breakpoints[i].line || !xxwidgets_valid_utf8(breakpoints[i].source_name ? breakpoints[i].source_name : "") ||
                !xxwidgets_valid_utf8(breakpoints[i].condition ? breakpoints[i].condition : "")) {
                free_breakpoints(copy, count);
                return XXWIDGETS_INVALID_ARGUMENT;
            }
            copy[i].source_name = xxwidgets_strdup(breakpoints[i].source_name ? breakpoints[i].source_name : "");
            copy[i].condition = xxwidgets_strdup(breakpoints[i].condition ? breakpoints[i].condition : "");
            copy[i].line = breakpoints[i].line;
            copy[i].ignore_count = breakpoints[i].ignore_count;
            if (!copy[i].source_name || !copy[i].condition) {
                free_breakpoints(copy, count);
                return XXWIDGETS_OUT_OF_MEMORY;
            }
            for (size_t j = 0; j < i; ++j)
                if (copy[j].line == copy[i].line && !strcmp(copy[j].source_name, copy[i].source_name)) {
                    free_breakpoints(copy, count);
                    return XXWIDGETS_INVALID_ARGUMENT;
                }
        }
    }
    r = xxwidgets_die_signature_debug_session_set_breakpoints(v->session, copy, count);
    if (r != XXWIDGETS_OK) {
        free_breakpoints(copy, count);
        return r;
    }
    free_breakpoints(v->breakpoints, v->breakpoint_count);
    v->breakpoints = copy;
    v->breakpoint_count = count;
    r = render_breakpoints(v);
    v->revision = UINT64_MAX;
    if (r == XXWIDGETS_OK) r = render_markers(v, v->state == XXWIDGETS_DIE_DEBUG_PAUSED ? v->last_line : 0);
    return r;
}
xxwidgets_status xxwidgets_die_signature_debugger_toggle_breakpoint(xxwidgets_die_signature_debugger *v)
{
    xxwidgets_die_signature_debug_breakpoint copy[DEBUG_MAX_BREAKPOINTS];
    size_t line, column, n = 0;
    int found = 0;
    xxwidgets_status r;
    if (!v || !v->source_available) return XXWIDGETS_UNAVAILABLE;
    r = xxwidgets_die_signature_edit_position(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE], &line, &column);
    if (r != XXWIDGETS_OK) return r;
    (void)column;
    for (size_t i = 0; i < v->breakpoint_count; ++i) {
        const char *name = *v->breakpoints[i].source_name ? v->breakpoints[i].source_name : v->primary_name;
        if (line == v->breakpoints[i].line && !strcmp(name, v->displayed_name)) found = 1;
        else copy[n++] = v->breakpoints[i];
    }
    if (!found) {
        if (n == DEBUG_MAX_BREAKPOINTS) return XXWIDGETS_INVALID_ARGUMENT;
        copy[n++] = (xxwidgets_die_signature_debug_breakpoint){v->displayed_name, line, NULL, 0};
    }
    return xxwidgets_die_signature_debugger_set_breakpoints(v, copy, n);
}
/* Asks for the condition and ignore count of the breakpoint chosen in the
 * list, or of the cursor line, which gets a breakpoint if it has none. */
static xxwidgets_status edit_condition(xxwidgets_die_signature_debugger *v)
{
    xxwidgets_die_signature_debug_breakpoint copy[DEBUG_MAX_BREAKPOINTS];
    xxwidgets_form_field fields[2] = {{0}};
    char condition[1024], ignore[24], *end;
    int selected = -1, accepted = 0;
    size_t at, n = v->breakpoint_count, line = 0, column;
    unsigned long long count;
    xxwidgets_status r = xxwidgets_die_signature_edit_position(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE], &line, &column);
    if (r != XXWIDGETS_OK) return r;
    if (n) memcpy(copy, v->breakpoints, n * sizeof(*copy));
    for (at = 0; at < n; ++at)
        if (copy[at].line == line && !strcmp(*copy[at].source_name ? copy[at].source_name : v->primary_name, v->displayed_name)) break;
    if (at == n && xxwidgets_widget_has_focus(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE]) != 1) {
        (void)xxwidgets_widget_get_value(v->controls[XXWIDGETS_DIE_DEBUGGER_BREAKPOINTS], &selected);
        if (selected >= 0 && (size_t)selected < n) at = (size_t)selected;
    }
    if (at == n) {
        if (n == DEBUG_MAX_BREAKPOINTS) return XXWIDGETS_INVALID_ARGUMENT;
        copy[n++] = (xxwidgets_die_signature_debug_breakpoint){v->displayed_name, line, NULL, 0};
    }
    snprintf(condition, sizeof(condition), "%s", copy[at].condition ? copy[at].condition : "");
    snprintf(ignore, sizeof(ignore), "%zu", copy[at].ignore_count);
    fields[0].label = XXW_TR(v->owner->app, "Pause when true (empty: always)");
    fields[0].value = condition;
    fields[0].capacity = sizeof(condition);
    fields[1].label = XXW_TR(v->owner->app, "Hits to skip first");
    fields[1].value = ignore;
    fields[1].capacity = sizeof(ignore);
    r = xxwidgets_form_dialog(v->owner, XXW_TR(v->owner->app, "Breakpoint condition"), fields, 2, &accepted);
    if (r != XXWIDGETS_OK || !accepted) return r;
    count = strtoull(ignore, &end, 10);
    if (*end || ignore[0] == '-' || count > INT_MAX) return XXWIDGETS_INVALID_ARGUMENT;
    copy[at].condition = condition;
    copy[at].ignore_count = (size_t)count;
    return xxwidgets_die_signature_debugger_set_breakpoints(v, copy, n);
}
xxwidgets_status xxwidgets_die_signature_debugger_set_watches(xxwidgets_die_signature_debugger *v, const char *const *identifiers, size_t count)
{
    char **copy = NULL;
    xxwidgets_status r;
    if (!v || count > DEBUG_MAX_WATCHES || (count && !identifiers)) return XXWIDGETS_INVALID_ARGUMENT;
    if (count) {
        copy = calloc(count, sizeof(*copy));
        if (!copy) return XXWIDGETS_OUT_OF_MEMORY;
        for (size_t i = 0; i < count; ++i) {
            if (!identifiers[i]) {
                free_watches(copy, count);
                return XXWIDGETS_INVALID_ARGUMENT;
            }
            copy[i] = xxwidgets_strdup(identifiers[i]);
            if (!copy[i]) {
                free_watches(copy, count);
                return XXWIDGETS_OUT_OF_MEMORY;
            }
        }
    }
    r = xxwidgets_die_signature_debug_session_set_watches(v->session, (const char *const *)copy, count);
    if (r != XXWIDGETS_OK) {
        free_watches(copy, count);
        return r;
    }
    free_watches(v->watches, v->watch_count);
    v->watches = copy;
    v->watch_count = count;
    v->revision = UINT64_MAX;
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_die_signature_debugger_run(xxwidgets_die_signature_debugger *v, int pause_on_entry)
{
    if (!v) return XXWIDGETS_INVALID_ARGUMENT;
    if (!outside(v)) return XXWIDGETS_BUSY;
    return xxwidgets_die_signature_debug_session_start(v->session, pause_on_entry);
}
xxwidgets_status xxwidgets_die_signature_debugger_command(xxwidgets_die_signature_debugger *v, xxwidgets_die_signature_debug_command command)
{
    if (!v) return XXWIDGETS_INVALID_ARGUMENT;
    return xxwidgets_die_signature_debug_session_command(v->session, command);
}
xxwidgets_status xxwidgets_die_signature_debugger_handle_event(xxwidgets_die_signature_debugger *v, const xxwidgets_event *event)
{
    if (!v || !event) return XXWIDGETS_INVALID_ARGUMENT;
    if (v->refreshing) return XXWIDGETS_OK;
    if (event->widget == v->controls[XXWIDGETS_DIE_DEBUGGER_EXCEPTIONS] && (event->type == XXWIDGETS_EVENT_CLICK || event->type == XXWIDGETS_EVENT_CHANGE)) {
        int enabled = 1;
        xxwidgets_status r = xxwidgets_widget_get_value(event->widget, &enabled);
        return r == XXWIDGETS_OK ? xxwidgets_die_signature_debug_session_set_pause_on_exception(v->session, enabled) : r;
    }
    if (event->type == XXWIDGETS_EVENT_CLICK)
        for (int i = XXWIDGETS_DIE_DEBUGGER_RUN_TO; i <= XXWIDGETS_DIE_DEBUGGER_EVALUATE; ++i)
            if (event->widget == v->controls[i]) {
                v->pending = i + 1;
                return XXWIDGETS_OK;
            }
    if (event->type == XXWIDGETS_EVENT_CLICK)
        for (int i = 0; i < 8; ++i)
            if (event->widget == v->controls[i]) {
                v->pending = i + 1;
                return XXWIDGETS_OK;
            }
    if ((event->type == XXWIDGETS_EVENT_SELECT || event->type == XXWIDGETS_EVENT_ACTIVATE) && event->widget == v->controls[XXWIDGETS_DIE_DEBUGGER_STACK]) {
        v->pending = 100;
        v->pending_value = event->value;
    } else if (event->type == XXWIDGETS_EVENT_ACTIVATE && event->widget == v->controls[XXWIDGETS_DIE_DEBUGGER_BREAKPOINTS]) {
        v->pending = 103;
        v->pending_value = event->value;
    } else if ((event->type == XXWIDGETS_EVENT_CLICK && event->widget == v->controls[XXWIDGETS_DIE_DEBUGGER_ADD_WATCH]) ||
               (event->type == XXWIDGETS_EVENT_ACTIVATE && event->widget == v->controls[XXWIDGETS_DIE_DEBUGGER_WATCH_INPUT]))
        v->pending = 101;
    else if (event->type == XXWIDGETS_EVENT_CLICK && event->widget == v->controls[XXWIDGETS_DIE_DEBUGGER_REMOVE_WATCH]) v->pending = 102;
    return XXWIDGETS_OK;
}
xxwidgets_status xxwidgets_die_signature_debugger_process_pending(xxwidgets_die_signature_debugger *v)
{
    int action, value;
    xxwidgets_status r = XXWIDGETS_OK;
    if (!v) return XXWIDGETS_INVALID_ARGUMENT;
    if (!outside(v)) return XXWIDGETS_BUSY;
    action = v->pending;
    value = v->pending_value;
    v->pending = 0;
    if (action == 1)
        r = v->state == XXWIDGETS_DIE_DEBUG_PAUSED ? xxwidgets_die_signature_debugger_command(v, XXWIDGETS_DIE_DEBUG_CONTINUE)
            : active(v->state)                     ? XXWIDGETS_OK
                                                   : xxwidgets_die_signature_debugger_run(v, 1);
    else if (action >= 2 && action <= 6) {
        static const xxwidgets_die_signature_debug_command commands[] = {XXWIDGETS_DIE_DEBUG_PAUSE, XXWIDGETS_DIE_DEBUG_STOP, XXWIDGETS_DIE_DEBUG_STEP_INTO,
                                                                         XXWIDGETS_DIE_DEBUG_STEP_OVER, XXWIDGETS_DIE_DEBUG_STEP_OUT};
        r = xxwidgets_die_signature_debugger_command(v, commands[action - 2]);
    } else if (action == 7) r = xxwidgets_die_signature_debugger_toggle_breakpoint(v);
    else if (action == 8) r = xxwidgets_die_signature_debugger_set_breakpoints(v, NULL, 0);
    else if (action == XXWIDGETS_DIE_DEBUGGER_RUN_TO + 1) {
        size_t line, column;
        r = !v->source_available ? XXWIDGETS_UNAVAILABLE : xxwidgets_die_signature_edit_position(v->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE], &line, &column);
        if (r == XXWIDGETS_OK) r = xxwidgets_die_signature_debug_session_run_to(v->session, v->displayed_name, line);
    } else if (action == XXWIDGETS_DIE_DEBUGGER_CONDITION + 1) r = edit_condition(v);
    else if (action == XXWIDGETS_DIE_DEBUGGER_EVALUATE + 1) {
        r = xxwidgets_die_signature_debug_session_evaluate(v->session, v->controls[XXWIDGETS_DIE_DEBUGGER_WATCH_INPUT]->text);
    } else if (action == 100 && value >= 0) r = xxwidgets_die_signature_debug_session_select_frame(v->session, (size_t)value);
    else if (action == 101) {
        const char *names[DEBUG_MAX_WATCHES];
        const char *name = v->controls[XXWIDGETS_DIE_DEBUGGER_WATCH_INPUT]->text;
        if (v->watch_count == DEBUG_MAX_WATCHES) r = XXWIDGETS_INVALID_ARGUMENT;
        else {
            for (size_t i = 0; i < v->watch_count; ++i) names[i] = v->watches[i];
            names[v->watch_count] = name;
            r = xxwidgets_die_signature_debugger_set_watches(v, names, v->watch_count + 1);
            if (r == XXWIDGETS_OK) (void)xxwidgets_widget_set_text(v->controls[XXWIDGETS_DIE_DEBUGGER_WATCH_INPUT], "");
        }
    } else if (action == 102) {
        int selected = -1;
        (void)xxwidgets_widget_get_value(v->controls[XXWIDGETS_DIE_DEBUGGER_WATCHES], &selected);
        if (selected >= 0 && (size_t)selected < v->watch_count) {
            const char *names[DEBUG_MAX_WATCHES];
            size_t n = 0;
            for (size_t i = 0; i < v->watch_count; ++i)
                if (i != (size_t)selected) names[n++] = v->watches[i];
            r = xxwidgets_die_signature_debugger_set_watches(v, names, n);
        }
    } else if (action == 103 && value >= 0 && (size_t)value < v->breakpoint_count) {
        xxwidgets_die_signature_debug_breakpoint bp[DEBUG_MAX_BREAKPOINTS];
        size_t n = 0;
        for (size_t i = 0; i < v->breakpoint_count; ++i)
            if (i != (size_t)value) bp[n++] = v->breakpoints[i];
        r = xxwidgets_die_signature_debugger_set_breakpoints(v, bp, n);
    }
    {
        xxwidgets_status display = refresh(v, 0);
        if (r == XXWIDGETS_OK) r = display;
    }
    if (r != XXWIDGETS_OK) {
        char text[180];
        snprintf(text, sizeof(text), "Debugger: %s", xxwidgets_status_string(r));
        (void)notice(v, text);
    }
    return r;
}

struct xxwidgets_die_signature_debugger_state {
    xxwidgets_die_signature_debug_breakpoint *breakpoints;
    size_t breakpoint_count;
    char **watches;
    size_t watch_count;
    int no_exceptions;
};
xxwidgets_status xxwidgets_die_signature_debugger_state_create(xxwidgets_die_signature_debugger_state **out)
{
    if (!out) return XXWIDGETS_INVALID_ARGUMENT;
    *out = calloc(1, sizeof(**out));
    return *out ? XXWIDGETS_OK : XXWIDGETS_OUT_OF_MEMORY;
}
void xxwidgets_die_signature_debugger_state_destroy(xxwidgets_die_signature_debugger_state *state)
{
    if (!state) return;
    free_breakpoints(state->breakpoints, state->breakpoint_count);
    free_watches(state->watches, state->watch_count);
    free(state);
}
typedef struct debugger_dialog {
    xxwidgets_widget *window, *close;
    xxwidgets_die_signature_debugger *view;
    int close_requested, relayout;
} debugger_dialog;
static void dialog_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    static const int actions[] = {XXWIDGETS_DIE_DEBUGGER_CONTINUE,  XXWIDGETS_DIE_DEBUGGER_PAUSE,    XXWIDGETS_DIE_DEBUGGER_STOP,
                                  XXWIDGETS_DIE_DEBUGGER_STEP_INTO, XXWIDGETS_DIE_DEBUGGER_STEP_OVER, XXWIDGETS_DIE_DEBUGGER_STEP_OUT,
                                  XXWIDGETS_DIE_DEBUGGER_RUN_TO,    XXWIDGETS_DIE_DEBUGGER_TOGGLE_BREAKPOINT};
    debugger_dialog *d = user;
    (void)app;
    if ((event->type == XXWIDGETS_EVENT_CLOSE && event->widget == d->window) || (event->type == XXWIDGETS_EVENT_CLICK && event->widget == d->close) ||
        (event->type == XXWIDGETS_EVENT_SHORTCUT && event->value == 100)) {
        d->close_requested = 1;
        return;
    }
    if (event->type == XXWIDGETS_EVENT_RESIZE && event->widget == d->window) {
        d->relayout = 1;
        return;
    }
    if (!d->view) return;
    if (event->type == XXWIDGETS_EVENT_SHORTCUT) {
        xxwidgets_event click = {0};
        if (event->value < 1 || (size_t)event->value > sizeof(actions) / sizeof(actions[0])) return;
        click.type = XXWIDGETS_EVENT_CLICK;
        click.widget = d->view->controls[actions[event->value - 1]];
        if (click.widget->enabled) (void)xxwidgets_die_signature_debugger_handle_event(d->view, &click);
        return;
    }
    (void)xxwidgets_die_signature_debugger_handle_event(d->view, event);
}
xxwidgets_status xxwidgets_die_signature_debugger_dialog(xxwidgets_widget *owner, const char *title, xxwidgets_die_signature_debug_session *session, const char *source,
                                                         const char *source_name, xxwidgets_die_signature_debug_source_fn resolver, void *resolver_user,
                                                         xxwidgets_die_signature_debugger_state *state)
{
    static const xxwidgets_shortcut shortcuts[] = {{"F5", 1},  {"F6", 2},        {"Shift+F5", 3}, {"F11", 4}, {"F10", 5},
                                                   {"Shift+F11", 6}, {"Ctrl+F10", 7}, {"F9", 8},       {"Esc", 100}};
    debugger_dialog d = {0};
    xxwidgets_app *app;
    xxwidgets_widget *focus = NULL, *widget, *previous_default, *previous_modal;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    xxwidgets_status status, cleanup;
    int width = 130, height = 44, owner_enabled, disabled = 0, attached = 0;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || !title || !xxwidgets_valid_utf8(title) || !session || !source || !source_name) return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || app->quit || (app->modal_window && app->modal_window != owner)) return XXWIDGETS_BUSY;
    if (xxwidgets_app_backend(app) == XXWIDGETS_BACKEND_TUI) {
        int columns = 0, rows = 0;
        /* This form needs all the terminal its windows are known to cover. */
        for (widget = app->widgets; widget; widget = widget->next)
            if (widget->kind == XXWIDGETS_WINDOW) {
                if (widget->rect.x + widget->rect.width > columns) columns = widget->rect.x + widget->rect.width;
                if (widget->rect.y + widget->rect.height > rows) rows = widget->rect.y + widget->rect.height;
            }
        if (columns < 102 || rows < 36) return XXWIDGETS_UNAVAILABLE;
        width = columns;
        height = rows;
    }
    previous_event = app->on_event;
    previous_user = app->user_data;
    previous_default = app->modal_default;
    previous_modal = app->modal_window;
    owner_enabled = owner->enabled;
    for (widget = app->widgets; widget; widget = widget->next)
        if (widget->parent == owner && xxwidgets_widget_has_focus(widget) == 1) focus = widget;
    app->on_event = dialog_event;
    app->user_data = &d;
    app->modal_default = NULL;
    status = xxwidgets_widget_create(
        app, NULL, XXWIDGETS_WINDOW, title,
        xxwidgets_app_backend(app) == XXWIDGETS_BACKEND_TUI ? (xxwidgets_rect){0, 0, width, height} : (xxwidgets_rect){owner->rect.x + 2, owner->rect.y + 1, width, height},
        &d.window);
    if (status != XXWIDGETS_OK) goto finish;
    app->modal_window = d.window;
    status = xxwidgets_window_set_minimum_size(d.window, 102, 36);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_create(app, d.window, XXWIDGETS_BUTTON, XXW_TR(app, "Close"), (xxwidgets_rect){width - 13, height - 3, 12, 2}, &d.close);
    if (status == XXWIDGETS_OK) status = xxwidgets_die_signature_debugger_create(d.window, (xxwidgets_rect){1, 1, width - 2, height - 4}, session, &d.view);
    if (status == XXWIDGETS_OK) status = xxwidgets_die_signature_debugger_set_source_resolver(d.view, resolver, resolver_user);
    if (status == XXWIDGETS_OK) status = xxwidgets_die_signature_debugger_set_source(d.view, source, source_name);
    if (status == XXWIDGETS_OK && state) {
        status = xxwidgets_die_signature_debugger_set_breakpoints(d.view, state->breakpoints, state->breakpoint_count);
        if (status == XXWIDGETS_OK) status = xxwidgets_die_signature_debugger_set_watches(d.view, (const char *const *)state->watches, state->watch_count);
        if (status == XXWIDGETS_OK && state->no_exceptions) {
            status = xxwidgets_widget_set_value(d.view->controls[XXWIDGETS_DIE_DEBUGGER_EXCEPTIONS], 0);
            if (status == XXWIDGETS_OK) status = xxwidgets_die_signature_debug_session_set_pause_on_exception(session, 0);
        }
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_shortcuts(d.window, shortcuts, sizeof(shortcuts) / sizeof(shortcuts[0]));
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(owner, 0);
    if (status != XXWIDGETS_OK) goto finish;
    disabled = 1;
    status = xxwidgets_window_set_modality(d.window, owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) goto finish;
    attached = 1;
    status = xxwidgets_widget_focus(d.view->controls[XXWIDGETS_DIE_DEBUGGER_SOURCE]);
    if (status == XXWIDGETS_OK) status = xxwidgets_die_signature_debugger_run(d.view, 1);
    while (status == XXWIDGETS_OK && !d.close_requested && !app->quit) {
        status = xxwidgets_app_poll(app, 30);
        if (status != XXWIDGETS_OK || app->quit) break;
        if (d.relayout) {
            xxwidgets_rect b;
            d.relayout = 0;
            if (xxwidgets_widget_get_rect(d.window, &b) == XXWIDGETS_OK && b.width >= 102 && b.height >= 36) {
                (void)xxwidgets_die_signature_debugger_set_rect(d.view, (xxwidgets_rect){1, 1, b.width - 2, b.height - 4});
                (void)xxwidgets_widget_set_rect(d.close, (xxwidgets_rect){b.width - 13, b.height - 3, 12, 2});
            }
        }
        /* A refused action says so in the status line. */
        (void)xxwidgets_die_signature_debugger_process_pending(d.view);
    }
finish:
    /* Wait for the program to end, but keep the window alive: a native call
     * may take a while to notice. */
    if (xxwidgets_die_signature_debug_session_command(session, XXWIDGETS_DIE_DEBUG_STOP) == XXWIDGETS_OK) {
        for (;;) {
            xxwidgets_die_signature_debug_snapshot snap = {0};
            int running = xxwidgets_die_signature_debug_session_snapshot(session, &snap) == XXWIDGETS_OK && active(snap.state);
            xxwidgets_die_signature_debug_snapshot_free(&snap);
            if (!running) break;
            if (app->quit || xxwidgets_app_poll(app, 10) != XXWIDGETS_OK) break;
        }
    }
    if (state && d.view && status == XXWIDGETS_OK) {
        int enabled = 1;
        free_breakpoints(state->breakpoints, state->breakpoint_count);
        free_watches(state->watches, state->watch_count);
        state->breakpoints = d.view->breakpoints;
        state->breakpoint_count = d.view->breakpoint_count;
        state->watches = d.view->watches;
        state->watch_count = d.view->watch_count;
        d.view->breakpoints = NULL;
        d.view->watches = NULL;
        d.view->breakpoint_count = d.view->watch_count = 0;
        (void)xxwidgets_widget_get_value(d.view->controls[XXWIDGETS_DIE_DEBUGGER_EXCEPTIONS], &enabled);
        state->no_exceptions = !enabled;
    }
    if (disabled) {
        cleanup = xxwidgets_widget_set_enabled(owner, owner_enabled);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (attached) {
        cleanup = xxwidgets_window_set_modality(d.window, NULL, XXWIDGETS_MODELESS);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (d.view) {
        cleanup = xxwidgets_die_signature_debugger_destroy(d.view);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (d.window) {
        cleanup = xxwidgets_widget_destroy(d.window);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    app->modal_window = previous_modal;
    app->modal_default = previous_default;
    app->on_event = previous_event;
    app->user_data = previous_user;
    if (focus) (void)xxwidgets_widget_focus(focus);
    return status;
}
