/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets/xxwidgets_debugger_xxdebug.h"
#include "xxfclib/fs/xx_fs.h"
#include "xxfclib/io/xx_io.h"
#include "xxfclib/formats/firmware/srec/xx_srec.h"
#include "xxfclib/formats/executable/com/xx_com.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static uint16_t read16(const unsigned char *p, int little)
{
    return little ? (uint16_t)((uint16_t)p[0] | (uint16_t)p[1] << 8) : (uint16_t)((uint16_t)p[0] << 8 | (uint16_t)p[1]);
}

static uint32_t read32(const unsigned char *p, int little)
{
    return little ? (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24
                  : (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3];
}

static uint64_t read64(const unsigned char *p, int little)
{
    return little ? (uint64_t)read32(p, 1) | (uint64_t)read32(p + 4, 1) << 32 : (uint64_t)read32(p, 0) << 32 | read32(p + 4, 0);
}

static int prg_suffix(const char *path)
{
    size_t length = strlen(path);
    if (length < 4) return 0;
    path += length - 4;
    return path[0] == '.' && (path[1] == 'p' || path[1] == 'P') && (path[2] == 'r' || path[2] == 'R') && (path[3] == 'g' || path[3] == 'G');
}

static int srec_suffix(const char *path)
{
    size_t length = strlen(path);
    if (length < 4) return 0;
    const char *end = path + length;
    if (end[-4] == '.' && (end[-3] == 's' || end[-3] == 'S') && end[-2] == '1' && end[-1] == '9') return 1;
    return length >= 5 && end[-5] == '.' && (end[-4] == 's' || end[-4] == 'S') && (end[-3] == 'r' || end[-3] == 'R') &&
           (end[-2] == 'e' || end[-2] == 'E') && (end[-1] == 'c' || end[-1] == 'C');
}

static int com_suffix(const char *path)
{
    size_t length = strlen(path);
    if (length < 4) return 0;
    path += length - 4;
    return path[0] == '.' && (path[1] == 'c' || path[1] == 'C') && (path[2] == 'o' || path[2] == 'O') && (path[3] == 'm' || path[3] == 'M');
}

#if defined(__linux__) || defined(_WIN32)
static int native_x86(int bits)
{
#if defined(__x86_64__) || defined(_M_X64)
    return bits == 32 || bits == 64;
#elif defined(__i386__) || defined(_M_IX86)
    return bits == 32;
#else
    (void)bits;
    return 0;
#endif
}
#endif

static void native_label(xxwidgets_debugger_project_info *info)
{
#if defined(_WIN32)
    wcscpy(info->native_label, L"Real debugger (Windows)");
#elif defined(__linux__)
    wcscpy(info->native_label, L"Real debugger (Linux)");
#elif defined(__APPLE__)
    wcscpy(info->native_label, L"Real debugger (macOS)");
#else
    wcscpy(info->native_label, L"Real debugger (host)");
#endif
    wcscpy(info->emulator_label, L"Emulator");
}

enum elf_segment_flags { ELF_HAS_LOAD = 1, ELF_HAS_DYNAMIC = 2, ELF_HAS_INTERP = 4 };

static int elf_program_flags(xx_io_device *device, int64_t size, const unsigned char *header, int bits, int little)
{
    uint64_t offset = bits == 64 ? read64(header + 32, little) : read32(header + 28, little);
    unsigned count = read16(header + (bits == 64 ? 56 : 44), little);
    unsigned stride = bits == 64 ? 56 : 32;
    unsigned char type[4];
    int flags = 0;
    if (!count || count > 256 || read16(header + (bits == 64 ? 54 : 42), little) != stride ||
        offset > (uint64_t)size || count * stride > (uint64_t)size - offset) return 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!xx_io_read_at(device, (int64_t)offset + stride * i, type, sizeof(type))) return 0;
        unsigned kind = read32(type, little);
        if (kind == 1) flags |= ELF_HAS_LOAD;
        if (kind == 2) flags |= ELF_HAS_DYNAMIC;
        if (kind == 3) flags |= ELF_HAS_INTERP;
    }
    return flags;
}

static int static_elf_programs(xx_io_device *device, int64_t size, const unsigned char *header, int bits, int little)
{
    return elf_program_flags(device, size, header, bits, little) == ELF_HAS_LOAD;
}

/* Linux PPC64 ELFv1 starts at a function descriptor, which can follow
 * the code segment. Remember executable file ranges until the PC is known. */
static int aligned_elf_entry(xx_io_device *device, int64_t size, const unsigned char *header, int bits, int little, unsigned abi, int *uses_opd)
{
    struct { uint64_t start, bytes; } code[256];
    int wide = bits == 64;
    uint64_t offset = wide ? read64(header + 32, little) : read32(header + 28, little);
    uint64_t pc = wide ? read64(header + 24, little) : read32(header + 24, little);
    unsigned count = read16(header + (wide ? 56 : 44), little), used = 0;
    unsigned stride = wide ? 56 : 32;
    int descriptor = uses_opd && wide && (abi == 1 || (!abi && !little));
    if (count > sizeof(code) / sizeof(*code) || !static_elf_programs(device, size, header, bits, little)) return 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned char ph[56];
        if (!xx_io_read_at(device, (int64_t)offset + stride * i, ph, stride)) return 0;
        if (read32(ph, little) != 1) continue;
        unsigned flags = read32(ph + (wide ? 4 : 24), little);
        uint64_t off = wide ? read64(ph + 8, little) : read32(ph + 4, little);
        uint64_t start = wide ? read64(ph + 16, little) : read32(ph + 8, little);
        uint64_t bytes = wide ? read64(ph + 32, little) : read32(ph + 16, little);
        uint64_t mem = wide ? read64(ph + 40, little) : read32(ph + 20, little);
        if (off > (uint64_t)size || bytes > (uint64_t)size - off || bytes > mem || start > UINT64_MAX - mem) return 0;
        if (descriptor && (abi || !(flags & 1u)) && pc >= start && pc - start < bytes) {
            unsigned char opd[24];
            uint64_t delta = pc - start;
            if ((pc & 7u) || bytes - delta < sizeof(opd) || !xx_io_read_at(device, (int64_t)(off + delta), opd, sizeof(opd))) return 0;
            pc = read64(opd, little);
            *uses_opd = 1;
            descriptor = 0;
        }
        if ((flags & 1u) && bytes >= 4) {
            code[used].start = start;
            code[used++].bytes = bytes;
        }
    }
    if ((abi == 1 && descriptor) || (pc & 3u)) return 0;
    for (unsigned i = 0; i < used; ++i)
        if (pc >= code[i].start && pc - code[i].start <= code[i].bytes - 4) return 1;
    return 0;
}

/* Inspect only the bounded program table. The image loader performs
 * final validation when the user starts a session. */
static int spu_programs(xx_io_device *device, uint64_t size, const unsigned char *header)
{
    uint64_t offset = read32(header + 28, 0);
    uint32_t entry = read32(header + 24, 0), starts[128], ends[128];
    unsigned count = read16(header + 44, 0), used = 0;
    int mapped = 0;
    if ((entry & 3u) || !count || count > 128 || offset < 52 || offset > size || count * 32u > size - offset ||
        read16(header + 42, 0) != 32 || read32(header + 36, 0)) return 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned char ph[32];
        if (!xx_io_read_at(device, (int64_t)offset + 32 * i, ph, sizeof(ph))) return 0;
        uint32_t type = read32(ph, 0);
        if (type == 2 || type == 3) return 0;
        if (type != 1) continue;
        uint32_t off = read32(ph + 4, 0), start = read32(ph + 8, 0);
        uint32_t bytes = read32(ph + 16, 0), mem = read32(ph + 20, 0);
        if (off > size || bytes > size - off || bytes > mem || start > 0x40000u || mem > 0x40000u - start) return 0;
        if (!mem) continue;
        for (unsigned j = 0; j < used; ++j) if (start < ends[j] && starts[j] < start + mem) return 0;
        starts[used] = start;
        ends[used++] = start + mem;
        if ((read32(ph + 24, 0) & 1u) && bytes >= 4 && entry >= start && entry - start <= bytes - 4) mapped = 1;
    }
    return mapped;
}

typedef struct elf_choices {
    xxwidgets_debugger_project_info *info;
    xxwidgets_debugger_project_exports *exports;
    int manual;
} elf_choices;

static int collect_elf_function(void *context, const char *name, uint64_t address)
{
    elf_choices *choices = context;
    xxwidgets_debugger_project_info *info = choices->info;
    xxwidgets_debugger_project_exports *exports = choices->exports;
    (void)address;
    if (!xxwidgets_debugger_project_export_name_valid(name)) return 1;
    /* The original preview API still promises ASCII-only choices. */
    if ((!exports && name[strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.$@")]) ||
        strlen(name) >= (exports ? sizeof(exports->names[0]) : sizeof(info->elf_functions[0]))) {
        choices->manual = 1;
        return 1;
    }
    if (exports) {
        strcpy(exports->names[exports->count++], name);
        return exports->count < sizeof(exports->names) / sizeof(exports->names[0]);
    }
    strcpy(info->elf_functions[info->elf_function_count++], name);
    return info->elf_function_count < sizeof(info->elf_functions) / sizeof(info->elf_functions[0]);
}

static void offer_elf_library(xxwidgets_debugger_project_info *info, xxdebug_status probe, const elf_choices *choices)
{
    int functions = info->elf_function_count || (choices->exports && choices->exports->count);
    wcscpy(info->emulator_label, L"Emulator (ELF initializer)");
    info->elf_initializer = probe == XXDEBUG_OK;
    if (choices->exports) choices->exports->manual_required = choices->manual && !functions && !info->elf_initializer;
    if (info->elf_initializer || functions || choices->manual) {
        info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        if (!info->elf_initializer) wcscpy(info->emulator_label, L"Emulator (ELF function)");
        if (choices->manual && !functions)
            snprintf(info->message, sizeof(info->message), "Enter --export=NAME first in Arguments to select a long ELF function name.");
        else if (functions)
            snprintf(info->message, sizeof(info->message), "Select a function compatible with (argc, argv, envp).\nFor other exports, put --export=NAME first in Arguments.");
    }
    else if (probe == XXDEBUG_E_NOT_FOUND)
        snprintf(info->message, sizeof(info->message), "No ELF initializer. Open the executable that loads this library.");
    else
        snprintf(info->message, sizeof(info->message), "Cannot start this ET_DYN library alone. Open the executable that loads it.");
}

static void probe_elf(const char *program, xx_io_device *device, int64_t size, const unsigned char *header, size_t got, int native_available,
                      int emulator_available, xxwidgets_debugger_project_info *info, xxwidgets_debugger_project_exports *exports)
{
    elf_choices choices = {info, exports, 0};
    int bits = got > 4 && header[4] == 1 ? 32 : got > 4 && header[4] == 2 ? 64 : 0;
    int little = got > 5 && header[5] == 1;
    unsigned machine, type, abi;
    int x86, linux_abi;
    wcscpy(info->emulator_label, L"Emulator (Linux)");
    snprintf(info->target, sizeof(info->target), "ELF executable");
    if (!bits || got < (size_t)(bits == 64 ? 64 : 52) || (header[5] != 1 && header[5] != 2) || header[6] != 1) {
        snprintf(info->message, sizeof(info->message), "The ELF header is incomplete or unsupported.");
        return;
    }
    machine = read16(header + 18, little);
    type = read16(header + 16, little);
    abi = header[7];
    x86 = (bits == 32 && machine == 3) || (bits == 64 && machine == 62);
    if (x86) info->arch = bits == 64 ? XXWIDGETS_DEBUGGER_ARCH_X86_64 : XXWIDGETS_DEBUGGER_ARCH_X86_32;
    else if (bits == 64 && machine == 183) info->arch = XXWIDGETS_DEBUGGER_ARCH_ARM64;
    else if (bits == 32 && machine == 40) info->arch = XXWIDGETS_DEBUGGER_ARCH_ARM32;
    linux_abi = abi == 0 || abi == 3 || (abi == 97 && info->arch == XXWIDGETS_DEBUGGER_ARCH_ARM32);
    info->format = bits == 64 ? XXWIDGETS_DEBUGGER_FORMAT_ELF64 : XXWIDGETS_DEBUGGER_FORMAT_ELF32;
    if (machine == 243) {
        unsigned flags = read32(header + (bits == 64 ? 48 : 36), little);
        info->arch = bits == 64 ? XXWIDGETS_DEBUGGER_ARCH_RISCV64 : XXWIDGETS_DEBUGGER_ARCH_RISCV32;
        snprintf(info->target, sizeof(info->target), "ELF%d / RISC-V %d%s / Linux", bits, bits, flags & 1 ? " (RVC)" : "");
        int available = emulator_available && (xxdebug_backend_emul()->caps & XXDEBUG_CAP_RISCV_ELF);
        if (!linux_abi || !little || (flags & ~7u) || (type != 2 && type != 3))
            snprintf(info->message, sizeof(info->message), "Choose a static little-endian Linux RV32 or RV64 executable.");
        else if (!available)
            snprintf(info->message, sizeof(info->message), "RISC-V emulation is unavailable in this build.");
        else if (type == 3) {
            uint64_t entry = 0;
            int executable = 0;
            xxdebug_status probe = XXDEBUG_E_UNSUPPORTED;
            if (elf_program_flags(device, size, header, bits, little) == (ELF_HAS_LOAD | ELF_HAS_DYNAMIC))
                probe = xxdebug_probe_elf_image(program, (xxdebug_format)info->format, &entry, collect_elf_function, &choices, &executable);
            if (probe == XXDEBUG_OK && executable) {
                snprintf(info->target, sizeof(info->target), "ELF%d / RISC-V %d%s / Linux PIE", bits, bits, flags & 1 ? " (RVC)" : "");
                info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
            } else if (probe == XXDEBUG_OK || probe == XXDEBUG_E_NOT_FOUND) {
                snprintf(info->target, sizeof(info->target), "ELF%d / RISC-V %d / Linux shared library", bits, bits);
                offer_elf_library(info, probe, &choices);
            } else snprintf(info->message, sizeof(info->message), "Expected a RISC-V PIE or shared library without an interpreter or dependencies.");
        } else if (static_elf_programs(device, size, header, bits, little))
            info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        else snprintf(info->message, sizeof(info->message), "Expected a static RISC-V executable.");
        return;
    }
    if (machine == 23) {
        info->arch = XXWIDGETS_DEBUGGER_ARCH_SPU;
        wcscpy(info->emulator_label, L"Emulator (Cell SPU)");
        snprintf(info->target, sizeof(info->target), "ELF%d / Cell SPU / %s", bits, little ? "LE" : "BE");
        if (bits != 32 || little || type != 2 || abi || !spu_programs(device, (uint64_t)size, header))
            snprintf(info->message, sizeof(info->message), "Choose a big-endian static SPU ELF32 image fitting 256 KiB of local store.");
        else if (emulator_available && (xxdebug_backend_emul()->caps & XXDEBUG_CAP_SPU_ELF))
            info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        else snprintf(info->message, sizeof(info->message), "SPU emulation is unavailable in this build.");
        return;
    }
    if (abi == 9 || (abi == 0 && !memcmp(header + 8, "FreeBSD", 7))) {
        wcscpy(info->emulator_label, L"Emulator (FreeBSD)");
        snprintf(info->target, sizeof(info->target), "ELF%d / FreeBSD / OS ABI %u / machine %u", bits, abi, machine);
        int arm64 = bits == 64 && machine == 183;
        int arm32 = bits == 32 && machine == 40 && header[39] == 5;
        int supported = abi == 9 && little && (x86 || arm64 || arm32);
        int pie = 0;
        if (supported && type == 3 && emulator_available &&
            elf_program_flags(device, size, header, bits, little) == (ELF_HAS_LOAD | ELF_HAS_DYNAMIC)) {
            uint64_t entry = 0;
            if (xxdebug_probe_elf_image(program, bits == 64 ? XXDEBUG_FORMAT_ELF64 : XXDEBUG_FORMAT_ELF32,
                                        &entry, NULL, NULL, &pie) != XXDEBUG_OK) pie = 0;
        }
        if (supported && (pie || (type == 2 && static_elf_programs(device, size, header, bits, little)))) {
            snprintf(info->target, sizeof(info->target), "ELF%d / %s / FreeBSD%s", bits, arm64 ? "ARM64" : arm32 ? (header[24] & 1 ? "Thumb" : "ARM32") :
                     bits == 64 ? "amd64" : "x86", pie ? " PIE" : "");
            if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        } else {
            snprintf(info->message, sizeof(info->message), "FreeBSD requires a static i386, amd64, ARM EABI5 or ARM64 executable or self-contained PIE with ELF OS ABI 9.");
        }
        return;
    }
    /* Let the primary loader distinguish standalone libraries from PIE.
     * A library has no native process entry. Stop at its first initializer. */
    if (type == 3 && linux_abi && (x86 || machine == 40 || machine == 183 || machine == 8)) {
        int flags = elf_program_flags(device, size, header, bits, little);
        uint64_t original_entry = bits == 64 ? read64(header + 24, little) : read32(header + 24, little);
        uint64_t entry = 0;
        xxdebug_status probe = XXDEBUG_E_UNSUPPORTED;
        int executable = 0;
        /* Avoid loading interpreter-dependent executables into a temporary emulator
         * when opening the project dialog. A library with dependencies can
         * fail the standalone loader without becoming a native executable. */
        if (emulator_available && flags == (ELF_HAS_LOAD | ELF_HAS_DYNAMIC))
            probe = xxdebug_probe_elf_image(program, bits == 64 ? XXDEBUG_FORMAT_ELF64 : XXDEBUG_FORMAT_ELF32,
                                                &entry, collect_elf_function, &choices, &executable);
        if (probe == XXDEBUG_OK || probe == XXDEBUG_E_NOT_FOUND || (!original_entry && (flags & ELF_HAS_DYNAMIC))) {
            const char *cpu = x86 ? (bits == 64 ? "x86-64" : "x86") : machine == 183 ? "ARM64" :
                              machine == 40 ? (((executable ? original_entry : entry) & 1) ? "Thumb" : "ARM32") : (bits == 64 ? "MIPS64" : "MIPS32");
            if (machine == 8) info->arch = bits == 64 ? XXWIDGETS_DEBUGGER_ARCH_MIPS64 : XXWIDGETS_DEBUGGER_ARCH_MIPS32;
            if (executable) {
                snprintf(info->target, sizeof(info->target), "ELF%d / %s%s / Linux PIE", bits, cpu, machine == 8 ? (little ? " LE" : " BE") : "");
                info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
#if defined(__linux__)
                if (native_available && x86 && native_x86(bits)) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_NATIVE;
#endif
                return;
            }
            snprintf(info->target, sizeof(info->target), "ELF%d / %s%s / Linux shared library", bits, cpu, machine == 8 ? (little ? " LE" : " BE") : "");
            offer_elf_library(info, probe, &choices);
            return;
        }
    }
    if (machine == 2 || machine == 18 || machine == 43) {
        info->arch = bits == 64 ? XXWIDGETS_DEBUGGER_ARCH_SPARC64 : XXWIDGETS_DEBUGGER_ARCH_SPARC32;
        snprintf(info->target, sizeof(info->target), "ELF%d / SPARC%d %s / %s", bits, bits, little ? "LE" : "BE", linux_abi ? "Linux" : "other");
        if (!linux_abi || little || (bits == 64) != (machine == 43) || type != 2 ||
            !aligned_elf_entry(device, size, header, bits, little, 0, NULL))
            snprintf(info->message, sizeof(info->message), "Choose a static big-endian Linux SPARC executable with a valid code entry.");
        else if (emulator_available && (xxdebug_backend_emul()->caps & XXDEBUG_CAP_SPARC_ELF))
            info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        return;
    }
    if ((machine == 20 || machine == 21) && linux_abi) {
        unsigned flags = read32(header + (bits == 64 ? 48 : 36), little);
        int valid = bits == 64 ? machine == 21 && flags <= 2 : machine == 20 && !flags;
        int uses_opd = 0;
        int ready = valid && type == 2 && aligned_elf_entry(device, size, header, bits, little, flags, &uses_opd);
        const char *profile = flags == 1 && bits == 64 ? " ELFv1" : flags == 2 && bits == 64 ? " ELFv2" :
                              ready && uses_opd ? " ELFv1 (inferred)" : "";
        info->arch = bits == 64 ? XXWIDGETS_DEBUGGER_ARCH_PPC64 : XXWIDGETS_DEBUGGER_ARCH_PPC32;
        snprintf(info->target, sizeof(info->target), "ELF%d / PowerPC%d %s%s / Linux", bits, bits, little ? "LE" : "BE", profile);
        if (!valid || type != 2)
            snprintf(info->message, sizeof(info->message), "Choose a static PowerPC ET_EXEC executable with a supported ABI.");
        else if (!ready)
            snprintf(info->message, sizeof(info->message), "Choose a static PowerPC executable with a valid code entry or ELFv1 descriptor.");
        else if (emulator_available && (xxdebug_backend_emul()->caps & XXDEBUG_CAP_PPC_ELF))
            info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        return;
    }
    if (machine == 8 && linux_abi) {
        unsigned flags = read32(header + (bits == 64 ? 48 : 36), little);
        unsigned isa = flags >> 28, abi_flags = flags & 0xf000u;
        int valid = bits == 64 ? !(flags & 0x0f000260u) && !abi_flags && (isa == 6 || isa == 8)
                               : !(flags & 0x06000020u) && (!abi_flags || abi_flags == 0x1000u) && (isa == 0 || isa == 1 || isa == 5 || isa == 7);
        info->arch = bits == 64 ? XXWIDGETS_DEBUGGER_ARCH_MIPS64 : XXWIDGETS_DEBUGGER_ARCH_MIPS32;
        snprintf(info->target, sizeof(info->target), "ELF%d / MIPS%d %s / Linux", bits, bits, little ? "LE" : "BE");
        if (!valid || type != 2 || !static_elf_programs(device, size, header, bits, little))
            snprintf(info->message, sizeof(info->message), "Choose a static MIPS o32 or n64 ET_EXEC or supported PIE executable.");
        else if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        return;
    }
    if (linux_abi)
        snprintf(info->target, sizeof(info->target), "ELF%d / %s / Linux%s", bits,
                 x86              ? (bits == 64 ? "x86-64" : "x86")
                 : machine == 183 ? "ARM64"
                 : machine == 40  ? "ARM32"
                                  : "other CPU",
                 type == 3 ? " (PIE/shared image)" : "");
    else snprintf(info->target, sizeof(info->target), "ELF%d / OS ABI %u / machine %u", bits, abi, machine);
#if defined(__linux__)
    if (native_available && linux_abi && little && x86 && native_x86(bits) && (type == 2 || type == 3)) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_NATIVE;
#else
    (void)native_available;
#endif
    int arm32 = info->arch == XXWIDGETS_DEBUGGER_ARCH_ARM32;
    int arm64 = info->arch == XXWIDGETS_DEBUGGER_ARCH_ARM64;
    if (emulator_available && linux_abi && little && (x86 || arm32 || arm64) && type == 2) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
    if (!linux_abi) snprintf(info->message, sizeof(info->message), "This ELF OS ABI is not supported by the Linux debugging backends.");
    else if (!little || (!x86 && !arm32 && !arm64)) snprintf(info->message, sizeof(info->message), "Choose a little-endian x86, ARM32 or ARM64 ELF target.");
    else if ((arm32 || arm64) && type == 3)
        snprintf(info->message, sizeof(info->message), "Cannot load this ARM ET_DYN image. Check the entry, interpreter and local dependencies.");
    else if (arm64 && type == 2 && !emulator_available) snprintf(info->message, sizeof(info->message), "ARM64 ELF requires the emulator backend.");
    else if (type == 3) snprintf(info->message, sizeof(info->message), "Emulation unavailable for this ET_DYN image. Check the entry point, interpreter and dependencies.");
    else if (type != 2) snprintf(info->message, sizeof(info->message), "Choose an ELF executable; relocatable objects cannot be launched.");
}

static int read_project_at(void *context, uint64_t offset, void *data, size_t size)
{
    return offset <= INT64_MAX && xx_io_read_at((xx_io_device *)context, (int64_t)offset, data, size);
}

static int compiled_target(const xxwidgets_debugger_project_info *info);

static void probe_legacy_x86(xx_io_device *device, int64_t size, uint32_t offset, int ne, int emulator_available,
                             xxwidgets_debugger_project_info *info)
{
    unsigned char header[0xc4];
    size_t length = ne ? 64 : sizeof(header);
    info->format = ne ? XXWIDGETS_DEBUGGER_FORMAT_WINDOWS_NE : XXWIDGETS_DEBUGGER_FORMAT_OS2_LX;
    info->arch = ne ? XXWIDGETS_DEBUGGER_ARCH_X86_16 : XXWIDGETS_DEBUGGER_ARCH_X86_32;
    wcscpy(info->emulator_label, ne ? L"Emulator (Win16)" : L"Emulator (OS/2)");
    snprintf(info->target, sizeof(info->target), "%s", ne ? "NE / x86 / Win16" : "LX / x86 / OS/2");
    if ((uint64_t)offset + length > (uint64_t)size || !xx_io_read_at(device, offset, header, length)) {
        snprintf(info->message, sizeof(info->message), "The %s header is incomplete.", ne ? "NE" : "LX");
        return;
    }
    /* A missing decoder says nothing about the validity of the image. */
    if (!emulator_available || !compiled_target(info)) {
        snprintf(info->message, sizeof(info->message), "Emulation of this target is disabled in this build.");
        return;
    }
    if (ne) {
        if (!xxdebug_probe_ne_layout(size, offset, header, length, read_project_at, device)) {
            snprintf(info->message, sizeof(info->message), "Expected a Win16 NE executable with a valid code segment and stack.");
            return;
        }
    } else if (!xxdebug_probe_lx_layout(device, offset)) {
        snprintf(info->message, sizeof(info->message), "Expected an OS/2 LX executable with a valid entry page and stack.");
        return;
    }
    info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
}

/* A PE/NE/LX signature alone does not imply a runnable DOS image. */
static int dos_entry_available(xx_io_device *device, const unsigned char *header, size_t got, int64_t size)
{
    if (got < 28) return 0;
    uint32_t pages = read16(header + 4, 1), last = read16(header + 2, 1);
    uint32_t bytes = read16(header + 8, 1) * 16u;
    if (!pages || last > 512 || bytes < 28) return 0;
    uint32_t declared = (pages - 1) * 512u + (last ? last : 512u);
    uint32_t entry = bytes + read16(header + 22, 1) * 16u + read16(header + 20, 1);
    uint32_t relocations = read16(header + 6, 1);
    if (entry >= declared || declared > size) return 0;
    if (!relocations) return 1;
    uint32_t offset = read16(header + 24, 1);
    if (offset + relocations * 4u > bytes) return 0;
    /* The DOS loader relocates words in the resident pages, never the
     * surrounding container or the zero-filled allocation beyond them. */
    uint32_t end = pages * 512u;
    if (end > size) end = (uint32_t)size;
    while (relocations) {
        unsigned char block[1024];
        uint32_t count = relocations > sizeof(block) / 4 ? sizeof(block) / 4 : relocations;
        if (!xx_io_read_at(device, offset, block, count * 4u)) return 0;
        for (uint32_t i = 0; i < count; ++i) {
            const unsigned char *record = block + i * 4u;
            uint32_t position = read16(record + 2, 1) * 16u + read16(record, 1);
            if (position + 2u > end - bytes) return 0;
        }
        offset += count * 4u;
        relocations -= count;
    }
    return 1;
}

/* An IA-64 PE entry points to two 64-bit words (code and GP), not
 * directly to the first instruction. Probe only the two required RVAs. */
static int ia64_entry_valid(xx_io_device *device, uint64_t size, uint32_t offset, const unsigned char *pe)
{
    uint64_t optional = (uint64_t)offset + 24, sections = optional + read16(pe + 20, 1);
    unsigned count = read16(pe + 6, 1);
    unsigned char header[64], section[40], descriptor[16];
    if (read16(pe + 20, 1) < 112 || !count || count > 96 || sections + count * 40u > size ||
        !xx_io_read_at(device, (int64_t)optional, header, sizeof(header))) return 0;
    uint64_t base = read64(header + 24, 1), rva = read32(header + 16, 1);
    uint64_t image_size = read32(header + 56, 1), headers = read32(header + 60, 1);
    if (!rva || (rva & 7u) || rva + 16 > image_size) return 0;
    for (unsigned pass = 0; pass < 2; ++pass) {
        uint64_t file = !pass && rva + 16 <= headers ? rva : UINT64_MAX;
        for (unsigned i = 0; i < count; ++i) {
            if (!xx_io_read_at(device, (int64_t)(sections + 40u * i), section, sizeof(section))) return 0;
            uint64_t start = read32(section + 12, 1), raw = read32(section + 16, 1), span = read32(section + 8, 1);
            if (rva < start || rva + 16 > start + raw) continue;
            if (pass && (!(read32(section + 36, 1) & 0x20000000u) || (span && rva + 16 > start + span))) continue;
            file = read32(section + 20, 1) + (rva - start);
            break;
        }
        if (file > size || size - file < 16) return 0;
        if (pass) return 1;
        if (!xx_io_read_at(device, (int64_t)file, descriptor, sizeof(descriptor))) return 0;
        uint64_t code = read64(descriptor, 1);
        if ((code & 15u) || code < base || image_size < 16 || code - base > image_size - 16) return 0;
        rva = code - base;
    }
    return 0;
}

static void probe_mz(const char *program, xx_io_device *device, int64_t size, const unsigned char *header, size_t got, int native_available, int emulator_available,
                     xxwidgets_debugger_project_info *info)
{
    unsigned char pe[26];
    uint32_t offset = got >= 64 ? read32(header + 60, 1) : 0;
    int signature = offset && (uint64_t)offset + 2 <= (uint64_t)size && xx_io_read_at(device, offset, pe, 2);
    unsigned char target_os = 0;
    int ne = signature && !memcmp(pe, "NE", 2);
    int extender = ne && (uint64_t)offset + 64 <= (uint64_t)size &&
                   xx_io_read_at(device, (int64_t)offset + 0x36, &target_os, 1) && target_os == 5;
    if (extender || (signature && !memcmp(pe, "LE", 2))) {
        info->format = XXWIDGETS_DEBUGGER_FORMAT_MZ;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_X86_16;
        wcscpy(info->emulator_label, L"Emulator (DOS loader)");
        snprintf(info->target, sizeof(info->target), "MZ / x86 / DOS loader for %s", extender ? "NE" : "LE");
        if (!info->dos_exe_available)
            snprintf(info->message, sizeof(info->message), "No usable DOS loader entry point.");
        else if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        return;
    }
    if (ne || (signature && !memcmp(pe, "LX", 2))) {
        probe_legacy_x86(device, size, offset, ne, emulator_available, info);
        return;
    }
    if (signature && (uint64_t)offset + 4 <= (uint64_t)size && xx_io_read_at(device, offset, pe, 4) && !memcmp(pe, "PE\0\0", 4)) {
        wcscpy(info->emulator_label, L"Emulator (Windows)");
        if ((uint64_t)offset + sizeof(pe) > (uint64_t)size || !xx_io_read_at(device, offset, pe, sizeof(pe))) {
            snprintf(info->target, sizeof(info->target), "PE / Windows");
            snprintf(info->message, sizeof(info->message), "The Windows PE header is incomplete.");
            return;
        }
        unsigned machine = read16(pe + 4, 1), magic = read16(pe + 24, 1);
        int bits = magic == 0x10b ? 32 : magic == 0x20b ? 64 : 0;
        /* Only open the managed loader when PE data directory 14 is present. */
        unsigned directory = bits == 64 ? 112u : 96u;
        uint64_t optional = (uint64_t)offset + 24;
        unsigned char clr[8], directories[4];
        if (bits && read16(pe + 20, 1) >= directory + 120 && optional + directory + 120 <= (uint64_t)size &&
            xx_io_read_at(device, (int64_t)(optional + directory - 4), directories, sizeof(directories)) && read32(directories, 1) >= 15 &&
            xx_io_read_at(device, (int64_t)(optional + directory + 112), clr, sizeof(clr)) && read32(clr, 1) && read32(clr + 4, 1) >= 72) {
            unsigned width = 0;
            xxdebug_status status = xxdebug_probe_cil(program, &width);
            info->format = XXWIDGETS_DEBUGGER_FORMAT_CIL;
            info->arch = width == 8 ? XXWIDGETS_DEBUGGER_ARCH_CIL64 : XXWIDGETS_DEBUGGER_ARCH_CIL32;
            wcscpy(info->emulator_label, L"Emulator (.NET CIL)");
            snprintf(info->target, sizeof(info->target), "Managed PE / CIL%u / .NET", width ? width * 8 : (unsigned)bits);
            if (emulator_available && (status == XXDEBUG_OK || status == XXDEBUG_E_NOT_FOUND)) {
                info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
                if (status == XXDEBUG_E_NOT_FOUND)
                    snprintf(info->message, sizeof(info->message), "Specify a static method in Arguments, e.g. --method=Demo::Main()System.Int32");
            } else snprintf(info->message, sizeof(info->message), "CIL: %s", xxdebug_status_string(status));
            return;
        }
        int x86 = (bits == 32 && machine == 0x14c) || (bits == 64 && machine == 0x8664);
        int arm = machine == 0x1c0 || machine == 0x1c2 || machine == 0x1c4;
        if (x86) info->arch = bits == 64 ? XXWIDGETS_DEBUGGER_ARCH_X86_64 : XXWIDGETS_DEBUGGER_ARCH_X86_32;
        else if (bits == 64 && machine == 0x200) info->arch = XXWIDGETS_DEBUGGER_ARCH_IA64;
        else if (bits == 64 && machine == 0xaa64) info->arch = XXWIDGETS_DEBUGGER_ARCH_ARM64;
        else if (bits == 32 && arm) info->arch = XXWIDGETS_DEBUGGER_ARCH_ARM32;
        snprintf(info->target, sizeof(info->target), "%s / %s / Windows", bits == 64 ? "PE64" : bits == 32 ? "PE32" : "PE",
                 x86 ? (bits == 64 ? "x86-64" : "x86") : machine == 0x200 ? "IA-64" : machine == 0xaa64 ? "ARM64" : arm ? "ARM32" : "other CPU");
        if (bits) info->format = bits == 64 ? XXWIDGETS_DEBUGGER_FORMAT_PE64 : XXWIDGETS_DEBUGGER_FORMAT_PE32;
        unsigned char dll_header[54];
        int dll = 0;
        if ((read16(pe + 22, 1) & 0x2000u) && read16(pe + 20, 1) >= 70 &&
            xx_io_read_at(device, (int64_t)(optional + 16), dll_header, sizeof(dll_header))) {
            unsigned subsystem = read16(dll_header + 52, 1);
            dll = subsystem < 10 || subsystem > 13;
        }
        if (dll && (x86 || arm || machine == 0xaa64)) {
            int has_entry = read32(dll_header, 1) != 0;
            snprintf(info->target + strlen(info->target), sizeof(info->target) - strlen(info->target),
                     " DLL / %s", has_entry ? "DllMain" : "no entry point");
            snprintf(info->message, sizeof(info->message), "%s", has_entry ?
                     "The emulator calls the DLL entry point with DLL_PROCESS_ATTACH." :
                     "This DLL has no entry point. Open a program that calls its exports to step through them.");
        }
#if defined(_WIN32)
        if (!dll && native_available && x86 && native_x86(bits)) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_NATIVE;
#else
        (void)native_available;
#endif
        if (info->arch == XXWIDGETS_DEBUGGER_ARCH_IA64) {
            if (!ia64_entry_valid(device, (uint64_t)size, offset, pe)) {
                snprintf(info->message, sizeof(info->message), "IA-64 requires a PE32+ entry descriptor pointing to an aligned executable bundle.");
                return;
            }
            if (!emulator_available || !(xxdebug_backend_emul()->caps & XXDEBUG_CAP_IA64_PE)) {
                snprintf(info->message, sizeof(info->message), "IA-64 Windows emulation is unavailable in this build.");
                return;
            }
        }
        if (emulator_available && info->arch != XXWIDGETS_DEBUGGER_ARCH_UNKNOWN) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        if (info->arch == XXWIDGETS_DEBUGGER_ARCH_UNKNOWN)
            snprintf(info->message, sizeof(info->message), "Unsupported PE machine or incompatible optional header.");
        return;
    }
    info->format = XXWIDGETS_DEBUGGER_FORMAT_MZ;
    info->arch = XXWIDGETS_DEBUGGER_ARCH_X86_16;
    wcscpy(info->emulator_label, L"Emulator (DOS)");
    snprintf(info->target, sizeof(info->target), "MZ / x86 / DOS");
    if (got < 28) snprintf(info->message, sizeof(info->message), "The DOS executable header is incomplete.");
    else if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
}

static int macho_arm64(const unsigned char *header, size_t got)
{
    return got >= 32 && read32(header, 1) == UINT32_C(0xfeedfacf) && read32(header + 4, 1) == UINT32_C(0x0100000c) && read32(header + 12, 1) == 2;
}

static int macho_entry_available(xx_io_device *device, uint64_t offset, uint64_t size, const unsigned char *header)
{
    size_t base = read32(header, 1) == UINT32_C(0xfeedfacf) ? 32u : 28u;
    uint32_t bytes = read32(header + 20, 1);
    /* Bound memory and I/O while probing on the UI thread. */
    if (bytes > 16u * 1024u * 1024u || base + bytes > size) return 0;
    unsigned char *prefix = malloc(base + bytes);
    int valid = prefix && xx_io_read_at(device, (int64_t)offset, prefix, base + bytes) &&
                xxdebug_probe_macho_entry(prefix, base + bytes, size);
    free(prefix);
    return valid;
}

static void probe_macho(xx_io_device *device, int64_t size, const unsigned char *header, size_t got, int native_available,
                        int emulator_available, xxwidgets_debugger_project_info *info)
{
    uint32_t magic = got >= 4 ? read32(header, 0) : 0;
    int fat = magic == UINT32_C(0xcafebabe) || magic == UINT32_C(0xbebafeca) || magic == UINT32_C(0xcafebabf) || magic == UINT32_C(0xbfbafeca);
    unsigned char image[32];
    uint64_t offset = 0, length = (uint64_t)size;
    if (fat) {
        unsigned char table[8 + 64 * 32];
        size_t bytes = length < sizeof(table) ? (size_t)length : sizeof(table);
        uint32_t cpu, subtype;
        int bits = xx_io_read_at(device, 0, table, bytes)
            ? xxdebug_select_macho_slice(table, bytes, length, &offset, &length, &cpu, &subtype) : -1;
        /* Only advertise additional slices with a usable entry. A missing
         * loader on the preferred CPU need not block an independent slice. */
        for (unsigned i = 0; bits > 0 && emulator_available && i < 5; ++i) {
            uint64_t start, size_in_file;
            uint32_t type, variant;
            unsigned char thin[32];
            int width = xxdebug_select_macho_slice_for(XXDEBUG_FORMAT_MACHO_I386 + i, table, bytes, (uint64_t)size,
                                                       &start, &size_in_file, &type, &variant);
            if (width <= 0 || start == offset || size_in_file < sizeof(thin) ||
                !xx_io_read_at(device, (int64_t)start, thin, sizeof(thin)) ||
                read32(thin, 1) != (width == 64 ? 0xfeedfacfu : 0xfeedfaceu) ||
                read32(thin + 4, 1) != type || read32(thin + 8, 1) != variant ||
                !macho_entry_available(device, start, size_in_file, thin)) continue;
            info->backends |= XXWIDGETS_DEBUGGER_PROJECT_MACHO_FIRST << i;
        }
        if (bits <= 0 || length < sizeof(image) || !xx_io_read_at(device, (int64_t)offset, image, sizeof(image)) ||
            read32(image, 1) != (bits == 64 ? 0xfeedfacfu : 0xfeedfaceu) ||
            read32(image + 4, 1) != cpu || read32(image + 8, 1) != subtype) {
            /* The format is only used for the preferred slice. The dialog
             * uses an explicit CPU format for each remaining alternative. */
            if (bits > 0) info->format = bits == 64 ? XXWIDGETS_DEBUGGER_FORMAT_MACHO64 : XXWIDGETS_DEBUGGER_FORMAT_MACHO32;
            snprintf(info->target, sizeof(info->target), "Universal Mach-O");
            snprintf(info->message, sizeof(info->message), "%s", bits == 0 ? "No supported CPU slice." : "Invalid universal table or slice header.");
            return;
        }
        header = image;
        got = sizeof(image);
        magic = read32(header, 0);
    }
    int alternatives = (info->backends & XXWIDGETS_DEBUGGER_PROJECT_MACHO_MASK) != 0;
    int arm64 = macho_arm64(header, got);
    int valid_entry = arm64 && macho_entry_available(device, offset, length, header);
    int arm64e = arm64 && (read32(header + 8, 1) & 0xffffffu) == 2;
    if (!arm64 && got >= 28 && (magic == UINT32_C(0xcefaedfe) || magic == UINT32_C(0xcffaedfe))) {
        int wide = magic == UINT32_C(0xcffaedfe);
        uint32_t cpu = read32(header + 4, 1);
        if (wide ? cpu == 0x01000007u : (cpu == 7 || cpu == 12)) {
            int valid = macho_entry_available(device, offset, length, header);
            info->format = wide ? XXWIDGETS_DEBUGGER_FORMAT_MACHO64 : XXWIDGETS_DEBUGGER_FORMAT_MACHO32;
            info->arch = wide ? XXWIDGETS_DEBUGGER_ARCH_X86_64 : cpu == 7 ? XXWIDGETS_DEBUGGER_ARCH_X86_32 : XXWIDGETS_DEBUGGER_ARCH_ARM32;
            wcscpy(info->emulator_label, !alternatives ? L"Emulator (CPU only)" :
                   wide ? L"Emulator (x86-64)" : cpu == 7 ? L"Emulator (i386)" : L"Emulator (ARM32)");
            snprintf(info->target, sizeof(info->target), "%s / %s / CPU only", fat ? "Universal Mach-O" : "Mach-O", wide ? "x86-64" : cpu == 7 ? "i386" : "ARM32");
            if (valid && emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
            snprintf(info->message, sizeof(info->message), "%s", valid ? "Instruction stepping only. No Darwin services or arguments."
                : "This CPU requires a standalone Mach-O with LC_MAIN and plain segments. No dynamic loader.");
            return;
        }
    }
    wcscpy(info->emulator_label, !alternatives ? L"Emulator (macOS)" :
           arm64e ? L"Emulator (ARM64e)" : L"Emulator (ARM64)");
    if (alternatives && !arm64) info->format = XXWIDGETS_DEBUGGER_FORMAT_MACHO64;
    if (arm64) {
        info->arch = XXWIDGETS_DEBUGGER_ARCH_ARM64;
        info->format = XXWIDGETS_DEBUGGER_FORMAT_MACHO64;
        if (emulator_available && valid_entry) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        if (emulator_available && !valid_entry)
            snprintf(info->message, sizeof(info->message), "Invalid ARM64 load commands or missing executable LC_MAIN / LC_UNIXTHREAD entry.");
    }
    snprintf(info->target, sizeof(info->target), "%s / %s / macOS", fat ? "Universal Mach-O" : "Mach-O", arm64 ? (arm64e ? "ARM64e" : "ARM64") : "other CPU");
#if defined(__APPLE__) && (defined(__arm64__) || defined(__aarch64__))
    if (native_available && arm64) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_NATIVE;
#else
    (void)native_available;
#endif
    if (!arm64) snprintf(info->message, sizeof(info->message), "Choose a macOS ARM64 executable, an ARM64 universal image or a supported standalone Mach-O.");
}

static int atari_relocations_valid(xx_io_device *device, int64_t size, const unsigned char *header)
{
    /* The caller has checked the 4 MiB memory limit and file ranges.
     * Skip symbols and any overlay past the maximum useful delta stream. */
    uint32_t length = read32(header + 2, 0) + read32(header + 6, 0);
    int64_t offset = 28 + (int64_t)length + read32(header + 14, 0);
    size_t limit = 5u + length / 4u;
    size_t bytes = size - offset < (int64_t)limit ? (size_t)(size - offset) : limit;
    unsigned char *stream = malloc(bytes);
    int valid = stream && xx_io_read_at(device, offset, stream, bytes) &&
                xxdebug_atari_relocations_valid(length, stream, bytes);
    free(stream);
    return valid;
}

static void probe_8bit_image(xx_io_device *device, int64_t size, int emulator_available, xxwidgets_debugger_project_info *info)
{
    int prg = info->format == XXWIDGETS_DEBUGGER_FORMAT_CBM_PRG;
    xxdebug_status status = XXDEBUG_E_BAD_IMAGE;
    uint64_t entry = 0;
    if (size > 0 && size <= (prg ? 65538 : 1024 * 1024)) {
        unsigned char *data = malloc((size_t)size);
        if (!data) status = XXDEBUG_E_OUT_OF_MEMORY;
        else if (!xx_io_read_at(device, 0, data, (size_t)size)) status = XXDEBUG_E_IO;
        else status = xxdebug_probe_8bit_image((xxdebug_format)info->format, data, (size_t)size, &entry);
        free(data);
    }
    if (status == XXDEBUG_OK && emulator_available) {
        size_t used = strlen(info->target);
        snprintf(info->target + used, sizeof(info->target) - used, " / PC 0x%04X", (unsigned)entry);
        info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
    } else if (status == XXDEBUG_E_BAD_IMAGE) {
        snprintf(info->message, sizeof(info->message), "%s", prg ?
            "Expected code fitting 64 KiB and a valid SYS target for a BASIC stub." :
            "Expected non-overlapping S1 records and an S9 entry in loaded data (1 MiB maximum).");
    } else if (status == XXDEBUG_E_UNSUPPORTED || !emulator_available) {
        snprintf(info->message, sizeof(info->message), "Emulation of this target is disabled in this build.");
    } else snprintf(info->message, sizeof(info->message), "%s", xxdebug_status_string(status));
}

static int compiled_target(const xxwidgets_debugger_project_info *info)
{
    xxdebug_mode mode;
    switch (info->arch) {
        case XXWIDGETS_DEBUGGER_ARCH_X86_16: mode = XXDEBUG_MODE_X86_16; break;
        case XXWIDGETS_DEBUGGER_ARCH_X86_32: mode = XXDEBUG_MODE_X86_32; break;
        case XXWIDGETS_DEBUGGER_ARCH_X86_64: mode = XXDEBUG_MODE_X86_64; break;
        case XXWIDGETS_DEBUGGER_ARCH_ARM32: mode = XXDEBUG_MODE_ARM_A32; break;
        case XXWIDGETS_DEBUGGER_ARCH_ARM64: mode = XXDEBUG_MODE_ARM64; break;
        case XXWIDGETS_DEBUGGER_ARCH_M68K: mode = XXDEBUG_MODE_M68K; break;
        case XXWIDGETS_DEBUGGER_ARCH_MIPS32: mode = XXDEBUG_MODE_MIPS32; break;
        case XXWIDGETS_DEBUGGER_ARCH_MIPS64: mode = XXDEBUG_MODE_MIPS64; break;
        case XXWIDGETS_DEBUGGER_ARCH_Z80: mode = XXDEBUG_MODE_Z80; break;
        case XXWIDGETS_DEBUGGER_ARCH_8080: mode = XXDEBUG_MODE_8080; break;
        case XXWIDGETS_DEBUGGER_ARCH_PPC32: mode = XXDEBUG_MODE_PPC32_BE; break;
        case XXWIDGETS_DEBUGGER_ARCH_PPC64: mode = XXDEBUG_MODE_PPC64_BE; break;
        case XXWIDGETS_DEBUGGER_ARCH_IA64: mode = XXDEBUG_MODE_IA64; break;
        case XXWIDGETS_DEBUGGER_ARCH_SPU: mode = XXDEBUG_MODE_SPU; break;
        case XXWIDGETS_DEBUGGER_ARCH_MOS6502: mode = XXDEBUG_MODE_MOS6502; break;
        case XXWIDGETS_DEBUGGER_ARCH_MC6800: mode = XXDEBUG_MODE_MC6800; break;
        case XXWIDGETS_DEBUGGER_ARCH_MC6809: mode = XXDEBUG_MODE_MC6809; break;
        case XXWIDGETS_DEBUGGER_ARCH_DALVIK: mode = XXDEBUG_MODE_DALVIK; break;
        case XXWIDGETS_DEBUGGER_ARCH_CIL32: mode = XXDEBUG_MODE_CIL32; break;
        case XXWIDGETS_DEBUGGER_ARCH_CIL64: mode = XXDEBUG_MODE_CIL64; break;
        case XXWIDGETS_DEBUGGER_ARCH_SPARC32: mode = XXDEBUG_MODE_SPARC32; break;
        case XXWIDGETS_DEBUGGER_ARCH_SPARC64: mode = XXDEBUG_MODE_SPARC64; break;
        case XXWIDGETS_DEBUGGER_ARCH_RISCV32: mode = XXDEBUG_MODE_RISCV32; break;
        case XXWIDGETS_DEBUGGER_ARCH_RISCV64: mode = XXDEBUG_MODE_RISCV64; break;
        default: return 0;
    }
    return xxdebug_emulator_supports_target((xxdebug_format)info->format, mode);
}

xxwidgets_status xxwidgets_debugger_xxdebug_probe_project(const char *program, xxwidgets_debugger_project_info *info, void *user_data)
{
    (void)user_data;
    return xxwidgets_debugger_xxdebug_probe_exports(program, info, NULL);
}

xxwidgets_status xxwidgets_debugger_xxdebug_probe_exports(const char *program, xxwidgets_debugger_project_info *info,
                                                         xxwidgets_debugger_project_exports *exports)
{
    unsigned char header[64];
    xx_io_device *device;
    int64_t size;
    size_t got;
    int native_available = xxdebug_backend_native() != NULL;
    int emulator_available = xxdebug_backend_emul() != NULL;
    uint32_t magic;
    if (exports) {
        exports->count = 0;
        exports->manual_required = 0;
    }
    if (!program || !info) return XXWIDGETS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    native_label(info);
    if (!program[0]) {
        snprintf(info->message, sizeof(info->message), "Choose a program to detect debugging options.");
        return XXWIDGETS_OK;
    }
    /* Do not open directories, FIFOs, devices or other non-file paths. */
    if (!xx_fs_is_file(program) || !(device = xx_io_file_open(program, "rb"))) {
        snprintf(info->message, sizeof(info->message), "Choose a readable regular program file.");
        return XXWIDGETS_OK;
    }
    size = xx_io_total_size(device);
    got = size > 0 && size < (int64_t)sizeof(header) ? (size_t)size : sizeof(header);
    if (size <= 0 || !xx_io_read_at(device, 0, header, got)) {
        xx_io_close(device);
        snprintf(info->message, sizeof(info->message), "The program file is empty or could not be read.");
        return XXWIDGETS_OK;
    }
    magic = got >= 4 ? read32(header, 0) : 0;
    if (got >= 4 && !memcmp(header, "\177ELF", 4)) probe_elf(program, device, size, header, got, native_available, emulator_available, info, exports);
    else if (got >= 2 && ((!memcmp(header, "MZ", 2)) || !memcmp(header, "ZM", 2))) {
        /* A real-mode stub has its own CPU, entry and loader. The extended
         * image may need an entirely different guest platform. */
        info->dos_exe_available = dos_entry_available(device, header, got, size);
        probe_mz(program, device, size, header, got, native_available, emulator_available, info);
        if (!emulator_available || !xxdebug_emulator_supports_target(XXDEBUG_FORMAT_DOS_EXE, XXDEBUG_MODE_X86_16))
            info->dos_exe_available = 0;
    } else if (got >= 2 && !memcmp(header, "LX", 2)) probe_legacy_x86(device, size, 0, 0, emulator_available, info);
    else if (magic == UINT32_C(0xfeedface) || magic == UINT32_C(0xcefaedfe) || magic == UINT32_C(0xfeedfacf) || magic == UINT32_C(0xcffaedfe) ||
             magic == UINT32_C(0xcafebabe) || magic == UINT32_C(0xbebafeca) || magic == UINT32_C(0xcafebabf) || magic == UINT32_C(0xbfbafeca))
        probe_macho(device, size, header, got, native_available, emulator_available, info);
    else if ((magic & UINT32_C(0x3fffffff)) == 0x3f3u) {
        info->format = XXWIDGETS_DEBUGGER_FORMAT_AMIGA_HUNK;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_M68K;
        wcscpy(info->emulator_label, L"Emulator (AmigaOS)");
        snprintf(info->target, sizeof(info->target), "Amiga Hunk / MC68000 / AmigaOS");
        if (!emulator_available || !compiled_target(info))
            snprintf(info->message, sizeof(info->message), "Emulation of this target is disabled in this build.");
        else if (!xxdebug_probe_hunk_layout((uint64_t)size, read_project_at, device))
            snprintf(info->message, sizeof(info->message), "Incomplete or unsupported Amiga Hunk segments or relocations.");
        else info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
    } else if (got >= 2 && header[0] == 0x60 && header[1] == 0x1a && !com_suffix(program)) {
        info->format = XXWIDGETS_DEBUGGER_FORMAT_ATARI_PRG;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_M68K;
        wcscpy(info->emulator_label, L"Emulator (Atari ST)");
        snprintf(info->target, sizeof(info->target), "Atari PRG / MC68000 / TOS");
        if (got < 28 || read32(header + 2, 0) < 2 ||
            UINT64_C(28) + read32(header + 2, 0) + read32(header + 6, 0) + read32(header + 14, 0) +
                ((header[26] || header[27]) ? 0u : 4u) > (uint64_t)size ||
            (uint64_t)read32(header + 2, 0) + read32(header + 6, 0) + read32(header + 10, 0) > 0x400000 - 0x10100 - 4096)
            snprintf(info->message, sizeof(info->message), "Incomplete or oversized Atari ST executable.");
        else if (emulator_available && !read16(header + 26, 0) && compiled_target(info) &&
                 !atari_relocations_valid(device, size, header))
            snprintf(info->message, sizeof(info->message), "Invalid Atari ST relocation table. Check offsets, overlap and termination.");
        else if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
    } else if (got >= 4 && (!memcmp(header, "dex\n", 4) || !memcmp(header, "PK\003\004", 4))) {
        int apk = header[0] == 'P';
        xxdebug_status status = xxdebug_probe_dex(program, apk ? XXDEBUG_FORMAT_APK : XXDEBUG_FORMAT_DEX);
        info->format = apk ? XXWIDGETS_DEBUGGER_FORMAT_APK : XXWIDGETS_DEBUGGER_FORMAT_DEX;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_DALVIK;
        wcscpy(info->emulator_label, L"Emulator (Dalvik)");
        snprintf(info->target, sizeof(info->target), "%s / Dalvik / static method", apk ? "APK" : "DEX");
        if (emulator_available && (status == XXDEBUG_OK || status == XXDEBUG_E_NOT_FOUND)) {
            info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
            if (status == XXDEBUG_E_NOT_FOUND)
                snprintf(info->message, sizeof(info->message), "Specify a static method without arguments, e.g. LDemo;->start()V, in Arguments.");
        } else snprintf(info->message, sizeof(info->message), "Dalvik: %s", xxdebug_status_string(status));
    } else if (!com_suffix(program) && !prg_suffix(program) && (srec_suffix(program) || xx_srec_check_magic(header, got))) {
        info->format = XXWIDGETS_DEBUGGER_FORMAT_S19_6800;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_MC6800;
        wcscpy(info->emulator_label, L"Emulator (MC6800)");
        snprintf(info->target, sizeof(info->target), "Motorola S-record / choose target CPU");
        probe_8bit_image(device, size, emulator_available, info);
    } else if (prg_suffix(program)) {
        info->format = XXWIDGETS_DEBUGGER_FORMAT_CBM_PRG;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_MOS6502;
        wcscpy(info->emulator_label, L"Emulator (MOS 6502)");
        snprintf(info->target, sizeof(info->target), "Commodore PRG / MOS 6502 / flat memory");
        probe_8bit_image(device, size, emulator_available, info);
    } else if (com_suffix(program)) {
        info->format = XXWIDGETS_DEBUGGER_FORMAT_COM;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_X86_16;
        /* CP/M reserves the command page and 256 stack bytes below BDOS. */
        const unsigned cpm_limit = 0xf100u - 2u - 0x100u - 256u;
        int cpm = emulator_available && (xxdebug_backend_emul()->caps & XXDEBUG_CAP_CPM);
        int cpm_only = cpm && !compiled_target(info);
        unsigned limit = cpm_only ? cpm_limit : XX_COM_MAX_FILE_SIZE;
        info->cpm_available = cpm && size <= cpm_limit;
        if (cpm_only) {
            info->format = XXWIDGETS_DEBUGGER_FORMAT_CPM_Z80;
            info->arch = XXWIDGETS_DEBUGGER_ARCH_Z80;
            wcscpy(info->emulator_label, L"Emulator (CP/M Z80)");
            snprintf(info->target, sizeof(info->target), "COM / Z80 / CP/M");
        } else {
            wcscpy(info->emulator_label, L"Emulator (DOS)");
            snprintf(info->target, sizeof(info->target), "COM / x86 / DOS");
        }
        if (size > limit)
            snprintf(info->message, sizeof(info->message), "The %s COM file exceeds the limit of %u bytes.", cpm_only ? "CP/M" : "DOS", limit);
        else if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
    } else {
        snprintf(info->target, sizeof(info->target), "%s", got >= 2 && !memcmp(header, "#!", 2) ? "Host script" : "Unknown executable format");
        if (native_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_NATIVE;
        snprintf(info->message, sizeof(info->message), "The host loader will validate this file; no emulator format was detected.");
    }
    /* Probe only complete, small DOS images. The backend checks the bytes
     * again at launch in case the file changed while the dialog was open. */
    unsigned char image[256];
    if ((info->format == XXWIDGETS_DEBUGGER_FORMAT_COM || info->format == XXWIDGETS_DEBUGGER_FORMAT_MZ) &&
        info->arch == XXWIDGETS_DEBUGGER_ARCH_X86_16 && size <= (int64_t)sizeof(image)) {
        if (xx_io_read_at(device, 0, image, (size_t)size) && xxdebug_kvm_test_image(image, (size_t)size)) {
            xxdebug_host_info host;
            xxdebug_get_host_info(&host);
            if (host.kvm_access) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_KVM;
        }
    }
    xx_io_close(device);
    /* Header recognition is independent of the compiled CPU and OS set.
     * Keep native launch available when only the guest engine is absent. */
    if ((info->backends & XXWIDGETS_DEBUGGER_PROJECT_EMULATOR) && !compiled_target(info)) {
        info->backends &= ~XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        if (exports) {
            exports->count = 0;
            exports->manual_required = 0;
        }
        info->elf_function_count = 0;
        info->elf_initializer = 0;
        if (!info->backends) snprintf(info->message, sizeof(info->message), "Emulation of this target is disabled in this build.");
    }
    /* Atari 60 1A is also the little-endian MOS 6502 load address $1A60.
     * Preserve the signature-based default and require an explicit choice.
     * All bytes after the two-byte address are flat code for this base. */
    if (info->format == XXWIDGETS_DEBUGGER_FORMAT_ATARI_PRG && prg_suffix(program) &&
        size >= 3 && size - 2 <= 65536 - 0x1a60 && emulator_available &&
        xxdebug_emulator_supports_target(XXDEBUG_FORMAT_CBM_PRG, XXDEBUG_MODE_MOS6502))
        info->backends |= XXWIDGETS_DEBUGGER_PROJECT_CBM_ALTERNATE;
    if (!info->backends && !info->message[0]) snprintf(info->message, sizeof(info->message), "No compiled debugger backend supports this target on this host.");
    return XXWIDGETS_OK;
}
