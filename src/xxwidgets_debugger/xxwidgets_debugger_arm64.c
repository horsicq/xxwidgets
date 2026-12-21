/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT
 */
#include "xxwidgets_debugger_arch_internal.h"

#include <stdio.h>

xxwidgets_status xxwidgets_debugger_format_arm64(const xxwidgets_debugger_arm64_state *state, xxwidgets_debugger_register_rows *rows)
{
    xxwidgets_status status;
    unsigned i;
    char name[12];

    if (!state || !rows) return XXWIDGETS_INVALID_ARGUMENT;
    /* Preserve all pointer bits, including ARM64e authentication bits. */
    for (i = 0; i < 31u; ++i) {
        snprintf(name, sizeof(name), "X%u", i);
        status = xxwidgets_debugger_add_scalar(rows, name, state->x[i], 16u);
        if (status != XXWIDGETS_OK) return status;
    }
    status = xxwidgets_debugger_add_scalar(rows, "SP", state->sp, 16u);
    if (status != XXWIDGETS_OK) return status;
    status = xxwidgets_debugger_add_scalar(rows, "PC", state->pc, 16u);
    if (status != XXWIDGETS_OK) return status;
    static const xxwidgets_debugger_field fields[] = {
        {"N", 31, 1}, {"Z", 30, 1}, {"C", 29, 1}, {"V", 28, 1},
        {"D", 9, 1}, {"A", 8, 1}, {"I", 7, 1}, {"F", 6, 1}, {"EL", 2, 3}, {"SPSel", 0, 1}
    };
    status = xxwidgets_debugger_add_scalar(rows, "CPSR", state->cpsr, 8u);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_fields(rows, state->cpsr, fields, sizeof(fields) / sizeof(fields[0]));
    if (status != XXWIDGETS_OK || !state->has_simd) return status;

    status = xxwidgets_debugger_add_scalar(rows, "FPSR", state->fpsr, 8u);
    if (status != XXWIDGETS_OK) return status;
    status = xxwidgets_debugger_add_scalar(rows, "FPCR", state->fpcr, 8u);
    if (status != XXWIDGETS_OK) return status;
    for (i = 0; i < 32u; ++i) {
        snprintf(name, sizeof(name), "V%u", i);
        status = xxwidgets_debugger_add_bytes(rows, name, state->v[i], 16);
        if (status != XXWIDGETS_OK) return status;
    }
    return XXWIDGETS_OK;
}
