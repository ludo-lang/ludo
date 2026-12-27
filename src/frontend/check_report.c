/* What the checker reports, and how it finds that two lines were read as one.

   Codes live under bootstrap: until ch7 5.7 assigns the spec's (src/frontend
   AST.md). A message is its fixed text followed by the name it is about. */
#include "checker.h"

/* subject is quoted in the message; entity is ch7 7.1's field. */
void ludo_check_report_text(checker *c, ludo_node_id at_node, const char *code, const char *message,
                            words subject, words entity) {
    size_t message_length = strlen(message);
    /* ": `" before the subject, "`" after it, and the terminator. */
    char *text = ludo_arena_alloc(c->arena, message_length + subject.length + 5);
    char *name = ludo_arena_alloc(c->arena, entity.length + 1);
    ludo_diagnostic *grown = grow(c, c->diagnostics, c->diagnostic_count, &c->diagnostic_capacity,
                                  sizeof *c->diagnostics);
    if (text == NULL || name == NULL || grown == NULL) {
        c->exhausted = true;
        return;
    }
    memcpy(text, message, message_length);
    size_t length = message_length;
    if (subject.length != 0) {
        memcpy(text + length, ": `", 3);
        length += 3;
        memcpy(text + length, subject.text, subject.length);
        length += subject.length;
        text[length++] = '`';
    }
    text[length] = '\0';
    if (entity.length != 0) {
        memcpy(name, entity.text, entity.length);
    }
    name[entity.length] = '\0';
    c->diagnostics = grown;
    c->diagnostics[c->diagnostic_count++] =
        (ludo_diagnostic){.code = code,
                          .message = text,
                          .primary = at(c, at_node)->span,
                          .entity = entity.length != 0 ? name : NULL};
}

/* What the mapping calls the module, or its file's name where it says nothing:
   a name is the caller's, and never read for a path. */
words ludo_check_module_name(const checker *c, const ludo_module *module) {
    const ludo_module_mapping *m = &c->session->mapping;
    size_t file = module->file->id - 1;
    const char *name = m->module_names != NULL && file < m->file_count ? m->module_names[file]
                                                                       : module->file->name;
    return (words){name, strlen(name)};
}

/* The node whose token names an expression: a call is known by its callee. */
static ludo_node_id named_by(const checker *c, ludo_node_id id) {
    while (kind_of(c, id) == LUDO_AST_CALL || kind_of(c, id) == LUDO_AST_MARK) {
        id = first(c, id);
    }
    return id;
}

/* The subject is a node, quoted by its token (named_by).
   When that token is not a name (a literal, an operator, or no subject at
   all), the entity is the declaration the error is in, or the module where
   that is a statement of its top level, which has no name (ch7 7.1, 7.4). */
void ludo_check_report(checker *c, ludo_node_id at_node, const char *code, const char *message,
                       ludo_node_id subject) {
    subject = named_by(c, subject);
    words text = {0};
    words name = {0};
    if (subject != 0) {
        text = words_of(c, subject);
    }
    ludo_node_id entity = token_kind(c, subject) == LUDO_TOK_IDENT ? subject : c->decl;
    if (token_kind(c, entity) == LUDO_TOK_IDENT) {
        name = words_of(c, entity);
    }
    const ludo_module *module = ludo_program_module(c->program, at_node);
    if (name.length == 0 && module != NULL) {
        name = ludo_check_module_name(c, module);
    }
    ludo_check_report_text(c, at_node, code, message, text, name);
}

/* ch7 6.3: the last error reported has a second place, and here it is. */
void ludo_check_also_at(checker *c, ludo_span place, const char *note) {
    ludo_secondary *other = ludo_arena_alloc(c->arena, sizeof *other);
    if (other == NULL || c->exhausted || c->diagnostic_count == 0) {
        c->exhausted = true;
        return;
    }
    *other = (ludo_secondary){place, note};
    c->diagnostics[c->diagnostic_count - 1].secondary = other;
    c->diagnostics[c->diagnostic_count - 1].secondary_count = 1;
}

void ludo_check_also(checker *c, ludo_node_id place, const char *note) {
    ludo_check_also_at(c, at(c, place)->span, note);
}

/* ---- Joined lines ----------------------------------------------------------
   A newline ends no statement (ch1 1.2), so a tail that starts with `{`, `(` or
   `-` continues the line above it. That is no error by itself. These find where
   it happened, for a program that is already wrong. */

/* Whether what follows the node is on a later line, and where that starts. */
bool ludo_check_line_ends_after(const checker *c, ludo_node_id id, ludo_span *second) {
    const ludo_module *module = ludo_program_module(c->program, id);
    if (id == 0 || module == NULL) {
        return false;
    }
    const ludo_parsed_file *file = module->file;
    size_t end = at(c, id)->span.offset + at(c, id)->span.length;
    size_t low = 0; /* the first token at or past end */
    for (size_t high = file->token_count; low < high;) {
        size_t middle = low + (high - low) / 2;
        if (file->tokens[middle].offset < end) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    bool newline = false;
    for (; low < file->token_count; low++) {
        const ludo_token *token = &file->tokens[low];
        if (token->kind != LUDO_TOK_WHITESPACE && token->kind != LUDO_TOK_COMMENT) {
            *second = (ludo_span){file->id, token->offset, token->length};
            return newline;
        }
        const char *text = file->source + token->offset;
        newline = newline || memchr(text, '\n', token->length) != NULL ||
                  memchr(text, '\r', token->length) != NULL;
    }
    return false;
}

/* A binary operator that could also have started an expression. */
bool ludo_check_is_sign(const checker *c, ludo_node_id id) {
    ludo_token_kind op = token_kind(c, id);
    return kind_of(c, id) == LUDO_AST_BINARY &&
           (op == LUDO_TOK_MINUS || op == LUDO_TOK_TILDE || op == LUDO_TOK_AMP);
}

/* The last call or sign at the end of a simple statement whose `(` or operator
   starts a line, no further than limit in the source. Nothing inside brackets
   counts, since no tail could start there. 0 where there is none. */
ludo_node_id ludo_check_find_joined(const checker *c, ludo_node_id id, size_t limit,
                                    ludo_span *second) {
    while (id != 0) {
        ludo_ast_kind kind = kind_of(c, id);
        if (kind == LUDO_AST_LET || kind == LUDO_AST_ASSIGN || kind == LUDO_AST_COMPOUND_ASSIGN ||
            kind == LUDO_AST_EXPR_STMT || kind == LUDO_AST_MODIFIER ||
            kind == LUDO_AST_BIND_CONDITION) {
            id = at(c, id)->last_child;
            continue;
        }
        if ((kind == LUDO_AST_CALL || ludo_check_is_sign(c, id)) &&
            ludo_check_line_ends_after(c, first(c, id), second) && second->offset <= limit) {
            return id;
        }
        if (kind == LUDO_AST_BINARY || kind == LUDO_AST_RESCUE) {
            ludo_node_id right = ludo_check_find_joined(c, at(c, id)->last_child, limit, second);
            if (right != 0) {
                return right;
            }
        } else if (kind != LUDO_AST_UNARY && kind != LUDO_AST_CAST && kind != LUDO_AST_MEMBER &&
                   kind != LUDO_AST_OPTIONAL_MEMBER && kind != LUDO_AST_CALL &&
                   kind != LUDO_AST_BRACKET && kind != LUDO_AST_MARK && kind != LUDO_AST_DEREF &&
                   (kind != LUDO_AST_AGGREGATE || (at(c, id)->flags & LUDO_AST_PREFIXED) == 0)) {
            return 0;
        }
        id = first(c, id);
    }
    return 0;
}

/* Reports the expression as two lines read as one, or returns false where its
   first part and what follows are on one line. */
bool ludo_check_report_joined(checker *c, ludo_node_id id) {
    ludo_span second = {0};
    ludo_node_id left = first(c, id);
    if (!ludo_check_line_ends_after(c, left, &second)) {
        return false;
    }
    ludo_node_id name = named_by(c, left);
    if (token_kind(c, name) != LUDO_TOK_IDENT) {
        name = c->decl;
    }
    /* No subject: the message ends in what to write, and a name after that
       would read as part of it. */
    ludo_check_report_text(
        c, left, "bootstrap:check-joined-lines",
        "two lines were read as one, because a newline ends no statement: if the second is "
        "the function's value, write `return` before it",
        (words){0}, words_of(c, name));
    ludo_check_also_at(c, second, "the second line continues the first from here");
    c->joined = id;
    return true;
}

/* `m := n` then `-m[0]`: a name with no meaning in its own initialiser, past a
   line's end there, was written as the next statement. */
bool ludo_check_report_joined_name(checker *c, ludo_node_id name) {
    ludo_node_id bound = first(c, first(c, c->let));
    while (bound != 0 && !same_name(c, bound, name)) {
        bound = next(c, bound);
    }
    ludo_span second = {0};
    ludo_node_id id =
        bound != 0 ? ludo_check_find_joined(c, c->let, at(c, name)->span.offset, &second) : 0;
    return id != 0 && (id == c->joined || ludo_check_report_joined(c, id));
}
