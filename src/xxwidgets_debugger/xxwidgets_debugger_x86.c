/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_debugger_arch_internal.h"

#include <stdio.h>
#include <string.h>

static const char *const gpr_names[16][4] = {
        {"AL", "AX", "EAX", "RAX"},      {"CL", "CX", "ECX", "RCX"},      {"DL", "DX", "EDX", "RDX"},      {"BL", "BX", "EBX", "RBX"},
        {"SPL", "SP", "ESP", "RSP"},     {"BPL", "BP", "EBP", "RBP"},     {"SIL", "SI", "ESI", "RSI"},     {"DIL", "DI", "EDI", "RDI"},
        {"R8B", "R8W", "R8D", "R8"},     {"R9B", "R9W", "R9D", "R9"},     {"R10B", "R10W", "R10D", "R10"}, {"R11B", "R11W", "R11D", "R11"},
        {"R12B", "R12W", "R12D", "R12"}, {"R13B", "R13W", "R13D", "R13"}, {"R14B", "R14W", "R14D", "R14"}, {"R15B", "R15W", "R15D", "R15"}};
static const char *const high[] = {"AH", "CH", "DH", "BH"};

const char *xxwidgets_debugger_x86_alias(unsigned index, unsigned bits, unsigned shift)
{
    if (index >= 16) return NULL;
    if (shift) return shift == 8 && bits == 8 && index < 4 ? high[index] : NULL;
    for (unsigned i = 0; i < 4; ++i)
        if ((8u << i) == bits) return gpr_names[index][i];
    return NULL;
}

static unsigned gpr_column(unsigned bits)
{
    return bits == 16 ? 1 : bits == 32 ? 2 : 3;
}

int xxwidgets_debugger_x86_gpr(const char *name, xxwidgets_debugger_gpr *out)
{
    unsigned column = gpr_column(out->parent_bits);
    for (unsigned i = 0; i < (column == 3 ? 16u : 8u); ++i) {
        /* SPL/BPL/SIL/DIL and R8..R15 require 64-bit mode. */
        for (unsigned j = i < 4 || column == 3 ? 0 : 1; j <= column; ++j) {
            unsigned shift = j == 0 && i < 4 && !strcmp(name, high[i]) ? 8 : 0;
            if (!shift && strcmp(name, gpr_names[i][j])) continue;
            strcpy(out->row_name, gpr_names[i][column]);
            out->index = i;
            out->bits = 8u << j;
            out->shift = shift;
            out->zero_extend = column == 3 && j == 2;
            return 1;
        }
    }
    return 0;
}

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
    const xxwidgets_debugger_x86_state *state = &cpu->regs.x86;
    unsigned digits = (unsigned)xxwidgets_debugger_arch_word_size(cpu->arch) * 2;
    unsigned column = gpr_column(digits * 4);
    unsigned count = digits == 16 ? 16 : 8;
    static const char *const segments[] = {"ES", "CS", "SS", "DS", "FS", "GS"};
    static const char *const bases[] = {"ES.base", "CS.base", "SS.base", "DS.base", "FS.base", "GS.base"};
    static const char *const debug_names[] = {"DR0", "DR1", "DR2", "DR3", "DR6", "DR7"};
    static const unsigned debug_indices[] = {0u, 1u, 2u, 3u, 6u, 7u};
    xxwidgets_status status;
    size_t i;

    for (i = 0; i < count; ++i) {
        status = xxwidgets_debugger_add_scalar(rows, gpr_names[i][column], state->gpr[i], digits);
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
    status = xxwidgets_debugger_add_fields(rows, state->flags, cpu->arch);
    if (status == XXWIDGETS_OK && state->has_fxsave) status = format_fp(state->fxsave, count, rows);
    return status;
}
