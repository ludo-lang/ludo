/* What the compiler does not do yet, said to the program's author. A construct has a name here,
   not at each place that refuses it. */
#include "lower.h"

/* The kinds that have no name, or no recognisable one, of their own in the source, else NULL. */
static const char *words_for(ludo_ast_kind kind) {
    static const char *const words[LUDO_AST_KIND_COUNT] = {
        [LUDO_AST_EXTERN_ITEM] = "a declared asset or slot",
        [LUDO_AST_EXTERN_FN] = "an `extern fn`",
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
        [LUDO_AST_BRACKET] = "an index or a slice",
        [LUDO_AST_AGGREGATE] = "a literal in braces",
        [LUDO_AST_RESCUE] = "`rescue`",
    };
    return words[kind];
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

ir_temp ludo_lower_refuse_type(lowering *l, ludo_node_id node, const char *before,
                               ludo_type_id type) {
    char name[96];
    const size_t length = ludo_type_name(l->program, type, name, sizeof name);
    return ludo_lower_refuse_named(l, node, before, name,
                                   length < sizeof name ? length : sizeof name - 1);
}

ir_temp ludo_lower_refuse_node(lowering *l, ludo_node_id node) {
    const ludo_ast_kind kind = ludo_lower_kind(l, node);
    const ludo_node_id callee = kind == LUDO_AST_CALL ? ludo_lower_first(l, node) : 0;
    if (callee != 0) {
        size_t length = 0;
        const char *name = ludo_program_text(l->program, callee, &length);
        return ludo_lower_refuse_named(l, node, "a call of ", name, length);
    }
    const char *const words = words_for(kind);
    if (words != NULL) {
        return ludo_lower_refuse(l, node, words);
    }
    size_t length = 0;
    const char *name = ludo_program_text(l->program, node, &length);
    return ludo_lower_refuse_named(l, node, "", name, length);
}

void ludo_lower_refuse_pending(lowering *l, ludo_node_id decl) {
    const ludo_checked_program *program = l->program;
    for (size_t i = 0; i < program->waiting_count; i++) {
        if (program->waiting[i].decl == decl) {
            (void)ludo_lower_refuse(l, program->waiting[i].node, program->waiting[i].what);
            return;
        }
    }
    (void)ludo_lower_refuse_node(l, decl);
}

void ludo_lower_refuse_unread(lowering *l, ludo_type_id type, ludo_node_id node) {
    const uint64_t which = ludo_lower_shape(l, type)->length;
    if (which == 0) {
        (void)ludo_lower_refuse_node(l, node);
        return;
    }
    const ludo_waiting *waiting = &l->program->waiting[which - 1];
    (void)ludo_lower_refuse(l, waiting->node, waiting->what);
}

const char *ludo_refusal_advice(const ludo_checked_program *program) {
    return ludo_program_can_start(program) ? "; `--interpreted` may run it"
                                           : "; nor can `--interpreted`";
}

bool ludo_refusal(const ludo_checked_program *program, ludo_arena *arena, ludo_node_id node,
                  const char *what, const char *advice, ludo_diagnostic *out) {
    const ludo_node_id decl = ludo_program_declaration(program, node);
    text_out message = {.arena = arena};
    text_out entity = {.arena = arena};
    ludo_put(&message, "compiled code cannot do this yet: ");
    ludo_put(&message, what);
    ludo_put(&message, advice);
    if (decl == 0) {
        ludo_put(&entity, ludo_program_module(program, node)->file->name);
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
