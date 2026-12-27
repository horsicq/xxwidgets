/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_debugger_arch_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static const char hex_digits[] = "0123456789ABCDEF";

static xxwidgets_status begin_row(xxwidgets_debugger_register_rows *rows, const char *name)
{
    size_t length;
    if (!rows || !name || rows->count >= XXWIDGETS_DEBUGGER_REGISTER_ROW_CAPACITY) return XXWIDGETS_INVALID_ARGUMENT;
    length = strlen(name);
    if (length >= XXWIDGETS_DEBUGGER_REGISTER_NAME_CAPACITY) return XXWIDGETS_INVALID_ARGUMENT;
    memcpy(rows->names[rows->count], name, length + 1);
    rows->rows[rows->count].name = rows->names[rows->count];
    rows->rows[rows->count].value = rows->values[rows->count];
    rows->rows[rows->count].flags = 0;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_add_scalar(xxwidgets_debugger_register_rows *rows, const char *name, uint64_t value, unsigned digits)
{
    xxwidgets_status status;
    unsigned i;
    if (!digits || digits > 16) return XXWIDGETS_INVALID_ARGUMENT;
    status = begin_row(rows, name);
    if (status != XXWIDGETS_OK) return status;
    for (i = 0; i < digits; ++i) {
        rows->values[rows->count][digits - i - 1] = hex_digits[value & 15u];
        value >>= 4;
    }
    rows->values[rows->count][digits] = 0;
    ++rows->count;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_add_bytes(xxwidgets_debugger_register_rows *rows, const char *name, const uint8_t *value, unsigned size)
{
    if (!value || !size || size > 16) return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_status status = begin_row(rows, name);
    if (status != XXWIDGETS_OK) return status;
    for (unsigned i = 0; i < size; ++i) {
        uint8_t byte = value[size - i - 1];
        rows->values[rows->count][i * 2] = hex_digits[byte >> 4];
        rows->values[rows->count][i * 2 + 1] = hex_digits[byte & 15u];
    }
    rows->values[rows->count][size * 2] = 0;
    ++rows->count;
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_add_empty(xxwidgets_debugger_register_rows *rows, const char *name)
{
    xxwidgets_status status = begin_row(rows, name);
    if (status == XXWIDGETS_OK) strcpy(rows->values[rows->count++], "empty");
    return status;
}

static const xxwidgets_debugger_field arm32_fields[] = {
    {"N", 31, 1}, {"Z", 30, 1}, {"C", 29, 1}, {"V", 28, 1},
    {"Q", 27, 1}, {"GE", 16, 15}, {"E", 9, 1}, {"A", 8, 1},
    {"I", 7, 1}, {"F", 6, 1}, {"T", 5, 1}, {"M", 0, 31}
};

static const xxwidgets_debugger_field arm64_fields[] = {
    {"N", 31, 1}, {"Z", 30, 1}, {"C", 29, 1}, {"V", 28, 1},
    {"D", 9, 1}, {"A", 8, 1}, {"I", 7, 1}, {"F", 6, 1},
    {"EL", 2, 3}, {"SPSel", 0, 1}
};

static const xxwidgets_debugger_field x86_fields[] = {
    {"CF", 0, 1}, {"PF", 2, 1}, {"AF", 4, 1}, {"ZF", 6, 1},
    {"SF", 7, 1}, {"TF", 8, 1}, {"IF", 9, 1}, {"DF", 10, 1},
    {"OF", 11, 1}, {"IOPL", 12, 3}, {"NT", 14, 1}, {"RF", 16, 1},
    {"VM", 17, 1}, {"AC", 18, 1}, {"VIF", 19, 1}, {"VIP", 20, 1},
    {"ID", 21, 1}
};

static const xxwidgets_debugger_field sparc_fields[] = {
    {"ICC", 0, 15}, {"ICC_N", 3, 1}, {"ICC_Z", 2, 1}, {"ICC_V", 1, 1}, {"ICC_C", 0, 1},
    {"XCC", 4, 15}, {"XCC_N", 7, 1}, {"XCC_Z", 6, 1}, {"XCC_V", 5, 1}, {"XCC_C", 4, 1}
};
static const xxwidgets_debugger_field riscv_fields[] = {
    {"FRM", 5, 7}, {"NV", 4, 1}, {"DZ", 3, 1}, {"OF", 2, 1}, {"UF", 1, 1}, {"NX", 0, 1}
};
static const xxwidgets_debugger_field ppc_xer_fields[] = {
    {"SO", 31, 1}, {"OV", 30, 1}, {"CA", 29, 1}, {"BC", 0, 127}
};
static const xxwidgets_debugger_field ppc_fields[] = {
    {"CR0", 28, 15}, {"CR1", 24, 15}, {"CR2", 20, 15}, {"CR3", 16, 15},
    {"CR4", 12, 15}, {"CR5", 8, 15}, {"CR6", 4, 15}, {"CR7", 0, 15}
};


static const char *const z80_pairs[] = {"AF", "BC", "DE", "HL", "SP", "IX", "IY"};
static const xxwidgets_debugger_field m680x_fields[] = {
    {"H", 5, 1}, {"I", 4, 1}, {"N", 3, 1}, {"Z", 2, 1}, {"V", 1, 1}, {"C", 0, 1}, {"E", 7, 1}, {"F", 6, 1}
};
static const xxwidgets_debugger_field mos6502_fields[] = {
    {"N", 7, 1}, {"V", 6, 1}, {"D", 3, 1}, {"I", 2, 1}, {"Z", 1, 1}, {"C", 0, 1}
};
static const xxwidgets_debugger_field z80_fields[] = {
    {"SF", 7, 1}, {"ZF", 6, 1}, {"HF", 4, 1}, {"P/V", 2, 1}, {"NF", 1, 1}, {"CF", 0, 1}
};
static const xxwidgets_debugger_field i8080_fields[] = {
    {"SF", 7, 1}, {"ZF", 6, 1}, {"AC", 4, 1}, {"PF", 2, 1}, {"CF", 0, 1}
};

static const xxwidgets_debugger_field m68k_fields[] = {
    {"T", 15, 1}, {"S", 13, 1}, {"IPL", 8, 7}, {"X", 4, 1},
    {"N", 3, 1}, {"Z", 2, 1}, {"V", 1, 1}, {"C", 0, 1}
};

static const xxwidgets_debugger_field *status_fields(xxwidgets_debugger_arch arch, size_t *count, const char **parent)
{
    switch (arch) {
        case XXWIDGETS_DEBUGGER_ARCH_X86_16:
        case XXWIDGETS_DEBUGGER_ARCH_X86_32:
        case XXWIDGETS_DEBUGGER_ARCH_X86_64:
            *parent = arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 ? "FLAGS" : arch == XXWIDGETS_DEBUGGER_ARCH_X86_32 ? "EFLAGS" : "RFLAGS";
            *count = sizeof(x86_fields) / sizeof(*x86_fields);
            while (arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 && *count && x86_fields[*count - 1].shift >= 16) --*count;
            return x86_fields;
        case XXWIDGETS_DEBUGGER_ARCH_ARM32:
            *parent = "CPSR";
            *count = sizeof(arm32_fields) / sizeof(*arm32_fields);
            return arm32_fields;
        case XXWIDGETS_DEBUGGER_ARCH_ARM64:
            *parent = "CPSR";
            *count = sizeof(arm64_fields) / sizeof(*arm64_fields);
            return arm64_fields;
        case XXWIDGETS_DEBUGGER_ARCH_SPARC32:
        case XXWIDGETS_DEBUGGER_ARCH_SPARC64:
            *parent = "CCR";
            *count = arch == XXWIDGETS_DEBUGGER_ARCH_SPARC64 ? 10 : 5;
            return sparc_fields;
        case XXWIDGETS_DEBUGGER_ARCH_RISCV32:
        case XXWIDGETS_DEBUGGER_ARCH_RISCV64:
            *parent = "FCSR";
            *count = sizeof(riscv_fields) / sizeof(*riscv_fields);
            return riscv_fields;
        case XXWIDGETS_DEBUGGER_ARCH_PPC32:
        case XXWIDGETS_DEBUGGER_ARCH_PPC64:
            *parent = "CR";
            *count = sizeof(ppc_fields) / sizeof(*ppc_fields);
            return ppc_fields;
        case XXWIDGETS_DEBUGGER_ARCH_MC6800:
        case XXWIDGETS_DEBUGGER_ARCH_MC6809:
            *parent = "CC";
            *count = arch == XXWIDGETS_DEBUGGER_ARCH_MC6809 ? 8 : 6;
            return m680x_fields;
        case XXWIDGETS_DEBUGGER_ARCH_MOS6502:
            *parent = "P";
            *count = sizeof(mos6502_fields) / sizeof(*mos6502_fields);
            return mos6502_fields;
        case XXWIDGETS_DEBUGGER_ARCH_Z80:
            *parent = "F";
            *count = sizeof(z80_fields) / sizeof(*z80_fields);
            return z80_fields;
        case XXWIDGETS_DEBUGGER_ARCH_8080:
            *parent = "F";
            *count = sizeof(i8080_fields) / sizeof(*i8080_fields);
            return i8080_fields;
        case XXWIDGETS_DEBUGGER_ARCH_M68K:
            *parent = "SR";
            *count = sizeof(m68k_fields) / sizeof(*m68k_fields);
            return m68k_fields;
        default: *parent = NULL; *count = 0; return NULL;
    }
}

xxwidgets_status xxwidgets_debugger_add_fields(xxwidgets_debugger_register_rows *rows, uint64_t value, xxwidgets_debugger_arch arch)
{
    size_t count;
    const char *parent;
    const xxwidgets_debugger_field *fields = status_fields(arch, &count, &parent);
    for (size_t i = 0; i < count; ++i) {
        const xxwidgets_debugger_field *f = &fields[i];
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, f->name, (value >> f->shift) & f->mask, f->mask > 15 ? 2 : 1);
        if (status != XXWIDGETS_OK) return status;
    }
    return XXWIDGETS_OK;
}

static xxwidgets_status arm32_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    return xxwidgets_debugger_format_arm32(&cpu->regs.arm32, rows);
}

static xxwidgets_status arm64_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    return xxwidgets_debugger_format_arm64(&cpu->regs.arm64, rows);
}

static xxwidgets_status cil_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    static const char *const types[] = {"NA", "I4", "I8", "F64", "OBJ", "NAT", "REF"};
    static const char *const counts[] = {"ARGS", "LOCALS", "DEPTH"};
    unsigned digits = cpu->arch == XXWIDGETS_DEBUGGER_ARCH_CIL64 ? 16 : 8;
    size_t used = 0;
    uint64_t omitted = 0;
    xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, "PC", cpu->regs.cil.pc, digits);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "SP", cpu->regs.cil.sp, digits);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "METHOD", cpu->regs.cil.method_base, digits);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "TOKEN", cpu->regs.cil.token, 8);
    for (unsigned g = 0; g < 3 && status == XXWIDGETS_OK; ++g) {
        uint32_t n = cpu->regs.cil.shown[g], first = cpu->regs.cil.first[g], total = cpu->regs.cil.counts[g];
        if (n > 128 - used || first > total || n > total - first) return XXWIDGETS_INVALID_ARGUMENT;
        omitted += total - n;
        status = xxwidgets_debugger_add_scalar(rows, counts[g], total, 8);
        for (unsigned j = 0; j < n && status == XXWIDGETS_OK; ++j, ++used) {
            unsigned kind = cpu->regs.cil.kinds[used];
            char name[XXWIDGETS_DEBUGGER_REGISTER_NAME_CAPACITY];
            if (kind >= sizeof(types) / sizeof(*types)) return XXWIDGETS_INVALID_ARGUMENT;
            uint32_t index = first + j;
            if (index > UINT16_MAX) return XXWIDGETS_INVALID_ARGUMENT;
            int len = snprintf(name, sizeof(name), "%c%u.%s", "ALS"[g], (unsigned)index, types[kind]);
            if (len < 0 || (size_t)len >= sizeof(name)) return XXWIDGETS_INVALID_ARGUMENT;
            unsigned width = kind == XXWIDGETS_CIL_I8 || kind == XXWIDGETS_CIL_F64 ? 16 : kind == XXWIDGETS_CIL_NATIVE ? digits : 8;
            /* A managed reference is not a guest address. Keep non-scalar
             * slots textual so numeric actions cannot follow a dummy zero. */
            if (kind == XXWIDGETS_CIL_UNINITIALIZED || kind == XXWIDGETS_CIL_BYREF) {
                status = begin_row(rows, name);
                if (status == XXWIDGETS_OK)
                    strcpy(rows->values[rows->count++], kind == XXWIDGETS_CIL_BYREF ? "<managed reference>" : "<uninitialized>");
            } else status = xxwidgets_debugger_add_scalar(rows, name, cpu->regs.cil.bits[used], width);
        }
    }
    if (status == XXWIDGETS_OK && omitted) status = xxwidgets_debugger_add_scalar(rows, "OMITTED", omitted, 8);
    return status;
}

static xxwidgets_status dalvik_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    unsigned count = cpu->regs.dalvik.count;
    xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, "PC", cpu->regs.dalvik.pc, 8);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "SP", cpu->regs.dalvik.sp, 8);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "METHOD", cpu->regs.dalvik.method_base, 8);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "VCOUNT", count, 4);
    for (unsigned i = 0; i < count && i < 128 && status == XXWIDGETS_OK; ++i) {
        char name[12];
        snprintf(name, sizeof(name), "V%u", i);
        status = xxwidgets_debugger_add_scalar(rows, name, cpu->regs.dalvik.v[i], 8);
    }
    if (status == XXWIDGETS_OK && count > 128) status = xxwidgets_debugger_add_scalar(rows, "OMITTED", count - 128, 4);
    return status;
}

static xxwidgets_status m680x_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    int extended = cpu->arch == XXWIDGETS_DEBUGGER_ARCH_MC6809;
    const char *names[] = {"PC", "SP", "S", "X", "A", "B", "CC", "D", "Y", "U", "DP"};
    uint16_t values[] = {cpu->regs.m680x.pc, (uint16_t)(cpu->regs.m680x.s + !extended), cpu->regs.m680x.s, cpu->regs.m680x.x,
                         cpu->regs.m680x.a, cpu->regs.m680x.b, cpu->regs.m680x.cc,
                         (uint16_t)(cpu->regs.m680x.a << 8 | cpu->regs.m680x.b), cpu->regs.m680x.y, cpu->regs.m680x.u, cpu->regs.m680x.dp};
    for (unsigned i = 0; i < (extended ? 11u : 7u); ++i) {
        unsigned digits = (i >= 4 && i <= 6) || i == 10 ? 2 : 4;
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, names[i], values[i], digits);
        if (status != XXWIDGETS_OK) return status;
    }
    return xxwidgets_debugger_add_fields(rows, cpu->regs.m680x.cc, cpu->arch);
}

static xxwidgets_status mos6502_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    const char *names[] = {"PC", "SP", "S", "A", "X", "Y", "P"};
    uint16_t values[] = {cpu->regs.mos6502.pc, 0x100u | (uint8_t)(cpu->regs.mos6502.s + 1u),
                         cpu->regs.mos6502.s, cpu->regs.mos6502.a, cpu->regs.mos6502.x, cpu->regs.mos6502.y, cpu->regs.mos6502.p};
    for (unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, names[i], values[i], i < 2 ? 4 : 2);
        if (status != XXWIDGETS_OK) return status;
    }
    return xxwidgets_debugger_add_fields(rows, cpu->regs.mos6502.p, cpu->arch);
}

static xxwidgets_status spu_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    uint64_t sp, lr;
    if (!xxwidgets_debugger_read_gpr(cpu, "SP", NULL, &sp) || !xxwidgets_debugger_read_gpr(cpu, "LR", NULL, &lr))
        return XXWIDGETS_INVALID_ARGUMENT;
    xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, "PC", cpu->regs.spu.pc, 8);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "SP", sp, 8);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "LR", lr, 8);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "STOP", cpu->regs.spu.stop_code, 4);
    for (unsigned i = 0; i < 128 && status == XXWIDGETS_OK; ++i) {
        uint8_t little[16];
        char name[8];
        snprintf(name, sizeof(name), "V%u", i);
        for (unsigned j = 0; j < 16; ++j) little[j] = cpu->regs.spu.gpr[i][15 - j];
        status = xxwidgets_debugger_add_bytes(rows, name, little, 16);
    }
    return status;
}

static xxwidgets_status ia64_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    const char *names[] = {"IP", "PR", "PFS", "SOF", "SOL"};
    uint64_t values[] = {cpu->regs.ia64.ip, cpu->regs.ia64.predicates, cpu->regs.ia64.pfs, cpu->regs.ia64.sof, cpu->regs.ia64.sol};
    if (cpu->regs.ia64.sof > 96 || cpu->regs.ia64.sol > cpu->regs.ia64.sof) return XXWIDGETS_INVALID_ARGUMENT;
    for (unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, names[i], values[i], i < 3 ? 16 : 2);
        if (status != XXWIDGETS_OK) return status;
    }
    for (unsigned i = 0; i < 8; ++i) {
        char name[] = {'B', (char)('0' + i), 0};
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, name, cpu->regs.ia64.br[i], 16);
        if (status != XXWIDGETS_OK) return status;
    }
    for (unsigned i = 0; i < 32u + cpu->regs.ia64.sof; ++i) {
        char name[8];
        snprintf(name, sizeof(name), "R%u", i);
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, name, cpu->regs.ia64.gr[i], 16);
        if (status != XXWIDGETS_OK) return status;
    }
    return XXWIDGETS_OK;
}

static const char *const riscv_names[32] = {
    "ZERO", "RA", "SP", "GP", "TP", "T0", "T1", "T2", "S0", "S1", "A0", "A1", "A2", "A3", "A4", "A5",
    "A6", "A7", "S2", "S3", "S4", "S5", "S6", "S7", "S8", "S9", "S10", "S11", "T3", "T4", "T5", "T6"
};

static const char sparc_banks[] = "GOLI";

static xxwidgets_status sparc_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    unsigned width = cpu->arch == XXWIDGETS_DEBUGGER_ARCH_SPARC64 ? 16 : 8;
    xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, "PC", cpu->regs.sparc.pc, width);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "NPC", cpu->regs.sparc.npc, width);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "SP", cpu->regs.sparc.sp, width);
    for (unsigned i = 0; i < 32 && status == XXWIDGETS_OK; ++i) {
        char name[3] = {sparc_banks[i / 8], (char)('0' + i % 8), 0};
        status = xxwidgets_debugger_add_scalar(rows, name, cpu->regs.sparc.r[i], width);
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "Y", cpu->regs.sparc.y, 8);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "CCR", cpu->regs.sparc.ccr & (width == 16 ? 255u : 15u), width == 16 ? 2 : 1);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_fields(rows, cpu->regs.sparc.ccr, cpu->arch);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "FSR", cpu->regs.sparc.fsr, width);
    for (unsigned i = 0; i < width * 4 && status == XXWIDGETS_OK; ++i) {
        char name[8];
        snprintf(name, sizeof(name), "F%u", i);
        status = xxwidgets_debugger_add_scalar(rows, name, cpu->regs.sparc.f[i], 8);
    }
    return status;
}

static xxwidgets_status riscv_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    unsigned width = cpu->arch == XXWIDGETS_DEBUGGER_ARCH_RISCV64 ? 16 : 8;
    for (unsigned i = 0; i < 32; ++i) {
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, riscv_names[i], cpu->regs.riscv.x[i], width);
        if (status != XXWIDGETS_OK) return status;
    }
    xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, "PC", cpu->regs.riscv.pc, width);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "FCSR", cpu->regs.riscv.fcsr, 8);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_fields(rows, cpu->regs.riscv.fcsr, cpu->arch);
    for (unsigned i = 0; i < 32 && status == XXWIDGETS_OK; ++i) {
        char name[4];
        snprintf(name, sizeof(name), "F%u", i);
        status = xxwidgets_debugger_add_scalar(rows, name, cpu->regs.riscv.f[i], 16);
    }
    return status;
}

static xxwidgets_status ppc_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    unsigned width = cpu->arch == XXWIDGETS_DEBUGGER_ARCH_PPC64 ? 16 : 8;
    const char *names[] = {"PC", "LR", "CTR", "XER", "CR"};
    uint64_t values[] = {cpu->regs.ppc.pc, cpu->regs.ppc.lr, cpu->regs.ppc.ctr, cpu->regs.ppc.xer, cpu->regs.ppc.cr};
    for (unsigned i = 0; i < 32; ++i) {
        char name[4];
        snprintf(name, sizeof(name), "R%u", i);
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, name, cpu->regs.ppc.gpr[i], width);
        if (status != XXWIDGETS_OK) return status;
    }
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, names[i], values[i], i < 3 ? width : 8);
        if (status != XXWIDGETS_OK) return status;
    }
    xxwidgets_status status = xxwidgets_debugger_add_fields(rows, cpu->regs.ppc.cr, cpu->arch);
    for (size_t i = 0; status == XXWIDGETS_OK && i < sizeof(ppc_xer_fields) / sizeof(*ppc_xer_fields); ++i) {
        const xxwidgets_debugger_field *field = &ppc_xer_fields[i];
        status = xxwidgets_debugger_add_scalar(rows, field->name, (cpu->regs.ppc.xer >> field->shift) & field->mask,
                                               field->mask > 15 ? 2 : 1);
    }
    return status;
}

static xxwidgets_status z80_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    size_t pairs = cpu->arch == XXWIDGETS_DEBUGGER_ARCH_Z80 ? 7 : 5;
    xxwidgets_status status = xxwidgets_debugger_add_scalar(rows, "PC", cpu->regs.z80.pc, 4);
    if (status != XXWIDGETS_OK) return status;
    for (size_t i = 0; i < pairs; ++i) {
        uint16_t value = cpu->regs.z80.pair[i];
        status = xxwidgets_debugger_add_scalar(rows, z80_pairs[i], value, 4);
        if (status != XXWIDGETS_OK) return status;
        if (i >= 4) continue;
        for (unsigned j = 0; j < 2; ++j) {
            char name[] = {z80_pairs[i][j], 0};
            status = xxwidgets_debugger_add_scalar(rows, name, (value >> (j ? 0 : 8)) & 255, 2);
            if (status != XXWIDGETS_OK) return status;
        }
    }
    return xxwidgets_debugger_add_fields(rows, cpu->regs.z80.pair[0] & 255, cpu->arch);
}

static xxwidgets_status m68k_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    return xxwidgets_debugger_format_m68k(&cpu->regs.m68k, rows);
}

const char *xxwidgets_debugger_mips_gpr_name(xxwidgets_debugger_arch arch, unsigned index)
{
    static const char *const names[] = {
        "ZERO", "AT", "V0", "V1", "A0", "A1", "A2", "A3", "T0", "T1", "T2", "T3", "T4", "T5", "T6", "T7",
        "S0", "S1", "S2", "S3", "S4", "S5", "S6", "S7", "T8", "T9", "K0", "K1", "GP", "SP", "FP", "RA"
    };
    static const char *const n64[] = {"A4", "A5", "A6", "A7", "T0", "T1", "T2", "T3"};
    if (index >= 32 || (arch != XXWIDGETS_DEBUGGER_ARCH_MIPS32 && arch != XXWIDGETS_DEBUGGER_ARCH_MIPS64)) return NULL;
    return arch == XXWIDGETS_DEBUGGER_ARCH_MIPS64 && index >= 8 && index < 16 ? n64[index - 8] : names[index];
}

static int register_number(const char *name, unsigned max, unsigned *index)
{
    if (name[0] < '0' || name[0] > '9') return 0;
    unsigned n = name[0] - '0';
    for (unsigned i = 1; name[i]; ++i) {
        if (!n || name[i] < '0' || name[i] > '9' || i >= 3) return 0;
        n = n * 10 + (unsigned)(name[i] - '0');
    }
    if (n > max) return 0;
    *index = n;
    return 1;
}

int xxwidgets_debugger_describe_gpr(xxwidgets_debugger_arch arch, const char *name, xxwidgets_debugger_gpr *out)
{
    char key[XXWIDGETS_DEBUGGER_REGISTER_NAME_CAPACITY];
    xxwidgets_debugger_gpr result = {0};
    if (!name || !*name || !out) return 0;
    for (size_t i = 0; ; ++i) {
        if (i == sizeof(key)) return 0;
        char ch = name[i];
        key[i] = ch >= 'a' && ch <= 'z' ? (char)(ch - 'a' + 'A') : ch;
        if (!ch) break;
    }
    result.bits = result.parent_bits = (unsigned)xxwidgets_debugger_arch_word_size(arch) * 8;
    unsigned index;
    switch (arch) {
        case XXWIDGETS_DEBUGGER_ARCH_X86_16:
        case XXWIDGETS_DEBUGGER_ARCH_X86_32:
        case XXWIDGETS_DEBUGGER_ARCH_X86_64:
            if (!xxwidgets_debugger_x86_gpr(key, &result)) return 0;
            break;
        case XXWIDGETS_DEBUGGER_ARCH_ARM32: {
            static const char *const special[] = {"SP", "LR", "PC"};
            if (!strcmp(key, "SP")) index = 13;
            else if (!strcmp(key, "LR")) index = 14;
            else if (!strcmp(key, "PC")) index = 15;
            else if (*key != 'R' || !register_number(key + 1, 15, &index)) return 0;
            result.index = index;
            strcpy(result.row_name, index < 13 ? key : special[index - 13]);
            break;
        }
        case XXWIDGETS_DEBUGGER_ARCH_ARM64:
            if (!strcmp(key, "SP") || !strcmp(key, "WSP")) index = 31;
            else if (!strcmp(key, "FP")) index = 29;
            else if (!strcmp(key, "LR")) index = 30;
            else if ((*key != 'X' && *key != 'W') || !register_number(key + 1, 30, &index)) return 0;
            result.index = index;
            if (*key == 'W') {
                result.bits = 32;
                result.zero_extend = 1;
            }
            if (index == 31) strcpy(result.row_name, "SP");
            else snprintf(result.row_name, sizeof(result.row_name), "X%u", index);
            break;
        case XXWIDGETS_DEBUGGER_ARCH_DALVIK:
            if (*key != 'V' || !register_number(key + 1, 127, &index)) return 0;
            result.index = index;
            result.bits = result.parent_bits = 32;
            snprintf(result.row_name, sizeof(result.row_name), "V%u", index);
            break;
        case XXWIDGETS_DEBUGGER_ARCH_MC6800:
        case XXWIDGETS_DEBUGGER_ARCH_MC6809: {
            const char *names[] = {"X", "S", "A", "B", "Y", "U", "D", "DP"};
            unsigned count = arch == XXWIDGETS_DEBUGGER_ARCH_MC6809 ? 8 : 4;
            for (index = 0; index < count && strcmp(names[index], key); ++index) {}
            if (index == count) return 0;
            result.index = index;
            result.bits = result.parent_bits = index == 2 || index == 3 || index == 7 ? 8 : 16;
            strcpy(result.row_name, key);
            if (count == 8 && (index == 2 || index == 3)) {
                result.parent_bits = 16;
                result.shift = index == 2 ? 8 : 0;
                strcpy(result.row_name, "D");
            }
            break;
        }
        case XXWIDGETS_DEBUGGER_ARCH_MOS6502:
            if (key[1] || !strchr("AXYS", *key)) return 0;
            result.index = *key == 'A' ? 0u : *key == 'X' ? 1u : *key == 'Y' ? 2u : 3u;
            strcpy(result.row_name, key);
            break;
        case XXWIDGETS_DEBUGGER_ARCH_SPU:
            if (!strcmp(key, "SP")) strcpy(key, "R1");
            if (!strcmp(key, "LR")) strcpy(key, "R0");
            if (*key != 'R' || !register_number(key + 1, 127, &index)) return 0;
            result.index = index;
            result.parent_bits = 128;
            result.shift = 96;
            key[0] = 'V';
            strcpy(result.row_name, key);
            break;
        case XXWIDGETS_DEBUGGER_ARCH_IA64:
            if (!strcmp(key, "SP")) strcpy(key, "R12");
            if (!strcmp(key, "GP")) strcpy(key, "R1");
            if (*key != 'R' || !register_number(key + 1, 127, &index)) return 0;
            result.index = index;
            strcpy(result.row_name, key);
            break;
        case XXWIDGETS_DEBUGGER_ARCH_SPARC32:
        case XXWIDGETS_DEBUGGER_ARCH_SPARC64: {
            const char *bank = strchr(sparc_banks, *key);
            if (!strcmp(key, "SP")) index = 32;
            else if (!strcmp(key, "FP")) index = 30;
            else if (*key == 'R') {
                if (!register_number(key + 1, 31, &index)) return 0;
            } else {
                if (!*key || !bank || !register_number(key + 1, 7, &index)) return 0;
                index += (unsigned)(bank - sparc_banks) * 8;
            }
            result.index = index;
            if (index == 32) strcpy(result.row_name, "SP");
            else snprintf(result.row_name, sizeof(result.row_name), "%c%u", sparc_banks[index / 8], index % 8);
            break;
        }
        case XXWIDGETS_DEBUGGER_ARCH_RISCV32:
        case XXWIDGETS_DEBUGGER_ARCH_RISCV64:
            if (*key == 'X') {
                if (!register_number(key + 1, 31, &index)) return 0;
            } else if (!strcmp(key, "FP")) index = 8;
            else {
                for (index = 0; index < 32 && strcmp(key, riscv_names[index]); ++index) {}
                if (index == 32) return 0;
            }
            result.index = index;
            strcpy(result.row_name, riscv_names[index]);
            break;
        case XXWIDGETS_DEBUGGER_ARCH_PPC32:
        case XXWIDGETS_DEBUGGER_ARCH_PPC64:
            if (!strcmp(key, "SP")) strcpy(key, "R1");
            if (arch == XXWIDGETS_DEBUGGER_ARCH_PPC64 && !strcmp(key, "TOC")) strcpy(key, "R2");
            if (*key != 'R' || !register_number(key + 1, 31, &index)) return 0;
            result.index = index;
            strcpy(result.row_name, key);
            break;
        case XXWIDGETS_DEBUGGER_ARCH_Z80:
        case XXWIDGETS_DEBUGGER_ARCH_8080: {
            unsigned pairs = arch == XXWIDGETS_DEBUGGER_ARCH_Z80 ? 7 : 5;
            for (index = 0; index < pairs; ++index) {
                if (!strcmp(key, z80_pairs[index])) break;
                if (index < 4 && key[0] && !key[1] && strchr(z80_pairs[index], key[0])) {
                    result.shift = key[0] == z80_pairs[index][0] ? 8 : 0;
                    result.bits = 8;
                    break;
                }
            }
            if (index == pairs) return 0;
            result.index = index;
            strcpy(result.row_name, z80_pairs[index]);
            break;
        }
        case XXWIDGETS_DEBUGGER_ARCH_M68K:
            if (!strcmp(key, "SP")) strcpy(key, "A7");
            if ((*key != 'D' && *key != 'A') || !register_number(key + 1, 7, &index)) return 0;
            result.index = index + (*key == 'A' ? 8u : 0u);
            strcpy(result.row_name, key);
            break;
        case XXWIDGETS_DEBUGGER_ARCH_MIPS32:
        case XXWIDGETS_DEBUGGER_ARCH_MIPS64: {
            const char *n = key + (*key == '$');
            if (!strcmp(n, "S8")) index = 30;
            else if (!((*key == '$' && register_number(n, 31, &index)) || (*n == 'R' && register_number(n + 1, 31, &index)))) {
                for (index = 0; index < 32; ++index)
                    if (!strcmp(n, xxwidgets_debugger_mips_gpr_name(arch, index))) break;
                if (index == 32) return 0;
            }
            result.index = index;
            strcpy(result.row_name, xxwidgets_debugger_mips_gpr_name(arch, index));
            break;
        }
        default: return 0;
    }
    *out = result;
    return 1;
}

int xxwidgets_debugger_read_gpr(const xxwidgets_debugger_cpu_snapshot *cpu, const char *name, xxwidgets_debugger_gpr *out, uint64_t *value)
{
    xxwidgets_debugger_gpr info;
    if (!cpu || !value || !name) return 0;
    char alias[12];
    if (cpu->arch == XXWIDGETS_DEBUGGER_ARCH_DALVIK && (*name == 'P' || *name == 'p')) {
        unsigned index, inputs = cpu->regs.dalvik.input_words;
        if (!register_number(name + 1, 127, &index) || index >= inputs || inputs > cpu->regs.dalvik.count) return 0;
        snprintf(alias, sizeof(alias), "V%u", cpu->regs.dalvik.count - inputs + index);
        name = alias;
    }
    if (!xxwidgets_debugger_describe_gpr(cpu->arch, name, &info)) return 0;
    unsigned i = info.index;
    uint64_t raw;
    switch (cpu->arch) {
        case XXWIDGETS_DEBUGGER_ARCH_X86_16:
        case XXWIDGETS_DEBUGGER_ARCH_X86_32:
        case XXWIDGETS_DEBUGGER_ARCH_X86_64: raw = cpu->regs.x86.gpr[i]; break;
        case XXWIDGETS_DEBUGGER_ARCH_ARM32: raw = cpu->regs.arm32.r[i]; break;
        case XXWIDGETS_DEBUGGER_ARCH_ARM64: raw = i == 31 ? cpu->regs.arm64.sp : cpu->regs.arm64.x[i]; break;
        case XXWIDGETS_DEBUGGER_ARCH_DALVIK:
            if (i >= cpu->regs.dalvik.count) return 0;
            raw = cpu->regs.dalvik.v[i];
            break;
        case XXWIDGETS_DEBUGGER_ARCH_MC6800:
        case XXWIDGETS_DEBUGGER_ARCH_MC6809:
            if (i == 0) raw = cpu->regs.m680x.x;
            else if (i == 1) raw = cpu->regs.m680x.s;
            else if (i == 4) raw = cpu->regs.m680x.y;
            else if (i == 5) raw = cpu->regs.m680x.u;
            else if (i == 7) raw = cpu->regs.m680x.dp;
            else if (cpu->arch == XXWIDGETS_DEBUGGER_ARCH_MC6809) raw = cpu->regs.m680x.a << 8 | cpu->regs.m680x.b;
            else raw = i == 2 ? cpu->regs.m680x.a : cpu->regs.m680x.b;
            break;
        case XXWIDGETS_DEBUGGER_ARCH_MOS6502:
            raw = i == 0 ? cpu->regs.mos6502.a : i == 1 ? cpu->regs.mos6502.x : i == 2 ? cpu->regs.mos6502.y : cpu->regs.mos6502.s;
            break;
        case XXWIDGETS_DEBUGGER_ARCH_SPU:
            raw = 0;
            for (unsigned j = 0; j < 4; ++j) raw = (raw << 8) | cpu->regs.spu.gpr[i][j];
            *value = raw;
            if (out) *out = info;
            return 1;
        case XXWIDGETS_DEBUGGER_ARCH_IA64:
            if (i >= 32u + cpu->regs.ia64.sof) return 0;
            raw = cpu->regs.ia64.gr[i];
            break;
        case XXWIDGETS_DEBUGGER_ARCH_SPARC32:
        case XXWIDGETS_DEBUGGER_ARCH_SPARC64: raw = i == 32 ? cpu->regs.sparc.sp : cpu->regs.sparc.r[i]; break;
        case XXWIDGETS_DEBUGGER_ARCH_RISCV32:
        case XXWIDGETS_DEBUGGER_ARCH_RISCV64: raw = cpu->regs.riscv.x[i]; break;
        case XXWIDGETS_DEBUGGER_ARCH_PPC32:
        case XXWIDGETS_DEBUGGER_ARCH_PPC64: raw = cpu->regs.ppc.gpr[i]; break;
        case XXWIDGETS_DEBUGGER_ARCH_Z80:
        case XXWIDGETS_DEBUGGER_ARCH_8080: raw = cpu->regs.z80.pair[i]; break;
        case XXWIDGETS_DEBUGGER_ARCH_M68K: raw = i < 8 ? cpu->regs.m68k.d[i] : cpu->regs.m68k.a[i - 8]; break;
        case XXWIDGETS_DEBUGGER_ARCH_MIPS32:
        case XXWIDGETS_DEBUGGER_ARCH_MIPS64: raw = cpu->regs.mips.gpr[i]; break;
        default: return 0;
    }
    *value = (raw >> info.shift) & (UINT64_MAX >> (64 - info.bits));
    if (out) *out = info;
    return 1;
}

static xxwidgets_status mips_rows(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows)
{
    const xxwidgets_debugger_mips_state *regs = &cpu->regs.mips;
    unsigned digits = cpu->arch == XXWIDGETS_DEBUGGER_ARCH_MIPS64 ? 16 : 8;
    xxwidgets_status status = XXWIDGETS_OK;
    for (unsigned i = 0; i < 32 && status == XXWIDGETS_OK; ++i) {
        const char *name = xxwidgets_debugger_mips_gpr_name(cpu->arch, i);
        status = xxwidgets_debugger_add_scalar(rows, name, regs->gpr[i], digits);
    }
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "PC", regs->pc, digits);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "HI", regs->hi, digits);
    if (status == XXWIDGETS_OK) status = xxwidgets_debugger_add_scalar(rows, "LO", regs->lo, digits);
    return status;
}

static int mips_frame(const xxwidgets_debugger_cpu_snapshot *cpu, uint64_t *out)
{
    *out = cpu->regs.mips.gpr[30];
    return 1;
}

static int x86_frame(const xxwidgets_debugger_cpu_snapshot *cpu, uint64_t *out)
{
    uint64_t bp = cpu->regs.x86.gpr[5];
    if (cpu->arch != XXWIDGETS_DEBUGGER_ARCH_X86_64) {
        bp &= cpu->arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 ? UINT16_MAX : UINT32_MAX;
        uint64_t base = cpu->regs.x86.seg_base[2];
        if (base > UINT64_MAX - bp) return 0;
        bp += base;
    }
    *out = bp;
    return 1;
}

static int arm64_frame(const xxwidgets_debugger_cpu_snapshot *cpu, uint64_t *out)
{
    *out = cpu->regs.arm64.x[29];
    return 1;
}

static xxwidgets_status stack_word(size_t word_size, int big_endian, const unsigned char *bytes, size_t available, char value[17])
{
    size_t i;
    char staged[17];
    if (!value || !word_size || available > word_size || (!bytes && available)) return XXWIDGETS_INVALID_ARGUMENT;
    for (i = 0; i < word_size; ++i) {
        size_t offset = big_endian ? i : word_size - i - 1;
        if (offset < available) {
            staged[i * 2] = hex_digits[bytes[offset] >> 4];
            staged[i * 2 + 1] = hex_digits[bytes[offset] & 15u];
        } else {
            staged[i * 2] = '?';
            staged[i * 2 + 1] = '?';
        }
    }
    staged[word_size * 2] = 0;
    memcpy(value, staged, word_size * 2 + 1);
    return XXWIDGETS_OK;
}

static xxwidgets_status stack_8(int big_endian, const unsigned char *bytes, size_t available, char value[17])
{
    return stack_word(1, big_endian, bytes, available, value);
}

static xxwidgets_status stack_16(int big_endian, const unsigned char *bytes, size_t available, char value[17])
{
    return stack_word(2, big_endian, bytes, available, value);
}

static xxwidgets_status stack_32(int big_endian, const unsigned char *bytes, size_t available, char value[17])
{
    return stack_word(4, big_endian, bytes, available, value);
}

static xxwidgets_status stack_64(int big_endian, const unsigned char *bytes, size_t available, char value[17])
{
    return stack_word(8, big_endian, bytes, available, value);
}

const xxwidgets_debugger_view_profile *xxwidgets_debugger_view_profiles(size_t *count)
{
    static const xxwidgets_debugger_view_profile profiles[] = {
        {XXWIDGETS_DEBUGGER_ARCH_X86_16, "x86 16-bit", "CS:IP", "SS:SP", "BP", 2, xxwidgets_debugger_format_x86, x86_frame, "BP", 4, stack_16},
        {XXWIDGETS_DEBUGGER_ARCH_X86_32, "x86", "EIP", "ESP", "EBP", 4, xxwidgets_debugger_format_x86, x86_frame, "BP", 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_X86_64, "x86-64", "RIP", "RSP", "RBP", 8, xxwidgets_debugger_format_x86, x86_frame, "BP", 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_ARM32, "ARM32", "PC", "SP", NULL, 4, arm32_rows, NULL, NULL, 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_ARM64, "AArch64", "PC", "SP", "X29", 8, arm64_rows, arm64_frame, "FP", 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_MIPS32, "MIPS32 o32", "PC", "SP", "FP", 4, mips_rows, mips_frame, "FP", 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_MIPS64, "MIPS64 n64", "PC", "SP", "FP", 8, mips_rows, mips_frame, "FP", 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_CIL32, "CIL32", "PC", "SP", NULL, 4, cil_rows, NULL, NULL, 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_CIL64, "CIL64", "PC", "SP", NULL, 8, cil_rows, NULL, NULL, 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_DALVIK, "Dalvik", "PC", "SP", NULL, 4, dalvik_rows, NULL, NULL, 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_MC6800, "MC6800", "PC", "SP", NULL, 1, m680x_rows, NULL, NULL, 2, stack_8},
        {XXWIDGETS_DEBUGGER_ARCH_MC6809, "MC6809", "PC", "SP", NULL, 1, m680x_rows, NULL, NULL, 2, stack_8},
        {XXWIDGETS_DEBUGGER_ARCH_MOS6502, "MOS 6502", "PC", "SP", NULL, 1, mos6502_rows, NULL, NULL, 2, stack_8},
        {XXWIDGETS_DEBUGGER_ARCH_SPU, "Cell SPU", "PC", "SP", NULL, 4, spu_rows, NULL, NULL, 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_IA64, "IA-64", "IP", "R12", NULL, 8, ia64_rows, NULL, NULL, 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_SPARC32, "SPARC32", "PC", "SP", "I6", 4, sparc_rows, NULL, NULL, 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_SPARC64, "SPARC64", "PC", "SP", "I6", 8, sparc_rows, NULL, NULL, 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_RISCV32, "RISC-V 32", "PC", "SP", "S0", 4, riscv_rows, NULL, NULL, 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_RISCV64, "RISC-V 64", "PC", "SP", "S0", 8, riscv_rows, NULL, NULL, 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_PPC32, "PowerPC32", "PC", "R1", NULL, 4, ppc_rows, NULL, NULL, 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_PPC64, "PowerPC64", "PC", "R1", NULL, 8, ppc_rows, NULL, NULL, 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_Z80, "Z80", "PC", "SP", NULL, 2, z80_rows, NULL, NULL, 2, stack_16},
        {XXWIDGETS_DEBUGGER_ARCH_8080, "Intel 8080", "PC", "SP", NULL, 2, z80_rows, NULL, NULL, 2, stack_16},
        {XXWIDGETS_DEBUGGER_ARCH_M68K, "M68K", "PC", "A7", NULL, 4, m68k_rows, NULL, NULL, 4, stack_32}
    };
    if (count) *count = sizeof(profiles) / sizeof(*profiles);
    return profiles;
}

const xxwidgets_debugger_view_profile *xxwidgets_debugger_view_for_arch(xxwidgets_debugger_arch arch)
{
    size_t count;
    const xxwidgets_debugger_view_profile *profiles = xxwidgets_debugger_view_profiles(&count);
    for (size_t i = 0; i < count; ++i)
        if (profiles[i].arch == arch) return &profiles[i];
    return NULL;
}

const xxwidgets_debugger_view_profile *xxwidgets_debugger_view_for_cpu(const xxwidgets_debugger_cpu_snapshot *cpu)
{
    static const xxwidgets_debugger_view_profile thumb = {
        XXWIDGETS_DEBUGGER_ARCH_ARM32, "ARM32 Thumb", "PC", "SP", NULL, 4, arm32_rows, NULL, NULL, 4, stack_32
    };
    if (!cpu) return NULL;
    if (cpu->arch == XXWIDGETS_DEBUGGER_ARCH_ARM32 && (cpu->regs.arm32.cpsr & 0x20u)) return &thumb;
    return xxwidgets_debugger_view_for_arch(cpu->arch);
}

xxwidgets_status xxwidgets_debugger_format_registers(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *output)
{
    xxwidgets_debugger_register_rows staged;
    xxwidgets_status status;
    size_t i;
    if (!cpu || !output) return XXWIDGETS_INVALID_ARGUMENT;
    memset(&staged, 0, sizeof(staged));
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_view_for_cpu(cpu);
    if (!profile) return XXWIDGETS_INVALID_ARGUMENT;
    status = profile->registers(cpu, &staged);
    if (status != XXWIDGETS_OK) return status;
    *output = staged;
    for (i = 0; i < output->count; ++i) {
        output->rows[i].name = output->names[i];
        output->rows[i].value = output->values[i];
    }
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_registers_set_cpu(xxwidgets_widget *widget, const xxwidgets_debugger_cpu_snapshot *cpu)
{
    xxwidgets_debugger_register_rows rows;
    xxwidgets_status status;
    if (!widget) return XXWIDGETS_INVALID_ARGUMENT;
    status = xxwidgets_debugger_format_registers(cpu, &rows);
    if (status != XXWIDGETS_OK) return status;
    return xxwidgets_debugger_registers_set_rows(widget, rows.rows, rows.count);
}

xxwidgets_status xxwidgets_debugger_set_cpu_registers(xxwidgets_debugger *view, const xxwidgets_debugger_cpu_snapshot *cpu)
{
    xxwidgets_debugger_register_rows rows;
    xxwidgets_status status;
    if (!view) return XXWIDGETS_INVALID_ARGUMENT;
    status = xxwidgets_debugger_format_registers(cpu, &rows);
    if (status != XXWIDGETS_OK) return status;
    return xxwidgets_debugger_set_registers(view, rows.rows, rows.count);
}

int xxwidgets_debugger_frame_pointer(const xxwidgets_debugger_cpu_snapshot *cpu, uint64_t *out)
{
    if (!cpu || !out) return 0;
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_view_for_cpu(cpu);
    return profile && profile->frame_address && profile->frame_address(cpu, out);
}

size_t xxwidgets_debugger_arch_word_size(xxwidgets_debugger_arch arch)
{
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_view_for_arch(arch);
    return profile ? profile->word_size : 0;
}

size_t xxwidgets_debugger_stack_window(const xxwidgets_debugger_cpu_snapshot *cpu, uint64_t address, size_t count)
{
    if (cpu && cpu->arch == XXWIDGETS_DEBUGGER_ARCH_X86_16) {
        /* A linear mapping may extend beyond SS:FFFF. Limit only the
         * automatic SS:SP preview, leaving explicit memory browsing alone. */
        uint64_t base = cpu->regs.x86.seg_base[2];
        uint16_t sp = (uint16_t)cpu->regs.x86.gpr[4];
        if (address >= base && address - base == sp) {
            size_t slots = (65536u - sp) / 2;
            return slots < count ? slots : count;
        }
    }
    if (cpu && (cpu->arch == XXWIDGETS_DEBUGGER_ARCH_CIL32 || cpu->arch == XXWIDGETS_DEBUGGER_ARCH_CIL64) && address == cpu->regs.cil.sp)
        return count < cpu->regs.cil.stack_words ? count : cpu->regs.cil.stack_words;
    if (cpu && cpu->arch == XXWIDGETS_DEBUGGER_ARCH_DALVIK && address == cpu->regs.dalvik.sp)
        return count < cpu->regs.dalvik.stack_words ? count : cpu->regs.dalvik.stack_words;
    if (cpu && (cpu->arch == XXWIDGETS_DEBUGGER_ARCH_Z80 || cpu->arch == XXWIDGETS_DEBUGGER_ARCH_8080) &&
        address == cpu->regs.z80.pair[4] && address < UINT16_MAX) {
        size_t slots = (65536u - (size_t)address) / 2;
        return slots < count ? slots : count;
    }
    if (cpu && (cpu->arch == XXWIDGETS_DEBUGGER_ARCH_MC6800 || cpu->arch == XXWIDGETS_DEBUGGER_ARCH_MC6809) &&
        address == (uint16_t)(cpu->regs.m680x.s + (cpu->arch == XXWIDGETS_DEBUGGER_ARCH_MC6800))) {
        size_t used = (uint16_t)(0u - address);
        return used < count ? used : count;
    }
    if (cpu && cpu->arch == XXWIDGETS_DEBUGGER_ARCH_MOS6502 && address == (0x100u | (uint8_t)(cpu->regs.mos6502.s + 1u))) {
        size_t used = 255u - cpu->regs.mos6502.s;
        return used < count ? used : count;
    }
    if (cpu && cpu->arch == XXWIDGETS_DEBUGGER_ARCH_SPU && address <= 0x40000u && !(address & 3u)) {
        uint64_t sp;
        size_t slots = (0x40000u - (size_t)address) / 4;
        if (xxwidgets_debugger_read_gpr(cpu, "SP", NULL, &sp) && address == sp && slots < count) return slots;
    }
    if (!cpu || cpu->arch != XXWIDGETS_DEBUGGER_ARCH_M68K) return count;
    uint64_t end = cpu->regs.m68k.memory_end;
    if (address != cpu->regs.m68k.a[7] || end <= address) return count;
    size_t width = xxwidgets_debugger_arch_word_size(cpu->arch);
    uint64_t available = end - address;
    if (available % width) return count;
    uint64_t slots = available / width;
    return slots < count ? (size_t)slots : count;
}

xxwidgets_status xxwidgets_debugger_format_stack_word(xxwidgets_debugger_arch arch, int big_endian, const unsigned char *bytes, size_t available, char value[17])
{
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_view_for_arch(arch);
    return profile ? profile->stack_word(big_endian, bytes, available, value) : XXWIDGETS_INVALID_ARGUMENT;
}

int xxwidgets_debugger_describe_register(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row,
                                         xxwidgets_debugger_register_info *out)
{
    const xxwidgets_debugger_view_profile *profile = xxwidgets_debugger_view_for_arch(arch);
    if (!profile || !row || !row->name || !*row->name || !row->value || !out) return 0;
    const char *name = row->name, *parent;
    size_t count;
    const xxwidgets_debugger_field *fields = status_fields(arch, &count, &parent);
    xxwidgets_debugger_register_info info = {XXWIDGETS_REG_GENERAL, (unsigned)profile->word_size * 8, 0, NULL, 1};
    if ((arch == XXWIDGETS_DEBUGGER_ARCH_PPC32 || arch == XXWIDGETS_DEBUGGER_ARCH_PPC64) && strncmp(name, "CR", 2)) {
        fields = ppc_xer_fields;
        count = sizeof(ppc_xer_fields) / sizeof(*ppc_xer_fields);
        parent = "XER";
    }
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(name, fields[i].name)) continue;
        info.kind = XXWIDGETS_REG_FIELD;
        info.parent = parent;
        info.shift = fields[i].shift;
        info.bits = 0;
        for (unsigned mask = fields[i].mask; mask; mask >>= 1) ++info.bits;
        *out = info;
        return 1;
    }
    unsigned index;
    xxwidgets_debugger_gpr gpr;
    if (parent && !strcmp(name, parent)) {
        info.kind = XXWIDGETS_REG_STATUS;
        if (arch == XXWIDGETS_DEBUGGER_ARCH_Z80 || arch == XXWIDGETS_DEBUGGER_ARCH_8080) info.bits = 8;
        if (arch == XXWIDGETS_DEBUGGER_ARCH_PPC32 || arch == XXWIDGETS_DEBUGGER_ARCH_PPC64 ||
            arch == XXWIDGETS_DEBUGGER_ARCH_RISCV32 || arch == XXWIDGETS_DEBUGGER_ARCH_RISCV64) info.bits = 32;
        if (arch == XXWIDGETS_DEBUGGER_ARCH_SPARC32) info.bits = 4;
        if (arch == XXWIDGETS_DEBUGGER_ARCH_SPARC64) info.bits = 8;
        if (arch == XXWIDGETS_DEBUGGER_ARCH_M68K) info.bits = 16;
        if (arch == XXWIDGETS_DEBUGGER_ARCH_ARM64) info.bits = 32;
    } else if (!strcmp(name, "PC") || !strcmp(name, profile->pc) ||
               (arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 && !strcmp(name, "IP"))) {
        info.kind = XXWIDGETS_REG_PC;
        if (!strcmp(name, "PC")) info.bits = (unsigned)profile->address_size * 8;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_CIL32 || arch == XXWIDGETS_DEBUGGER_ARCH_CIL64) {
        const char *type = strchr(name, '.');
        if (!strcmp(name, "SP")) info.kind = XXWIDGETS_REG_SP;
        else if (!strcmp(name, "METHOD")) info.kind = XXWIDGETS_REG_CONTROL;
        else if (type && !strcmp(type, ".F64")) {
            info.kind = XXWIDGETS_REG_FLOAT;
            info.bits = 64;
        } else if (type && !strcmp(type, ".I8")) info.bits = 64;
        else if (!type || strcmp(type, ".NAT")) info.bits = 32;
        if (type && (!strcmp(type, ".NA") || !strcmp(type, ".REF"))) info.available = 0;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_DALVIK) {
        if (!strcmp(name, "SP")) info.kind = XXWIDGETS_REG_SP;
        if (!strcmp(name, "VCOUNT") || !strcmp(name, "OMITTED")) info.bits = 16;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_MC6800 || arch == XXWIDGETS_DEBUGGER_ARCH_MC6809) {
        if (!strcmp(name, "SP")) {
            info.kind = XXWIDGETS_REG_SP;
            info.bits = 16;
        } else if (xxwidgets_debugger_describe_gpr(arch, name, &gpr)) {
            info.bits = gpr.bits;
            if (gpr.parent_bits > gpr.bits) {
                info.parent = "D";
                info.shift = gpr.shift;
            }
        } else return 0;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_MOS6502 && !strcmp(name, "SP")) {
        info.kind = XXWIDGETS_REG_SP;
        info.bits = 16;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_SPU) {
        if (!strcmp(name, "SP") || !strcmp(name, "LR")) {
            info.kind = *name == 'S' ? XXWIDGETS_REG_SP : XXWIDGETS_REG_CONTROL;
            info.parent = *name == 'S' ? "V1" : "V0";
            info.shift = 96;
        } else if (!strcmp(name, "STOP")) {
            info.kind = XXWIDGETS_REG_STATUS;
            info.bits = 14;
        } else if (*name == 'V' && register_number(name + 1, 127, &index)) {
            info.kind = XXWIDGETS_REG_VECTOR;
            info.bits = 128;
        } else return 0;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_IA64 && !strcmp(name, "PR")) {
        info.kind = XXWIDGETS_REG_STATUS;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_IA64 && (!strcmp(name, "SOF") || !strcmp(name, "SOL"))) {
        info.kind = XXWIDGETS_REG_CONTROL;
        info.bits = 8;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_IA64 && (!strcmp(name, "PFS") || (*name == 'B' && register_number(name + 1, 7, &index)))) {
        info.kind = XXWIDGETS_REG_CONTROL;
    } else if ((arch == XXWIDGETS_DEBUGGER_ARCH_RISCV32 || arch == XXWIDGETS_DEBUGGER_ARCH_RISCV64) &&
               *name == 'F' && register_number(name + 1, 31, &index)) {
        info.kind = XXWIDGETS_REG_FLOAT;
        info.bits = 64;
    } else if ((arch == XXWIDGETS_DEBUGGER_ARCH_PPC32 || arch == XXWIDGETS_DEBUGGER_ARCH_PPC64) &&
               (!strcmp(name, "LR") || !strcmp(name, "CTR"))) {
        info.kind = XXWIDGETS_REG_CONTROL;
    } else if ((arch == XXWIDGETS_DEBUGGER_ARCH_Z80 || arch == XXWIDGETS_DEBUGGER_ARCH_8080) &&
               xxwidgets_debugger_describe_gpr(arch, name, &gpr) && gpr.bits == 8) {
        info.parent = z80_pairs[gpr.index];
        info.bits = 8;
        info.shift = gpr.shift;
    } else if (xxwidgets_debugger_describe_gpr(arch, name, &gpr) && !strcmp(name, gpr.row_name)) {
        if (!strcmp(name, profile->sp) || !strcmp(name, "SP")) info.kind = XXWIDGETS_REG_SP;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 || arch == XXWIDGETS_DEBUGGER_ARCH_X86_32 ||
               arch == XXWIDGETS_DEBUGGER_ARCH_X86_64) {
        if (strchr("ECSDFG", *name) && name[1] == 'S' && (!name[2] || !strcmp(name + 2, ".base"))) {
            info.kind = name[2] ? XXWIDGETS_REG_SEGMENT_BASE : XXWIDGETS_REG_SEGMENT;
            info.bits = name[2] ? (unsigned)profile->address_size * 8 : 16;
        } else if (!strncmp(name, "DR", 2) && register_number(name + 2, 7, &index) && index != 4 && index != 5) {
            info.kind = XXWIDGETS_REG_DEBUG;
            info.bits = arch == XXWIDGETS_DEBUGGER_ARCH_X86_64 ? 64 : 32;
        } else if (!strncmp(name, "XMM", 3) && register_number(name + 3, info.bits == 64 ? 15 : 7, &index)) {
            info.kind = XXWIDGETS_REG_VECTOR;
            info.bits = 128;
        } else if (!strncmp(name, "ST", 2) && register_number(name + 2, 7, &index)) {
            info.kind = XXWIDGETS_REG_FLOAT;
            info.bits = 80;
            info.available = strcmp(row->value, "empty") != 0;
        } else if (!strcmp(name, "FCW") || !strcmp(name, "FSW") || !strcmp(name, "FTW") || !strcmp(name, "MXCSR")) {
            info.kind = XXWIDGETS_REG_CONTROL;
            info.bits = !strcmp(name, "FTW") ? 8 : !strcmp(name, "MXCSR") ? 32 : 16;
        } else return 0;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_ARM32 || arch == XXWIDGETS_DEBUGGER_ARCH_ARM64) {
        if (name[0] == (arch == XXWIDGETS_DEBUGGER_ARCH_ARM32 ? 'D' : 'V') && register_number(name + 1, 31, &index)) {
            info.kind = arch == XXWIDGETS_DEBUGGER_ARCH_ARM32 ? XXWIDGETS_REG_FLOAT : XXWIDGETS_REG_VECTOR;
            info.bits = arch == XXWIDGETS_DEBUGGER_ARCH_ARM32 ? 64 : 128;
        } else if (arch == XXWIDGETS_DEBUGGER_ARCH_ARM32 ? !strcmp(name, "FPSCR") : (!strcmp(name, "FPSR") || !strcmp(name, "FPCR"))) {
            info.kind = XXWIDGETS_REG_CONTROL;
            info.bits = 32;
        } else return 0;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_SPARC32 || arch == XXWIDGETS_DEBUGGER_ARCH_SPARC64) {
        if (!strcmp(name, "NPC") || !strcmp(name, "FSR")) info.kind = XXWIDGETS_REG_CONTROL;
        else if (!strcmp(name, "Y")) {
            info.kind = XXWIDGETS_REG_ACCUMULATOR;
            info.bits = 32;
        } else if (*name == 'F' && register_number(name + 1, arch == XXWIDGETS_DEBUGGER_ARCH_SPARC64 ? 63 : 31, &index)) {
            info.kind = XXWIDGETS_REG_FLOAT;
            info.bits = 32;
        } else return 0;
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_M68K && (!strcmp(name, "USP") || !strcmp(name, "SSP"))) {
        info.kind = XXWIDGETS_REG_SP;
    } else if ((arch == XXWIDGETS_DEBUGGER_ARCH_MIPS32 || arch == XXWIDGETS_DEBUGGER_ARCH_MIPS64) &&
               (!strcmp(name, "HI") || !strcmp(name, "LO"))) {
        info.kind = XXWIDGETS_REG_ACCUMULATOR;
    } else return 0;
    *out = info;
    return 1;
}

/* Short annotations for the narrow Registers column and row inspector.
 * Work from raw hexadecimal rows, independently of the display radix. */
static int ppc_detail(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row, char text[32])
{
    const char *name = row->name;
    if (!strcmp(name, "R1")) strcpy(text, "Stack pointer");
    else if (!strcmp(name, "R2") && arch == XXWIDGETS_DEBUGGER_ARCH_PPC64) strcpy(text, "TOC pointer");
    else if (!strcmp(name, "LR")) strcpy(text, "Link register");
    else if (!strcmp(name, "CTR")) strcpy(text, "Count register");
    else if (!strcmp(name, "SO")) strcpy(text, "XER[31] Summary overflow");
    else if (!strcmp(name, "OV")) strcpy(text, "XER[30] Overflow");
    else if (!strcmp(name, "CA")) strcpy(text, "XER[29] Carry");
    else if (!strcmp(name, "BC")) strcpy(text, "XER[6:0] Byte count");
    else if (!strcmp(name, "XER")) {
        unsigned value = (unsigned)strtoul(row->value, NULL, 16);
        snprintf(text, 32, "%s%s%sBC=%u", value & 0x80000000u ? "SO " : "", value & 0x40000000u ? "OV " : "",
                 value & 0x20000000u ? "CA " : "", value & 127u);
    } else if (!strcmp(name, "CR")) strcpy(text, "Condition register");
    else if (!strncmp(name, "CR", 2) && name[2] >= '0' && name[2] <= '7' && !name[3]) {
        unsigned bit = 28u - 4u * (unsigned)(name[2] - '0');
        unsigned value = (unsigned)strtoul(row->value, NULL, 16);
        snprintf(text, 32, "CR[%u:%u]%s%s%s%s", bit + 3, bit, value & 8 ? " LT" : "", value & 4 ? " GT" : "",
                 value & 2 ? " EQ" : "", value & 1 ? " SO" : "");
    } else return 0;
    return 1;
}

static int sparc_detail(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row, char text[32])
{
    const char *name = row->name;
    int wide = arch == XXWIDGETS_DEBUGGER_ARCH_SPARC64;
    xxwidgets_debugger_gpr gpr;
    if (!strcmp(name, "NPC")) strcpy(text, "Next program counter");
    else if (!strcmp(name, "SP")) strcpy(text, wide ? "Effective SP = O6 + 2047" : "Effective SP = O6");
    else if (!strcmp(name, "FSR")) strcpy(text, "Floating-point status");
    else if (!strcmp(name, "Y")) strcpy(text, "Multiply/divide high word");
    else if (!strcmp(name, "CCR")) {
        unsigned v = (unsigned)strtoul(row->value, NULL, 16);
        snprintf(text, 32, "ICC=%c%c%c%c", v & 8 ? 'N' : '-', v & 4 ? 'Z' : '-', v & 2 ? 'V' : '-', v & 1 ? 'C' : '-');
        if (wide) snprintf(text + 8, 24, " XCC=%c%c%c%c", v & 128 ? 'N' : '-', v & 64 ? 'Z' : '-', v & 32 ? 'V' : '-', v & 16 ? 'C' : '-');
    } else if (!strcmp(name, "ICC")) strcpy(text, "CCR[3:0] 32-bit NZVC");
    else if (!strcmp(name, "XCC") && wide) strcpy(text, "CCR[7:4] 64-bit NZVC");
    else if (xxwidgets_debugger_describe_gpr(arch, name, &gpr) && gpr.index < 32) {
        static const char *const groups[] = {"global", "outgoing", "local", "incoming"};
        const char *role = groups[gpr.index / 8];
        if (!gpr.index) role = "constant zero";
        else if (gpr.index == 14) role = wide ? "biased stack pointer" : "stack pointer";
        else if (gpr.index == 15) role = "outgoing call link";
        else if (gpr.index == 30) role = wide ? "FP (biased)" : "FP";
        else if (gpr.index == 31) role = "incoming call link";
        snprintf(text, 32, "R%u / %s", gpr.index, role);
    } else {
        static const char *const labels[] = {"Carry", "Overflow", "Zero", "Negative"};
        for (size_t i = 0; i < (wide ? 10u : 5u); ++i) {
            if (strcmp(name, sparc_fields[i].name)) continue;
            unsigned shift = sparc_fields[i].shift;
            snprintf(text, 32, "CCR[%u] %s", shift, labels[shift % 4]);
            return 1;
        }
        return 0;
    }
    return 1;
}

static int cil_detail(const char *name, char text[32])
{
    if (!strcmp(name, "METHOD")) strcpy(text, "Method start");
    else if (!strcmp(name, "TOKEN")) strcpy(text, "Method metadata token");
    else if (!strcmp(name, "ARGS")) strcpy(text, "Argument count");
    else if (!strcmp(name, "LOCALS")) strcpy(text, "Local count");
    else if (!strcmp(name, "DEPTH")) strcpy(text, "Evaluation stack depth");
    else if (!strcmp(name, "OMITTED")) strcpy(text, "Slots outside this view");
    else {
        const char *type = strchr(name, '.');
        if (!type || type <= name + 1 || type - name > 6 || !strchr("ALS", *name)) return 0;
        const char *group = *name == 'A' ? "Argument" : *name == 'L' ? "Local" : "Evaluation slot";
        snprintf(text, 32, "%s %.*s", group, (int)(type - name - 1), name + 1);
    }
    return 1;
}

static int flag_detail(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row, char text[32])
{
    static const char *const x86[32] = {
        "Carry", NULL, "Parity", NULL, "Auxiliary carry", NULL, "Zero", "Sign",
        "Trap", "Interrupt enable", "Direction", "Overflow", "I/O privilege", NULL, "Nested task", NULL,
        "Resume", "Virtual 8086", "Alignment check", "Virtual interrupt", "Virtual IRQ pending", "ID"
    };
    static const char *const arm32[32] = {
        [0] = "Processor mode", [5] = "Thumb state", [6] = "FIQ mask", [7] = "IRQ mask",
        [8] = "Async abort mask", [9] = "Data endianness", [16] = "SIMD comparison",
        [27] = "Saturation", [28] = "Overflow", [29] = "Carry", [30] = "Zero", [31] = "Negative"
    };
    static const char *const arm64[32] = {
        [0] = "Stack pointer select", [2] = "Exception level", [6] = "FIQ mask", [7] = "IRQ mask",
        [8] = "SError mask", [9] = "Debug mask", [28] = "Overflow", [29] = "Carry", [30] = "Zero", [31] = "Negative"
    };
    const char *const *labels = arch == XXWIDGETS_DEBUGGER_ARCH_ARM32 ? arm32 : arch == XXWIDGETS_DEBUGGER_ARCH_ARM64 ? arm64 : x86;
    xxwidgets_debugger_register_info info;
    if (!xxwidgets_debugger_describe_register(arch, row, &info) || info.kind != XXWIDGETS_REG_FIELD ||
        info.shift >= 32 || !labels[info.shift]) return 0;
    int n = info.bits == 1
        ? snprintf(text, 32, "%s[%u] %s", info.parent, info.shift, labels[info.shift])
        : snprintf(text, 32, "%s[%u:%u] %s", info.parent, info.shift + info.bits - 1, info.shift, labels[info.shift]);
    return n > 0 && n < 32;
}

int xxwidgets_debugger_retro_detail(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row, char text[32])
{
    if (arch == XXWIDGETS_DEBUGGER_ARCH_DALVIK) {
        if (!strcmp(row->name, "METHOD")) strcpy(text, "Method start");
        else if (!strcmp(row->name, "VCOUNT")) strcpy(text, "Register word count");
        else if (!strcmp(row->name, "OMITTED")) strcpy(text, "Words outside this view");
        else return 0;
        return 1;
    }
    if (arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 || arch == XXWIDGETS_DEBUGGER_ARCH_X86_32 ||
        arch == XXWIDGETS_DEBUGGER_ARCH_X86_64 || arch == XXWIDGETS_DEBUGGER_ARCH_ARM32 ||
        arch == XXWIDGETS_DEBUGGER_ARCH_ARM64) return flag_detail(arch, row, text);
    if (arch == XXWIDGETS_DEBUGGER_ARCH_CIL32 || arch == XXWIDGETS_DEBUGGER_ARCH_CIL64) return cil_detail(row->name, text);
    if (arch == XXWIDGETS_DEBUGGER_ARCH_SPARC32 || arch == XXWIDGETS_DEBUGGER_ARCH_SPARC64) return sparc_detail(arch, row, text);
    if (arch == XXWIDGETS_DEBUGGER_ARCH_PPC32 || arch == XXWIDGETS_DEBUGGER_ARCH_PPC64) return ppc_detail(arch, row, text);
    int cpm = arch == XXWIDGETS_DEBUGGER_ARCH_Z80 || arch == XXWIDGETS_DEBUGGER_ARCH_8080;
    int motorola = arch == XXWIDGETS_DEBUGGER_ARCH_MC6800 || arch == XXWIDGETS_DEBUGGER_ARCH_MC6809;
    int m68k = arch == XXWIDGETS_DEBUGGER_ARCH_M68K;
    if (!cpm && !motorola && !m68k && arch != XXWIDGETS_DEBUGGER_ARCH_MOS6502) return 0;
    const char *name = row->name, *value = row->value, *parent;
    size_t count;
    const xxwidgets_debugger_field *fields = status_fields(arch, &count, &parent);
    if (!strcmp(name, parent)) {
        size_t digits = m68k ? 4 : 2;
        if (strlen(value) != digits || strspn(value, "0123456789ABCDEFabcdef") != digits) return 0;
        unsigned flags = (unsigned)strtoul(value, NULL, 16);
        size_t used = 0;
        for (size_t i = 0; i < count; ++i) {
            unsigned field = (flags >> fields[i].shift) & fields[i].mask;
            if (fields[i].mask == 1 && !field) continue;
            const char *separator = used ? " " : "";
            int n = fields[i].mask == 1 ? snprintf(text + used, 32 - used, "%s%s", separator, fields[i].name)
                                        : snprintf(text + used, 32 - used, "%s%s=%u", separator, fields[i].name, field);
            if (n < 0 || (size_t)n >= 32 - used) return 0;
            used += (size_t)n;
        }
        if (!used) strcpy(text, "No flags set");
        return 1;
    }
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(name, fields[i].name)) continue;
        /* Index by physical bit position, independent of row ordering. */
        static const char *const z80[8] = {"Carry", "Subtract", "Parity/overflow", NULL, "Half carry", NULL, "Zero", "Sign"};
        static const char *const i8080[8] = {"Carry", NULL, "Parity", NULL, "Auxiliary carry", NULL, "Zero", "Sign"};
        static const char *const mos[8] = {"Carry", "Zero", "Interrupt disable", "Decimal mode", NULL, NULL, "Overflow", "Negative"};
        static const char *const m680x[8] = {"Carry", "Overflow", "Zero", "Negative", "IRQ mask", "Half carry", "FIRQ mask", "Entire state"};
        if (m68k) {
            static const char *const meanings[16] = {
                "Carry", "Overflow", "Zero", "Negative", "Extend", NULL, NULL, NULL,
                "Interrupt priority", NULL, NULL, NULL, NULL, "Supervisor", NULL, "Trace"
            };
            unsigned bit = fields[i].shift;
            if (bit >= 16 || !meanings[bit]) return 0;
            if (fields[i].mask == 7) snprintf(text, 32, "SR[10:8] %s", meanings[bit]);
            else snprintf(text, 32, "SR[%u] %s", bit, meanings[bit]);
            return 1;
        }
        const char *const *labels = fields == z80_fields ? z80 : fields == i8080_fields ? i8080 : motorola ? m680x : mos;
        unsigned bit = fields[i].shift;
        if (bit >= 8 || !labels[bit]) return 0;
        snprintf(text, 32, "%s[%u] %s", parent, bit, labels[bit]);
        return 1;
    }
    if (m68k) {
        if (!strcmp(name, "USP")) strcpy(text, "User stack");
        else if (!strcmp(name, "SSP")) strcpy(text, "Supervisor stack");
        else return 0;
        return 1;
    }
    const char *pair = NULL;
    if (cpm) {
        for (unsigned i = 0; i < 4; ++i)
            if (!strcmp(name, z80_pairs[i])) pair = z80_pairs[i];
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_MC6809 && !strcmp(name, "D")) pair = "AB";
    if (pair && strlen(value) == 4 && strspn(value, "0123456789ABCDEFabcdef") == 4) {
        snprintf(text, 32, "%c=%.2s %c=%.2s", pair[0], value, pair[1], value + 2);
        return 1;
    }
    if (!strcmp(name, "S") && !cpm) {
        strcpy(text, arch == XXWIDGETS_DEBUGGER_ARCH_MC6809 ? "System stack" : "Next push slot");
        return 1;
    }
    if (arch == XXWIDGETS_DEBUGGER_ARCH_MC6809 && (!strcmp(name, "U") || !strcmp(name, "DP"))) {
        strcpy(text, *name == 'U' ? "User stack" : "Direct page");
        return 1;
    }
    return 0;
}

const char *xxwidgets_debugger_riscv_alias(xxwidgets_debugger_arch arch, const char *row_name)
{
    static const char *const integer[] = {
        "X0", "X1", "X2", "X3", "X4", "X5", "X6", "X7", "X8", "X9", "X10", "X11", "X12", "X13", "X14", "X15",
        "X16", "X17", "X18", "X19", "X20", "X21", "X22", "X23", "X24", "X25", "X26", "X27", "X28", "X29", "X30", "X31"
    };
    static const char *const floating[] = {
        "FT0", "FT1", "FT2", "FT3", "FT4", "FT5", "FT6", "FT7", "FS0", "FS1", "FA0", "FA1", "FA2", "FA3", "FA4", "FA5",
        "FA6", "FA7", "FS2", "FS3", "FS4", "FS5", "FS6", "FS7", "FS8", "FS9", "FS10", "FS11", "FT8", "FT9", "FT10", "FT11"
    };
    if (!row_name || (arch != XXWIDGETS_DEBUGGER_ARCH_RISCV32 && arch != XXWIDGETS_DEBUGGER_ARCH_RISCV64)) return NULL;
    unsigned index;
    if (*row_name == 'F' && register_number(row_name + 1, 31, &index)) return floating[index];
    for (index = 0; index < 32; ++index)
        if (!strcmp(row_name, riscv_names[index])) return integer[index];
    return NULL;
}

static void riscv_summary(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row, char text[48])
{
    static const char *const rounding[] = {"RNE", "RTZ", "RDN", "RUP", "RMM", "Reserved 5", "Reserved 6", "Reserved 7"};
    static const char *const exceptions[] = {"Inexact", "Underflow", "Overflow", "Divide by zero", "Invalid operation"};
    const char *name = row->name;
    xxwidgets_debugger_gpr gpr;
    unsigned index;
    if (xxwidgets_debugger_describe_gpr(arch, name, &gpr)) {
        const char *role;
        switch (gpr.index) {
            case 0: role = "constant zero"; break;
            case 1: role = "return address"; break;
            case 2: role = NULL; break; /* Already described as the stack pointer. */
            case 3: role = "global pointer"; break;
            case 4: role = "thread pointer"; break;
            case 8: role = "FP / saved"; break;
            case 10: case 11: role = "argument / return value"; break;
            default:
                if (gpr.index >= 12 && gpr.index <= 17) role = "argument";
                else if (gpr.index == 9 || (gpr.index >= 18 && gpr.index <= 27)) role = "saved";
                else role = "temporary";
        }
        snprintf(text, 48, "X%u%s%s", gpr.index, role ? " / " : "", role ? role : "");
    } else if (*name == 'F' && register_number(name + 1, 31, &index)) {
        const char *alias = xxwidgets_debugger_riscv_alias(arch, name);
        const char *role = alias[1] == 'T' ? "temporary" : alias[1] == 'S' ? "saved" :
                           index < 12 ? "argument / return value" : "argument";
        snprintf(text, 48, "%s / %s", alias, role);
    } else if (!strcmp(name, "FCSR") || !strcmp(name, "FRM")) {
        unsigned value = (unsigned)strtoul(row->value, NULL, 16);
        if (!strcmp(name, "FRM")) snprintf(text, 48, "Rounding mode %s", rounding[value & 7]);
        else snprintf(text, 48, "FRM=%s%s%s%s%s%s", rounding[(value >> 5) & 7], value & 16 ? " NV" : "",
                      value & 8 ? " DZ" : "", value & 4 ? " OF" : "", value & 2 ? " UF" : "", value & 1 ? " NX" : "");
    } else {
        for (size_t i = 0; i < sizeof(riscv_fields) / sizeof(*riscv_fields); ++i) {
            if (!strcmp(name, riscv_fields[i].name) && riscv_fields[i].shift < 5)
                snprintf(text, 48, "%s", exceptions[riscv_fields[i].shift]);
        }
    }
}

int xxwidgets_debugger_dalvik_parameter(const xxwidgets_debugger_cpu_snapshot *cpu, const char *name, unsigned *index)
{
    xxwidgets_debugger_gpr reg;
    if (!cpu || cpu->arch != XXWIDGETS_DEBUGGER_ARCH_DALVIK || !index ||
        !xxwidgets_debugger_describe_gpr(cpu->arch, name, &reg)) return 0;
    unsigned count = cpu->regs.dalvik.count, inputs = cpu->regs.dalvik.input_words;
    if (inputs > count || reg.index < count - inputs || reg.index >= count) return 0;
    *index = reg.index - (count - inputs);
    return 1;
}

static xxwidgets_status register_summary(xxwidgets_debugger_arch arch, const xxwidgets_debugger_cpu_snapshot *cpu,
                                         const xxwidgets_debugger_register *row, char *text, size_t capacity)
{
    static const char *const classes[] = {
        "General", "Program counter", "Stack pointer", "Status", "Field", "Segment", "Segment base",
        "Debug", "Floating point", "Vector", "Control", "Accumulator"
    };
    xxwidgets_debugger_register_info info;
    if (!text || !xxwidgets_debugger_describe_register(arch, row, &info)) return XXWIDGETS_INVALID_ARGUMENT;
    char result[192];
    if (!info.available && (arch == XXWIDGETS_DEBUGGER_ARCH_CIL32 || arch == XXWIDGETS_DEBUGGER_ARCH_CIL64)) {
        char slot[32];
        if (!cil_detail(row->name, slot)) return XXWIDGETS_INVALID_ARGUMENT;
        int length = snprintf(result, sizeof(result), "%s (%s)", slot, strstr(row->name, ".REF") ? "managed reference" : "uninitialized");
        if (length < 0 || (size_t)length >= capacity || (size_t)length >= sizeof(result)) return XXWIDGETS_BUFFER_TOO_SMALL;
        memcpy(text, result, (size_t)length + 1);
        return XXWIDGETS_OK;
    }
    int n = snprintf(result, sizeof(result), "%s (%u-bit)", classes[info.kind], info.bits);
    if (info.parent) {
        if (info.bits == 1) n = snprintf(result, sizeof(result), "%s[%u] (1-bit)", info.parent, info.shift);
        else n = snprintf(result, sizeof(result), "%s[%u:%u] (%u-bit)", info.parent, info.shift + info.bits - 1, info.shift, info.bits);
    } else if (arch == XXWIDGETS_DEBUGGER_ARCH_SPU && info.kind == XXWIDGETS_REG_VECTOR && strlen(row->value) == 32) {
        n += snprintf(result + n, sizeof(result) - n, "\nR%s=0x%.8s", row->name + 1, row->value);
    } else if (info.kind == XXWIDGETS_REG_GENERAL || info.kind == XXWIDGETS_REG_SP) {
        xxwidgets_debugger_gpr gpr;
        size_t length = strlen(row->value);
        if (xxwidgets_debugger_describe_gpr(arch, row->name, &gpr) && length == gpr.bits / 4 &&
            strspn(row->value, "0123456789ABCDEFabcdef") == length) {
            if (arch == XXWIDGETS_DEBUGGER_ARCH_ARM64) {
                char alias[8];
                if (gpr.index == 31) strcpy(alias, "WSP");
                else snprintf(alias, sizeof(alias), "W%u", gpr.index);
                n += snprintf(result + n, sizeof(result) - n, "\n%s=0x%s", alias, row->value + 8);
            } else if (arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 || arch == XXWIDGETS_DEBUGGER_ARCH_X86_32 ||
                       arch == XXWIDGETS_DEBUGGER_ARCH_X86_64) {
                for (unsigned bits = info.bits / 2; bits >= 8; bits /= 2) {
                    if (bits == 8 && gpr.index >= 4 && info.bits != 64) break;
                    const char *alias = xxwidgets_debugger_x86_alias(gpr.index, bits, 0);
                    n += snprintf(result + n, sizeof(result) - n, "%s%s=0x%s", bits == info.bits / 2 ? "\n" : "  ",
                                  alias, row->value + length - bits / 4);
                }
                const char *high = xxwidgets_debugger_x86_alias(gpr.index, 8, 8);
                if (high) n += snprintf(result + n, sizeof(result) - n, "  %s=0x%.2s", high, row->value + length - 4);
            }
        }
    }
    if (arch == XXWIDGETS_DEBUGGER_ARCH_RISCV32 || arch == XXWIDGETS_DEBUGGER_ARCH_RISCV64) {
        char abi[48] = {0};
        riscv_summary(arch, row, abi);
        if (*abi && n >= 0 && (size_t)n < sizeof(result)) n += snprintf(result + n, sizeof(result) - n, "\n%s", abi);
    }
    unsigned parameter;
    if (n >= 0 && (size_t)n < sizeof(result) && xxwidgets_debugger_dalvik_parameter(cpu, row->name, &parameter))
        n += snprintf(result + n, sizeof(result) - n, "\nP%u / incoming word", parameter);
    char detail[32];
    if (n >= 0 && (size_t)n < sizeof(result) && xxwidgets_debugger_retro_detail(arch, row, detail)) {
        if (info.kind == XXWIDGETS_REG_FIELD) n = snprintf(result, sizeof(result), "%s (%u-bit)", detail, (unsigned)info.bits);
        else n += snprintf(result + n, sizeof(result) - n, "\n%s", detail);
    }
    if (n < 0 || (size_t)n >= capacity || (size_t)n >= sizeof(result)) return XXWIDGETS_BUFFER_TOO_SMALL;
    memcpy(text, result, (size_t)n + 1);
    return XXWIDGETS_OK;
}

xxwidgets_status xxwidgets_debugger_register_summary(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row,
                                                    char *text, size_t capacity)
{
    return register_summary(arch, NULL, row, text, capacity);
}

xxwidgets_status xxwidgets_debugger_snapshot_summary(const xxwidgets_debugger_cpu_snapshot *cpu, const xxwidgets_debugger_register *row,
                                                     char *text, size_t capacity)
{
    if (!cpu) return XXWIDGETS_INVALID_ARGUMENT;
    return register_summary(cpu->arch, cpu, row, text, capacity);
}
