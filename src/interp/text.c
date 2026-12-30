/* Text as bytes (ch2 17). interp/ has no printf, and would not want its
   rounding if it had: a float is written as the fewest digits that read back
   as the same value, the same on every machine. */
#include "text.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

size_t ludo_text_fit(const uint8_t *bytes, size_t length, size_t capacity) {
    size_t fits = 0;
    while (fits < length) {
        size_t end = fits;
        (void)ludo_utf8_decode(bytes, length, &end);
        if (end > capacity) {
            break;
        }
        fits = end;
    }
    return fits;
}

size_t ludo_text_integer(uint64_t bits, bool is_signed, uint8_t *out) {
    size_t used = 0;
    if (is_signed && (bits >> 63u) != 0) {
        out[used++] = '-';
        bits = 0u - bits;
    }
    uint8_t digits[20];
    size_t count = 0;
    do {
        digits[count++] = (uint8_t)('0' + bits % 10u);
        bits /= 10u;
    } while (bits != 0);
    while (count != 0) {
        out[used++] = digits[--count];
    }
    return used;
}

/* A decimal: 0.d1 d2 d3 ... times ten to the point. */
typedef struct decimal {
    uint8_t digits[800]; /* an f64 has at most 767 significant digits */
    size_t count;
    int point;
} decimal;

/* The exact value of a finite, positive double. */
static decimal exact(double value) {
    enum { LIMBS = 96 };
    static const uint32_t base = 1000000000u;
    uint32_t limbs[LIMBS] = {0};
    size_t used = 0;
    int exponent = 0;
    uint64_t whole = (uint64_t)ldexp(frexp(value, &exponent), 53);
    exponent -= 53;
    for (; exponent < 0 && whole % 2 == 0; exponent++) {
        whole /= 2;
    }
    for (; whole != 0; whole /= base) {
        limbs[used++] = (uint32_t)(whole % base);
    }
    /* m * 2^-k is m * 5^k / 10^k. */
    uint32_t factor = exponent < 0 ? 5 : 2;
    int times = exponent < 0 ? -exponent : exponent;
    for (int i = 0; i < times; i++) {
        uint64_t carry = 0;
        for (size_t k = 0; k < used; k++) {
            uint64_t product = (uint64_t)limbs[k] * factor + carry;
            limbs[k] = (uint32_t)(product % base);
            carry = product / base;
        }
        if (carry != 0) {
            limbs[used++] = (uint32_t)carry;
        }
    }
    decimal made = {.count = 0};
    for (size_t k = used; k-- != 0;) {
        uint32_t limb = limbs[k];
        for (uint32_t place = base / 10; place != 0; place /= 10) {
            uint8_t digit = (uint8_t)(limb / place % 10u);
            if (made.count != 0 || digit != 0) {
                made.digits[made.count++] = digit;
            }
        }
    }
    made.point = (int)made.count - (exponent < 0 ? times : 0);
    return made;
}

/* from, correctly rounded to at most count digits, a tie to the even one. */
static decimal rounded(const decimal *from, size_t count) {
    decimal made = {.count = from->count < count ? from->count : count, .point = from->point};
    memcpy(made.digits, from->digits, made.count);
    if (from->count > count) {
        uint8_t dropped = from->digits[count];
        bool more = false;
        for (size_t i = count + 1; i < from->count; i++) {
            more = more || from->digits[i] != 0;
        }
        bool up = dropped > 5 || (dropped == 5 && (more || made.digits[count - 1] % 2 != 0));
        size_t i = count;
        while (up && i != 0) {
            up = ++made.digits[--i] == 10;
            made.digits[i] = up ? 0 : made.digits[i];
        }
        if (up) { /* 99.9 became 100 */
            made.digits[0] = 1;
            made.count = 1;
            made.point++;
        }
    }
    while (made.count > 1 && made.digits[made.count - 1] == 0) {
        made.count--;
    }
    return made;
}

static size_t write_decimal(const decimal *value, uint8_t *out) {
    size_t used = 0;
    int digits = (int)value->count;
    int last = value->point >= digits ? value->point + 1 : digits; /* a digit after the point */
    if (value->point <= 0) {
        out[used++] = '0';
        out[used++] = '.';
    }
    for (int i = value->point < 0 ? value->point : 0; i < last; i++) {
        if (i == value->point && i > 0) {
            out[used++] = '.';
        }
        out[used++] = (uint8_t)('0' + (i >= 0 && i < digits ? value->digits[i] : 0));
    }
    return used;
}

static size_t write_word(const char *word, uint8_t *out) {
    size_t length = strlen(word);
    memcpy(out, word, length);
    return length;
}

size_t ludo_text_float(double value, bool single, uint8_t *out) {
    if (isnan(value)) {
        return write_word("nan", out);
    }
    size_t sign = signbit(value) ? 1u : 0u;
    out[0] = '-'; /* written over when there is none */
    out += sign;
    if (isinf(value)) {
        return sign + write_word("inf", out);
    }
    if (value == 0.0) {
        return sign + write_word("0.0", out);
    }
    double magnitude = fabs(value);
    decimal whole = exact(magnitude);
    size_t used = 0;
    /* 17 digits tell any two f64s apart, so the last turn always reads back. */
    for (size_t count = 1; count <= 17; count++) {
        char text[LUDO_TEXT_NUMBER_MAX + 1];
        decimal candidate = rounded(&whole, count);
        used = write_decimal(&candidate, out);
        memcpy(text, out, used);
        text[used] = '\0';
        if ((single ? (double)strtof(text, NULL) : strtod(text, NULL)) == magnitude) {
            break;
        }
    }
    return sign + used;
}

bool ludo_text_add(ludo_text_builder *to, const uint8_t *bytes, size_t count) {
    uint8_t *grown = ludo_arena_widen(to->arena, to->bytes, to->count, count, &to->capacity);
    if (grown == NULL && count != 0) {
        return false;
    }
    to->bytes = grown;
    if (count != 0) {
        memcpy(to->bytes + to->count, bytes, count);
    }
    to->count += count;
    return true;
}

bool ludo_text_add_text(ludo_text_builder *to, const uint8_t *bytes, size_t count) {
    for (size_t at = 0; at < count;) {
        uint8_t encoded[4];
        const size_t length = ludo_encode_scalar(ludo_utf8_decode(bytes, count, &at), encoded);
        if (!ludo_text_add(to, encoded, length)) {
            return false;
        }
    }
    return true;
}

bool ludo_text_add_value(ludo_text_builder *to, ludo_type_kind kind, uint64_t bits, double number) {
    uint8_t digits[LUDO_TEXT_NUMBER_MAX];
    if (kind == LUDO_TYPE_BOOL) {
        return ludo_text_add(to, digits, write_word(bits != 0 ? "true" : "false", digits));
    }
    if (kind == LUDO_TYPE_F32 || kind == LUDO_TYPE_F64) {
        return ludo_text_add(to, digits, ludo_text_float(number, kind == LUDO_TYPE_F32, digits));
    }
    if (kind == LUDO_TYPE_CHAR) {
        return ludo_text_add(to, digits, ludo_encode_scalar((uint32_t)bits, digits));
    }
    const bool is_signed = kind >= LUDO_TYPE_I8 && kind <= LUDO_TYPE_I64;
    return ludo_text_add(to, digits, ludo_text_integer(bits, is_signed, digits));
}

bool ludo_text_add_words(ludo_text_builder *to, const char *words) {
    return ludo_text_add(to, (const uint8_t *)words, strlen(words));
}

bool ludo_text_add_pixels(ludo_text_builder *to, float value) {
    uint8_t digits[LUDO_TEXT_NUMBER_MAX];
    size_t count = ludo_text_float((double)value, true, digits);
    if (count > 2 && memcmp(digits + count - 2, ".0", 2) == 0) {
        count -= 2;
    }
    return ludo_text_add(to, digits, count);
}
