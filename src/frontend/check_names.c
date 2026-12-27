/* What a name denotes: a local, a declaration of this module, what a `use`
   binds, or a generic parameter (ch4 4, 5). */
#include "checker.h"

/* Prelude identifiers (ch1 2.6-2.9, ch3 9.11, 10.3) that mean something only
   where a rule here looks for them first, as `List` does in a type. Anywhere
   else, and for one no rule reads, such as `Map`, naming it is PENDING; naming
   an unknown identifier is an error. */
static const char *const unread_prelude[] = {
    "Range", "RevRange", "Allocator", "List", "Map", "TextBuf", "Handle", "Iter", "format", "char",
};

bool ludo_check_in_unread_prelude(const checker *c, ludo_node_id id) {
    for (size_t i = 0; i < sizeof unread_prelude / sizeof unread_prelude[0]; i++) {
        if (named(c, id, unread_prelude[i])) {
            return true;
        }
    }
    return false;
}

bool ludo_check_declares_name(ludo_ast_kind kind) {
    return kind == LUDO_AST_TYPE_DECL || kind == LUDO_AST_CONST || kind == LUDO_AST_FN ||
           kind == LUDO_AST_EXTERN_FN || kind == LUDO_AST_EXTERN_ITEM || kind == LUDO_AST_PERSIST;
}

/* What a module's top level holds that is not a declaration (ch1 4.2, 4.3). */
bool ludo_check_is_statement(ludo_ast_kind kind) {
    return kind == LUDO_AST_LET || kind == LUDO_AST_ASSIGN || kind == LUDO_AST_COMPOUND_ASSIGN ||
           kind == LUDO_AST_EXPR_STMT || kind == LUDO_AST_TAIL || kind == LUDO_AST_RETURN ||
           kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE || kind == LUDO_AST_DEFER ||
           kind == LUDO_AST_MODIFIER || kind == LUDO_AST_IF || kind == LUDO_AST_WHILE ||
           kind == LUDO_AST_FOR || kind == LUDO_AST_UNSAFE || kind == LUDO_AST_MATCH;
}

/* The declaration of this name in the module that holds the node `within`. */
ludo_node_id ludo_check_lookup_in(const checker *c, ludo_node_id within, ludo_node_id name) {
    if (within == 0 || name == 0) {
        return 0;
    }
    const module_scope *scope = scope_of(c, within);
    for (size_t i = scope->first_decl; i < scope->decl_end; i++) {
        if (same_name(c, c->decls[i], name)) {
            return c->decls[i];
        }
    }
    return 0;
}

ludo_node_id ludo_check_lookup_decl(const checker *c, ludo_node_id name) {
    return ludo_check_lookup_in(c, name, name);
}

/* The `use` binding a name refers to, in the module it is written in. */
const ludo_binding *ludo_check_lookup_binding(const checker *c, ludo_node_id name) {
    if (kind_of(c, name) != LUDO_AST_IDENT) {
        return NULL;
    }
    size_t length = 0;
    const char *text = text_of(c, name, &length);
    const module_scope *scope = scope_of(c, name);
    for (size_t i = scope->first_binding; i < scope->binding_end && length != 0; i++) {
        const ludo_binding *it = &c->bindings[i];
        if (it->length == length && memcmp(it->name, text, length) == 0) {
            return it;
        }
    }
    return NULL;
}

bool ludo_check_is_public(const checker *c, ludo_node_id decl) {
    return (at(c, decl)->flags & LUDO_AST_PUBLIC) != 0;
}

/* module.name, without a report: the declaration, or 0 when receiver binds no
   module, the module declares no such name, or the name is not `pub`. */
ludo_node_id ludo_check_find_qualified(const checker *c, ludo_node_id receiver, ludo_node_id name) {
    const ludo_binding *bound = ludo_check_lookup_binding(c, receiver);
    ludo_node_id decl = bound != NULL ? ludo_check_lookup_in(c, bound->module, name) : 0;
    return decl != 0 && ludo_check_is_public(c, decl) ? decl : 0;
}

/* module.name, where receiver binds a module (ch4 3.4.1, 5.5). name is the node
   whose token is the name, and the one an error is at. 0 when reported. */
ludo_node_id ludo_check_qualified(checker *c, const ludo_binding *bound, ludo_node_id receiver,
                                  ludo_node_id name) {
    if (bound->module == 0) {
        return 0; /* the use was reported */
    }
    c->facts[receiver].ref = LUDO_REF_MODULE;
    c->facts[receiver].target = bound->module;
    ludo_node_id decl = ludo_check_lookup_in(c, bound->module, name);
    if (decl == 0) {
        if (token_kind(c, name) == LUDO_TOK_IDENT) {
            ludo_check_report(c, name, "bootstrap:check-unknown-name",
                              "this module declares no such name", name);
        }
        return 0;
    }
    if (!ludo_check_is_public(c, decl)) {
        ludo_check_report(c, name, "bootstrap:check-private",
                          "this is not `pub`, so only the module that declares it can name it",
                          name);
        return 0;
    }
    return decl;
}

static ludo_node_id declared_in(const ludo_module *module, const char *name, size_t length) {
    const ludo_ast *ast = &module->file->ast;
    for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
         it = ast->nodes[it].next_sibling) {
        size_t own = 0;
        const char *text = ludo_node_text(module->file, it, &own);
        if (ludo_check_declares_name(ast->nodes[it].kind) && own == length &&
            memcmp(text, name, own) == 0) {
            return module->base + it;
        }
    }
    return 0;
}

ludo_node_id ludo_checked_lookup(const ludo_checked_program *checked, const char *name,
                                 size_t name_length) {
    const char *dot = name_length != 0 ? memchr(name, '.', name_length) : NULL;
    const ludo_module *entry = &checked->modules[checked->module_count - 1];
    if (dot == NULL) {
        return declared_in(entry, name, name_length);
    }
    size_t prefix = (size_t)(dot - name);
    for (size_t i = 0; i < checked->binding_count; i++) {
        const ludo_binding *it = &checked->bindings[i];
        if (it->length == prefix && it->module != 0 && memcmp(it->name, name, prefix) == 0) {
            return declared_in(ludo_program_module(checked, it->module), dot + 1,
                               name_length - prefix - 1);
        }
    }
    return 0;
}

local *ludo_check_lookup_local(checker *c, ludo_node_id name) {
    size_t length = 0;
    const char *text = text_of(c, name, &length);
    for (size_t i = c->local_count; i != 0 && length != 0; i--) {
        local *entry = &c->locals[i - 1];
        if (entry->length == length && memcmp(entry->name, text, length) == 0) {
            return entry;
        }
    }
    return NULL;
}

ludo_node_id ludo_check_lookup_generic(const checker *c, ludo_node_id name) {
    for (ludo_node_id it = first(c, c->generics); it != 0; it = next(c, it)) {
        if (same_name(c, it, name)) {
            return it;
        }
    }
    return 0;
}
