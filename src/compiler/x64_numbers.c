/* Arithmetic, casts and comparison. a is in rax or xmm0, and b in rcx or xmm1 when it is not read
   from its cell. A float operation has a on the left as written, because which NaN comes out
   depends on it. */
#include "x64.h"

static unsigned float_flags(ir_type type) {
    return type == IR_F32 ? (unsigned)X64_F3 : (unsigned)X64_F2;
}

static void load_float(x64_generator *g, ir_type type, uint32_t to, ir_temp temp) {
    ludo_x64_op(g, float_flags(type), 0x0F10, to, ludo_x64_temp(g, temp)); /* movss, movsd */
}

static void float_arithmetic(x64_generator *g, const ir_instruction *it) {
    const uint32_t opcode = it->op == IR_ADD        ? 0x0F58u
                            : it->op == IR_SUBTRACT ? 0x0F5Cu
                            : it->op == IR_MULTIPLY ? 0x0F59u
                                                    : 0x0F5Eu;
    load_float(g, it->type, 0, it->a);
    ludo_x64_op(g, float_flags(it->type), opcode, 0, ludo_x64_temp(g, it->b));
    ludo_x64_op(g, float_flags(it->type), 0x0F11, 0, ludo_x64_temp(g, it->to));
}

enum { JO = 0x0F80, JC = 0x0F82, JAE = 0x0F83, JNE = 0x0F85 };

/* rax cut to the type's width, and extended as its sign says. */
static void cut_to(x64_generator *g, ir_type type, uint32_t to) {
    static const struct {
        unsigned flags;
        uint32_t opcode;
    } cuts[] = {
        [IR_I8] = {X64_WIDE, 0x0FBE}, [IR_I16] = {X64_WIDE, 0x0FBF}, [IR_I32] = {X64_WIDE, 0x63},
        [IR_U8] = {0, 0x0FB6},        [IR_U16] = {0, 0x0FB7},        [IR_U32] = {0, 0x8B}};
    ludo_x64_op(g, cuts[type].flags, cuts[type].opcode, to, ludo_x64_reg(X64_RAX));
}

/* The result of a 64-bit operation, which was right if the type has 64 bits and the flags say so,
   or is right if it is the same once cut to the type. No product, sum or difference of two
   narrower integers goes wrong in 64 bits. */
static void check_fits(x64_generator *g, const ir_instruction *it) {
    if (it->label == 0) {
        return;
    }
    if (ludo_ir_size(it->type) == 8) {
        ludo_x64_jump(g, ludo_ir_is_signed(it->type) ? JO : JC, it->label);
        return;
    }
    cut_to(g, it->type, X64_RCX);
    ludo_x64_op(g, X64_WIDE, 0x39, X64_RCX, ludo_x64_reg(X64_RAX)); /* cmp rax, rcx */
    ludo_x64_jump(g, JNE, it->label);
}

void ludo_x64_arithmetic(x64_generator *g, const ir_instruction *it) {
    if (ludo_ir_is_float(it->type)) {
        float_arithmetic(g, it);
        return;
    }
    const x64_operand b = ludo_x64_temp(g, it->b);
    ludo_x64_load_temp(g, X64_RAX, it->a);
    if (it->op == IR_ADD) {
        ludo_x64_op(g, X64_WIDE, 0x03, X64_RAX, b);
    } else if (it->op == IR_SUBTRACT) {
        ludo_x64_op(g, X64_WIDE, 0x2B, X64_RAX, b);
    } else if (it->type == IR_U64) {
        ludo_x64_op(g, X64_WIDE, 0xF7, 4, b); /* mul: the carry says that rdx has some of it */
    } else {
        ludo_x64_op(g, X64_WIDE, 0x0FAF, X64_RAX, b); /* imul */
    }
    check_fits(g, it);
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

/* A jump forward within one instruction's code, and where it lands. The opcode is a jump's with
   one byte after it. */
static size_t skip(x64_generator *g, uint32_t opcode) {
    ludo_x64_byte(g, opcode);
    ludo_x64_byte(g, 0);
    return g->size;
}

static void land(x64_generator *g, size_t from) {
    if (!g->failed) {
        g->bytes[from - 1] = (uint8_t)(g->size - from);
    }
}

/* idiv traps on the least i64 by -1. So -1 is taken apart: the quotient is the negation, which
   sets the overflow flag for that one value, and the remainder is 0. */
static void divide_signed(x64_generator *g, const ir_instruction *it) {
    enum { JNE_SHORT = 0x75, JMP_SHORT = 0xEB };
    ludo_x64_load_temp(g, X64_RCX, it->b);
    ludo_x64_op(g, X64_WIDE, 0x83, 7, ludo_x64_reg(X64_RCX)); /* cmp rcx, -1 */
    ludo_x64_byte(g, 0xFF);
    const size_t otherwise = skip(g, JNE_SHORT);
    if (it->op == IR_DIVIDE) {
        ludo_x64_op(g, X64_WIDE, 0xF7, 3, ludo_x64_reg(X64_RAX)); /* neg rax */
        check_fits(g, it);
    } else {
        ludo_x64_op(g, 0, 0x31, X64_RDX, ludo_x64_reg(X64_RDX)); /* xor edx, edx */
    }
    const size_t done = skip(g, JMP_SHORT);
    land(g, otherwise);
    ludo_x64_byte(g, 0x48); /* cqo: rdx is rax's sign */
    ludo_x64_byte(g, 0x99);
    ludo_x64_op(g, X64_WIDE, 0xF7, 7, ludo_x64_reg(X64_RCX)); /* idiv rcx */
    land(g, done);
}

void ludo_x64_divide(x64_generator *g, const ir_instruction *it) {
    if (ludo_ir_is_float(it->type)) {
        float_arithmetic(g, it);
        return;
    }
    ludo_x64_load_temp(g, X64_RAX, it->a);
    if (ludo_ir_is_signed(it->type)) {
        divide_signed(g, it);
    } else {
        ludo_x64_op(g, 0, 0x31, X64_RDX, ludo_x64_reg(X64_RDX));
        ludo_x64_op(g, X64_WIDE, 0xF7, 6, ludo_x64_temp(g, it->b)); /* div */
    }
    ludo_x64_store_temp(g, it->to, it->op == IR_DIVIDE ? X64_RAX : X64_RDX);
}

/* Two extended cells give an extended one. */
void ludo_x64_bits(x64_generator *g, const ir_instruction *it) {
    const uint32_t opcode = it->op == IR_AND ? 0x23u : it->op == IR_OR ? 0x0Bu : 0x33u;
    ludo_x64_load_temp(g, X64_RAX, it->a);
    ludo_x64_op(g, X64_WIDE, opcode, X64_RAX, ludo_x64_temp(g, it->b));
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

/* A count below 0 is a great one without its sign. The bits that a shift to the left pushes out of
   the type are gone (ch2 8.3.1). */
void ludo_x64_shift(x64_generator *g, const ir_instruction *it) {
    enum { SHL = 4, SHR = 5, SAR = 7 };
    const uint32_t size = ludo_ir_size(it->type);
    const uint32_t shift = it->op == IR_SHIFT_LEFT       ? (uint32_t)SHL
                           : ludo_ir_is_signed(it->type) ? (uint32_t)SAR
                                                         : (uint32_t)SHR;
    ludo_x64_load_temp(g, X64_RAX, it->a);
    ludo_x64_load_temp(g, X64_RCX, it->b);
    ludo_x64_op(g, X64_WIDE, 0x83, 7, ludo_x64_reg(X64_RCX)); /* cmp rcx, the width */
    ludo_x64_byte(g, 8 * size);
    ludo_x64_jump(g, JAE, it->label);
    ludo_x64_op(g, X64_WIDE, 0xD3, shift, ludo_x64_reg(X64_RAX)); /* by cl */
    if (it->op == IR_SHIFT_LEFT && size < 8) {
        cut_to(g, it->type, X64_RAX);
    }
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

/* btc: the sign bit the other way. */
void ludo_x64_negate(x64_generator *g, const ir_instruction *it) {
    ludo_x64_load_temp(g, X64_RAX, it->a);
    ludo_x64_op(g, X64_WIDE, 0x0FBA, 7, ludo_x64_reg(X64_RAX));
    ludo_x64_byte(g, it->type == IR_F32 ? 31 : 63);
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

void ludo_x64_cast(x64_generator *g, const ir_instruction *it) {
    const ir_type from = g->function->temps[it->a];
    const x64_operand a = ludo_x64_temp(g, it->a);
    if (!ludo_ir_is_float(it->type)) {
        ludo_x64_read(g, it->type, a); /* the cell's low bytes, extended as the target is */
        ludo_x64_store_temp(g, it->to, X64_RAX);
        return;
    }
    if (ludo_ir_is_float(from)) { /* cvtss2sd, cvtsd2ss: the prefix says from what */
        ludo_x64_op(g, float_flags(from), 0x0F5A, 0, a);
    } else { /* cvtsi2ss, cvtsi2sd, from the whole cell */
        ludo_x64_op(g, float_flags(it->type) | X64_WIDE, 0x0F2A, 0, a);
    }
    ludo_x64_op(g, float_flags(it->type), 0x0F11, 0, ludo_x64_temp(g, it->to));
}

void ludo_x64_not(x64_generator *g, const ir_instruction *it) {
    ludo_x64_load_temp(g, X64_RAX, it->a);
    ludo_x64_op(g, 0, 0x83, 6, ludo_x64_reg(X64_RAX)); /* xor eax, 1 */
    ludo_x64_byte(g, 1);
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

/* setcc al */
static void set(x64_generator *g, uint32_t condition, x64_register to) {
    ludo_x64_op(g, 0, 0x0F90 | condition, 0, ludo_x64_reg(to));
}

enum {
    BELOW = 2,
    ABOVE_EQUAL,
    EQUAL,
    NOT_EQUAL,
    BELOW_EQUAL,
    ABOVE,
    ODD = 10,
    NOT_ODD,
    LESS,
    GREATER_EQUAL,
    LESS_EQUAL,
    GREATER
};

/* ucomiss sets the flags of an unsigned comparison, and all of "below", "equal" and "odd" when
   one of them is a NaN. So `<` is asked as `>` the other way about. */
static void compare_floats(x64_generator *g, const ir_instruction *it) {
    const bool swaps = it->comparison == IR_LESS || it->comparison == IR_LESS_EQUAL;
    const bool or_equal = it->comparison == IR_LESS_EQUAL || it->comparison == IR_GREATER_EQUAL;
    load_float(g, it->type, 0, swaps ? it->b : it->a);
    ludo_x64_op(g, it->type == IR_F64 ? (unsigned)X64_66 : 0u, 0x0F2E, 0,
                ludo_x64_temp(g, swaps ? it->a : it->b));
    if (it->comparison == IR_EQUAL) {
        set(g, EQUAL, X64_RAX);
        set(g, NOT_ODD, X64_RCX);
        ludo_x64_op(g, 0, 0x20, X64_RCX, ludo_x64_reg(X64_RAX)); /* and al, cl */
    } else if (it->comparison == IR_NOT_EQUAL) {
        set(g, NOT_EQUAL, X64_RAX);
        set(g, ODD, X64_RCX);
        ludo_x64_op(g, 0, 0x08, X64_RCX, ludo_x64_reg(X64_RAX)); /* or al, cl */
    } else {
        set(g, or_equal ? ABOVE_EQUAL : ABOVE, X64_RAX);
    }
}

static void compare_integers(x64_generator *g, const ir_instruction *it) {
    static const uint32_t conditions[2][6] = {{[IR_EQUAL] = EQUAL,
                                               [IR_NOT_EQUAL] = NOT_EQUAL,
                                               [IR_LESS] = BELOW,
                                               [IR_LESS_EQUAL] = BELOW_EQUAL,
                                               [IR_GREATER] = ABOVE,
                                               [IR_GREATER_EQUAL] = ABOVE_EQUAL},
                                              {[IR_EQUAL] = EQUAL,
                                               [IR_NOT_EQUAL] = NOT_EQUAL,
                                               [IR_LESS] = LESS,
                                               [IR_LESS_EQUAL] = LESS_EQUAL,
                                               [IR_GREATER] = GREATER,
                                               [IR_GREATER_EQUAL] = GREATER_EQUAL}};
    ludo_x64_load_temp(g, X64_RAX, it->a);
    ludo_x64_op(g, X64_WIDE, 0x3B, X64_RAX, ludo_x64_temp(g, it->b)); /* cmp rax, [b] */
    set(g, conditions[ludo_ir_is_signed(it->type) ? 1 : 0][it->comparison], X64_RAX);
}

void ludo_x64_compare(x64_generator *g, const ir_instruction *it) {
    if (ludo_ir_is_float(it->type)) {
        compare_floats(g, it);
    } else {
        compare_integers(g, it);
    }
    ludo_x64_op(g, 0, 0x0FB6, X64_RAX, ludo_x64_reg(X64_RAX)); /* movzx eax, al */
    ludo_x64_store_temp(g, it->to, X64_RAX);
}
