/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_DEBUGGER_ARCH_INTERNAL_H
#define XXWIDGETS_DEBUGGER_ARCH_INTERNAL_H

#include "xxwidgets/xxwidgets_debugger_arch.h"

int xxwidgets_debugger_retro_detail(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row, char text[32]);

/* Append a row with flags zero. Scalars use the low digits * 4 bits, with
 * 1..16 uppercase hexadecimal digits. Vectors contain little-endian bytes. */
xxwidgets_status xxwidgets_debugger_add_scalar(xxwidgets_debugger_register_rows *rows, const char *name, uint64_t value, unsigned digits);
xxwidgets_status xxwidgets_debugger_add_bytes(xxwidgets_debugger_register_rows *rows, const char *name, const uint8_t *value, unsigned size);
xxwidgets_status xxwidgets_debugger_add_empty(xxwidgets_debugger_register_rows *rows, const char *name);
typedef struct xxwidgets_debugger_field {
    const char *name;
    unsigned shift, mask;
} xxwidgets_debugger_field;
xxwidgets_status xxwidgets_debugger_add_fields(xxwidgets_debugger_register_rows *rows, uint64_t value,
                                              xxwidgets_debugger_arch arch);
const char *xxwidgets_debugger_x86_alias(unsigned index, unsigned bits, unsigned shift);
int xxwidgets_debugger_x86_gpr(const char *name, xxwidgets_debugger_gpr *out);
xxwidgets_status xxwidgets_debugger_format_x86(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows);
xxwidgets_status xxwidgets_debugger_format_m68k(const xxwidgets_debugger_m68k_state *state, xxwidgets_debugger_register_rows *rows);
xxwidgets_status xxwidgets_debugger_format_arm32(const xxwidgets_debugger_arm32_state *state, xxwidgets_debugger_register_rows *rows);
xxwidgets_status xxwidgets_debugger_format_arm64(const xxwidgets_debugger_arm64_state *state, xxwidgets_debugger_register_rows *rows);

#endif
