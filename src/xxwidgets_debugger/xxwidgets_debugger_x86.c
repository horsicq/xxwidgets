/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_debugger_arch_internal.h"

#include <stdio.h>

static xxwidgets_status format_fp(const uint8_t fx[512], unsigned xmm_count, xxwidgets_debugger_register_rows *rows)
{
    char name[12];
    xxwidgets_status status = xxwidgets_debugger_add_bytes(rows, "FCW", fx, 2);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_bytes(rows, "FSW", fx + 2, 2);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "FTW", fx[4], 2);
    if (status != XXWIDGETS_OK) return status;
    /* FXSAVE slots are logical ST(i), but the abridged tag bits are physical. */
    unsigned top = (fx[3] >> 3) & 7u;
    for (unsigned i = 0; i < 8; ++i) {
        snprintf(name, sizeof(name), "ST%u", i);
        if (fx[4] & (1u << ((top + i) & 7u)))
            status = xxwidgets_debugger_add_bytes(rows, name, fx + 32 + 16 * i, 10);
        else status = xxwidgets_debugger_add_empty(rows, name);
        if (status != XXWIDGETS_OK) return status;
    }
    status = xxwidgets_debugger_add_bytes(rows, "MXCSR", fx + 24, 4);
    if (status != XXWIDGETS_OK) return status;
    for (unsigned i = 0; i < xmm_count; ++i) {
        snprintf(name, sizeof(name), "XMM%u", i);
        status = xxwidgets_debugger_add_bytes(rows, name, fx + 160 + 16 * i, 16);
        if (status != XXWIDGETS_OK) return status;
    }
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_format_x86(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    static const char *const names16[] = {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
    static const char *const names32[] = {"EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"};
    static const char *const names64[] = {"RAX", "RCX", "RDX", "RBX", "RSP", "RBP", "RSI", "RDI", "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15"};
    static const xxwidgets_debugger_field flags[] = {
        {"CF", 0, 1}, {"PF", 2, 1}, {"AF", 4, 1}, {"ZF", 6, 1}, {"SF", 7, 1}, {"TF", 8, 1},
        {"IF", 9, 1}, {"DF", 10, 1}, {"OF", 11, 1}, {"IOPL", 12, 3}, {"NT", 14, 1}
    };
    static const xxwidgets_debugger_field extended[] = {
        {"RF", 16, 1}, {"VM", 17, 1}, {"AC", 18, 1}, {"VIF", 19, 1}, {"VIP", 20, 1}, {"ID", 21, 1}
    };
    const xxwidgets_debugger_x86_state *state = &cpu->regs.x86;
    unsigned digits = (unsigned)xxwidgets_debugger_arch_word_size(cpu->arch) * 2;
    const char *const *names = digits == 4 ? names16 : digits == 8 ? names32 : names64;
    unsigned count = digits == 16 ? 16 : 8;
    static const char *const segments[] = {"ES", "CS", "SS", "DS", "FS", "GS"};
    static const char *const bases[] = {"ES.base", "CS.base", "SS.base", "DS.base", "FS.base", "GS.base"};
    static const char *const debug_names[] = {"DR0", "DR1", "DR2", "DR3", "DR6", "DR7"};
    static const unsigned debug_indices[] = {0u, 1u, 2u, 3u, 6u, 7u};
    xxwidgets_status status;
    size_t i;

    for (i = 0; i < count; ++i) {
        status = xxwidgets_debugger_add_scalar(rows, names[i], state->gpr[i], digits);
        if (status != XXWIDGETS_OK) return status;
    }
    status = xxwidgets_debugger_add_scalar(rows, digits == 4 ? "IP" : digits == 8 ? "EIP" : "RIP", state->ip, digits);
    if (status != XXWIDGETS_OK) return status;
    status = xxwidgets_debugger_add_scalar(rows, "PC", state->pc, 16u);
    if (status != XXWIDGETS_OK) return status;
    status = xxwidgets_debugger_add_scalar(rows, digits == 4 ? "FLAGS" : digits == 8 ? "EFLAGS" : "RFLAGS", state->flags, digits);
    if (status != XXWIDGETS_OK) return status;
    for (i = 0; i < 6u; ++i) {
        status = xxwidgets_debugger_add_scalar(rows, segments[i], state->seg[i], 4u);
        if (status != XXWIDGETS_OK) return status;
        status = xxwidgets_debugger_add_scalar(rows, bases[i], state->seg_base[i], 16u);
        if (status != XXWIDGETS_OK) return status;
    }
    for (i = 0; !(state->unavailable & XXWIDGETS_DEBUGGER_X86_NO_DEBUG_REGISTERS) && i < 6u; ++i) {
        status = xxwidgets_debugger_add_scalar(rows, debug_names[i], state->dr[debug_indices[i]], 16u);
        if (status != XXWIDGETS_OK) return status;
    }
    status = xxwidgets_debugger_add_fields(rows, state->flags, flags, sizeof(flags) / sizeof(flags[0]));
    if (status == XXWIDGETS_OK && digits > 4)
        status = xxwidgets_debugger_add_fields(rows, state->flags, extended, sizeof(extended) / sizeof(extended[0]));
    if (status == XXWIDGETS_OK && state->has_fxsave) status = format_fp(state->fxsave, count, rows);
    return status;
}
