/* The value a literal denotes, from its token's text (ch1 3), and the UTF-8 a
   string is made of. */
#include "ludo_frontend.h"

#include <math.h>
#include <stdlib.h>

bool ludo_literal_integer(const char *text, size_t length, uint64_t *value) {
    unsigned base = 10;
    size_t i = 0;
    if (length > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'b')) {
        base = text[1] == 'x' ? 16u : 2u;
        i = 2;
    }
    uint64_t total = 0;
    for (; i < length; i++) {
        char ch = text[i];
        unsigned digit;
        if (ch == '_') {
            continue;
        }
        if (ch >= '0' && ch <= '9') {
            digit = (unsigned)(ch - '0');
        } else if (ch >= 'a' && ch <= 'f') {
            digit = (unsigned)(ch - 'a') + 10u;
        } else {
            digit = (unsigned)(ch - 'A') + 10u;
        }
        if (total > (UINT64_MAX - digit) / base) {
            return false;
        }
        total = total * base + digit;
    }
    *value = total;
    return true;
}

/* strtod wants a terminated buffer and the source is not one; the digit
   separators ch1 3.1 admits are dropped on the way. A float literal longer
   than the buffer reads as infinity, which no literal in a real program is. */
double ludo_literal_float(const char *text, size_t length) {
    char buffer[128];
    size_t used = 0;
    for (size_t i = 0; i < length; i++) {
        if (text[i] != '_') {
            if (used + 1 >= sizeof buffer) {
                return HUGE_VAL;
            }
            buffer[used++] = text[i];
        }
    }
    buffer[used] = '\0';
    return strtod(buffer, NULL);
}

static uint32_t digit_of(char ch) {
    return ch <= '9' ? (uint32_t)(ch - '0') : (uint32_t)((ch | 0x20) - 'a') + 10u;
}

/* ch1 1.1: a scalar value's UTF-8. */
size_t ludo_encode_scalar(uint32_t scalar, uint8_t *out) {
    if (scalar < 0x80u) {
        out[0] = (uint8_t)scalar;
        return 1;
    }
    size_t rest = scalar < 0x800u ? 1 : scalar < 0x10000u ? 2 : 3;
    static const uint8_t lead[] = {0, 0xC0u, 0xE0u, 0xF0u};
    out[0] = (uint8_t)(lead[rest] | (scalar >> (6u * rest)));
    for (size_t i = 1; i <= rest; i++) {
        out[i] = (uint8_t)(0x80u | ((scalar >> (6u * (rest - i))) & 0x3Fu));
    }
    return rest + 1;
}

size_t ludo_literal_string(const char *text, size_t length, uint8_t *out) {
    static const char escapes[] = "n\nt\tr\r0\0\\\\\"\"";
    size_t used = 0;
    for (size_t i = 1; i + 1 < length; i++) { /* inside the quotes */
        if (text[i] != '\\') {
            out[used++] = (uint8_t)text[i];
            continue;
        }
        i++;
        if (text[i] == 'u' && text[i + 1] == '{') {
            uint32_t scalar = 0;
            for (i += 2; i + 1 < length && text[i] != '}'; i++) {
                scalar = (scalar << 4) | (digit_of(text[i]) & 0xFu);
            }
            used += ludo_encode_scalar(scalar & 0x1FFFFFu, out + used);
            continue;
        }
        for (size_t e = 0; e + 2 < sizeof escapes; e += 2) {
            if (escapes[e] == text[i]) {
                out[used++] = (uint8_t)escapes[e + 1];
            }
        }
    }
    return used;
}

uint32_t ludo_utf8_decode(const uint8_t *bytes, size_t length, size_t *at) {
    static const uint32_t replacement = 0xFFFDu;
    uint8_t lead = bytes[(*at)++];
    if (lead < 0x80u) {
        return lead;
    }
    if (lead < 0xC2u || lead > 0xF4u) {
        return replacement;
    }
    unsigned rest = lead < 0xE0u ? 1 : lead < 0xF0u ? 2 : 3;
    uint32_t scalar = lead & (0x3Fu >> rest);
    /* The first continuation byte is narrowed where an overlong form, a
       surrogate or a value past U+10FFFF would start. */
    uint8_t low = lead == 0xE0u ? 0xA0u : lead == 0xF0u ? 0x90u : 0x80u;
    uint8_t high = lead == 0xEDu ? 0x9Fu : lead == 0xF4u ? 0x8Fu : 0xBFu;
    for (unsigned i = 0; i < rest; i++) {
        if (*at >= length || bytes[*at] < low || bytes[*at] > high) {
            return replacement;
        }
        scalar = (scalar << 6u) | (bytes[(*at)++] & 0x3Fu);
        low = 0x80u;
        high = 0xBFu;
    }
    return scalar;
}
