/* What the compiler does not do yet, said to the program's author. A construct has a name here,
   not at each place that refuses it. */
#include "lower.h"

/* The kinds a person would not recognise by "this". */
static const char *words_for(ludo_ast_kind kind) {
    static const char *const words[LUDO_AST_KIND_COUNT] = {
        [LUDO_AST_EXTERN_ITEM] = "a declared asset or slot",
        [LUDO_AST_EXTERN_FN] = "an `extern fn`",
        [LUDO_AST_PERSIST] = "this `persist`",
        [LUDO_AST_CONST] = "this constant",
        [LUDO_AST_FN] = "this function",
        [LUDO_AST_PARAM] = "a parameter of this type",
        [LUDO_AST_FIELD] = "a field of this type",
        [LUDO_AST_LET] = "this binding",
        [LUDO_AST_BINDINGS] = "several values from one call",
        [LUDO_AST_DEFER] = "`defer`",
        [LUDO_AST_UNSAFE] = "an `unsafe` block",
        [LUDO_AST_BREAK] = "`break`",
        [LUDO_AST_CONTINUE] = "`continue`",
        [LUDO_AST_WHILE] = "a `while` loop",
        [LUDO_AST_FOR] = "a `for` loop",
        [LUDO_AST_MATCH] = "a `match`",
        [LUDO_AST_BIND_CONDITION] = "a condition that binds a name",
        [LUDO_AST_CAST] = "a cast with `as`",
        [LUDO_AST_OPTIONAL_MEMBER] = "`?.`",
        [LUDO_AST_MEMBER] = "this member",
        [LUDO_AST_BRACKET] = "an index or a slice",
        [LUDO_AST_AGGREGATE] = "a literal in braces",
        [LUDO_AST_RESCUE] = "`rescue`",
        [LUDO_AST_LITERAL] = "this literal",
        [LUDO_AST_BINARY] = "this operator",
        [LUDO_AST_UNARY] = "this operator",
    };
    return words[kind] != NULL ? words[kind] : "this";
}

ir_temp ludo_lower_refuse(lowering *l, ludo_node_id node, const char *what) {
    if (l->refused == NULL) {
        l->refused = what;
        l->refused_at = node;
    }
    return 0;
}

ir_temp ludo_lower_refuse_named(lowering *l, ludo_node_id node, const char *before,
                                const char *name, size_t length) {
    text_out what = {.arena = l->arena};
    ludo_put(&what, before);
    ludo_put(&what, "`");
    ludo_put_bytes(&what, name, length);
    ludo_put(&what, "`");
    l->no_memory = l->no_memory || what.failed;
    return what.failed ? 0 : ludo_lower_refuse(l, node, what.text);
}

ir_temp ludo_lower_refuse_node(lowering *l, ludo_node_id node) {
    const ludo_ast_kind kind = ludo_lower_kind(l, node);
    const ludo_node_id callee = kind == LUDO_AST_CALL ? ludo_lower_first(l, node) : 0;
    if (callee != 0) {
        size_t length = 0;
        const char *name = ludo_program_text(l->program, callee, &length);
        return ludo_lower_refuse_named(l, node, "a call of ", name, length);
    }
    if (kind == LUDO_AST_BINARY || kind == LUDO_AST_UNARY || kind == LUDO_AST_MEMBER) {
        size_t length = 0;
        const char *name = ludo_program_text(l->program, node, &length);
        return ludo_lower_refuse_named(l, node, "", name, length);
    }
    return ludo_lower_refuse(l, node, words_for(kind));
}

/* The first node that made its declaration PENDING, or 0: one with a PENDING type and none
   inside it, or a statement that the checker does not read. */
static ludo_node_id innermost_pending(const lowering *l, ludo_node_id node) {
    for (ludo_node_id it = ludo_lower_first(l, node); it != 0; it = ludo_lower_next(l, it)) {
        const ludo_node_id found = innermost_pending(l, it);
        if (found != 0) {
            return found;
        }
    }
    const ludo_ast_kind kind = ludo_lower_kind(l, node);
    return kind == LUDO_AST_DEFER || kind == LUDO_AST_UNSAFE ||
                   ludo_lower_shape(l, l->facts[node].type)->kind == LUDO_TYPE_PENDING
               ? node
               : 0;
}

void ludo_lower_refuse_pending(lowering *l, ludo_node_id decl) {
    const ludo_node_id found = innermost_pending(l, decl);
    (void)ludo_lower_refuse_node(l, found != 0 ? found : decl);
}

/* ch7 7.1: the declaration of the entry file or of a module that a node is in. */
static ludo_node_id declaration_of(const ludo_checked_program *program, const ludo_module *module,
                                   ludo_node_id node) {
    const ludo_ast_node *nodes = program->ast.nodes;
    const ludo_span at = nodes[node].span;
    ludo_node_id it = nodes[module->base + module->file->ast.root].first_child;
    while (it != 0 && nodes[it].span.offset + nodes[it].span.length <= at.offset) {
        it = nodes[it].next_sibling;
    }
    const ludo_ast_kind kind = it != 0 ? nodes[it].kind : LUDO_AST_ERROR;
    return kind == LUDO_AST_FN || kind == LUDO_AST_FRAME || kind == LUDO_AST_CONST ||
                   kind == LUDO_AST_PERSIST || kind == LUDO_AST_EXTERN_ITEM
               ? it
               : 0;
}

bool ludo_refusal(const ludo_checked_program *program, ludo_arena *arena, ludo_node_id node,
                  const char *what, ludo_diagnostic *out) {
    const ludo_module *module = ludo_program_module(program, node);
    const ludo_node_id decl = declaration_of(program, module, node);
    text_out message = {.arena = arena};
    text_out entity = {.arena = arena};
    ludo_put(&message, "compiled code cannot do this yet: ");
    ludo_put(&message, what);
    if (decl == 0) {
        ludo_put(&entity, module->file->name);
    } else {
        size_t length = 0;
        const char *name = ludo_program_text(program, decl, &length);
        ludo_put_bytes(&entity, name, length);
    }
    if (message.failed || entity.failed) {
        return false;
    }
    *out = (ludo_diagnostic){.code = "bootstrap:compile-unsupported",
                             .message = message.text,
                             .primary = program->ast.nodes[node].span,
                             .entity = entity.text,
                             .severity = LUDO_SEVERITY_ERROR,
                             .producer = LUDO_PRODUCER_COMPILE};
    return true;
}
