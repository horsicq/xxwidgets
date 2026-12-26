/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_DEBUGGER_ARCH_H
#define XXWIDGETS_DEBUGGER_ARCH_H

#include "xxwidgets/xxwidgets_debugger.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xxwidgets_debugger_arch {
    XXWIDGETS_DEBUGGER_ARCH_UNKNOWN = 0,
    XXWIDGETS_DEBUGGER_ARCH_X86_16,
    XXWIDGETS_DEBUGGER_ARCH_X86_32,
    XXWIDGETS_DEBUGGER_ARCH_X86_64,
    XXWIDGETS_DEBUGGER_ARCH_ARM32,
    XXWIDGETS_DEBUGGER_ARCH_ARM64,
    XXWIDGETS_DEBUGGER_ARCH_M68K,
    XXWIDGETS_DEBUGGER_ARCH_MIPS32,
    XXWIDGETS_DEBUGGER_ARCH_MIPS64,
    XXWIDGETS_DEBUGGER_ARCH_Z80,
    XXWIDGETS_DEBUGGER_ARCH_8080,
    XXWIDGETS_DEBUGGER_ARCH_PPC32,
    XXWIDGETS_DEBUGGER_ARCH_PPC64,
    XXWIDGETS_DEBUGGER_ARCH_IA64,
    XXWIDGETS_DEBUGGER_ARCH_SPU,
    XXWIDGETS_DEBUGGER_ARCH_MOS6502,
    XXWIDGETS_DEBUGGER_ARCH_MC6800,
    XXWIDGETS_DEBUGGER_ARCH_MC6809,
    XXWIDGETS_DEBUGGER_ARCH_DALVIK,
    XXWIDGETS_DEBUGGER_ARCH_CIL32,
    XXWIDGETS_DEBUGGER_ARCH_CIL64,
    XXWIDGETS_DEBUGGER_ARCH_RISCV32,
    XXWIDGETS_DEBUGGER_ARCH_RISCV64,
    XXWIDGETS_DEBUGGER_ARCH_SPARC32,
    XXWIDGETS_DEBUGGER_ARCH_SPARC64
} xxwidgets_debugger_arch;

#define XXWIDGETS_DEBUGGER_X86_NO_DEBUG_REGISTERS 1u

/* gpr[] follows x86 encoding order, matching xxdebug: AX/CX/DX/BX/SP/BP/SI/DI,
 * then R8..R15. Narrow modes use the low 16 or 32 bits. seg[] and seg_base[]
 * are ES/CS/SS/DS/FS/GS. ip is the instruction offset; pc and seg_base[] are
 * linear addresses. dr[] contains DR0..DR7 (DR4/DR5 are reserved). No xxdebug
 * dependency is needed to populate these snapshots. */
typedef struct xxwidgets_debugger_x86_state {
    uint64_t gpr[16];
    uint64_t ip, pc, flags;
    uint16_t seg[6];
    uint64_t seg_base[6], dr[8];
    /* Set NO_DEBUG_REGISTERS when a provider cannot read DR0..DR7. Such
     * rows are omitted, rather than presenting fabricated zero values. */
    unsigned unavailable;
    /* Optional little-endian FXSAVE image. Only the x87, MXCSR and XMM
     * fields are consumed. Leave has_fxsave zero for scalar-only sources. */
    int has_fxsave;
    uint8_t fxsave[512];
} xxwidgets_debugger_x86_state;

/* r[13] is SP, r[14] is LR, r[15] is PC. cpsr also carries the Thumb state.
 * Set has_vfp nonzero when D0..D31 and FPSCR are available. d[] contains raw
 * 64-bit register bits; VFP values are presented as hexadecimal bits. */
typedef struct xxwidgets_debugger_arm32_state {
    uint32_t r[16], cpsr;
    int has_vfp;
    uint64_t d[32];
    uint32_t fpscr;
} xxwidgets_debugger_arm32_state;

/* x[29] is FP and x[30] is LR. Set has_simd nonzero when V0..V31 and FPSR/FPCR
 * are available. v[] contains little-endian bytes of each 128-bit register,
 * independent of the host byte order. ARM64e uses this same presentation. */
typedef struct xxwidgets_debugger_arm64_state {
    uint64_t x[31], sp, pc;
    uint32_t cpsr, fpsr, fpcr;
    int has_simd;
    uint8_t v[32][16];
} xxwidgets_debugger_arm64_state;

/* MC68000 uses big-endian 32-bit words; A7 is the active stack pointer. */
typedef struct xxwidgets_debugger_m68k_state {
    uint32_t d[8], a[8], pc, usp, ssp;
    uint16_t sr;
    uint64_t memory_end; /* Exclusive flat-map limit, zero if unknown. */
} xxwidgets_debugger_m68k_state;

/* Shared o32/n64 snapshot. o32 values are zero-extended. */
typedef struct xxwidgets_debugger_mips_state {
    uint64_t gpr[32], pc, hi, lo;
} xxwidgets_debugger_mips_state;

typedef enum xxwidgets_debugger_cil_kind {
    XXWIDGETS_CIL_UNINITIALIZED, XXWIDGETS_CIL_I4, XXWIDGETS_CIL_I8, XXWIDGETS_CIL_F64,
    XXWIDGETS_CIL_OBJECT, XXWIDGETS_CIL_NATIVE, XXWIDGETS_CIL_BYREF
} xxwidgets_debugger_cil_kind;

typedef struct xxwidgets_debugger_cpu_snapshot {
    xxwidgets_debugger_arch arch;
    union {
        xxwidgets_debugger_x86_state x86;
        xxwidgets_debugger_arm32_state arm32;
        xxwidgets_debugger_arm64_state arm64;
        xxwidgets_debugger_m68k_state m68k;
        xxwidgets_debugger_mips_state mips;
        struct {
            uint64_t gr[128], br[8], ip, predicates, pfs;
            uint8_t sof, sol; /* Only R32..R(31+sof) are active. */
        } ia64;
        struct {
            uint8_t gpr[128][16]; /* Big-endian vectors, preferred word at byte zero. */
            uint32_t pc, stop_code;
        } spu;
        struct {
            uint16_t pc;
            uint8_t a, x, y, s, p; /* S is the next free offset in page 1. */
        } mos6502;
        struct {
            uint16_t pc, s, x, y, u;
            uint8_t a, b, cc, dp;
        } m680x;
        struct {
            uint32_t pc, sp, method_base, code_size, image_base, image_size, v[128];
            uint16_t count, stack_words; /* Full count. Snapshot covers the first 128 words. */
            uint16_t input_words; /* P0 starts at count - input_words. */
        } dalvik;
        struct {
            uint32_t pc, sp, method_base, token;
            uint32_t counts[3], first[3], shown[3], stack_words;
            uint64_t bits[128]; /* Arguments, locals and top evaluation slots. */
            uint8_t kinds[128];
        } cil;
        struct {
            uint64_t gpr[32], pc, lr, ctr;
            uint32_t cr, xer;
        } ppc;
        struct {
            uint64_t x[32], pc, f[32];
            uint32_t fcsr;
        } riscv;
        struct {
            uint64_t pc, npc, sp, r[32], y, fsr;
            uint32_t f[64], ccr;
        } sparc;
        struct {
            uint16_t pair[7]; /* AF, BC, DE, HL, SP, IX, IY */
            uint16_t pc;
        } z80;
    } regs;
} xxwidgets_debugger_cpu_snapshot;

#define XXWIDGETS_DEBUGGER_REGISTER_ROW_CAPACITY 144u
#define XXWIDGETS_DEBUGGER_REGISTER_NAME_CAPACITY 12u
#define XXWIDGETS_DEBUGGER_REGISTER_VALUE_CAPACITY 33u

/* General-purpose register names map to the row of the containing register.
 * index follows the CPU snapshot arrays (A7 = 15 on M68K, SP = 31 on ARM64).
 * SPU Rn is the preferred scalar Vn[127:96]. Use read_gpr for extraction.
 * zero_extend describes a narrow write, not permission to change the target. */
typedef struct xxwidgets_debugger_gpr {
    char row_name[XXWIDGETS_DEBUGGER_REGISTER_NAME_CAPACITY];
    unsigned index, bits, shift, parent_bits;
    int zero_extend;
} xxwidgets_debugger_gpr;

/* Alternate spelling of a displayed RISC-V register, e.g. A0 -> X10 or F10 -> FA0.
 * The returned name is static. Other rows and architectures return NULL. */
XXWIDGETS_API const char *xxwidgets_debugger_riscv_alias(xxwidgets_debugger_arch arch, const char *row_name);

/* ASCII names are case-insensitive. Unknown or unavailable aliases return
 * zero and leave the output untouched. read_gpr returns the raw subfield,
 * without address translation (e.g. SP on a segmented target). */
XXWIDGETS_API int xxwidgets_debugger_describe_gpr(xxwidgets_debugger_arch arch, const char *name, xxwidgets_debugger_gpr *out);
XXWIDGETS_API int xxwidgets_debugger_read_gpr(const xxwidgets_debugger_cpu_snapshot *cpu, const char *name, xxwidgets_debugger_gpr *out, uint64_t *value);

/* Storage for formatted rows: every name/value pointer references this same
 * object's buffers. Do not shallow-copy or move a populated result; format
 * into the destination again instead. The table setters deep-copy its rows,
 * so this storage may be released immediately after a successful setter. */
typedef struct xxwidgets_debugger_register_rows {
    size_t count;
    xxwidgets_debugger_register rows[XXWIDGETS_DEBUGGER_REGISTER_ROW_CAPACITY];
    char names[XXWIDGETS_DEBUGGER_REGISTER_ROW_CAPACITY][XXWIDGETS_DEBUGGER_REGISTER_NAME_CAPACITY];
    char values[XXWIDGETS_DEBUGGER_REGISTER_ROW_CAPACITY][XXWIDGETS_DEBUGGER_REGISTER_VALUE_CAPACITY];
} xxwidgets_debugger_register_rows;

/* Immutable CPU-specific implementation shared by project preview, Registers
 * and Stack. A running session always resolves its own snapshot architecture.
 * NULL frame means that no unambiguous frame register is available. */
typedef struct xxwidgets_debugger_view_profile {
    xxwidgets_debugger_arch arch;
    const char *name, *pc, *sp, *frame;
    size_t word_size;
    xxwidgets_status (*registers)(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *rows);
    int (*frame_address)(const xxwidgets_debugger_cpu_snapshot *cpu, uint64_t *address);
    const char *frame_alias; /* Stack expression token, independent of the physical register name. */
    size_t address_size;      /* Linear address bytes, distinct from a stack slot. */
    xxwidgets_status (*stack_word)(int big_endian, const unsigned char *bytes, size_t available, char value[17]);
} xxwidgets_debugger_view_profile;

/* One default profile per architecture. The returned array has static
 * lifetime. Use view_for_cpu for execution-state variants such as Thumb. */
XXWIDGETS_API const xxwidgets_debugger_view_profile *xxwidgets_debugger_view_profiles(size_t *count);

XXWIDGETS_API const xxwidgets_debugger_view_profile *xxwidgets_debugger_view_for_arch(xxwidgets_debugger_arch arch);

/* Mode-specific factory and current model identity. Profiles have static lifetime.
 * A table populated with raw rows or cleared has no attached CPU profile.
 * The native control stays alive when a session replaces its CPU-specific model. */
XXWIDGETS_API const xxwidgets_debugger_view_profile *xxwidgets_debugger_view_for_cpu(const xxwidgets_debugger_cpu_snapshot *cpu);
XXWIDGETS_API const xxwidgets_debugger_view_profile *xxwidgets_debugger_table_profile(const xxwidgets_widget *widget, int *big_endian);

/* Metadata for a canonical register row emitted by format_registers.
 * Bit fields point to the owning status register. Availability describes
 * the snapshot value (empty x87 slots have no value), never edit rights. */
typedef enum xxwidgets_debugger_register_class {
    XXWIDGETS_REG_GENERAL, XXWIDGETS_REG_PC, XXWIDGETS_REG_SP, XXWIDGETS_REG_STATUS,
    XXWIDGETS_REG_FIELD, XXWIDGETS_REG_SEGMENT, XXWIDGETS_REG_SEGMENT_BASE,
    XXWIDGETS_REG_DEBUG, XXWIDGETS_REG_FLOAT, XXWIDGETS_REG_VECTOR, XXWIDGETS_REG_CONTROL,
    XXWIDGETS_REG_ACCUMULATOR
} xxwidgets_debugger_register_class;

typedef struct xxwidgets_debugger_register_info {
    xxwidgets_debugger_register_class kind;
    unsigned bits, shift;
    const char *parent; /* Static name for a bit field, NULL otherwise. */
    int available;
} xxwidgets_debugger_register_info;

XXWIDGETS_API int xxwidgets_debugger_describe_register(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row,
                                                       xxwidgets_debugger_register_info *out);
/* Compact bit ranges and subregister values for tooltips and text views.
 * Input values use the unmodified hexadecimal representation from the CPU. */
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_register_summary(xxwidgets_debugger_arch arch, const xxwidgets_debugger_register *row,
                                                                  char *text, size_t capacity);

/* Frame-dependent aliases are resolved only for visible register words. */
XXWIDGETS_API int xxwidgets_debugger_dalvik_parameter(const xxwidgets_debugger_cpu_snapshot *cpu, const char *name, unsigned *index);
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_snapshot_summary(const xxwidgets_debugger_cpu_snapshot *cpu, const xxwidgets_debugger_register *row,
                                                     char *text, size_t capacity);

/* Pure formatting, with no UI/session/backend access. Values are uppercase,
 * fixed-width hexadecimal without a prefix (empty x87 slots show "empty"); row flags start at zero. Unknown
 * architectures and NULL arguments return INVALID_ARGUMENT. Failure leaves
 * output unchanged. Hosts may add CHANGED markers before setting the rows. */
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_format_registers(const xxwidgets_debugger_cpu_snapshot *cpu, xxwidgets_debugger_register_rows *output);

/* Convenience setters for a standalone Registers widget or the currently
 * installed Registers pane. They format and deep-copy a snapshot on the UI
 * thread, following the normal table/composite setter rules. Other panes,
 * including the architecture-independent Hex view, are unaffected. */
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_registers_set_cpu(xxwidgets_widget *widget, const xxwidgets_debugger_cpu_snapshot *cpu);
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_set_cpu_registers(xxwidgets_debugger *view, const xxwidgets_debugger_cpu_snapshot *cpu);

/* ABI name for a MIPS register, or NULL for an invalid index or architecture. */
XXWIDGETS_API const char *xxwidgets_debugger_mips_gpr_name(xxwidgets_debugger_arch arch, unsigned index);

/* Return the linear SS:BP (x86), X29 (ARM64) or FP (MIPS) register address.
 * This does not imply a valid call frame. A zero return leaves out unchanged. */
XXWIDGETS_API int xxwidgets_debugger_frame_pointer(const xxwidgets_debugger_cpu_snapshot *cpu, uint64_t *out);

/* Returns 1, 2, 4 or 8 bytes, or zero for an unknown architecture. */
XXWIDGETS_API size_t xxwidgets_debugger_arch_word_size(xxwidgets_debugger_arch arch);

/* Bound an automatic stack preview at a known map end. Keep the original
 * request for unknown limits, invalid addresses and partial last slots so
 * providers can report actual faults and partial data. */
XXWIDGETS_API size_t xxwidgets_debugger_stack_window(const xxwidgets_debugger_cpu_snapshot *cpu, uint64_t address, size_t count);

/* Format one stack word in target byte order. bytes holds available bytes
 * starting at the word's lowest address; missing bytes display as "??".
 * available must not exceed word_size. bytes may be NULL only when available
 * is zero. big_endian is zero for little-endian, nonzero for big-endian.
 * value needs 17 bytes (including NUL), even for narrower words. Invalid
 * arguments leave value unchanged. No UI/backend access is performed. */
XXWIDGETS_API xxwidgets_status xxwidgets_debugger_format_stack_word(xxwidgets_debugger_arch arch, int big_endian, const unsigned char *bytes, size_t available,
                                                                    char value[17]);

#ifdef __cplusplus
}
#endif
#endif
