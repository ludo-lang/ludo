#include "constant.h"

#include <string.h>

static ludo_type_kind number_kind(const ludo_checked_program *program, ludo_node_id id) {
    const ludo_type *t = &program->types[program->facts[id].type];
    while (t->kind == LUDO_TYPE_DISTINCT) {
        t = &program->types[t->inner];
    }
    return t->kind;
}

/* The checker found it constant, so there is no cycle, and nothing in it overflows. */
bool ludo_constant_integer(const ludo_checked_program *program, ludo_node_id id, uint64_t *value) {
    const ludo_ast_node *node = &program->ast.nodes[id];
    const ludo_node_fact *fact = &program->facts[id];
    const ludo_type_kind kind = number_kind(program, id);
    size_t length = 0;
    if (kind < LUDO_TYPE_I8 || kind > LUDO_TYPE_USIZE) {
        return false;
    }
    if (node->kind == LUDO_AST_LITERAL) {
        const char *text = ludo_program_text(program, id, &length);
        return ludo_literal_integer(text, length, value);
    }
    if (node->kind == LUDO_AST_GROUP) {
        return ludo_constant_integer(program, node->first_child, value);
    }
    if (fact->ref == LUDO_REF_DECL && program->ast.nodes[fact->target].kind == LUDO_AST_CONST) {
        return ludo_constant_integer(program, program->ast.nodes[fact->target].last_child, value);
    }
    uint64_t left = 0;
    uint64_t right = 0;
    if (node->kind == LUDO_AST_CAST) {
        double none = 0.0;
        if (!ludo_constant_integer(program, node->first_child, &left)) {
            return false;
        }
        (void)ludo_number_cast(number_kind(program, node->first_child), kind, left, 0.0, value,
                               &none);
        return true;
    }
    return node->kind == LUDO_AST_BINARY &&
           ludo_constant_integer(program, node->first_child, &left) &&
           ludo_constant_integer(program, node->last_child, &right) &&
           ludo_integer_op(kind, ludo_program_token(program, id)->kind, left, right, value) ==
               LUDO_INTEGER_OK;
}

bool ludo_declared_align(const ludo_checked_program *program, ludo_node_id decl, uint64_t *n) {
    *n = 0;
    for (ludo_node_id it = program->ast.nodes[decl].first_child;
         it != 0 && program->ast.nodes[it].kind == LUDO_AST_ATTRIBUTE;
         it = program->ast.nodes[it].next_sibling) {
        size_t length = 0;
        const char *name = ludo_program_text(program, it, &length);
        if (length == strlen("align") && memcmp(name, "align", length) == 0) {
            return ludo_constant_integer(program, program->ast.nodes[it].first_child, n);
        }
    }
    return true;
}
