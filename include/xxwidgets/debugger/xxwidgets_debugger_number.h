/* SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_DEBUGGER_NUMBER_H
#define XXWIDGETS_DEBUGGER_NUMBER_H
#include <float.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { XXNUM_HEX, XXNUM_SIGNED, XXNUM_UNSIGNED, XXNUM_BINARY, XXNUM_HEX8, XXNUM_HEX16, XXNUM_HEX32, XXNUM_HEX64, XXNUM_FLOAT32, XXNUM_FLOAT64, XXNUM_COUNT };
#define XXNUM_TEXT_SIZE 129

/* Keep the exact selection width, including leading zeroes and odd byte
 * counts, so the signed conversion uses the correct sign bit. */
#define XXNUM_MAX_BYTES 16u
#define XXNUM_RAW_SIZE (2 * XXNUM_MAX_BYTES + 3)
static inline int xxwidgets_debug_memory_number(const unsigned char *data, size_t width, int big_endian, char out[XXNUM_RAW_SIZE])
{
    static const char digits[] = "0123456789ABCDEF";
    if (!data || !out || !width || width > XXNUM_MAX_BYTES) return 0;
    out[0] = '0';
    out[1] = 'x';
    for (size_t i = 0; i < width; ++i) {
        unsigned byte = data[big_endian ? i : width - 1 - i];
        out[2 + 2 * i] = digits[byte >> 4];
        out[3 + 2 * i] = digits[byte & 15];
    }
    out[2 + 2 * width] = 0;
    return 1;
}

/* Render a complete stack word in increasing address order. Grouped
 * number formats instead keep the most significant digit on the left. */
static inline int xxwidgets_debug_memory_bytes(const char *raw, size_t width, int big_endian, char out[24])
{
    if (!raw || !out || !width || width > 8) return 0;
    if (raw[0] == '0' && (raw[1] == 'x' || raw[1] == 'X')) raw += 2;
    if (strlen(raw) != width * 2 || strspn(raw, "0123456789abcdefABCDEF") != width * 2) return 0;
    for (size_t i = 0; i < width; ++i) {
        size_t source = 2 * (big_endian ? i : width - 1 - i);
        out[3 * i] = raw[source];
        out[3 * i + 1] = raw[source + 1];
        out[3 * i + 2] = i + 1 == width ? 0 : ' ';
    }
    return 1;
}

/* The integer is already in host byte order. Inspect special values before
 * loading a float so even signaling NaNs can be displayed safely. */
static inline int xxwidgets_debug_float(uint64_t bits, size_t width, char *out, size_t capacity)
{
#if FLT_RADIX == 2 && FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128 && DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024
    if (!out || !capacity || sizeof(float) != 4 || sizeof(double) != 8 || (width != 4 && width != 8)) return 0;
    uint64_t exponent = width == 4 ? UINT64_C(0x7f800000) : UINT64_C(0x7ff0000000000000);
    uint64_t fraction = width == 4 ? UINT64_C(0x007fffff) : UINT64_C(0x000fffffffffffff);
    if ((bits & exponent) == exponent) {
        const char *text = (bits & fraction) ? "NaN" : ((bits >> (width * 8 - 1)) & 1) ? "-Inf" : "+Inf";
        int n = snprintf(out, capacity, "%s", text);
        return n > 0 && (size_t)n < capacity;
    }
    double value;
    if (width == 4) {
        uint32_t raw = (uint32_t)bits;
        float single;
        memcpy(&single, &raw, sizeof(single));
        value = single;
    } else memcpy(&value, &bits, sizeof(value));
    int n = snprintf(out, capacity, width == 4 ? "%.9g" : "%.17g", value);
    if (n <= 0 || (size_t)n >= capacity) return 0;
    /* Keep a dot in copied numbers without changing the process locale. */
    char *point = out + strspn(out, "-0123456789");
    if (*point && *point != 'e' && *point != '.') {
        char *digits = point + strcspn(point, "0123456789");
        *point = '.';
        memmove(point + 1, digits, strlen(digits) + 1);
    }
    return 1;
#else
    (void)bits;
    (void)width;
    (void)out;
    (void)capacity;
    return 0;
#endif
}

/* Render the complete width supplied by the register/stack provider, including
 * XMM and 80-bit payloads. Missing bytes and non-numeric rows stay verbatim. */
static inline const char *xxwidgets_debug_number(const char *raw, unsigned format, char out[XXNUM_TEXT_SIZE])
{
    if (!raw || format == XXNUM_HEX || format >= XXNUM_COUNT) return raw;
    const char *digits = raw;
    if (raw[0] == '0' && (raw[1] == 'x' || raw[1] == 'X')) digits += 2;
    size_t width = strlen(digits);
    if (!width || width > 32) return raw;
    unsigned char nibbles[32];
    for (size_t i = 0; i < width; ++i) {
        char c = digits[i];
        if (c >= '0' && c <= '9') nibbles[i] = c - '0';
        else if (c >= 'a' && c <= 'f') nibbles[i] = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') nibbles[i] = c - 'A' + 10;
        else return raw;
    }
    if (format == XXNUM_FLOAT32 || format == XXNUM_FLOAT64) {
        size_t group = format == XXNUM_FLOAT32 ? 8 : 16;
        if ((width != 8 && width != 16 && width != 32) || width < group) return raw;
        /* SIMD lane zero occupies the low bits, at the right of the input. */
        size_t used = 0;
        if (width > group) out[used++] = '[';
        for (size_t end = width; end; end -= group) {
            uint64_t bits = 0;
            for (size_t i = end - group; i < end; ++i) bits = (bits << 4) | nibbles[i];
            if (end != width) {
                out[used++] = ',';
                out[used++] = ' ';
            }
            if (!xxwidgets_debug_float(bits, group / 2, out + used, XXNUM_TEXT_SIZE - used)) return raw;
            used += strlen(out + used);
            if (used > XXNUM_TEXT_SIZE - 3) return raw;
        }
        if (width > group) out[used++] = ']';
        out[used] = 0;
        return out;
    }
    if (format >= XXNUM_HEX8) {
        /* Split the displayed value, not memory. Keep the high bits on the
         * left regardless of target byte order, without padding short rows. */
        size_t group = (size_t)2 << (format - XXNUM_HEX8);
        if (width <= group || width % group) return raw;
        char *at = out;
        if (raw != digits) {
            *at++ = raw[0];
            *at++ = raw[1];
        }
        for (size_t i = 0; i < width; ++i) {
            if (i && i % group == 0) *at++ = ' ';
            *at++ = digits[i];
        }
        *at = 0;
        return out;
    }
    if (format == XXNUM_BINARY) {
        for (size_t i = 0; i < width * 4; ++i)
            out[i] = (char)('0' + ((nibbles[i / 4] >> (3 - i % 4)) & 1));
        out[width * 4] = 0;
        return out;
    }
    int negative = format == XXNUM_SIGNED && nibbles[0] >= 8;
    if (negative) {
        unsigned carry = 1;
        for (size_t i = width; i; --i) {
            unsigned next = 15u - nibbles[i - 1] + carry;
            nibbles[i - 1] = next & 15u;
            carry = next >> 4;
        }
    }
    unsigned char decimal[40] = {0};
    size_t used = 1;
    for (size_t i = 0; i < width; ++i) {
        unsigned carry = nibbles[i];
        for (size_t j = 0; j < used; ++j) {
            unsigned next = decimal[j] * 16u + carry;
            decimal[j] = next % 10u;
            carry = next / 10u;
        }
        while (carry) {
            decimal[used++] = carry % 10u;
            carry /= 10u;
        }
    }
    char *at = out;
    if (negative) *at++ = '-';
    while (used) *at++ = (char)('0' + decimal[--used]);
    *at = 0;
    return out;
}

/* Hex text rounds the width up to whole nibbles. Trim only padding
 * in binary output when the provider knows the exact field width. */
static inline const char *xxwidgets_debug_number_bits(const char *raw, unsigned format, unsigned bits, char out[XXNUM_TEXT_SIZE])
{
    const char *result = xxwidgets_debug_number(raw, format, out);
    if (format == XXNUM_BINARY && bits && result == out) {
        size_t length = strlen(out);
        if (length > bits && strspn(out, "0") >= length - bits)
            memmove(out, out + length - bits, bits + 1);
    }
    return result;
}
#endif
