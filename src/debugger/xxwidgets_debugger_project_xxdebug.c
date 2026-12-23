/* Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT */
#include "xxwidgets/xxwidgets_debugger_xxdebug.h"
#include "xxfclib/fs/xx_fs.h"
#include "xxfclib/io/xx_io.h"
#include <stdio.h>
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

/* FreeBSD/i386 and MIPS sessions require static process images. */
static int static_elf_programs(xx_io_device *device, int64_t size, const unsigned char *header, int bits, int little)
{
    uint64_t offset = bits == 64 ? read64(header + 32, little) : read32(header + 28, little);
    unsigned count = read16(header + (bits == 64 ? 56 : 44), little);
    unsigned stride = bits == 64 ? 56 : 32;
    unsigned char type[4];
    int load = 0;
    if (!count || count > 256 || read16(header + (bits == 64 ? 54 : 42), little) != stride ||
        offset > (uint64_t)size || count * stride > (uint64_t)size - offset) return 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!xx_io_read_at(device, (int64_t)offset + stride * i, type, sizeof(type))) return 0;
        unsigned kind = read32(type, little);
        if (kind == 2 || kind == 3) return 0; /* PT_DYNAMIC or PT_INTERP */
        if (kind == 1) load = 1;
    }
    return load;
}

static void probe_elf(xx_io_device *device, int64_t size, const unsigned char *header, size_t got, int native_available,
                      int emulator_available, xxwidgets_debugger_project_info *info)
{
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
    if (abi == 9 || (abi == 0 && !memcmp(header + 8, "FreeBSD", 7))) {
        wcscpy(info->emulator_label, L"Emulator (FreeBSD)");
        snprintf(info->target, sizeof(info->target), "ELF%d / FreeBSD / OS ABI %u / machine %u", bits, abi, machine);
        if (abi == 9 && little && bits == 32 && x86 && type == 2 && static_elf_programs(device, size, header, bits, little)) {
            snprintf(info->target, sizeof(info->target), "ELF32 / x86 / FreeBSD");
            if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
        } else {
            snprintf(info->message, sizeof(info->message), "FreeBSD requires a static i386 executable with ELF OS ABI 9.");
        }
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
            snprintf(info->message, sizeof(info->message), "Choose a static MIPS o32 or n64 ET_EXEC executable.");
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
    else if (arm32 && type == 3) snprintf(info->message, sizeof(info->message), "ARM32 ELF emulation requires ET_EXEC, not ET_DYN.");
    else if (arm64 && type == 3) snprintf(info->message, sizeof(info->message), "ARM64 ELF emulation requires ET_EXEC, not ET_DYN.");
    else if (arm64 && type == 2 && !emulator_available) snprintf(info->message, sizeof(info->message), "ARM64 ELF requires the emulator backend.");
    else if (type == 3) snprintf(info->message, sizeof(info->message), "ELF emulation requires ET_EXEC; PIE/shared images (ET_DYN) need real debugging.");
    else if (type != 2) snprintf(info->message, sizeof(info->message), "Choose an ELF executable; relocatable objects cannot be launched.");
}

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
    if (ne) {
        if (offset < 64 || header[0x36] != 2 || (read16(header + 12, 1) & 0xa010) ||
            !read16(header + 22, 1) || read16(header + 22, 1) > read16(header + 28, 1)) {
            snprintf(info->message, sizeof(info->message), "Expected a Win16 NE executable with a code segment.");
            return;
        }
    } else if (read16(header + 2, 1) || read32(header + 4, 1) || read16(header + 8, 1) < 2 ||
               read16(header + 8, 1) > 4 || read16(header + 10, 1) != 1 || (read32(header + 16, 1) & 0x3a000) ||
               read32(header + 40, 1) != 4096 || !read32(header + 24, 1) || read32(header + 24, 1) > read32(header + 68, 1)) {
        snprintf(info->message, sizeof(info->message), "Expected an OS/2 LX executable with a valid start object.");
        return;
    }
    if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
}

/* A PE/NE/LX signature alone does not imply a runnable DOS image. */
static int dos_entry_available(const unsigned char *header, size_t got, int64_t size)
{
    if (got < 28) return 0;
    uint32_t pages = read16(header + 4, 1), last = read16(header + 2, 1);
    uint32_t bytes = read16(header + 8, 1) * 16u;
    if (!pages || last > 512 || bytes < 28) return 0;
    uint32_t declared = (pages - 1) * 512u + (last ? last : 512u);
    uint32_t entry = bytes + read16(header + 22, 1) * 16u + read16(header + 20, 1);
    uint32_t relocations = read16(header + 6, 1);
    return entry < declared && declared <= size &&
           (!relocations || read16(header + 24, 1) + relocations * 4u <= bytes);
}

static void probe_mz(xx_io_device *device, int64_t size, const unsigned char *header, size_t got, int native_available, int emulator_available,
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
        if (!dos_entry_available(header, got, size))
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
        int x86 = (bits == 32 && machine == 0x14c) || (bits == 64 && machine == 0x8664);
        int arm = machine == 0x1c0 || machine == 0x1c2 || machine == 0x1c4;
        if (x86) info->arch = bits == 64 ? XXWIDGETS_DEBUGGER_ARCH_X86_64 : XXWIDGETS_DEBUGGER_ARCH_X86_32;
        else if (bits == 64 && machine == 0xaa64) info->arch = XXWIDGETS_DEBUGGER_ARCH_ARM64;
        else if (bits == 32 && arm) info->arch = XXWIDGETS_DEBUGGER_ARCH_ARM32;
        snprintf(info->target, sizeof(info->target), "%s / %s / Windows", bits == 64 ? "PE64" : bits == 32 ? "PE32" : "PE",
                 x86 ? (bits == 64 ? "x86-64" : "x86") : machine == 0xaa64 ? "ARM64" : arm ? "ARM32" : "other CPU");
        if (bits) info->format = bits == 64 ? XXWIDGETS_DEBUGGER_FORMAT_PE64 : XXWIDGETS_DEBUGGER_FORMAT_PE32;
#if defined(_WIN32)
        if (native_available && x86 && native_x86(bits)) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_NATIVE;
#else
        (void)native_available;
#endif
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

static void probe_macho(xx_io_device *device, int64_t size, const unsigned char *header, size_t got, int native_available,
                        int emulator_available, xxwidgets_debugger_project_info *info)
{
    uint32_t magic = got >= 4 ? read32(header, 0) : 0;
    int arm64 = macho_arm64(header, got);
    int fat = magic == UINT32_C(0xcafebabe) || magic == UINT32_C(0xbebafeca) || magic == UINT32_C(0xcafebabf) || magic == UINT32_C(0xbfbafeca);
    wcscpy(info->emulator_label, L"Emulator (macOS)");
    if (fat && got >= 8) {
        int little = magic == UINT32_C(0xbebafeca) || magic == UINT32_C(0xbfbafeca);
        int wide = magic == UINT32_C(0xcafebabf) || magic == UINT32_C(0xbfbafeca);
        unsigned count = read32(header + 4, little), stride = wide ? 32u : 20u;
        uint64_t table_end = 8u + (uint64_t)count * stride;
        /* Match xxemul's slice preference and reject invalid container extents. */
        int best = 0;
        if (count <= 64 && table_end <= (uint64_t)size) {
            for (unsigned i = 0; i < count; ++i) {
                unsigned char slice[32], image[32];
                if (!xx_io_read_at(device, 8 + (int64_t)i * stride, slice, stride)) { arm64 = 0; break; }
                uint64_t offset = wide ? read64(slice + 8, little) : read32(slice + 8, little);
                uint64_t length = wide ? read64(slice + 16, little) : read32(slice + 12, little);
                unsigned alignment = read32(slice + (wide ? 24 : 16), little);
                if (alignment > 63 || (offset & ((UINT64_C(1) << alignment) - 1)) || offset < table_end || !length ||
                    offset > (uint64_t)size || length > (uint64_t)size - offset || (wide && read32(slice + 28, little))) {
                    arm64 = 0;
                    break;
                }
                if (read32(slice, little) != UINT32_C(0x0100000c)) continue;
                unsigned subtype = read32(slice + 4, little), cpu = subtype & 0xffffffu;
                int rank = cpu == 2 ? 2 : cpu == 0 ? 1 : 0;
                if (rank <= best) continue;
                best = rank;
                arm64 = length >= sizeof(image) && xx_io_read_at(device, (int64_t)offset, image, sizeof(image)) &&
                        macho_arm64(image, sizeof(image)) && read32(image + 8, 1) == subtype;
            }
        }
    }
    if (arm64) {
        info->arch = XXWIDGETS_DEBUGGER_ARCH_ARM64;
        info->format = XXWIDGETS_DEBUGGER_FORMAT_MACHO64;
        if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
    }
    snprintf(info->target, sizeof(info->target), "%s / %s / macOS", fat ? "Universal Mach-O" : "Mach-O", arm64 ? "ARM64" : "other CPU");
#if defined(__APPLE__) && (defined(__arm64__) || defined(__aarch64__))
    if (native_available && arm64) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_NATIVE;
#else
    (void)native_available;
#endif
    if (!arm64) snprintf(info->message, sizeof(info->message), "Choose a macOS ARM64 executable or a universal image containing an ARM64 slice.");
}

xxwidgets_status xxwidgets_debugger_xxdebug_probe_project(const char *program, xxwidgets_debugger_project_info *info, void *user_data)
{
    unsigned char header[64];
    xx_io_device *device;
    int64_t size;
    size_t got;
    int native_available = xxdebug_backend_native() != NULL;
    int emulator_available = xxdebug_backend_emul() != NULL;
    uint32_t magic;
    (void)user_data;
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
    if (got >= 4 && !memcmp(header, "\177ELF", 4)) probe_elf(device, size, header, got, native_available, emulator_available, info);
    else if (got >= 2 && ((!memcmp(header, "MZ", 2)) || !memcmp(header, "ZM", 2))) {
        probe_mz(device, size, header, got, native_available, emulator_available, info);
        info->dos_exe_available = (info->backends & XXWIDGETS_DEBUGGER_PROJECT_EMULATOR) && dos_entry_available(header, got, size);
    } else if (got >= 2 && !memcmp(header, "LX", 2)) probe_legacy_x86(device, size, 0, 0, emulator_available, info);
    else if (magic == UINT32_C(0xfeedface) || magic == UINT32_C(0xcefaedfe) || magic == UINT32_C(0xfeedfacf) || magic == UINT32_C(0xcffaedfe) ||
             magic == UINT32_C(0xcafebabe) || magic == UINT32_C(0xbebafeca) || magic == UINT32_C(0xcafebabf) || magic == UINT32_C(0xbfbafeca))
        probe_macho(device, size, header, got, native_available, emulator_available, info);
    else if ((magic & UINT32_C(0x3fffffff)) == 0x3f3u) {
        info->format = XXWIDGETS_DEBUGGER_FORMAT_AMIGA_HUNK;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_M68K;
        wcscpy(info->emulator_label, L"Emulator (AmigaOS)");
        snprintf(info->target, sizeof(info->target), "Amiga Hunk / MC68000 / AmigaOS");
        if (got < 40 || (size & 3) || read32(header + 4, 0) || read32(header + 12, 0) > read32(header + 16, 0) ||
            read32(header + 16, 0) >= read32(header + 8, 0) || read32(header + 16, 0) - read32(header + 12, 0) >= 65536u)
            snprintf(info->message, sizeof(info->message), "Incomplete or unsupported Amiga Hunk executable.");
        else if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
    } else if (com_suffix(program)) {
        info->format = XXWIDGETS_DEBUGGER_FORMAT_COM;
        info->arch = XXWIDGETS_DEBUGGER_ARCH_X86_16;
        wcscpy(info->emulator_label, L"Emulator (DOS)");
        snprintf(info->target, sizeof(info->target), "COM / x86 / DOS");
        if (emulator_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_EMULATOR;
    } else {
        snprintf(info->target, sizeof(info->target), "%s", got >= 2 && !memcmp(header, "#!", 2) ? "Host script" : "Unknown executable format");
        if (native_available) info->backends |= XXWIDGETS_DEBUGGER_PROJECT_NATIVE;
        snprintf(info->message, sizeof(info->message), "The host loader will validate this file; no emulator format was detected.");
    }
    xx_io_close(device);
    if (!info->backends && !info->message[0]) snprintf(info->message, sizeof(info->message), "No compiled debugger backend supports this target on this host.");
    return XXWIDGETS_OK;
}
