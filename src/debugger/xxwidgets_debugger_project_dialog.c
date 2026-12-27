/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "../xxwidgets_internal.h"
#include "xxwidgets/debugger/xxwidgets_debugger_project_dialog.h"
#include "xxwidgets/debugger/xxwidgets_debugger_arguments.h"
#include "xxwidgets/xxwidgets_combobox.h"
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif
#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
#include <intrin.h>
#elif defined(__i386__) || defined(__x86_64__)
#include <cpuid.h>
#endif

int xxwidgets_debugger_host_profile(void)
{
    unsigned vendor[3] = {0};
#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
    int regs[4];
    __cpuid(regs, 0);
    vendor[0] = regs[1];
    vendor[1] = regs[3];
    vendor[2] = regs[2];
#elif defined(__i386__) || defined(__x86_64__)
    unsigned max_leaf;
    if (!__get_cpuid(0, &max_leaf, &vendor[0], &vendor[2], &vendor[1])) return 3;
#endif
    if (!memcmp(vendor, "GenuineIntel", 12)) return 1;
    if (!memcmp(vendor, "AuthenticAMD", 12)) return 2;
    return 3;
}

typedef struct modal_context {
    xxwidgets_widget *owner, *window, *focus, *previous_default;
    xxwidgets_app *app;
    xxwidgets_event_fn previous_event;
    void *previous_user;
    int owner_enabled, disabled, attached, active;
} modal_context;

static xxwidgets_status modal_begin(modal_context *modal, xxwidgets_widget *owner, const char *title, xxwidgets_event_fn handler, void *user)
{
    xxwidgets_widget *control;
    xxwidgets_app *app;
    int width;
    if (!owner || owner->kind != XXWIDGETS_WINDOW || owner->rect.x > INT_MAX - 86 || owner->rect.y > INT_MAX - 22) return XXWIDGETS_INVALID_ARGUMENT;
    app = owner->app;
    if (app->dispatch_depth || app->polling || app->syncing || app->modal_window || app->quit) return XXWIDGETS_BUSY;
    modal->owner = owner;
    modal->app = app;
    modal->previous_event = app->on_event;
    modal->previous_user = app->user_data;
    modal->previous_default = app->modal_default;
    modal->owner_enabled = owner->enabled;
    for (control = app->widgets; control; control = control->next)
        if (control->parent == owner && xxwidgets_focusable(control) && (!modal->focus || xxwidgets_widget_has_focus(control) == 1)) modal->focus = control;
    app->on_event = handler;
    app->user_data = user;
    modal->active = 1;
    width = owner->rect.width < 86 ? owner->rect.width : 86;
    if (width < 66) width = 66;
    xxwidgets_status status = xxwidgets_modal_create_window(owner, XXW_TR(app, title), width, 22, &modal->window);
    if (status == XXWIDGETS_OK) {
        app->modal_window = modal->window;
        status = xxwidgets_window_set_minimum_size(modal->window, 66, 22);
    }
    return status;
}

static xxwidgets_status modal_show(modal_context *modal, xxwidgets_widget *focus, xxwidgets_widget *default_button)
{
    xxwidgets_status status = xxwidgets_widget_set_enabled(modal->owner, 0);
    if (status != XXWIDGETS_OK) return status;
    modal->disabled = 1;
    status = xxwidgets_window_set_modality(modal->window, modal->owner, XXWIDGETS_WINDOW_MODAL);
    if (status != XXWIDGETS_OK) return status;
    modal->attached = 1;
    modal->app->modal_default = default_button;
    return xxwidgets_modal_present(modal->window, focus);
}

static xxwidgets_status modal_finish(modal_context *modal, xxwidgets_status status)
{
    xxwidgets_status cleanup;
    if (!modal->active) return status;
    if (modal->disabled) {
        cleanup = xxwidgets_widget_set_enabled(modal->owner, modal->owner_enabled);
        if (cleanup != XXWIDGETS_OK) {
            modal->owner->enabled = modal->owner_enabled;
            ++modal->app->syncing;
            (void)modal->app->ops->sync(modal->owner);
            --modal->app->syncing;
        }
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal->attached) {
        cleanup = xxwidgets_window_set_modality(modal->window, NULL, XXWIDGETS_MODELESS);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    if (modal->window) {
        cleanup = xxwidgets_widget_destroy(modal->window);
        if (status == XXWIDGETS_OK) status = cleanup;
    }
    modal->app->modal_window = NULL;
    modal->app->modal_default = modal->previous_default;
    modal->app->on_event = modal->previous_event;
    modal->app->user_data = modal->previous_user;
    if (modal->focus && !modal->app->quit) (void)xxwidgets_widget_focus(modal->focus);
    return status;
}

static xxwidgets_status control(modal_context *modal, xxwidgets_widget **out, xxwidgets_kind kind, const char *text)
{
    if (kind == XXWIDGETS_LABEL || kind == XXWIDGETS_BUTTON || kind == XXWIDGETS_CHECKBOX) text = XXW_TR(modal->app, text);
    return xxwidgets_widget_create(modal->app, modal->window, kind, text, (xxwidgets_rect){1, 1, 20, 1}, out);
}

static xxwidgets_status place(xxwidgets_widget *widget, int x, int y, int width, int height)
{
    return xxwidgets_widget_set_rect(widget, (xxwidgets_rect){x, y, width, height});
}

static xxwidgets_status choices(xxwidgets_widget *widget, const wchar_t *const *names, size_t count)
{
    char *keys[XXWIDGETS_DEBUGGER_FORMAT_LAST + 1] = {0};
    const char *labels[sizeof(keys) / sizeof(keys[0])] = {0};
    xxwidgets_status status = XXWIDGETS_OK;
    if (count > sizeof(keys) / sizeof(keys[0])) return XXWIDGETS_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; ++i) {
        keys[i] = xxwidgets_combo_wide_utf8(names[i], wcslen(names[i]), &status);
        if (!keys[i]) break;
        labels[i] = XXW_TR(widget->app, keys[i]);
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_combobox_set_items(widget, labels, count);
    for (size_t i = 0; i < count; ++i) free(keys[i]);
    return status;
}

typedef struct project_state {
    modal_context modal;
    xxwidgets_widget *program_label, *program, *browse, *arguments_label, *arguments;
    xxwidgets_widget *directory_label, *directory, *backend_label, *backend, *format_label, *format;
    xxwidgets_widget *breakpoint_label, *breakpoint, *hint, *error, *start, *cancel;
    xxwidgets_widget *function_label, *function;
    xxwidgets_widget *folder, *type_label, *type, *cpu_label, *cpu, *syntax_label, *syntax;
#ifdef __linux__
    xxwidgets_widget *exitkill, *capture, *auto_pages;
#endif
    xxwidgets_debugger_project_options options;
    xxwidgets_debugger_project_exports_fn probe_exports;
    xxwidgets_debugger_project_exports *exports;
    xxwidgets_debugger_project_info info;
    char probed_program[4096];
    int backend_values[10], backend_count, preferred_emulate, type_count;
    xxwidgets_debugger_project_format initial_format;
    int done, pending, accepted, program_dirty, backend_dirty, fields_dirty, probed, program_too_long;
    xxwidgets_status layout_status;
} project_state;

enum {
    PROJECT_ACCEPT = 1,
    PROJECT_BROWSE,
    PROJECT_FOLDER,
    PROJECT_BACKEND,
    DIALOG_CANCEL
};

static xxwidgets_status project_layout(project_state *state)
{
    if (!state->cancel) return XXWIDGETS_OK;
    xxwidgets_rect bounds;
    xxwidgets_status status = xxwidgets_widget_get_rect(state->modal.window, &bounds);
    if (status != XXWIDGETS_OK) return status;
    int w = bounds.width, bottom = bounds.height - 2;
#define PLACE(member, x, y, width, height)                  \
    do {                                                    \
        status = place(state->member, x, y, width, height); \
        if (status != XXWIDGETS_OK) return status;          \
    } while (0)
    PLACE(program_label, 2, 0, w - 4, 1);
    PLACE(program, 2, 1, w - 18, 1);
    PLACE(browse, w - 14, 1, 12, 1);
    PLACE(arguments_label, 2, 2, w - 4, 1);
    PLACE(arguments, 2, 3, w - 4, 1);
    PLACE(directory_label, 2, 4, w - 4, 1);
    PLACE(directory, 2, 5, w - 18, 1);
    PLACE(folder, w - 14, 5, 12, 1);
    int half = w / 2 - 3;
    PLACE(backend_label, 2, 6, half, 1);
    PLACE(backend, 2, 7, half, 1);
    PLACE(format_label, w / 2 + 1, 6, half, 1);
    PLACE(format, w / 2 + 1, 7, half, 1);
    PLACE(breakpoint_label, 2, 8, half, 1);
    PLACE(breakpoint, 2, 9, half, 1);
    PLACE(type_label, w / 2 + 1, 8, half, 1);
    PLACE(type, w / 2 + 1, 9, half, 1);
    PLACE(cpu_label, 2, 10, half, 1);
    PLACE(cpu, 2, 11, half, 1);
    PLACE(syntax_label, w / 2 + 1, 10, half, 1);
    PLACE(syntax, w / 2 + 1, 11, half, 1);
#ifdef __linux__
    PLACE(capture, 2, 12, w - 4, 1);
    PLACE(exitkill, 2, 13, w - 4, 1);
    PLACE(auto_pages, 2, 14, w - 4, 1);
#endif
    PLACE(function_label, 2, 12, w - 4, 1);
    PLACE(function, 2, 13, w - 4, 1);
    PLACE(hint, 2, 15, w - 4, 2);
    PLACE(error, 2, bottom - 2, w - 4, 1);
    PLACE(start, w - 36, bottom, 20, 1);
    PLACE(cancel, w - 14, bottom, 12, 1);
#undef PLACE
    return XXWIDGETS_OK;
}

static void project_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    project_state *state = user;
    (void)app;
    if (event->widget == state->modal.window && event->type == XXWIDGETS_EVENT_CLOSE) state->done = 1;
    else if (event->widget == state->modal.window && event->type == XXWIDGETS_EVENT_RESIZE) state->layout_status = project_layout(state);
    else if (event->type == XXWIDGETS_EVENT_SHORTCUT) {
        if (event->value == DIALOG_CANCEL) state->done = 1;
        else state->pending = event->value;
    } else if (event->type == XXWIDGETS_EVENT_CLICK) {
        if (event->widget == state->cancel) state->done = 1;
        else if (event->widget == state->start) state->pending = PROJECT_ACCEPT;
        else if (event->widget == state->browse) state->pending = PROJECT_BROWSE;
        else if (event->widget == state->folder) state->pending = PROJECT_FOLDER;
    } else if (event->type == XXWIDGETS_EVENT_SELECT && event->widget == state->backend) state->backend_dirty = 1;
    else if (event->type == XXWIDGETS_EVENT_SELECT && event->widget == state->function) state->fields_dirty = 1;
    else if (event->type == XXWIDGETS_EVENT_CHANGE && event->widget == state->program) state->program_dirty = 1;
    else if (event->type == XXWIDGETS_EVENT_CHANGE && (event->widget == state->arguments || event->widget == state->directory))
        state->fields_dirty = 1;
}

enum { BACKEND_NATIVE, BACKEND_EMULATOR, BACKEND_DOS_EXE, BACKEND_CPM_Z80, BACKEND_CPM_8080, BACKEND_S19_6809, BACKEND_CBM, BACKEND_UNAVAILABLE, BACKEND_KVM };

/* Mach-O alternatives use the format ID itself as the backend value. */
static const struct {
    const wchar_t *label;
    const char *profile;
    xxwidgets_debugger_arch arch;
} macho_choices[] = {
    {L"Emulator (i386)", "Universal Mach-O / i386 / CPU only", XXWIDGETS_DEBUGGER_ARCH_X86_32},
    {L"Emulator (ARM32)", "Universal Mach-O / ARM32 / CPU only", XXWIDGETS_DEBUGGER_ARCH_ARM32},
    {L"Emulator (x86-64)", "Universal Mach-O / x86-64 / CPU only", XXWIDGETS_DEBUGGER_ARCH_X86_64},
    {L"Emulator (ARM64)", "Universal Mach-O / ARM64 / macOS", XXWIDGETS_DEBUGGER_ARCH_ARM64},
    {L"Emulator (ARM64e)", "Universal Mach-O / ARM64e / macOS", XXWIDGETS_DEBUGGER_ARCH_ARM64}
};

static int macho_choice(int mode)
{
    return mode >= XXWIDGETS_DEBUGGER_FORMAT_MACHO_I386 && mode <= XXWIDGETS_DEBUGGER_FORMAT_MACHO_ARM64E
               ? mode - XXWIDGETS_DEBUGGER_FORMAT_MACHO_I386 : -1;
}

static int project_mode(project_state *state)
{
    int index = -1;
    if (xxwidgets_widget_get_value(state->backend, &index) == XXWIDGETS_OK && index >= 0 && index < state->backend_count) return state->backend_values[index];
    return state->preferred_emulate;
}

static int project_x86_controls(xxwidgets_debugger_arch arch)
{
    return arch == XXWIDGETS_DEBUGGER_ARCH_UNKNOWN || arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 ||
           arch == XXWIDGETS_DEBUGGER_ARCH_X86_32 || arch == XXWIDGETS_DEBUGGER_ARCH_X86_64;
}

static xxwidgets_status project_hint(project_state *state, xxwidgets_debugger_arch arch)
{
    char hint[1024];
    xxwidgets_app *app = state->modal.app;
    const xxwidgets_debugger_view_profile *view = xxwidgets_debugger_view_for_arch(arch);
    int mode = project_mode(state);
    const char *message = state->info.message[0] ? XXW_TR(app, state->info.message) : "";
    if (!view || !(macho_choice(mode) >= 0 || mode == BACKEND_DOS_EXE || mode == BACKEND_CBM ||
                   (state->info.backends && !state->info.message[0])))
        return xxwidgets_widget_set_text(state->hint, message);
    char width[32];
    snprintf(width, sizeof(width), "%u-bit stack", (unsigned)view->word_size * 8);
    int notice = mode == BACKEND_DOS_EXE && !state->info.backends && *message;
    int n = snprintf(hint, sizeof(hint), "%s   %s / %s%s%s   %s%s%s", view->name, view->pc, view->sp,
                     view->frame ? " / " : "", view->frame ? view->frame : "", XXW_TR(app, width),
                     notice ? "\n" : "", notice ? message : "");
    if (n < 0 || (size_t)n >= sizeof(hint)) return XXWIDGETS_BUFFER_TOO_SMALL;
    return xxwidgets_widget_set_text(state->hint, hint);
}

static int no_command_line(xxwidgets_debugger_project_format format, xxwidgets_debugger_arch arch)
{
    return (format >= XXWIDGETS_DEBUGGER_FORMAT_MACHO_I386 && format <= XXWIDGETS_DEBUGGER_FORMAT_MACHO_X64) ||
           format == XXWIDGETS_DEBUGGER_FORMAT_CBM_PRG || format == XXWIDGETS_DEBUGGER_FORMAT_S19_6800 ||
           format == XXWIDGETS_DEBUGGER_FORMAT_S19_6809 || arch == XXWIDGETS_DEBUGGER_ARCH_SPU ||
           format == XXWIDGETS_DEBUGGER_FORMAT_MACHO32 || (format == XXWIDGETS_DEBUGGER_FORMAT_MACHO64 && arch == XXWIDGETS_DEBUGGER_ARCH_X86_64);
}

static xxwidgets_status project_apply_mode(project_state *state)
{
    int mode = project_mode(state), emulate = mode != BACKEND_NATIVE;
    int dos = mode == BACKEND_DOS_EXE;
    xxwidgets_debugger_arch arch = dos ? XXWIDGETS_DEBUGGER_ARCH_X86_16 : state->info.arch;
    xxwidgets_debugger_project_format format = dos ? XXWIDGETS_DEBUGGER_FORMAT_DOS_EXE : state->info.format;
    int cpm = mode == BACKEND_CPM_Z80 || mode == BACKEND_CPM_8080;
    if (cpm) {
        arch = mode == BACKEND_CPM_Z80 ? XXWIDGETS_DEBUGGER_ARCH_Z80 : XXWIDGETS_DEBUGGER_ARCH_8080;
        format = mode == BACKEND_CPM_Z80 ? XXWIDGETS_DEBUGGER_FORMAT_CPM_Z80 : XXWIDGETS_DEBUGGER_FORMAT_CPM_8080;
    }
    if (mode == BACKEND_CBM) {
        arch = XXWIDGETS_DEBUGGER_ARCH_MOS6502;
        format = XXWIDGETS_DEBUGGER_FORMAT_CBM_PRG;
    }
    if (mode == BACKEND_S19_6809) {
        arch = XXWIDGETS_DEBUGGER_ARCH_MC6809;
        format = XXWIDGETS_DEBUGGER_FORMAT_S19_6809;
    }
    int slice = macho_choice(mode);
    if (slice >= 0) {
        arch = macho_choices[slice].arch;
        format = (xxwidgets_debugger_project_format)mode;
    }
    int detected = (state->options.probe || state->probe_exports) && state->info.format != XXWIDGETS_DEBUGGER_FORMAT_AUTO;
    xxwidgets_status status = XXWIDGETS_OK;
    static const wchar_t *const types[] = {L"Software", L"Hardware", L"Hidden"};
    int count = mode == BACKEND_KVM ? 1 : emulate ? 3 : 2;
    const wchar_t *const *labels = types;
#if defined(__linux__) && (defined(__i386__) || defined(__x86_64__))
    static const wchar_t *const native_types[] = {L"Software", L"Hardware", L"Trace", L"Memory"};
    if (!emulate) {
        labels = native_types;
        count = 4;
    }
#endif
    if (state->type_count != count) {
        int type = 0;
        if (state->type_count) status = xxwidgets_widget_get_value(state->type, &type);
        if (status == XXWIDGETS_OK) status = choices(state->type, labels, count);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state->type, type >= 0 && type < 2 && type < count ? type : 0);
        if (status != XXWIDGETS_OK) return status;
        state->type_count = count;
    }
    /* A file with just one backend must not overwrite the user's choice
     * when browsing back to a file with both backends. */
    if (!dos && state->backend_count > 1 && state->backend_values[0] == BACKEND_NATIVE) state->preferred_emulate = emulate;
    int launchable = !state->program_too_long && state->backend_count && mode != BACKEND_UNAVAILABLE;
    int show_x86 = project_x86_controls(arch);
    xxwidgets_widget *x86_controls[] = {state->cpu_label, state->cpu, state->syntax_label, state->syntax};
    for (size_t i = 0; i < sizeof(x86_controls) / sizeof(*x86_controls); ++i) {
        status = xxwidgets_widget_set_visible(x86_controls[i], show_x86);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(x86_controls[i], launchable && show_x86);
        if (status != XXWIDGETS_OK) return status;
    }
    if (state->probed) {
        const char *profile = dos ? "DOS EXE / x86 / MS-DOS" : state->info.target;
        if (slice >= 0) profile = macho_choices[slice].profile;
        if (mode == BACKEND_KVM)
            profile = format == XXWIDGETS_DEBUGGER_FORMAT_MZ ? "KVM / MZ / x86-16 / isolated test / 128 KiB"
                                                            : "KVM / COM / x86-16 / isolated test / 64 KiB";
        if (mode == BACKEND_UNAVAILABLE) profile = "Atari PRG unavailable / choose MOS 6502 for code at 0x1A60";
        if (mode == BACKEND_CBM) profile = "Commodore PRG / MOS 6502 / flat memory / PC 0x1A60";
        if (dos && !state->info.backends) profile = "DOS stub only / x86 / MS-DOS";
        if (cpm) profile = mode == BACKEND_CPM_Z80 ? "COM / Z80 / CP/M" : "COM / Intel 8080 / CP/M";
        status = project_hint(state, arch);
        if (status == XXWIDGETS_OK)
            status = xxwidgets_widget_set_text(state->arguments_label, emulate && no_command_line(format, arch)
                ? XXW_TR(state->modal.app, "Arguments (leave empty for this target)") : XXW_TR(state->modal.app, "Arguments"));
        if (status != XXWIDGETS_OK) return status;
        char heading[1024];
        int n = snprintf(heading, sizeof(heading), "%s%s%s", XXW_TR(state->modal.app, "Program"), *profile ? "   —   " : "",
                         *profile ? XXW_TR(state->modal.app, profile) : "");
        if (n < 0 || (size_t)n >= sizeof(heading)) return XXWIDGETS_BUFFER_TOO_SMALL;
        status = xxwidgets_widget_set_text(state->program_label, heading);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->start, launchable);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->type, launchable);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->arguments, mode != BACKEND_KVM);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->directory, mode != BACKEND_KVM);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->folder, mode != BACKEND_KVM);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->breakpoint, launchable);
        if (status != XXWIDGETS_OK) return status;
    }
#ifdef __linux__
    xxwidgets_widget *linux_controls[] = {state->capture, state->exitkill, state->auto_pages};
    int native = !state->probed || (state->info.backends & XXWIDGETS_DEBUGGER_PROJECT_NATIVE);
    for (size_t i = 0; i < sizeof(linux_controls) / sizeof(*linux_controls); ++i) {
        status = xxwidgets_widget_set_enabled(linux_controls[i], native && !emulate);
        if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(linux_controls[i], native);
        if (status != XXWIDGETS_OK) return status;
    }
#endif
    int functions = emulate && state->function->item_count > 1;
    status = xxwidgets_widget_set_visible(state->function_label, functions);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_visible(state->function, functions);
    if (status != XXWIDGETS_OK) return status;
    if (!emulate || detected) status = xxwidgets_widget_set_value(state->format, emulate ? format : XXWIDGETS_DEBUGGER_FORMAT_AUTO);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->format, launchable && emulate && !detected);
    return status;
}

/* The selector inserts a name verbatim in --export=NAME. Retain the
 * original bytes for symbol lookup, independent of the UI locale. */
int xxwidgets_debugger_project_export_name_valid(const char *name)
{
    if (!name || !*name || !xxwidgets_valid_utf8(name)) return 0;
    const unsigned char *p = (const unsigned char *)name;
    while (*p) {
        unsigned c = *p++;
        if (c < 0x80) {
            if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.$@", (int)c)) return 0;
            continue;
        }
        /* UTF-8 has already been checked above. Exclude separators and
         * invisible layout controls from single-line choices. */
        c &= c < 0xe0 ? 31u : c < 0xf0 ? 15u : 7u;
        while ((*p & 0xc0) == 0x80) c = (c << 6) | (*p++ & 63u);
        if (c <= 0xa0 || c == 0xad || c == 0x61c || c == 0x1680 || c == 0x180e ||
            (c >= 0x2000 && c <= 0x200f) || (c >= 0x2028 && c <= 0x202f) ||
            (c >= 0x205f && c <= 0x206f) || c == 0x3000 || c == 0xfeff) return 0;
    }
    return 1;
}

static int valid_project_info(const xxwidgets_debugger_project_info *info)
{
    if (info->elf_function_count > sizeof(info->elf_functions) / sizeof(info->elf_functions[0])) return 0;
    for (unsigned i = 0; i < info->elf_function_count; ++i) {
        const char *name = info->elf_functions[i];
        if (!*name || !memchr(name, 0, sizeof(info->elf_functions[0])) ||
            name[strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.$@")]) return 0;
    }
    if ((info->backends & XXWIDGETS_DEBUGGER_PROJECT_KVM) &&
        (info->arch != XXWIDGETS_DEBUGGER_ARCH_X86_16 ||
         (info->format != XXWIDGETS_DEBUGGER_FORMAT_COM && info->format != XXWIDGETS_DEBUGGER_FORMAT_MZ))) return 0;
    if ((info->backends & XXWIDGETS_DEBUGGER_PROJECT_CBM_ALTERNATE) && info->format != XXWIDGETS_DEBUGGER_FORMAT_ATARI_PRG) return 0;
    if ((info->backends & XXWIDGETS_DEBUGGER_PROJECT_MACHO_MASK) &&
        (info->format != XXWIDGETS_DEBUGGER_FORMAT_MACHO32 && info->format != XXWIDGETS_DEBUGGER_FORMAT_MACHO64)) return 0;
    return !(info->backends & ~(XXWIDGETS_DEBUGGER_PROJECT_MACHO_MASK | XXWIDGETS_DEBUGGER_PROJECT_NATIVE | XXWIDGETS_DEBUGGER_PROJECT_EMULATOR |
                                XXWIDGETS_DEBUGGER_PROJECT_CBM_ALTERNATE | XXWIDGETS_DEBUGGER_PROJECT_KVM)) && info->format >= XXWIDGETS_DEBUGGER_FORMAT_AUTO &&
           info->format <= XXWIDGETS_DEBUGGER_FORMAT_LAST && wmemchr(info->native_label, 0, 64) && wmemchr(info->emulator_label, 0, 64) &&
           memchr(info->target, 0, sizeof(info->target)) && memchr(info->message, 0, sizeof(info->message)) && xxwidgets_valid_utf8(info->target) &&
           xxwidgets_valid_utf8(info->message);
}

static int compare_export_names(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

static xxwidgets_status project_refresh(project_state *state, int *changed)
{
    char program[sizeof(state->probed_program)];
    const wchar_t *labels[10];
    int selected = 0, old_mode = project_mode(state), old_format = 0, new_format = 0, reset_format;
    int preferred = state->preferred_emulate;
    xxwidgets_debugger_project_info info = {0};
    xxwidgets_status status;
    *changed = 0;
    if (!state->options.probe && !state->probe_exports) return XXWIDGETS_OK;
    status = xxwidgets_widget_get_text(state->program, program, sizeof(program), NULL);
    /* Keep the editable text intact. Never probe a truncated path. */
    state->program_too_long = status == XXWIDGETS_BUFFER_TOO_SMALL;
    if (state->program_too_long) {
        program[0] = 0;
        status = XXWIDGETS_OK;
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->format, &old_format);
    if (status == XXWIDGETS_OK && state->probe_exports) {
        state->exports->count = 0;
        state->exports->manual_required = 0;
        status = state->probe_exports(program, &info, state->exports);
    } else if (status == XXWIDGETS_OK) status = state->options.probe(program, &info, state->options.user_data);
    if (status != XXWIDGETS_OK) return status;
    if (!valid_project_info(&info)) return XXWIDGETS_INVALID_ARGUMENT;
    reset_format = info.format == XXWIDGETS_DEBUGGER_FORMAT_AUTO && state->probed && (strcmp(program, state->probed_program) || state->info.format != info.format);
    /* Preserve an explicit alternate backend through partial edits of a
     * blank path. Consume the preference on the first recognized file,
     * then keep an override only for re-probes of that same program. */
    int requested = XXWIDGETS_DEBUGGER_FORMAT_AUTO;
    if (state->initial_format != XXWIDGETS_DEBUGGER_FORMAT_AUTO && program[0] && (info.backends || info.dos_exe_available) &&
        info.format != XXWIDGETS_DEBUGGER_FORMAT_AUTO) {
        requested = state->initial_format;
        state->initial_format = XXWIDGETS_DEBUGGER_FORMAT_AUTO;
    } else if ((!state->probed && old_mode == BACKEND_EMULATOR) ||
               (state->probed && !strcmp(program, state->probed_program))) {
        requested = old_format;
    }
    if (info.dos_exe_available && requested == XXWIDGETS_DEBUGGER_FORMAT_DOS_EXE) preferred = BACKEND_DOS_EXE;
    int cpm_only = info.cpm_available && info.format == XXWIDGETS_DEBUGGER_FORMAT_CPM_Z80;
    int offer_cpm = cpm_only || (info.cpm_available && info.format == XXWIDGETS_DEBUGGER_FORMAT_COM);
    if (offer_cpm) {
        if (requested == XXWIDGETS_DEBUGGER_FORMAT_CPM_Z80) preferred = BACKEND_CPM_Z80;
        if (requested == XXWIDGETS_DEBUGGER_FORMAT_CPM_8080) preferred = BACKEND_CPM_8080;
    }
    if (info.format == XXWIDGETS_DEBUGGER_FORMAT_S19_6800 && requested == XXWIDGETS_DEBUGGER_FORMAT_S19_6809)
        preferred = BACKEND_S19_6809;
    /* The combo owns copies of the names. Keep the selection when the
     * acceptance probe returns the same list, including long exports. */
    size_t count = state->exports ? state->exports->count : info.elf_function_count;
    const char *items[1 + sizeof(state->exports->names) / sizeof(state->exports->names[0])];
    if (count >= sizeof(items) / sizeof(items[0])) return XXWIDGETS_INVALID_ARGUMENT;
    items[0] = info.elf_initializer ? XXW_TR(state->modal.app, "Initializers only") : XXW_TR(state->modal.app, "Choose a function...");
    size_t total = count ? count + 1 : 0;
    int refresh = strcmp(program, state->probed_program) || total != state->function->item_count;
    for (size_t i = 0; i < count; ++i) {
        const char *name = state->exports ? state->exports->names[i] : info.elf_functions[i];
        if (state->exports && (!memchr(name, 0, sizeof(state->exports->names[0])) ||
                               !xxwidgets_debugger_project_export_name_valid(name))) return XXWIDGETS_INVALID_ARGUMENT;
        items[i + 1] = name;
    }
    if (state->exports && count > 1) qsort(items + 1, count, sizeof(items[0]), compare_export_names);
    for (size_t i = 0; !refresh && i < total; ++i)
        if (strcmp(items[i], state->function->items[i])) refresh = 1;
    if (refresh && (total || state->function->item_count)) {
        status = xxwidgets_combobox_set_items(state->function, total ? items : NULL, total);
        if (status != XXWIDGETS_OK) return status;
        *changed = state->probed;
    }
    if (state->probed && old_mode == BACKEND_KVM && !strcmp(program, state->probed_program)) preferred = BACKEND_KVM;
    strcpy(state->probed_program, program);
    state->probed = 1;
    state->info = info;
    state->backend_count = 0;
    if (info.backends & XXWIDGETS_DEBUGGER_PROJECT_NATIVE) {
        labels[state->backend_count] = info.native_label[0] ? info.native_label : L"Real debugger";
        state->backend_values[state->backend_count++] = BACKEND_NATIVE;
    }
    if (info.backends & XXWIDGETS_DEBUGGER_PROJECT_EMULATOR) {
        if (!cpm_only) {
            labels[state->backend_count] = info.emulator_label[0] ? info.emulator_label : L"Emulator";
            state->backend_values[state->backend_count++] = BACKEND_EMULATOR;
        }
        if (info.format == XXWIDGETS_DEBUGGER_FORMAT_S19_6800) {
            labels[state->backend_count] = L"Emulator (MC6809)";
            state->backend_values[state->backend_count++] = BACKEND_S19_6809;
        }
        if (offer_cpm) {
            labels[state->backend_count] = L"Emulator (CP/M Z80)";
            state->backend_values[state->backend_count++] = BACKEND_CPM_Z80;
            labels[state->backend_count] = L"Emulator (CP/M 8080)";
            state->backend_values[state->backend_count++] = BACKEND_CPM_8080;
        }
    }
    /* Keep the same preference order as automatic selection even when the
     * first slice has no usable entry and only explicit choices remain. */
    for (int i = (int)(sizeof(macho_choices) / sizeof(macho_choices[0])) - 1; i >= 0; --i) {
        if (!(info.backends & (XXWIDGETS_DEBUGGER_PROJECT_MACHO_FIRST << i))) continue;
        int choice = XXWIDGETS_DEBUGGER_FORMAT_MACHO_I386 + i;
        if (requested == choice) preferred = choice;
        labels[state->backend_count] = macho_choices[i].label;
        state->backend_values[state->backend_count++] = choice;
    }
    if (info.backends & XXWIDGETS_DEBUGGER_PROJECT_CBM_ALTERNATE) {
        if (requested == XXWIDGETS_DEBUGGER_FORMAT_CBM_PRG) preferred = BACKEND_CBM;
        if (!state->backend_count) {
            labels[state->backend_count] = L"Atari ST (unavailable)";
            state->backend_values[state->backend_count++] = BACKEND_UNAVAILABLE;
        }
        labels[state->backend_count] = L"Emulator (MOS 6502)";
        state->backend_values[state->backend_count++] = BACKEND_CBM;
    }
    if (info.backends & XXWIDGETS_DEBUGGER_PROJECT_KVM) {
        labels[state->backend_count] = L"KVM (x86 test)";
        state->backend_values[state->backend_count++] = BACKEND_KVM;
    }
    if (info.dos_exe_available) {
        labels[state->backend_count] = L"Emulator (MS-DOS EXE)";
        state->backend_values[state->backend_count++] = BACKEND_DOS_EXE;
    }
    for (int i = 0; i < state->backend_count; ++i)
        if (state->backend_values[i] == preferred) selected = i;
    status = choices(state->backend, labels, (size_t)state->backend_count);
    if (status == XXWIDGETS_OK && state->backend_count) status = xxwidgets_widget_set_value(state->backend, selected);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state->backend, state->backend_count != 0);
    if (status == XXWIDGETS_OK && reset_format) status = xxwidgets_widget_set_value(state->format, XXWIDGETS_DEBUGGER_FORMAT_AUTO);
    if (status == XXWIDGETS_OK) status = project_apply_mode(state);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->format, &new_format);
    if (status != XXWIDGETS_OK) return status;
    *changed = *changed || old_mode != project_mode(state) || old_format != new_format;
    return status;
}

static int valid_settings(const xxwidgets_debugger_project_settings *settings)
{
    return settings && settings->breakpoint_type >= 0 && settings->breakpoint_type <= 4 &&
           settings->cpu_profile >= 0 && settings->cpu_profile <= 5 && (settings->att_syntax == 0 || settings->att_syntax == 1) &&
           memchr(settings->program, 0, sizeof(settings->program)) && memchr(settings->arguments, 0, sizeof(settings->arguments)) &&
           memchr(settings->working_directory, 0, sizeof(settings->working_directory)) && xxwidgets_valid_utf8(settings->program) &&
           xxwidgets_valid_utf8(settings->arguments) && xxwidgets_valid_utf8(settings->working_directory) &&
           settings->breakpoint >= XXWIDGETS_DEBUGGER_BREAK_ENTRY_POINT && settings->breakpoint <= XXWIDGETS_DEBUGGER_BREAK_PROCESS_CREATION &&
           (settings->emulate == 0 || settings->emulate == 1 || settings->emulate == XXWIDGETS_DEBUGGER_ENGINE_KVM) && settings->format >= XXWIDGETS_DEBUGGER_FORMAT_AUTO &&
           settings->format <= XXWIDGETS_DEBUGGER_FORMAT_LAST;
}

/* Use the same separators as xxwidgets_debugger_arguments_parse both
 * when editing a saved export and when preparing the launch arguments. */
static const char argument_space[] = " \t\r\n\v\f";

static xxwidgets_status read_project_field(xxwidgets_widget *field, char *text, size_t capacity)
{
    xxwidgets_status status = xxwidgets_widget_get_text(field, text, capacity, NULL);
    if (status == XXWIDGETS_BUFFER_TOO_SMALL) (void)xxwidgets_widget_focus(field);
    return status;
}

static xxwidgets_status read_settings(project_state *state, xxwidgets_debugger_project_settings *selected, char *error, size_t error_capacity)
{
    int breakpoint, emulate, format, argc = 0;
    char **argv = NULL;
    xxwidgets_status status = read_project_field(state->program, selected->program, sizeof(selected->program));
    int mode = project_mode(state);
    if (mode == BACKEND_KVM) {
        selected->arguments[0] = 0;
        selected->working_directory[0] = 0;
    } else {
        if (status == XXWIDGETS_OK) status = read_project_field(state->arguments, selected->arguments, sizeof(selected->arguments));
        if (status == XXWIDGETS_OK) status = read_project_field(state->directory, selected->working_directory, sizeof(selected->working_directory));
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->breakpoint, &breakpoint);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->type, &selected->breakpoint_type);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->cpu, &selected->cpu_profile);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->syntax, &selected->att_syntax);
    emulate = mode != BACKEND_NATIVE;
    int slice = macho_choice(mode);
    xxwidgets_debugger_arch selected_arch = slice >= 0 ? macho_choices[slice].arch : state->info.arch;
    if (mode == BACKEND_CPM_Z80 || mode == BACKEND_CPM_8080 ||
        (mode != BACKEND_DOS_EXE && !project_x86_controls(selected_arch))) {
        selected->cpu_profile = 0;
        selected->att_syntax = 0;
    }
    /* Native rows omit Hidden, which retains its public value of 2. */
    if (!emulate && selected->breakpoint_type >= 2) ++selected->breakpoint_type;
#ifdef __linux__
    int capture = 1, exitkill = 1, pages = 0;
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->capture, &capture);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->exitkill, &exitkill);
    selected->inherit_stdio = !emulate && !capture;
    selected->keep_on_exit = !emulate && !exitkill;
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->auto_pages, &pages);
    selected->auto_pages = !emulate && pages;
#endif
#ifndef _WIN32
    struct stat dir;
    if (status == XXWIDGETS_OK && !emulate && selected->working_directory[0] &&
        (stat(selected->working_directory, &dir) || !S_ISDIR(dir.st_mode))) {
        (void)xxwidgets_widget_focus(state->directory);
        snprintf(error, error_capacity, "Choose an existing working directory.");
        return XXWIDGETS_INVALID_ARGUMENT;
    }
#endif
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_get_value(state->format, &format);
    if (status != XXWIDGETS_OK) {
        snprintf(error, error_capacity, "A path or argument list is too long.");
        return status;
    }
    selected->breakpoint = (xxwidgets_debugger_initial_breakpoint)breakpoint;
    selected->emulate = mode == BACKEND_KVM ? XXWIDGETS_DEBUGGER_ENGINE_KVM : emulate;
    selected->format = (xxwidgets_debugger_project_format)format;
    if (!selected->program[0]) {
        (void)xxwidgets_widget_focus(state->program);
        snprintf(error, error_capacity, "Choose a program to debug.");
        return XXWIDGETS_INVALID_ARGUMENT;
    }
    if (!state->backend_count || mode == BACKEND_UNAVAILABLE) {
        snprintf(error, error_capacity, "%s", state->info.message[0] ? state->info.message : "No compatible debugger is available for this program.");
        return XXWIDGETS_INVALID_ARGUMENT;
    }
    if (!valid_settings(selected) || (!emulate && format != XXWIDGETS_DEBUGGER_FORMAT_AUTO)) {
        snprintf(error, error_capacity, "Choose a valid backend, format, and debug breakpoint.");
        return XXWIDGETS_INVALID_ARGUMENT;
    }
    if (emulate && (state->function->item_count > 1 || (state->exports && state->exports->manual_required))) {
        int index = 0;
        if (state->function->item_count > 1) {
            status = xxwidgets_widget_get_value(state->function, &index);
            if (status != XXWIDGETS_OK || index < 0 || (size_t)index >= state->function->item_count) return XXWIDGETS_INVALID_ARGUMENT;
        }
        const char *args = selected->arguments + strspn(selected->arguments, argument_space);
        int manual = !strncmp(args, "--export=", 9);
        if (index) {
            char command[sizeof(selected->arguments)];
            if (manual) {
                args += strcspn(args, argument_space);
                args += strspn(args, argument_space);
            }
            int n = snprintf(command, sizeof(command), "--export=%s%s%s", state->function->items[index], *args ? " " : "", args);
            if (n < 0 || (size_t)n >= sizeof(command)) {
                (void)xxwidgets_widget_focus(state->arguments);
                snprintf(error, error_capacity, "Argument list is too long for the selected export.");
                return XXWIDGETS_INVALID_ARGUMENT;
            }
            strcpy(selected->arguments, command);
        } else if ((!manual && !state->info.elf_initializer) || (manual && !strcspn(args + 9, argument_space))) {
            (void)xxwidgets_widget_focus(manual || state->function->item_count <= 1 ? state->arguments : state->function);
            snprintf(error, error_capacity, "Choose an exported ELF function.");
            return XXWIDGETS_INVALID_ARGUMENT;
        }
    }
    status = xxwidgets_debugger_arguments_parse(selected->program, selected->arguments, &argc, &argv, error, error_capacity);
    if (status == XXWIDGETS_OK && emulate && selected->format == XXWIDGETS_DEBUGGER_FORMAT_OS2_LX)
        status = xxwidgets_debugger_os2_arguments(selected->program, argc, (const char *const *)argv, error, error_capacity);
    int win16 = selected->format == XXWIDGETS_DEBUGGER_FORMAT_WINDOWS_NE;
    if (status == XXWIDGETS_OK && emulate && (win16 || selected->format == XXWIDGETS_DEBUGGER_FORMAT_COM ||
        selected->format == XXWIDGETS_DEBUGGER_FORMAT_MZ || selected->format == XXWIDGETS_DEBUGGER_FORMAT_DOS_EXE))
        status = xxwidgets_debugger_psp_arguments(win16, argc, (const char *const *)argv, error, error_capacity);
    int cpm = selected->format == XXWIDGETS_DEBUGGER_FORMAT_CPM_Z80 || selected->format == XXWIDGETS_DEBUGGER_FORMAT_CPM_8080;
    if (status == XXWIDGETS_OK && emulate && (cpm || selected->format == XXWIDGETS_DEBUGGER_FORMAT_ATARI_PRG)) {
        size_t bytes = xxwidgets_debugger_argument_bytes(argc, (const char *const *)argv);
        if (bytes > 126) {
            snprintf(error, error_capacity, "%s arguments use %zu bytes. The limit is 126 bytes including spaces.", cpm ? "CP/M" : "Atari ST", bytes);
            status = XXWIDGETS_INVALID_ARGUMENT;
        }
    }
    xxwidgets_debugger_arguments_free(argc, argv);
    if (status == XXWIDGETS_OK && emulate && argc > 1 && no_command_line(selected->format, selected_arch)) {
        snprintf(error, error_capacity, "This target has no command line. Clear the Arguments field.");
        status = XXWIDGETS_INVALID_ARGUMENT;
    }
    if (status == XXWIDGETS_INVALID_ARGUMENT || status == XXWIDGETS_BUFFER_TOO_SMALL)
        (void)xxwidgets_widget_focus(state->arguments);
    return status;
}

static xxwidgets_status project_dialog(xxwidgets_widget *owner, xxwidgets_debugger_project_settings *settings,
                                       const xxwidgets_debugger_project_options *options, xxwidgets_debugger_project_exports_fn probe, int *accepted)
{
    static const wchar_t *const breakpoints[] = {L"Program Entry Point", L"None (run immediately)", L"Process creation (loader)"};
    static const wchar_t *const syntax[] = {L"Intel", L"AT&T"};
    int host = xxwidgets_debugger_host_profile();
    const wchar_t *const profiles[] = {host == 1 ? L"Auto (Generic Intel)" : host == 2 ? L"Auto (Generic AMD)" : L"Auto (Generic x86)",
                                      L"Generic Intel", L"Generic AMD", L"Generic x86", L"Intel Skylake", L"AMD Zen 4"};
    static const wchar_t *const backends[] = {L"Native debugger", L"Emulator"};
    static const char *const formats[] = {"auto", "com", "mz", "pe32", "pe64", "elf32", "elf64", "macho32", "macho64", "hunk", "lx", "ne", "dos-exe", "prg", "cpm-z80", "cpm-8080", "cbm-prg", "s19-6800", "s19-6809", "dex", "apk", "cil", "macho-i386", "macho-arm", "macho-x64", "macho-arm64", "macho-arm64e"};
    static const xxwidgets_shortcut shortcuts[] = {{"Escape", DIALOG_CANCEL}, {"Ctrl+O", PROJECT_BROWSE}, {"Ctrl+Shift+O", PROJECT_FOLDER}};
    project_state state = {0};
    xxwidgets_debugger_project_settings selected = {0};
    xxwidgets_status status;
    if (accepted) *accepted = 0;
    if (!accepted || !valid_settings(settings)) return XXWIDGETS_INVALID_ARGUMENT;
    if (options) state.options = *options;
    if (probe) {
        state.probe_exports = probe;
        state.exports = calloc(1, sizeof(*state.exports));
        if (!state.exports) return XXWIDGETS_OUT_OF_MEMORY;
    }
    state.preferred_emulate = settings->emulate == XXWIDGETS_DEBUGGER_ENGINE_KVM ? BACKEND_KVM : settings->emulate;
    if (settings->emulate && !settings->program[0]) state.initial_format = settings->format;
    state.backend_count = 2;
    state.backend_values[0] = 0;
    state.backend_values[1] = 1;
    status = modal_begin(&state.modal, owner, "New Debug Project", project_event, &state);
    if (status != XXWIDGETS_OK) goto done;
#define CONTROL(member, kind, text)                                \
    do {                                                           \
        status = control(&state.modal, &state.member, kind, text); \
        if (status != XXWIDGETS_OK) goto done;                     \
    } while (0)
    CONTROL(program_label, XXWIDGETS_LABEL, "Program path");
    CONTROL(program, XXWIDGETS_EDIT, settings->program);
    CONTROL(browse, XXWIDGETS_BUTTON, "Browse...");
    CONTROL(arguments_label, XXWIDGETS_LABEL, "Arguments");
    CONTROL(arguments, XXWIDGETS_EDIT, settings->arguments);
    CONTROL(directory_label, XXWIDGETS_LABEL, "Working directory (empty: current debugger directory)");
    CONTROL(directory, XXWIDGETS_EDIT, settings->working_directory);
    CONTROL(folder, XXWIDGETS_BUTTON, "Folder...");
    CONTROL(backend_label, XXWIDGETS_LABEL, "Debugger backend");
    CONTROL(backend, XXWIDGETS_COMBOBOX, "");
    CONTROL(format_label, XXWIDGETS_LABEL, "Program format");
    CONTROL(format, XXWIDGETS_COMBOBOX, "");
    CONTROL(breakpoint_label, XXWIDGETS_LABEL, "Initial stop");
    CONTROL(breakpoint, XXWIDGETS_COMBOBOX, "");
    CONTROL(type_label, XXWIDGETS_LABEL, "Default breakpoint type");
    CONTROL(type, XXWIDGETS_COMBOBOX, "");
    CONTROL(cpu_label, XXWIDGETS_LABEL, "Disassembler (x86 CPU)");
    CONTROL(cpu, XXWIDGETS_COMBOBOX, "");
    CONTROL(syntax_label, XXWIDGETS_LABEL, "Assembly syntax (x86)");
    CONTROL(syntax, XXWIDGETS_COMBOBOX, "");
#ifdef __linux__
    CONTROL(capture, XXWIDGETS_CHECKBOX, "Capture program output");
    CONTROL(exitkill, XXWIDGETS_CHECKBOX, "Kill target if tracer exits (PTRACE_O_EXITKILL)");
    CONTROL(auto_pages, XXWIDGETS_CHECKBOX, "Use mprotect for ELF data, heap and stack");
#endif
    CONTROL(function_label, XXWIDGETS_LABEL, "After ELF initialization");
    CONTROL(function, XXWIDGETS_COMBOBOX, "");
    CONTROL(hint, XXWIDGETS_LABEL, "Use quotes around arguments with spaces; no shell expansion.\nEntry Point: stop at entry. None: run immediately.");
    CONTROL(error, XXWIDGETS_LABEL, "");
    CONTROL(start, XXWIDGETS_BUTTON, "Start debugging");
    CONTROL(cancel, XXWIDGETS_BUTTON, "Cancel");
#undef CONTROL
    status = choices(state.breakpoint, breakpoints, 3);

    if (status == XXWIDGETS_OK) status = choices(state.cpu, profiles, 6);
    if (status == XXWIDGETS_OK) status = choices(state.syntax, syntax, 2);

    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state.cpu, settings->cpu_profile);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state.syntax, settings->att_syntax);
#ifdef __linux__
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state.capture, !settings->inherit_stdio);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state.exitkill, !settings->keep_on_exit);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state.auto_pages, settings->auto_pages);
#endif
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state.folder, xxwidgets_file_dialog_available(state.modal.app));
    if (status == XXWIDGETS_OK) status = choices(state.backend, backends, 2);
    if (status == XXWIDGETS_OK) status = xxwidgets_combobox_set_items(state.format, formats, sizeof(formats) / sizeof(formats[0]));
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state.breakpoint, settings->breakpoint);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state.backend, !!settings->emulate);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_value(state.format, settings->emulate ? settings->format : XXWIDGETS_DEBUGGER_FORMAT_AUTO);
    if (status == XXWIDGETS_OK) status = project_apply_mode(&state);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_enabled(state.browse, xxwidgets_file_dialog_available(state.modal.app));
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_tooltip(state.browse, XXW_TR(state.modal.app, "Open program (Ctrl+O)"));
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_tooltip(state.folder, XXW_TR(state.modal.app, "Choose working directory (Ctrl+Shift+O)"));
    if (status == XXWIDGETS_OK) status = xxwidgets_window_set_shortcuts(state.modal.window, shortcuts, sizeof(shortcuts) / sizeof(shortcuts[0]));
    if (status == XXWIDGETS_OK) status = project_layout(&state);
    if (status == XXWIDGETS_OK) {
        int changed;
        status = project_refresh(&state, &changed);
    }
    /* Reopen a saved selection without passing it to the guest or leaving
     * it in Arguments when switching back to initializers only. */
    const char *saved = settings->arguments + strspn(settings->arguments, argument_space);
    if (status == XXWIDGETS_OK && state.function->item_count > 1 && !strncmp(saved, "--export=", 9)) {
        const char *name = saved + 9;
        size_t length = strcspn(name, argument_space);
        for (size_t i = 0; i + 1 < state.function->item_count; ++i) {
            if (strlen(state.function->items[i + 1]) == length && !strncmp(name, state.function->items[i + 1], length)) {
                const char *args = name + length;
                status = xxwidgets_widget_set_value(state.function, (int)i + 1);
                if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(state.arguments, args + strspn(args, argument_space));
                break;
            }
        }
    }
    int row = settings->breakpoint_type;
    if (!project_mode(&state) && row >= 2) row = row == 2 ? 0 : row - 1;
    if (status == XXWIDGETS_OK && row < state.type_count)
        status = xxwidgets_widget_set_value(state.type, row);
    if (status == XXWIDGETS_OK) status = modal_show(&state.modal, settings->program[0] ? state.arguments : state.program, state.start);
    while (status == XXWIDGETS_OK && !state.done && !state.modal.app->quit) {
        status = xxwidgets_app_poll(state.modal.app, 30);
        if (status == XXWIDGETS_OK) status = state.layout_status;
        if (status != XXWIDGETS_OK || state.done || state.modal.app->quit) break;
        int pending = state.pending, changed = 0;
        state.pending = 0;
        if (state.program_dirty) {
            state.program_dirty = 0;
            status = project_refresh(&state, &changed);
            state.fields_dirty = 1;
        }
        if (status == XXWIDGETS_OK && state.backend_dirty) {
            state.backend_dirty = 0;
            status = project_apply_mode(&state);
            state.fields_dirty = 1;
        }
        if (status == XXWIDGETS_OK && state.fields_dirty) {
            state.fields_dirty = 0;
            status = xxwidgets_widget_set_text(state.error, state.program_too_long ?
                XXW_TR(state.modal.app, "A path or argument list is too long.") : "");
        }
        if (status != XXWIDGETS_OK) break;
        if ((pending == PROJECT_BROWSE || pending == PROJECT_FOLDER) && xxwidgets_file_dialog_available(state.modal.app)) {
            char initial[4096], *path = NULL;
            int picked = 0;
            int folder = pending == PROJECT_FOLDER;
            xxwidgets_widget *field = folder ? state.directory : state.program;
            status = xxwidgets_widget_get_text(field, initial, sizeof(initial), NULL);
            if (status == XXWIDGETS_BUFFER_TOO_SMALL) {
                initial[0] = 0;
                status = XXWIDGETS_OK;
            }
            if (status == XXWIDGETS_OK) status = xxwidgets_file_dialog(state.modal.window, folder ? XXWIDGETS_FILE_DIALOG_FOLDER : XXWIDGETS_FILE_DIALOG_OPEN,
                                                                     folder ? "Working directory" : "Open File", initial, &path, &picked);
            if (status == XXWIDGETS_OK && picked) {
                status = xxwidgets_widget_set_text(field, path);
                if (!folder && status == XXWIDGETS_OK) {
                    state.program_dirty = 0;
                    status = project_refresh(&state, &changed);
                }
                state.fields_dirty = 1;
            }
            free(path);
        } else if (pending == PROJECT_ACCEPT) {
            char message[256] = "";
            int checked_change = 0;
            status = project_refresh(&state, &checked_change);
            if (status == XXWIDGETS_OK && (changed || checked_change)) {
                status = xxwidgets_widget_set_text(state.error, XXW_TR(state.modal.app, "Program compatibility changed. Review the settings and press Start again."));
                continue;
            }
            if (status == XXWIDGETS_OK) status = read_settings(&state, &selected, message, sizeof(message));
            if (status == XXWIDGETS_INVALID_ARGUMENT || status == XXWIDGETS_BUFFER_TOO_SMALL)
                status = xxwidgets_widget_set_text(state.error, XXW_TR(state.modal.app, message[0] ? message : "Check the project settings."));
            else if (status == XXWIDGETS_OK) state.accepted = state.done = 1;
        }
    }
    if (state.modal.app->quit) state.accepted = 0;
done:
    free(state.exports);
    status = modal_finish(&state.modal, status);
    if (status == XXWIDGETS_OK && state.accepted) {
        *settings = selected;
        *accepted = 1;
    }
    return status;
}

xxwidgets_status xxwidgets_debugger_project_dialog_ex(xxwidgets_widget *owner, xxwidgets_debugger_project_settings *settings,
                                                      const xxwidgets_debugger_project_options *options, int *accepted)
{
    return project_dialog(owner, settings, options, NULL, accepted);
}

xxwidgets_status xxwidgets_debugger_project_dialog_exports(xxwidgets_widget *owner, xxwidgets_debugger_project_settings *settings,
                                                          xxwidgets_debugger_project_exports_fn probe, int *accepted)
{
    return project_dialog(owner, settings, NULL, probe, accepted);
}

xxwidgets_status xxwidgets_debugger_project_dialog(xxwidgets_widget *owner, xxwidgets_debugger_project_settings *settings, int *accepted)
{
    return xxwidgets_debugger_project_dialog_ex(owner, settings, NULL, accepted);
}

typedef struct attach_state {
    modal_context modal;
    xxwidgets_widget *processes, *pid_label, *pid, *refresh, *path, *error, *attach, *cancel;
    int done, pending, accepted;
    xxwidgets_status layout_status;
} attach_state;

enum {
    ATTACH_ACCEPT = 10,
    ATTACH_REFRESH,
    ATTACH_SELECT,
    ATTACH_ACTIVATE
};

static xxwidgets_status attach_layout(attach_state *state)
{
    if (!state->cancel) return XXWIDGETS_OK;
    xxwidgets_rect bounds;
    xxwidgets_status status = xxwidgets_widget_get_rect(state->modal.window, &bounds);
    if (status != XXWIDGETS_OK) return status;
    int w = bounds.width, h = bounds.height;
#define PLACE(member, x, y, width, height)                  \
    do {                                                    \
        status = place(state->member, x, y, width, height); \
        if (status != XXWIDGETS_OK) return status;          \
    } while (0)
    PLACE(processes, 2, 1, w - 4, h - 10);
    PLACE(pid_label, 2, h - 8, 6, 1);
    PLACE(pid, 8, h - 8, w - 28, 1);
    PLACE(refresh, w - 18, h - 8, 16, 1);
    PLACE(path, 2, h - 6, w - 4, 2);
    PLACE(error, 2, h - 4, w - 4, 1);
    PLACE(attach, w - 28, h - 2, 12, 1);
    PLACE(cancel, w - 14, h - 2, 12, 1);
#undef PLACE
    return XXWIDGETS_OK;
}

static void attach_event(xxwidgets_app *app, const xxwidgets_event *event, void *user)
{
    attach_state *state = user;
    (void)app;
    if (event->widget == state->modal.window && event->type == XXWIDGETS_EVENT_CLOSE) state->done = 1;
    else if (event->widget == state->modal.window && event->type == XXWIDGETS_EVENT_RESIZE) state->layout_status = attach_layout(state);
    else if (event->type == XXWIDGETS_EVENT_SHORTCUT) {
        if (event->value == DIALOG_CANCEL) state->done = 1;
        else state->pending = event->value;
    } else if (event->type == XXWIDGETS_EVENT_CLICK) {
        if (event->widget == state->cancel) state->done = 1;
        else if (event->widget == state->attach) state->pending = ATTACH_ACCEPT;
        else if (event->widget == state->refresh) state->pending = ATTACH_REFRESH;
    } else if (event->widget == state->processes) {
        if (event->type == XXWIDGETS_EVENT_SELECT) state->pending = ATTACH_SELECT;
        else if (event->type == XXWIDGETS_EVENT_ACTIVATE) state->pending = ATTACH_ACTIVATE;
    }
}

static xxwidgets_status attach_selection(attach_state *state)
{
    xxwidgets_process_info process;
    size_t index;
    xxwidgets_status status = xxwidget_systemprocessesviewer_get_selection(state->processes, &index, &process);
    if (status != XXWIDGETS_OK || index == SIZE_MAX) return status;
    char text[32];
    snprintf(text, sizeof(text), "%" PRIu64, process.pid);
    status = xxwidgets_widget_set_text(state->pid, text);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(state->path, process.path && *process.path ? process.path : process.name);
    if (status == XXWIDGETS_OK) status = xxwidgets_widget_set_text(state->error, "");
    return status;
}

static int decimal_pid(const char *text, uint64_t *pid)
{
    uint64_t value = 0;
    if (!*text) return 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return 0;
        unsigned digit = (unsigned)(*text - '0');
        if (value > (UINT64_MAX - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    if (!value) return 0;
    *pid = value;
    return 1;
}

/* The process viewer normally selects its first row after population. Keep
 * its highlight consistent with the explicit PID instead of suggesting an
 * unrelated process when no selection has been made yet. */
static xxwidgets_status attach_match_pid(attach_state *state)
{
    char text[128];
    uint64_t pid = 0;
    int selected = -1;
    xxwidgets_process_info process = {0};
    xxwidgets_status status = xxwidgets_widget_get_text(state->pid, text, sizeof(text), NULL);
    if (status != XXWIDGETS_OK && status != XXWIDGETS_BUFFER_TOO_SMALL) return status;
    if (status == XXWIDGETS_OK && decimal_pid(text, &pid)) {
        size_t count = xxwidget_systemprocessesviewer_count(state->processes);
        for (size_t i = 0; i < count; ++i) {
            status = xxwidget_systemprocessesviewer_get_process(state->processes, i, &process);
            if (status != XXWIDGETS_OK) return status;
            if (process.pid == pid) {
                selected = (int)i;
                break;
            }
        }
    }
    status = xxwidgets_widget_set_value(state->processes, selected);
    if (status == XXWIDGETS_OK)
        status = xxwidgets_widget_set_text(state->path, selected < 0                    ? "Select a running process or enter its PID."
                                                        : process.path && *process.path ? process.path
                                                                                        : process.name);
    return status;
}

xxwidgets_status xxwidgets_debugger_attach_dialog(xxwidgets_widget *owner, uint64_t *pid, int *accepted)
{
    static const xxwidgets_shortcut shortcuts[] = {{"Escape", DIALOG_CANCEL}, {"F5", ATTACH_REFRESH}};
    attach_state state = {0};
    xxwidgets_status status;
    uint64_t selected = 0;
    char text[128] = "";
    if (accepted) *accepted = 0;
    if (!accepted || !pid) return XXWIDGETS_INVALID_ARGUMENT;
    if (*pid) snprintf(text, sizeof(text), "%" PRIu64, *pid);
    status = modal_begin(&state.modal, owner, "Attach to Process", attach_event, &state);
    if (status != XXWIDGETS_OK) goto done;
#define CONTROL(member, kind, value)                                \
    do {                                                            \
        status = control(&state.modal, &state.member, kind, value); \
        if (status != XXWIDGETS_OK) goto done;                      \
    } while (0)
    CONTROL(processes, XXWIDGET_SYSTEMPROCESSESVIEWER, "Running processes");
    CONTROL(pid_label, XXWIDGETS_LABEL, "PID");
    CONTROL(pid, XXWIDGETS_EDIT, text);
    CONTROL(refresh, XXWIDGETS_BUTTON, "Refresh / F5");
    CONTROL(path, XXWIDGETS_LABEL, "Select a running process or enter its PID.");
    CONTROL(error, XXWIDGETS_LABEL, "");
    CONTROL(attach, XXWIDGETS_BUTTON, "Attach");
    CONTROL(cancel, XXWIDGETS_BUTTON, "Cancel");
#undef CONTROL
    status = xxwidgets_window_set_shortcuts(state.modal.window, shortcuts, sizeof(shortcuts) / sizeof(shortcuts[0]));
    if (status == XXWIDGETS_OK) status = attach_layout(&state);
    if (status == XXWIDGETS_OK) {
        xxwidgets_status refresh = xxwidget_systemprocessesviewer_refresh(state.processes);
        if (refresh != XXWIDGETS_OK) status = xxwidgets_widget_set_text(state.error, "Cannot list processes. Enter a PID manually, or try Refresh.");
        else status = attach_match_pid(&state);
    }
    if (status == XXWIDGETS_OK) status = modal_show(&state.modal, *pid ? state.pid : state.processes, state.attach);
    while (status == XXWIDGETS_OK && !state.done && !state.modal.app->quit) {
        status = xxwidgets_app_poll(state.modal.app, 30);
        if (status == XXWIDGETS_OK) status = state.layout_status;
        if (status != XXWIDGETS_OK || state.done || state.modal.app->quit) break;
        int pending = state.pending;
        state.pending = 0;
        if (pending == ATTACH_REFRESH) {
            xxwidgets_status refresh = xxwidget_systemprocessesviewer_refresh(state.processes);
            status = xxwidgets_widget_set_text(state.error, refresh == XXWIDGETS_OK ? "Process list refreshed." : "Cannot refresh processes. Enter a PID manually.");
            if (status == XXWIDGETS_OK && refresh == XXWIDGETS_OK) status = attach_match_pid(&state);
        } else if (pending == ATTACH_SELECT || pending == ATTACH_ACTIVATE) {
            status = attach_selection(&state);
            if (status == XXWIDGETS_OK && pending == ATTACH_ACTIVATE) pending = ATTACH_ACCEPT;
        }
        if (status == XXWIDGETS_OK && pending == ATTACH_ACCEPT) {
            status = xxwidgets_widget_get_text(state.pid, text, sizeof(text), NULL);
            if (status == XXWIDGETS_BUFFER_TOO_SMALL || (status == XXWIDGETS_OK && !decimal_pid(text, &selected)))
                status = xxwidgets_widget_set_text(state.error, "Select a process or enter a positive decimal PID.");
            else if (status == XXWIDGETS_OK) state.accepted = state.done = 1;
        }
    }
    if (state.modal.app->quit) state.accepted = 0;
done:
    status = modal_finish(&state.modal, status);
    if (status == XXWIDGETS_OK && state.accepted) {
        *pid = selected;
        *accepted = 1;
    }
    return status;
}
