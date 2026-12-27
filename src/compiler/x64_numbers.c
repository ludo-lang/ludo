/* Arithmetic and comparison. a is in rax or xmm0, and b in rcx or xmm1 when it is not read from
   its cell. A float operation has a on the left as written, because which NaN comes out depends
   on it. */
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

enum { JO = 0x0F80, JC = 0x0F82, JNE = 0x0F85 };

/* The result of a 64-bit operation, which was right if the type has 64 bits and the flags say so,
   or is right if it is the same once cut to the type. No product, sum or difference of two
   narrower integers goes wrong in 64 bits. */
static void check_fits(x64_generator *g, const ir_instruction *it) {
    if (ludo_ir_size(it->type) == 8) {
        ludo_x64_jump(g, ludo_ir_is_signed(it->type) ? JO : JC, it->label);
        return;
    }
    static const struct {
        unsigned flags;
        uint32_t opcode;
    } cuts[] = {
        [IR_I8] = {X64_WIDE, 0x0FBE}, [IR_I16] = {X64_WIDE, 0x0FBF}, [IR_I32] = {X64_WIDE, 0x63},
        [IR_U8] = {0, 0x0FB6},        [IR_U16] = {0, 0x0FB7},        [IR_U32] = {0, 0x8B}};
    ludo_x64_op(g, cuts[it->type].flags, cuts[it->type].opcode, X64_RCX, ludo_x64_reg(X64_RAX));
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

/* btc: the sign bit the other way. */
void ludo_x64_negate(x64_generator *g, const ir_instruction *it) {
    ludo_x64_load_temp(g, X64_RAX, it->a);
    ludo_x64_op(g, X64_WIDE, 0x0FBA, 7, ludo_x64_reg(X64_RAX));
    ludo_x64_byte(g, it->type == IR_F32 ? 31 : 63);
    ludo_x64_store_temp(g, it->to, X64_RAX);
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
