/* Constants, loads, stores and copies. */
#include "run.h"

x64_operand ludo_x64_temp(const x64_generator *g, ir_temp temp) {
    return ludo_x64_at(X64_RSP, g->temps + 8 * temp);
}

void ludo_x64_load_temp(x64_generator *g, x64_register to, ir_temp temp) {
    ludo_x64_op(g, X64_WIDE, 0x8B, to, ludo_x64_temp(g, temp)); /* mov to, [temp] */
}

void ludo_x64_store_temp(x64_generator *g, ir_temp temp, x64_register from) {
    ludo_x64_op(g, X64_WIDE, 0x89, from, ludo_x64_temp(g, temp)); /* mov [temp], from */
}

x64_operand ludo_x64_address(x64_generator *g, ir_address at, x64_register scratch) {
    if (at.base == IR_AT_SLOT && g->is_away[at.which]) {
        ludo_x64_op(g, X64_WIDE, 0x8B, scratch, ludo_x64_at(X64_RSP, g->slots[at.which]));
        return ludo_x64_at(scratch, at.offset);
    }
    if (at.base == IR_AT_SLOT) {
        return ludo_x64_at(X64_RSP, g->slots[at.which] + at.offset);
    }
    if (at.base == IR_AT_TEMP) {
        ludo_x64_load_temp(g, scratch, at.which);
    } else {
        const size_t area = at.base == IR_AT_PERSIST  ? offsetof(machine_context, persists)
                            : at.base == IR_AT_GLOBAL ? offsetof(machine_context, globals)
                                                      : offsetof(machine_context, literals);
        ludo_x64_op(g, X64_WIDE, 0x8B, scratch, ludo_x64_at(X64_R15, (uint32_t)area));
        if (at.base == IR_AT_PERSIST) { /* a table of their addresses */
            ludo_x64_op(g, X64_WIDE, 0x8B, scratch, ludo_x64_at(scratch, 8 * at.which));
        }
    }
    return ludo_x64_at(scratch, at.offset);
}

void ludo_x64_const(x64_generator *g, const ir_instruction *it) {
    if (it->bits <= UINT32_MAX) {
        ludo_x64_byte(g, 0xB8); /* mov eax, imm32: clears the upper half */
        ludo_x64_u32(g, (uint32_t)it->bits);
    } else {
        ludo_x64_byte(g, 0x48); /* mov rax, imm64 */
        ludo_x64_byte(g, 0xB8);
        ludo_x64_u64(g, it->bits);
    }
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

void ludo_x64_read(x64_generator *g, ir_type type, x64_operand from) {
    /* movzx, movsx, or a mov, which clears the upper half when it is of 32 bits. */
    static const struct {
        unsigned flags;
        uint32_t opcode;
    } reads[] = {
        [IR_NONE] = {0, 0x8B},          [IR_BOOL] = {0, 0x0FB6},     [IR_I8] = {X64_WIDE, 0x0FBE},
        [IR_I16] = {X64_WIDE, 0x0FBF},  [IR_I32] = {X64_WIDE, 0x63}, [IR_I64] = {X64_WIDE, 0x8B},
        [IR_U8] = {0, 0x0FB6},          [IR_U16] = {0, 0x0FB7},      [IR_U32] = {0, 0x8B},
        [IR_U64] = {X64_WIDE, 0x8B},    [IR_F32] = {0, 0x8B},        [IR_F64] = {X64_WIDE, 0x8B},
        [IR_ADDRESS] = {X64_WIDE, 0x8B}};
    ludo_x64_op(g, reads[type].flags, reads[type].opcode, X64_RAX, from);
}

/* The low bytes of a register, at most 8, to memory. */
static void write_bytes(x64_generator *g, uint32_t size, x64_register from, x64_operand to) {
    const unsigned flags = size == 8 ? (unsigned)X64_WIDE : size == 2 ? (unsigned)X64_66 : 0u;
    ludo_x64_op(g, flags, size == 1 ? 0x88 : 0x89, from, to);
}

void ludo_x64_load(x64_generator *g, const ir_instruction *it) {
    ludo_x64_read(g, it->type, ludo_x64_address(g, it->at, X64_RDX));
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

void ludo_x64_store(x64_generator *g, const ir_instruction *it) {
    const x64_operand at = ludo_x64_address(g, it->at, X64_RDX);
    ludo_x64_load_temp(g, X64_RAX, it->a);
    write_bytes(g, ludo_ir_size(it->type), X64_RAX, at);
}

void ludo_x64_address_of(x64_generator *g, const ir_instruction *it) {
    const x64_operand at = ludo_x64_address(g, it->at, X64_RDX);
    ludo_x64_op(g, X64_WIDE, 0x8D, X64_RAX, at); /* lea */
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

void ludo_x64_element(x64_generator *g, const ir_instruction *it) {
    const x64_operand at = ludo_x64_address(g, it->at, X64_RDX);
    ludo_x64_op(g, X64_WIDE, 0x69, X64_RAX, ludo_x64_temp(g, it->b)); /* imul rax, [b], bits */
    ludo_x64_u32(g, (uint32_t)it->bits);
    ludo_x64_op(g, X64_WIDE, 0x8D, X64_RCX, at);                    /* lea */
    ludo_x64_op(g, X64_WIDE, 0x01, X64_RCX, ludo_x64_reg(X64_RAX)); /* add rax, rcx */
    ludo_x64_store_temp(g, it->to, X64_RAX);
}

void ludo_x64_copy_bytes(x64_generator *g, const ir_instruction *it) {
    enum { BY_PIECES = 64 };
    x64_operand to = ludo_x64_address(g, it->at, X64_RDI);
    x64_operand from = ludo_x64_address(g, it->from, X64_RSI);
    uint32_t left = (uint32_t)it->bits;
    if (left > BY_PIECES) {
        ludo_x64_op(g, X64_WIDE, 0x8D, X64_RDI, to);
        ludo_x64_op(g, X64_WIDE, 0x8D, X64_RSI, from);
        ludo_x64_byte(g, 0xB9); /* mov ecx, imm32 */
        ludo_x64_u32(g, left);
        ludo_x64_byte(g, 0xF3); /* rep movsb */
        ludo_x64_byte(g, 0xA4);
        return;
    }
    for (uint32_t size = 8; size != 0; size /= 2) {
        for (; left >= size; left -= size, to.offset += size, from.offset += size) {
            const ir_type as = size == 8 ? IR_U64 : size == 4 ? IR_U32 : size == 2 ? IR_U16 : IR_U8;
            ludo_x64_read(g, as, from);
            write_bytes(g, size, X64_RAX, to);
        }
    }
}
