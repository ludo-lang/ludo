#include "run.h"

#include <string.h>

/* ---- Types of two programs --------------------------------------------------------------- */

/* The declared types being compared further out, which a type inside may name again. */
typedef struct pair {
    ludo_node_id x;
    ludo_node_id y;
    const struct pair *outer;
} pair;

typedef struct sides {
    const ludo_checked_program *a;
    const ludo_checked_program *b;
} sides;

static bool same_type(sides of, ludo_type_id x, ludo_type_id y, const pair *outer);

static bool same_text(sides of, ludo_node_id x, ludo_node_id y) {
    size_t length = 0;
    size_t other = 0;
    const char *text = ludo_program_text(of.a, x, &length);
    const char *against = ludo_program_text(of.b, y, &other);
    return length == other && memcmp(text, against, length) == 0;
}

static bool same_tree(sides of, ludo_node_id x, ludo_node_id y) {
    if (of.a->ast.nodes[x].kind != of.b->ast.nodes[y].kind || !same_text(of, x, y)) {
        return false;
    }
    ludo_node_id i = of.a->ast.nodes[x].first_child;
    ludo_node_id k = of.b->ast.nodes[y].first_child;
    while (i != 0 && k != 0 && same_tree(of, i, k)) {
        i = of.a->ast.nodes[i].next_sibling;
        k = of.b->ast.nodes[k].next_sibling;
    }
    return i == 0 && k == 0;
}

/* A field and its type, or a variant and the types of its payload. */
static bool same_member(sides of, ludo_node_id x, ludo_node_id y, const pair *outer) {
    if (!same_text(of, x, y)) {
        return false;
    }
    const bool field = of.a->ast.nodes[x].kind == LUDO_AST_FIELD;
    ludo_node_id i = of.a->ast.nodes[x].first_child;
    ludo_node_id k = of.b->ast.nodes[y].first_child;
    while (i != 0 && k != 0) {
        if (!same_type(of, of.a->facts[i].type, of.b->facts[k].type, outer)) {
            return false;
        }
        if (field) {
            return true; /* a default is no part of the type */
        }
        i = of.a->ast.nodes[i].next_sibling;
        k = of.b->ast.nodes[k].next_sibling;
    }
    return i == 0 && k == 0;
}

/* A struct's or an enum's declaration: its attributes, then its body. */
static bool same_declaration(sides of, ludo_node_id x, ludo_node_id y, const pair *outer) {
    for (const pair *it = outer; it != NULL; it = it->outer) {
        if (it->x == x || it->y == y) {
            return it->x == x && it->y == y;
        }
    }
    const pair here = {x, y, outer};
    ludo_node_id i = of.a->ast.nodes[x].first_child;
    ludo_node_id k = of.b->ast.nodes[y].first_child;
    while (i != 0 && k != 0 && of.a->ast.nodes[i].kind == LUDO_AST_ATTRIBUTE &&
           same_tree(of, i, k)) {
        i = of.a->ast.nodes[i].next_sibling;
        k = of.b->ast.nodes[k].next_sibling;
    }
    if (i == 0 || k == 0 || of.a->ast.nodes[i].kind != of.b->ast.nodes[k].kind ||
        (of.a->ast.nodes[i].kind != LUDO_AST_STRUCT && of.a->ast.nodes[i].kind != LUDO_AST_ENUM)) {
        return false;
    }
    i = of.a->ast.nodes[i].first_child;
    k = of.b->ast.nodes[k].first_child;
    while (i != 0 && k != 0 && same_member(of, i, k, &here)) {
        i = of.a->ast.nodes[i].next_sibling;
        k = of.b->ast.nodes[k].next_sibling;
    }
    return i == 0 && k == 0;
}

static bool same_type(sides of, ludo_type_id x, ludo_type_id y, const pair *outer) {
    const ludo_type *a = &of.a->types[x];
    const ludo_type *b = &of.b->types[y];
    if (a->kind != b->kind) {
        return false;
    }
    if (a->kind >= LUDO_TYPE_BOOL && a->kind <= LUDO_TYPE_TARGET) {
        return true;
    }
    if (a->kind == LUDO_TYPE_STRUCT || a->kind == LUDO_TYPE_ENUM) {
        return same_declaration(of, a->decl, b->decl, outer);
    }
    if (a->kind == LUDO_TYPE_FACADE) {
        return a->facade == b->facade;
    }
    if (a->kind == LUDO_TYPE_FALLIBLE) {
        return same_type(of, a->inner, b->inner, outer) && same_type(of, a->error, b->error, outer);
    }
    if (a->kind == LUDO_TYPE_EXTERN) {
        return a->extern_class == b->extern_class;
    }
    const bool wraps = a->kind == LUDO_TYPE_DISTINCT || a->kind == LUDO_TYPE_ARRAY ||
                       a->kind == LUDO_TYPE_LIST || a->kind == LUDO_TYPE_HANDLE ||
                       a->kind == LUDO_TYPE_RANGE || a->kind == LUDO_TYPE_REV_RANGE ||
                       a->kind == LUDO_TYPE_OPTIONAL || a->kind == LUDO_TYPE_TEXTBUF;
    return wraps && a->length == b->length && a->facade == b->facade &&
           same_type(of, a->inner, b->inner, outer);
}

bool ludo_same_structure(const ludo_checked_program *a, ludo_type_id x,
                         const ludo_checked_program *b, ludo_type_id y) {
    return same_type((sides){a, b}, x, y, NULL);
}

/* ---- Declarations ------------------------------------------------------------------------ */

const ir_global *ludo_persist_before(const ir_program *old, const ir_program *now,
                                     const ir_global *it) {
    const sides of = {old->checked, now->checked};
    for (size_t i = 0; i < old->global_count; i++) {
        const ir_global *was = &old->globals[i];
        if (was->at.base == IR_AT_PERSIST && same_text(of, was->node, it->node)) {
            /* The layout is only a guard: it follows from the structure. */
            return was->size == it->size && was->align == it->align &&
                           ludo_same_structure(of.a, was->type, of.b, it->type)
                       ? was
                       : NULL;
        }
    }
    return NULL;
}

persist *ludo_persist_make(const ir_global *of) {
    ludo_arena arena = {0};
    persist *made = ludo_arena_alloc(&arena, sizeof *made);
    uint8_t *bytes = ludo_arena_alloc(&arena, (size_t)of->size + of->align);
    if (made == NULL || bytes == NULL) {
        ludo_arena_destroy(&arena);
        return NULL;
    }
    memset(bytes, 0, (size_t)of->size + of->align);
    bytes += (of->align - (uintptr_t)bytes % of->align) % of->align;
    *made = (persist){.arena = arena, .bytes = bytes, .size = of->size};
    return made;
}

void ludo_persist_free(persist *it) {
    ludo_arena arena = it->arena; /* it is in there itself */
    ludo_arena_destroy(&arena);
}

bool ludo_support_persist_kept(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->build->kept[cells[0]];
    return true;
}
