/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets_debugger_arch_internal.h"
#include <string.h>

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

xxwidgets_status xxwidgets_debugger_add_fields(xxwidgets_debugger_register_rows *rows, uint64_t value,
                                              const xxwidgets_debugger_field *fields, size_t count)
{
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

const xxwidgets_debugger_view_profile *xxwidgets_debugger_view_for_arch(xxwidgets_debugger_arch arch)
{
    static const xxwidgets_debugger_view_profile profiles[] = {
        {XXWIDGETS_DEBUGGER_ARCH_X86_16, "x86 16-bit", "CS:IP", "SS:SP", "BP", 2, xxwidgets_debugger_format_x86, x86_frame, "BP", 4, stack_16},
        {XXWIDGETS_DEBUGGER_ARCH_X86_32, "x86", "EIP", "ESP", "EBP", 4, xxwidgets_debugger_format_x86, x86_frame, "BP", 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_X86_64, "x86-64", "RIP", "RSP", "RBP", 8, xxwidgets_debugger_format_x86, x86_frame, "BP", 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_ARM32, "ARM32", "PC", "SP", NULL, 4, arm32_rows, NULL, NULL, 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_ARM64, "AArch64", "PC", "SP", "X29", 8, arm64_rows, arm64_frame, "FP", 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_MIPS32, "MIPS32 o32", "PC", "SP", "FP", 4, mips_rows, mips_frame, "FP", 4, stack_32},
        {XXWIDGETS_DEBUGGER_ARCH_MIPS64, "MIPS64 n64", "PC", "SP", "FP", 8, mips_rows, mips_frame, "FP", 8, stack_64},
        {XXWIDGETS_DEBUGGER_ARCH_M68K, "M68K", "PC", "A7", NULL, 4, m68k_rows, NULL, NULL, 4, stack_32}
    };
    for (size_t i = 0; i < sizeof(profiles) / sizeof(*profiles); ++i)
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
