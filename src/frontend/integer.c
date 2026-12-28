#include "ludo_frontend.h"

#include <math.h>

/* One definition of arithmetic and casts for the constant folder and the
   evaluator, so ch4 12.10 holds by construction: a constant never folds to a
   value the same expression would not produce at run time. */

static unsigned width(ludo_type_kind kind) {
    static const unsigned bits[] = {8, 16, 32, 64, 8, 16, 32, 64, 64};
    return bits[(size_t)kind - (size_t)LUDO_TYPE_I8];
}

static bool is_signed(ludo_type_kind kind) { return kind >= LUDO_TYPE_I8 && kind <= LUDO_TYPE_I64; }

static bool fits(ludo_type_kind kind, int64_t value_signed, uint64_t value_unsigned) {
    unsigned w = width(kind);
    if (is_signed(kind)) {
        if (w == 64) {
            return true;
        }
        int64_t limit = (int64_t)1 << (w - 1);
        return value_signed >= -limit && value_signed < limit;
    }
    return w == 64 || value_unsigned < ((uint64_t)1 << w);
}

/* ch2 2.9.1: truncate or extend to the width, under the target's sign. */
static uint64_t to_width(ludo_type_kind kind, uint64_t bits) {
    unsigned w = width(kind);
    if (w == 64) {
        return bits;
    }
    uint64_t mask = ((uint64_t)1 << w) - 1;
    bits &= mask;
    bool negative = is_signed(kind) && (bits >> (w - 1)) != 0;
    return negative ? bits | ~mask : bits;
}

ludo_integer_status ludo_integer_op(ludo_type_kind kind, ludo_token_kind op, uint64_t a, uint64_t b,
                                    uint64_t *out) {
    bool overflow = false;
    if ((op == LUDO_TOK_SLASH || op == LUDO_TOK_PERCENT) && b == 0) {
        return LUDO_INTEGER_DIVISION_BY_ZERO;
    }
    if (is_signed(kind)) {
        int64_t x = (int64_t)a;
        int64_t y = (int64_t)b;
        int64_t r = 0;
        if (op == LUDO_TOK_PLUS) {
            overflow = __builtin_add_overflow(x, y, &r);
        } else if (op == LUDO_TOK_MINUS) {
            overflow = __builtin_sub_overflow(x, y, &r);
        } else if (op == LUDO_TOK_STAR) {
            overflow = __builtin_mul_overflow(x, y, &r);
        } else if (op == LUDO_TOK_SLASH) {
            overflow = x == INT64_MIN && y == -1;
            r = overflow ? 0 : x / y;
        } else if (op == LUDO_TOK_PERCENT) {
            r = y == -1 ? 0 : x % y; /* ch2 8.3: 0 fits, and C has no INT64_MIN % -1 */
        } else if (op == LUDO_TOK_AMP) {
            r = x & y;
        } else if (op == LUDO_TOK_PIPE) {
            r = x | y;
        } else if (op == LUDO_TOK_TILDE) {
            r = x ^ y;
        } else {
            /* A count outside the width is a fault, and the bits that << pushes out are gone
               (ch2 8.3.1). */
            overflow = y < 0 || y >= (int64_t)width(kind);
            r = overflow ? 0
                         : (op == LUDO_TOK_SHL ? (int64_t)to_width(kind, (uint64_t)x << (unsigned)y)
                                               : x >> (unsigned)y);
        }
        *out = (uint64_t)r;
        return overflow || !fits(kind, r, 0) ? LUDO_INTEGER_OVERFLOW : LUDO_INTEGER_OK;
    }
    uint64_t r = 0;
    if (op == LUDO_TOK_PLUS) {
        overflow = __builtin_add_overflow(a, b, &r);
    } else if (op == LUDO_TOK_MINUS) {
        overflow = __builtin_sub_overflow(a, b, &r);
    } else if (op == LUDO_TOK_STAR) {
        overflow = __builtin_mul_overflow(a, b, &r);
    } else if (op == LUDO_TOK_SLASH) {
        r = a / b;
    } else if (op == LUDO_TOK_PERCENT) {
        r = a % b;
    } else if (op == LUDO_TOK_AMP) {
        r = a & b;
    } else if (op == LUDO_TOK_PIPE) {
        r = a | b;
    } else if (op == LUDO_TOK_TILDE) {
        r = a ^ b;
    } else {
        overflow = b >= width(kind);
        r = overflow ? 0 : (op == LUDO_TOK_SHL ? to_width(kind, a << b) : a >> b);
    }
    *out = r;
    return overflow || !fits(kind, 0, r) ? LUDO_INTEGER_OVERFLOW : LUDO_INTEGER_OK;
}

double ludo_float_op(ludo_type_kind kind, ludo_token_kind op, double a, double b) {
    if (kind == LUDO_TYPE_F32) {
        float x = (float)a;
        float y = (float)b;
        float r = op == LUDO_TOK_PLUS    ? x + y
                  : op == LUDO_TOK_MINUS ? x - y
                  : op == LUDO_TOK_STAR  ? x * y
                  : op == LUDO_TOK_SLASH ? x / y
                                         : fmodf(x, y);
        return r;
    }
    return op == LUDO_TOK_PLUS    ? a + b
           : op == LUDO_TOK_MINUS ? a - b
           : op == LUDO_TOK_STAR  ? a * b
           : op == LUDO_TOK_SLASH ? a / b
                                  : fmod(a, b);
}

/* ch2 2.9.2: toward zero, saturating, and NaN is 0. */
static uint64_t float_to_integer(ludo_type_kind kind, double value) {
    unsigned w = width(kind);
    if (isnan(value)) {
        return 0;
    }
    if (is_signed(kind)) {
        double limit = ldexp(1.0, (int)w - 1);
        int64_t largest = (int64_t)(((uint64_t)1 << (w - 1)) - 1);
        int64_t r = value >= limit ? largest : value < -limit ? -largest - 1 : (int64_t)value;
        return (uint64_t)r;
    }
    if (value <= 0.0) {
        return 0;
    }
    return value >= ldexp(1.0, (int)w) ? UINT64_MAX >> (64 - w) : (uint64_t)value;
}

static double integer_to_float(ludo_type_kind from, ludo_type_kind to, uint64_t bits) {
    if (to == LUDO_TYPE_F32) {
        return is_signed(from) ? (float)(int64_t)bits : (float)bits;
    }
    return is_signed(from) ? (double)(int64_t)bits : (double)bits;
}

static bool is_float(ludo_type_kind kind) { return kind == LUDO_TYPE_F32 || kind == LUDO_TYPE_F64; }

bool ludo_number_cast(ludo_type_kind from, ludo_type_kind to, uint64_t bits, double number,
                      uint64_t *out_bits, double *out_number) {
    *out_bits = 0;
    *out_number = 0.0;
    if (is_float(from) && is_float(to)) {
        *out_number = to == LUDO_TYPE_F32 ? (double)(float)number : number;
        return *out_number == number;
    }
    if (is_float(from)) {
        *out_bits = float_to_integer(to, number);
        return integer_to_float(to, LUDO_TYPE_F64, *out_bits) == number;
    }
    if (is_float(to)) {
        *out_number = integer_to_float(from, to, bits);
        /* The largest integers round up to a power of two their own type does
           not hold, and coming back would saturate onto the original. */
        double limit = ldexp(1.0, (int)width(from) - (is_signed(from) ? 1 : 0));
        return *out_number < limit && float_to_integer(from, *out_number) == bits;
    }
    *out_bits = to_width(to, bits);
    return to_width(from, *out_bits) == bits;
}
