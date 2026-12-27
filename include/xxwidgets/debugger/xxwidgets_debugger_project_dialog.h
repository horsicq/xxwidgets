/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_DEBUGGER_PROJECT_DIALOG_H
#define XXWIDGETS_DEBUGGER_PROJECT_DIALOG_H

#include "xxwidgets/xxwidgets.h"
#include "xxwidgets/xxwidgets_debugger_arch.h"
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xxwidgets_debugger_initial_breakpoint {
    XXWIDGETS_DEBUGGER_BREAK_ENTRY_POINT = 0,
    XXWIDGETS_DEBUGGER_BREAK_NONE,
    XXWIDGETS_DEBUGGER_BREAK_PROCESS_CREATION
} xxwidgets_debugger_initial_breakpoint;

typedef enum xxwidgets_debugger_project_format {
    XXWIDGETS_DEBUGGER_FORMAT_AUTO = 0,
    XXWIDGETS_DEBUGGER_FORMAT_COM,
    XXWIDGETS_DEBUGGER_FORMAT_MZ,
    XXWIDGETS_DEBUGGER_FORMAT_PE32,
    XXWIDGETS_DEBUGGER_FORMAT_PE64,
    XXWIDGETS_DEBUGGER_FORMAT_ELF32,
    XXWIDGETS_DEBUGGER_FORMAT_ELF64,
    XXWIDGETS_DEBUGGER_FORMAT_MACHO32,
    XXWIDGETS_DEBUGGER_FORMAT_MACHO64,
    XXWIDGETS_DEBUGGER_FORMAT_AMIGA_HUNK,
    XXWIDGETS_DEBUGGER_FORMAT_OS2_LX,
    XXWIDGETS_DEBUGGER_FORMAT_WINDOWS_NE,
    XXWIDGETS_DEBUGGER_FORMAT_DOS_EXE,
    XXWIDGETS_DEBUGGER_FORMAT_ATARI_PRG,
    XXWIDGETS_DEBUGGER_FORMAT_CPM_Z80,
    XXWIDGETS_DEBUGGER_FORMAT_CPM_8080,
    XXWIDGETS_DEBUGGER_FORMAT_CBM_PRG,
    XXWIDGETS_DEBUGGER_FORMAT_S19_6800,
    XXWIDGETS_DEBUGGER_FORMAT_S19_6809,
    XXWIDGETS_DEBUGGER_FORMAT_DEX,
    XXWIDGETS_DEBUGGER_FORMAT_APK,
    XXWIDGETS_DEBUGGER_FORMAT_CIL,
    XXWIDGETS_DEBUGGER_FORMAT_MACHO_I386,
    XXWIDGETS_DEBUGGER_FORMAT_MACHO_ARM,
    XXWIDGETS_DEBUGGER_FORMAT_MACHO_X64,
    XXWIDGETS_DEBUGGER_FORMAT_MACHO_ARM64,
    XXWIDGETS_DEBUGGER_FORMAT_MACHO_ARM64E,
    XXWIDGETS_DEBUGGER_FORMAT_LAST = XXWIDGETS_DEBUGGER_FORMAT_MACHO_ARM64E
} xxwidgets_debugger_project_format;

/* Third guest engine, distinct from the emulator and never a launch default. */
#define XXWIDGETS_DEBUGGER_ENGINE_KVM 2

typedef struct xxwidgets_debugger_project_settings {
    char program[4096];
    char arguments[8192];
    char working_directory[4096];
    xxwidgets_debugger_initial_breakpoint breakpoint;
    int emulate; /* 0: native debugger; 1: emulator; 2: KVM test guest. */
    xxwidgets_debugger_project_format format;
    int breakpoint_type; /* Software, hardware, hidden */
    int cpu_profile; /* Auto, Intel, AMD, generic, Skylake, Zen 4 */
    int att_syntax;
    int keep_on_exit, inherit_stdio, auto_pages; /* Native Linux only */
} xxwidgets_debugger_project_settings;

#define XXWIDGETS_DEBUGGER_PROJECT_NATIVE 1u
#define XXWIDGETS_DEBUGGER_PROJECT_EMULATOR 2u
#define XXWIDGETS_DEBUGGER_PROJECT_KVM 256u
/* Explicit alternate interpretation of a .prg with Atari magic 60 1A.
 * A standalone bit does not enable automatic launch of a damaged Atari file. */
#define XXWIDGETS_DEBUGGER_PROJECT_CBM_ALTERNATE 4u
/* Additional validated universal slices, in MACHO_I386 .. MACHO_ARM64E order. */
#define XXWIDGETS_DEBUGGER_PROJECT_MACHO_FIRST 8u
#define XXWIDGETS_DEBUGGER_PROJECT_MACHO_MASK (31u * XXWIDGETS_DEBUGGER_PROJECT_MACHO_FIRST)

typedef struct xxwidgets_debugger_project_info {
    unsigned backends;                        /* Bitwise OR of the available PROJECT_* backends. */
    xxwidgets_debugger_project_format format; /* Detected emulator format. */
    wchar_t native_label[64];
    wchar_t emulator_label[64];
    char target[160];
    char message[192];
    xxwidgets_debugger_arch arch; /* Header hint only. Live views use the stopped CPU snapshot. */
    int dos_exe_available; /* Independent real-mode entry, even when backends == 0. */
    int cpm_available; /* Offer both CP/M CPUs. Prefer DOS when available. */
    /* Optional standalone ELF entry choices. Only simple ASCII names
     * are offered here. Longer names can be supplied in Arguments. */
    int elf_initializer;
    unsigned elf_function_count;
    char elf_functions[16][96];
} xxwidgets_debugger_project_info;

/* Called outside input callbacks on initial display, after path changes, and
 * before acceptance. Do not launch targets or show another modal dialog here.
 * Return OK with backends == 0 and an explanatory message for missing files
 * or unsupported targets. All strings must be terminated; target/message are
 * UTF-8. A known format fixes the emulator format; AUTO allows manual choice.
 * This is a compatibility probe, not a guarantee that launching will succeed. */
typedef xxwidgets_status (*xxwidgets_debugger_project_probe_fn)(const char *program, xxwidgets_debugger_project_info *info, void *user_data);

typedef struct xxwidgets_debugger_project_options {
    xxwidgets_debugger_project_probe_fn probe;
    void *user_data;
} xxwidgets_debugger_project_options;

/* Zero initialization selects native debugging, auto format, and a breakpoint
 * at the program entry point. Strings are UTF-8 and must be NUL-terminated.
 * Arguments remain text: the caller parses them into argv without a shell.
 * On Start, validated settings replace the caller's object and accepted is 1.
 * Cancellation/close leaves settings unchanged and reports accepted == 0.
 * Call on the UI thread outside an input callback, as other modal APIs do. */
XXWIDGETS_API int xxwidgets_debugger_host_profile(void);
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_project_dialog(xxwidgets_widget *owner, xxwidgets_debugger_project_settings *settings, int *accepted);

/* Optional file-aware chooser. The callback supplies available backend labels
 * and target details; xxwidgets itself has no required debugger dependency.
 * A still-available backend selection is preserved when the path changes.
 * No available backend disables Start. If rechecking on Start changes the
 * selected backend or format, the user must accept the updated settings again.
 * NULL options/probe has the same behavior as project_dialog(). */
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_project_dialog_ex(xxwidgets_widget *owner, xxwidgets_debugger_project_settings *settings,
                                                                    const xxwidgets_debugger_project_options *options, int *accepted);

/* A UTF-8 name that can be shown and passed as one unquoted --export argument. */
XXWIDGETS_API int xxwidgets_debugger_project_export_name_valid(const char *name);

/* Extended probe for the project dialog. The dialog owns this scratch
 * space and resets count and manual_required before each probe. Supply UTF-8 names
 * here instead of the short preview in project_info. */
typedef struct xxwidgets_debugger_project_exports {
    size_t count;
    int manual_required; /* No initializer or listed function, use --export=NAME. */
    char names[512][256];
} xxwidgets_debugger_project_exports;

typedef xxwidgets_status (*xxwidgets_debugger_project_exports_fn)(const char *program, xxwidgets_debugger_project_info *info,
                                                                 xxwidgets_debugger_project_exports *exports);
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_project_dialog_exports(xxwidgets_widget *owner, xxwidgets_debugger_project_settings *settings,
                                                                        xxwidgets_debugger_project_exports_fn probe, int *accepted);

/* Displays running processes plus an editable decimal PID. Refresh never
 * attaches to, suspends, or modifies any process. Only accepting changes pid.
 * The caller performs the attachment after this dialog returns. */
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_attach_dialog(xxwidgets_widget *owner, uint64_t *pid, int *accepted);

#ifdef __cplusplus
}
#endif
#endif
