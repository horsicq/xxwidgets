/* SPDX-License-Identifier: MIT */
#ifndef XXWIDGETS_DEBUGGER_NUMBER_H
#define XXWIDGETS_DEBUGGER_NUMBER_H
#include <stddef.h>
#include <string.h>

enum { XXNUM_HEX, XXNUM_SIGNED, XXNUM_UNSIGNED, XXNUM_BINARY, XXNUM_COUNT };
#define XXNUM_TEXT_SIZE 129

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
#endif
