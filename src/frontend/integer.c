#include "ludo_frontend.h"

/* One definition of integer arithmetic for the constant folder and the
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
        } else if (op == LUDO_TOK_SLASH || op == LUDO_TOK_PERCENT) {
            overflow = x == INT64_MIN && y == -1;
            r = overflow ? 0 : (op == LUDO_TOK_SLASH ? x / y : x % y);
        } else if (op == LUDO_TOK_AMP) {
            r = x & y;
        } else if (op == LUDO_TOK_PIPE) {
            r = x | y;
        } else if (op == LUDO_TOK_TILDE) {
            r = x ^ y;
        } else {
            /* Shifts: a count outside the width is a fault, never a wrap. */
            overflow = y < 0 || y >= (int64_t)width(kind);
            r = overflow ? 0
                         : (op == LUDO_TOK_SHL ? (int64_t)((uint64_t)x << (unsigned)y)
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
        r = overflow ? 0 : (op == LUDO_TOK_SHL ? a << b : a >> b);
    }
    *out = r;
    return overflow || !fits(kind, 0, r) ? LUDO_INTEGER_OVERFLOW : LUDO_INTEGER_OK;
}
