/* The two printed forms, for whoever looks for the half that made a mistake: the instruction
   list, and the machine code beside it. */
#include "lower.h"
#include "x64.h"

/* ---- The list --------------------------------------------------------------------------- */

static const char *type_name(ir_type type) {
    static const char *const names[] = {
        [IR_NONE] = "nothing",   [IR_BOOL] = "bool", [IR_I8] = "i8",   [IR_I16] = "i16",
        [IR_I32] = "i32",        [IR_I64] = "i64",   [IR_U8] = "u8",   [IR_U16] = "u16",
        [IR_U32] = "u32",        [IR_U64] = "u64",   [IR_F32] = "f32", [IR_F64] = "f64",
        [IR_ADDRESS] = "address"};
    return names[type];
}

static const char *op_name(ir_op op) {
    static const char *const names[] = {[IR_CONST] = "const",
                                        [IR_COPY] = "copy",
                                        [IR_PARAMETER] = "parameter",
                                        [IR_LOAD] = "load",
                                        [IR_STORE] = "store",
                                        [IR_ADDRESS_OF] = "address of",
                                        [IR_FUNCTION] = "function",
                                        [IR_ELEMENT] = "element of",
                                        [IR_COPY_BYTES] = "copy bytes",
                                        [IR_ADD] = "add",
                                        [IR_SUBTRACT] = "subtract",
                                        [IR_MULTIPLY] = "multiply",
                                        [IR_DIVIDE] = "divide",
                                        [IR_REMAINDER] = "remainder",
                                        [IR_AND] = "and",
                                        [IR_OR] = "or",
                                        [IR_XOR] = "xor",
                                        [IR_SHIFT_LEFT] = "shift left",
                                        [IR_SHIFT_RIGHT] = "shift right",
                                        [IR_NEGATE] = "negate",
                                        [IR_CAST] = "cast to",
                                        [IR_NOT] = "not",
                                        [IR_COMPARE] = "compare",
                                        [IR_LABEL] = "label",
                                        [IR_JUMP] = "jump",
                                        [IR_JUMP_IF] = "jump if",
                                        [IR_JUMP_UNLESS] = "jump unless",
                                        [IR_CALL] = "call",
                                        [IR_CALL_AT] = "call at",
                                        [IR_SUPPORT] = "support",
                                        [IR_RETURN] = "return"};
    return names[op];
}

static void put_temp(text_out *out, const char *before, ir_temp temp) {
    ludo_put(out, before);
    ludo_put(out, "%");
    ludo_put_number(out, temp);
}

static void put_label(text_out *out, const char *before, ir_label label) {
    ludo_put(out, before);
    ludo_put(out, "L");
    ludo_put_number(out, label);
}

static void put_address(text_out *out, ir_address at) {
    static const char *const bases[] = {
        [IR_AT_NOTHING] = "nothing", [IR_AT_SLOT] = "slot",     [IR_AT_TEMP] = "%",
        [IR_AT_PERSIST] = "persist", [IR_AT_GLOBAL] = "global", [IR_AT_LITERAL] = "literal"};
    ludo_put(out, " [");
    ludo_put(out, bases[at.base]);
    if (at.base == IR_AT_SLOT || at.base == IR_AT_TEMP || at.base == IR_AT_PERSIST) {
        ludo_put_number(out, at.which);
    }
    if (at.offset != 0) {
        ludo_put(out, " + ");
        ludo_put_number(out, at.offset);
    }
    ludo_put(out, "]");
}

/* A float's bits, which say all of it. */
static void put_constant(text_out *out, const ir_instruction *it) {
    ludo_put(out, " ");
    if (ludo_ir_is_float(it->type)) {
        ludo_put(out, "bits 0x");
        ludo_put_hex(out, it->bits, it->type == IR_F32 ? 8 : 16);
        return;
    }
    const bool negative = ludo_ir_is_signed(it->type) && it->bits >> 63u != 0;
    ludo_put(out, negative ? "-" : "");
    ludo_put_number(out, negative ? 0 - it->bits : it->bits);
}

static void put_arguments(text_out *out, const ir_instruction *it) {
    ludo_put(out, "(");
    for (size_t i = 0; i < it->arg_count; i++) {
        put_temp(out, i == 0 ? "" : ", ", it->args[i]);
    }
    ludo_put(out, ")");
}

static void put_instruction(text_out *out, const ir_program *program, const ir_instruction *it) {
    static const char *const comparisons[] = {
        [IR_EQUAL] = " == ",      [IR_NOT_EQUAL] = " != ", [IR_LESS] = " < ",
        [IR_LESS_EQUAL] = " <= ", [IR_GREATER] = " > ",    [IR_GREATER_EQUAL] = " >= "};
    if (it->op == IR_LABEL) {
        put_label(out, "", it->label);
        ludo_put(out, ":");
        return;
    }
    ludo_put(out, "  ");
    if (it->to != 0) {
        put_temp(out, "", it->to);
        ludo_put(out, " = ");
    }
    ludo_put(out, op_name(it->op));
    if (it->type != IR_NONE) {
        ludo_put(out, " ");
        ludo_put(out, type_name(it->type));
    }
    if (it->at.base != IR_AT_NOTHING) {
        put_address(out, it->at);
    }
    if (it->op == IR_STORE) {
        ludo_put(out, " =");
    }
    if (it->a != 0) {
        put_temp(out, " ", it->a);
    }
    if (it->b != 0) {
        put_temp(out, it->op == IR_COMPARE ? comparisons[it->comparison] : ", ", it->b);
    }
    if (it->op == IR_CONST) {
        put_constant(out, it);
    } else if (it->op == IR_PARAMETER) {
        ludo_put(out, " ");
        ludo_put_number(out, it->bits);
    } else if (it->op == IR_ELEMENT) {
        ludo_put(out, " * ");
        ludo_put_number(out, it->bits);
    } else if (it->op == IR_COPY_BYTES) {
        ludo_put(out, " =");
        put_address(out, it->from);
        ludo_put(out, ", ");
        ludo_put_number(out, it->bits);
    } else if (it->op == IR_FUNCTION) {
        ludo_put(out, " ");
        ludo_put(out, program->functions[it->bits]->name);
    } else if (it->op == IR_CALL_AT) {
        put_arguments(out, it);
    } else if (it->op == IR_CALL || it->op == IR_SUPPORT) {
        ludo_put(out, " ");
        ludo_put(out, it->op == IR_CALL ? program->functions[it->bits]->name
                                        : ludo_support[it->bits].name);
        put_arguments(out, it);
    }
    if (it->label != 0) {
        put_label(out,
                  it->op == IR_JUMP || it->op == IR_JUMP_IF || it->op == IR_JUMP_UNLESS
                      ? " to "
                      : ", or to ",
                  it->label);
    }
}

/* ---- The source beside it --------------------------------------------------------------- */

/* The line that a node begins in, unless it is the line that was put last. */
typedef struct source_line {
    const ludo_parsed_file *file;
    size_t start;
} source_line;

static void put_source(text_out *out, const ir_program *program, ludo_node_id node,
                       source_line *last) {
    if (node == 0) {
        return;
    }
    const ludo_parsed_file *file = ludo_program_module(program->checked, node)->file;
    size_t start = program->checked->ast.nodes[node].span.offset;
    size_t end = start;
    size_t number = 1;
    while (start != 0 && file->source[start - 1] != '\n') {
        start--;
    }
    if (last->file == file && last->start == start) {
        return;
    }
    *last = (source_line){file, start};
    while (end < file->length && file->source[end] != '\n') {
        end++;
    }
    for (size_t i = 0; i < start; i++) {
        number += file->source[i] == '\n' ? 1 : 0;
    }
    ludo_put(out, "  -- ");
    ludo_put(out, file->name);
    ludo_put(out, ":");
    ludo_put_number(out, number);
    ludo_put(out, ": ");
    while (start < end && file->source[start] == ' ') {
        start++;
    }
    ludo_put_bytes(out, file->source + start, end - start);
    ludo_put(out, "\n");
}

static void put_global(text_out *out, const ir_program *program, const ir_global *it) {
    char type[96];
    size_t length = 0;
    const char *name = ludo_program_text(program->checked, it->node, &length);
    ludo_put(out, " ");
    put_address(out, it->at);
    ludo_put(out, " ");
    ludo_put_bytes(out, name, length);
    ludo_put(out, ": ");
    length = ludo_type_name(program->checked, it->type, type, sizeof type);
    ludo_put_bytes(out, type, length < sizeof type ? length : sizeof type - 1);
    ludo_put(out, ", ");
    ludo_put_number(out, it->size);
    ludo_put(out, " bytes, aligned to ");
    ludo_put_number(out, it->align);
    ludo_put(out, "\n");
}

static void put_function_head(text_out *out, const ir_function *fn) {
    ludo_put(out, "\n");
    ludo_put(out, fn->name);
    ludo_put(out, "\n");
    for (size_t i = 0; i < fn->slot_count; i++) {
        ludo_put(out, "  slot");
        ludo_put_number(out, i);
        ludo_put(out, ": ");
        ludo_put_number(out, fn->slots[i].size);
        ludo_put(out, " bytes, aligned to ");
        ludo_put_number(out, fn->slots[i].align);
        ludo_put(out, "\n");
    }
}

static void put_list(text_out *out, const ir_program *program) {
    for (size_t i = 0; i < program->global_count; i++) {
        put_global(out, program, &program->globals[i]);
    }
    for (size_t f = 0; f < program->function_count; f++) {
        const ir_function *fn = program->functions[f];
        source_line last = {0};
        put_function_head(out, fn);
        for (size_t i = 0; i < fn->instruction_count; i++) {
            put_source(out, program, fn->instructions[i].node, &last);
            put_instruction(out, program, &fn->instructions[i]);
            ludo_put(out, "\n");
        }
    }
}

/* ---- The machine code ------------------------------------------------------------------- */

static void put_bytes(text_out *out, const x64_program *code, size_t from, size_t to) {
    enum { A_LINE = 16 };
    for (size_t at = from; at < to; at++) {
        if ((at - from) % A_LINE == 0) {
            ludo_put(out, at == from ? "    " : "\n    ");
            ludo_put_hex(out, at, 6);
            ludo_put(out, " ");
        }
        ludo_put(out, " ");
        ludo_put_hex(out, code->bytes[at], 2);
    }
    ludo_put(out, from != to ? "\n" : "");
}

/* tools/disassemble.py reads this form: the lines of bytes begin with four spaces. */
static void put_code(text_out *out, const ir_program *program, const x64_program *code) {
    ludo_put(out, "entering and leaving\n");
    put_bytes(out, code, 0, program->function_count != 0 ? code->functions[0] : code->size);
    for (size_t m = 0; m < code->mark_count; m++) {
        const x64_mark *it = &code->marks[m];
        const ir_function *fn = program->functions[it->function];
        if (it->instruction == 0) {
            put_function_head(out, fn);
            put_bytes(out, code, code->functions[it->function], it->offset);
        }
        size_t end = m + 1 < code->mark_count ? code->marks[m + 1].offset : code->size;
        if (it->instruction + 1 == fn->instruction_count &&
            it->function + 1 < program->function_count) {
            end = code->functions[it->function + 1];
        }
        put_instruction(out, program, &fn->instructions[it->instruction]);
        ludo_put(out, "\n");
        put_bytes(out, code, it->offset, end);
    }
}

ludo_interp_status ludo_compiled_print(const ludo_checked_program *program, ludo_compiled_form form,
                                       ludo_arena *arena, const char **text, size_t *length,
                                       ludo_diagnostic *refusal) {
    ir_program list;
    x64_program code;
    text_out out = {.arena = arena};
    const ludo_interp_status status = ludo_lower(program, arena, &list, refusal);
    if (status != LUDO_INTERP_OK) {
        return status;
    }
    if (form == LUDO_COMPILED_LIST) {
        put_list(&out, &list);
    } else if (ludo_x64_generate(&list, arena, &code)) {
        put_code(&out, &list, &code);
    } else {
        out.failed = true;
    }
    *text = out.text;
    *length = out.length;
    return out.failed ? LUDO_INTERP_OUT_OF_MEMORY : LUDO_INTERP_OK;
}
