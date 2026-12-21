/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT
 */
#include "xxwidgets_debugger_arch_internal.h"

#include <stdio.h>

xxwidgets_status xxwidgets_debugger_format_arm32(const xxwidgets_debugger_arm32_state *state, xxwidgets_debugger_register_rows *rows)
{
    static const char *const aliases[] = {"SP", "LR", "PC"};
    xxwidgets_status status;
    unsigned i;
    char name[12];

    if (!state || !rows) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < 13u; ++i) {
        snprintf(name, sizeof(name), "R%u", i);
        status = xxwidgets_debugger_add_scalar(rows, name, state->r[i], 8u);
        if (status != XXWIDGETS_OK) return status;
    }
    for (i = 0; i < 3u; ++i) {
        status = xxwidgets_debugger_add_scalar(rows, aliases[i], state->r[13u + i], 8u);
        if (status != XXWIDGETS_OK) return status;
    }
    static const xxwidgets_debugger_field fields[] = {
        {"N", 31, 1}, {"Z", 30, 1}, {"C", 29, 1}, {"V", 28, 1},
        {"Q", 27, 1}, {"GE", 16, 15}, {"E", 9, 1}, {"A", 8, 1}, {"I", 7, 1}, {"F", 6, 1}, {"T", 5, 1}, {"M", 0, 31}
    };
    status = xxwidgets_debugger_add_scalar(rows, "CPSR", state->cpsr, 8u);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_fields(rows, state->cpsr, fields, sizeof(fields) / sizeof(fields[0]));
    if (status != XXWIDGETS_OK || !state->has_vfp) return status;

    status = xxwidgets_debugger_add_scalar(rows, "FPSCR", state->fpscr, 8u);
    if (status != XXWIDGETS_OK) return status;
    for (i = 0; i < 32u; ++i) {
        snprintf(name, sizeof(name), "D%u", i);
        status = xxwidgets_debugger_add_scalar(rows, name, state->d[i], 16u);
        if (status != XXWIDGETS_OK) return status;
    }
    return XXWIDGETS_OK;
}
