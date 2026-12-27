#include "ir.h"

uint32_t ludo_ir_size(ir_type type) {
    static const uint32_t sizes[] = {
        [IR_NONE] = 0, [IR_BOOL] = 1, [IR_I8] = 1,     [IR_I16] = 2, [IR_I32] = 4,
        [IR_I64] = 8,  [IR_U8] = 1,   [IR_U16] = 2,    [IR_U32] = 4, [IR_U64] = 8,
        [IR_F32] = 4,  [IR_F64] = 8,  [IR_ADDRESS] = 8};
    return sizes[type];
}

bool ludo_ir_is_signed(ir_type type) { return type >= IR_I8 && type <= IR_I64; }

bool ludo_ir_is_float(ir_type type) { return type == IR_F32 || type == IR_F64; }

/* The type of what an instruction yields, or NONE. */
static ir_type result_type(const ir_instruction *it) {
    const ir_op op = it->op;
    if (op == IR_ADDRESS_OF || op == IR_FUNCTION || op == IR_ELEMENT) {
        return IR_ADDRESS;
    }
    if (op == IR_NOT || op == IR_COMPARE) {
        return IR_BOOL;
    }
    const bool yields = op != IR_STORE && op != IR_COPY_BYTES && op != IR_LABEL && op != IR_JUMP &&
                        op != IR_JUMP_IF && op != IR_JUMP_UNLESS && op != IR_RETURN;
    return yields ? it->type : IR_NONE;
}

static bool add_temp(ludo_arena *arena, ir_function *function, ir_type type, ir_temp *out) {
    ir_type *temps = ludo_arena_grow(arena, function->temps, function->temp_count,
                                     &function->temp_capacity, sizeof *temps);
    if (temps == NULL) {
        return false;
    }
    function->temps = temps;
    if (function->temp_count == 0) {
        temps[function->temp_count++] = IR_NONE;
    }
    *out = (ir_temp)function->temp_count;
    temps[function->temp_count++] = type;
    return true;
}

bool ludo_ir_emit(ludo_arena *arena, ir_function *function, ir_instruction it, ir_temp *result) {
    const ir_type type = result_type(&it);
    if (type != IR_NONE && it.to == 0 && !add_temp(arena, function, type, &it.to)) {
        return false;
    }
    ir_instruction *instructions =
        ludo_arena_grow(arena, function->instructions, function->instruction_count,
                        &function->instruction_capacity, sizeof *instructions);
    if (instructions == NULL) {
        return false;
    }
    function->instructions = instructions;
    instructions[function->instruction_count++] = it;
    *result = it.to;
    return true;
}
