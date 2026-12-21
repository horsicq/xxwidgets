/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_debugger_arch_internal.h"

xxwidgets_status xxwidgets_debugger_format_m68k(const xxwidgets_debugger_m68k_state *state, xxwidgets_debugger_register_rows *rows)
{
    static const char *const flags[] = {"T", "S", "IPL", "X", "N", "Z", "V", "C"};
    static const unsigned shifts[] = {15, 13, 8, 4, 3, 2, 1, 0};
    xxwidgets_status status;
    size_t i;
    char name[3] = {'D', '0', 0};
    for (i = 0; i < 8u; ++i) {
        name[1] = (char)('0' + i);
        status = xxwidgets_debugger_add_scalar(rows, name, state->d[i], 8u);
        if (status != XXWIDGETS_OK) return status;
    }
    name[0] = 'A';
    for (i = 0; i < 8u; ++i) {
        name[1] = (char)('0' + i);
        status = xxwidgets_debugger_add_scalar(rows, name, state->a[i], 8u);
        if (status != XXWIDGETS_OK) return status;
    }
    status = xxwidgets_debugger_add_scalar(rows, "PC", state->pc, 8u);
    if (status != XXWIDGETS_OK) return status;
    status = xxwidgets_debugger_add_scalar(rows, "SR", state->sr, 4u);
    if (status != XXWIDGETS_OK) return status;
    for (i = 0; i < sizeof(shifts) / sizeof(shifts[0]); ++i) {
        status = xxwidgets_debugger_add_scalar(rows, flags[i], (state->sr >> shifts[i]) & (i == 2u ? 7u : 1u), 1u);
        if (status != XXWIDGETS_OK) return status;
    }
    status = xxwidgets_debugger_add_scalar(rows, "USP", state->usp, 8u);
    if (status != XXWIDGETS_OK) return status;
    return xxwidgets_debugger_add_scalar(rows, "SSP", state->ssp, 8u);
}
