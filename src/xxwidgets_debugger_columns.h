/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_DEBUGGER_COLUMNS_H
#define XXWIDGETS_DEBUGGER_COLUMNS_H
#include "xxwidgets/xxwidgets_stack.h"
#include "xxwidgets/xxwidgets_debugger_arch.h"
typedef struct xxwidgets_stack_origins {
    uint64_t sp, frame;
} xxwidgets_stack_origins;

void xxwidgets_stack_offset(char *out, size_t capacity, const char *name, uint64_t address, uint64_t origin);

typedef struct debugger_descriptor {
    size_t record_size, string_count, offsets[3], flags_offset, columns;
    unsigned flag_mask;
    const char *titles[6];
    size_t widths[6], maximums[6];
} debugger_descriptor;

xxwidgets_status xxwidgets_debugger_set_profile_rows(xxwidgets_widget *widget, xxwidgets_kind kind, const void *rows, size_t count,
                                                     const char *const *comments, const xxwidgets_debugger_view_profile *profile, int big_endian,
                                                     const xxwidgets_stack_origins *origins);
extern const debugger_descriptor xxwidgets_registers_columns;
extern const debugger_descriptor xxwidgets_stack_columns;
const char *xxwidgets_registers_cell(const xxwidgets_debugger_register *, size_t);
const char *xxwidgets_stack_cell(const xxwidgets_debugger_stack_entry *, size_t, char buffer[64]);
#endif
