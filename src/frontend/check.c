/* The checker, built in the six bands of #129, which cover the reference
   program whole (#143 to #148).

   Two passes over the program's modules. The first collects every top-level
   name and resolves every signature, so a body may name a declaration written
   after it (ch4 7.3's flat mapping, order-independent top level). The second
   checks each body against those signatures. A name is looked up in the module
   it is written in, or through a `use` in the module that names (ch4 4, 5).

   A construct no band covers yields LUDO_TYPE_PENDING. PENDING satisfies every
   check silently and marks its declaration PENDING, so an error here is always
   about a construct this checker claims to understand. */
#include "facades.h"
#include "session.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/* Why a local can no longer be read (ch3 3.2, 7.1). */
typedef enum death { ALIVE, DEAD_MARKED, DEAD_MOVED, DEAD_REBOUND, DEAD_OUT_OF_SCOPE } death;

typedef struct local {
    const char *name;
    size_t length;
    ludo_node_id def;
    ludo_type_id type;
    bool mutable_place; /* declared with !, or a writable view: may be written */
    bool parameter;     /* never rebound (ch2 12.2.1) */
    bool persistent;    /* a persist: likewise, and nothing moves out (ch5 4.2.5) */
    bool constant;      /* a top-level binding, read in the frame (ch5 2.6) */
    bool element;       /* what `for x in xs!` binds: a place in xs (ch3 12.2) */
    bool tracked;       /* holds a view or a container, so it can die */
    bool reported;      /* this death was reported once already */
    death dead;
    ludo_node_id killer; /* the name whose mark, move or rebinding killed it */
    size_t dead_at;      /* the event count when it died */
    /* ch3 7.4.1: the locals this one derives from, transitively closed. */
    const ludo_node_id *origins;
    size_t origin_count;
} local;

/* What a body does to its tracked locals, in textual order. A loop's body is
   read again as its own next turn (ch3 7.2.1), and this is what it reads. */
typedef enum event_kind {
    EVENT_USE,
    EVENT_TAKE,
    EVENT_KILL, /* what derives from the local died */
    EVENT_LEND, /* the container was handed on whole, to be changed (ch3 7.3.1) */
    EVENT_MOVE, /* the container was moved */
    EVENT_OPEN,
    EVENT_CLOSE
} event_kind;

typedef struct event {
    event_kind kind;
    ludo_node_id def; /* the local, for all but OPEN and CLOSE */
    ludo_node_id node;
    death why; /* for KILL */
} event;

/* A rebinding, with what the local was before it: a rebinding inside a block
   may not have happened, so leaving the block undoes what it revived. */
typedef struct take {
    size_t index;
    local before;
} take;

typedef struct scope {
    size_t locals;
    size_t takes;
    size_t start; /* the event count at entry; a death inside is after it */
} scope;

typedef struct loop {
    size_t start;  /* the event count at entry */
    size_t locals; /* the locals bound outside it */
    size_t exits;
} loop;

/* The alignment a type is known to need. low and high differ where the spec
   leaves a representation open (ch3 16.2.3). */
typedef struct alignment {
    uint64_t low;
    uint64_t high;
} alignment;

typedef enum progress { UNKNOWN, WORKING, KNOWN } progress;

/* Per type declaration, computed on first use: is it move-only (ch3 3.3), and
   what alignment does it have (ch3 8.3.1)? */
typedef struct settled {
    progress move_state;
    bool move_only;
    progress align_state;
    alignment align;
    size_t searched;      /* the last search of its parts (reaches) */
    progress parts_state; /* have the types it holds by value been demanded? */
} settled;

/* A constant's value, once it folds: bits for an integer, number for a float,
   and for an array or a struct the literal that builds it. Neither known nor a
   literal also covers what the fold does not compute: bools, and anything a
   later band types. */
typedef struct folded {
    bool known;
    uint64_t bits;
    double number;
    ludo_node_id literal;
} folded;

/* How far a constant may reach through those below it before the rest is
   pending: each step is native stack. */
#define MAX_DEMANDS 128

/* What belongs to one module: its names, and what ch1 and ch2 say per file. */
typedef struct module_scope {
    size_t first_decl; /* its run of decls and of bindings */
    size_t decl_end;
    size_t first_binding;
    size_t binding_end;
    bool explicit_module; /* marked #explicit (ch1 11) */
    /* ch2 10.6.0a: the enums a signature names after `rescue`. A bare `rescue`
       denotes the first, and is an error when there is none or a second. */
    ludo_node_id error_set;
    ludo_node_id second_error_set;
    bool prelude_error_set; /* one is a facade's or the prelude's */
} module_scope;

typedef struct checker {
    ludo_arena *arena;
    const ludo_session *session;         /* what the mapping says of a path */
    const ludo_checked_program *program; /* the modules and the nodes; the rest is this one's */
    const ludo_ast *ast;
    module_scope *scopes; /* one per module, in the program's order */
    ludo_node_fact *facts;
    bool *chain;       /* per node: inside a ?. chain (ch2 9.8) */
    bool *nested;      /* per variant pattern: a payload pattern that can fail */
    folded *constants; /* per const declaration, and per expression that folded (ch4 12) */
    progress *demands; /* per const and type declaration; per field, for its default, which
                          stays WORKING where it does not fold */
    bool demanding;    /* a constant or a type is settled when it is first read */
    size_t demand_depth;
    settled *settled; /* per type declaration */

    ludo_type *types;
    size_t type_count;
    size_t type_capacity;
    ludo_instance *instances;
    size_t instance_count;
    size_t instance_capacity;
    ludo_impl *impls;
    size_t impl_count;
    size_t impl_capacity;
    ludo_diagnostic *diagnostics;
    size_t diagnostic_count;
    size_t diagnostic_capacity;

    ludo_node_id *decls; /* named top-level declarations */
    size_t decl_count;
    size_t decl_capacity;
    ludo_binding *bindings; /* the names `use` lines bind */
    size_t binding_count;
    size_t binding_capacity;

    local *locals;
    size_t local_count;
    size_t local_capacity;

    ludo_node_id decl;     /* the top-level declaration being checked */
    ludo_node_id generics; /* the generic-params of the declaration being checked */
    ludo_type_id result;   /* the function being checked returns this */
    ludo_node_id receiver; /* the function being checked: its first parameter, or 0 */
    size_t loop_depth;

    event *events;
    size_t event_count;
    size_t event_capacity;
    take *takes;
    size_t take_count;
    size_t take_capacity;
    take *exits; /* what was dead at a `break`, for the end of its loop */
    size_t exit_count;
    size_t exit_capacity;
    ludo_node_id *lent; /* ch3 12.2: the containers the enclosing loops iterate */
    size_t lent_count;
    size_t lent_capacity;
    loop turn; /* the innermost loop */

    /* The entry file's top level (ch5 2). top_level: it is being checked, and
       its bindings and persists are the locals in scope. */
    bool top_level;
    ludo_node_id persist;     /* the persist whose initialiser is being checked, or 0 */
    ludo_node_id statement;   /* the top-level statement being checked, or 0 */
    ludo_node_id canvas_call; /* the program's one set_canvas, once it is read */
    ludo_node_id frame;       /* the program's one frame entry, once it is read */
    size_t searches;

    ludo_node_id let;    /* the `:=` or typed binding whose initialiser is being checked, or 0 */
    ludo_node_id joined; /* the last expression reported for running over a line's end, or 0 */

    bool constant; /* checking what must fold, which reports a name that cannot */
    bool inferred; /* completing an argument whose typed items infer_argument read */
    bool pending;  /* the declaration being checked reached a later band */
    bool exhausted;
} checker;

/* ---- Memory ------------------------------------------------------------- */

static void *grow(checker *c, void *items, size_t count, size_t *capacity, size_t size) {
    void *room = ludo_arena_grow(c->arena, items, count, capacity, size);
    c->exhausted = c->exhausted || room == NULL;
    return room;
}

/* ---- The tree ------------------------------------------------------------ */

static const ludo_ast_node *at(const checker *c, ludo_node_id id) { return &c->ast->nodes[id]; }

static ludo_ast_kind kind_of(const checker *c, ludo_node_id id) {
    return id == 0 ? LUDO_AST_ERROR : at(c, id)->kind;
}

static ludo_node_id first(const checker *c, ludo_node_id id) {
    return id == 0 ? 0 : at(c, id)->first_child;
}

static ludo_node_id next(const checker *c, ludo_node_id id) { return at(c, id)->next_sibling; }

static ludo_node_id child_of_kind(const checker *c, ludo_node_id id, ludo_ast_kind kind) {
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (kind_of(c, it) == kind) {
            return it;
        }
    }
    return 0;
}

static size_t child_count(const checker *c, ludo_node_id id) {
    size_t count = 0;
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        count++;
    }
    return count;
}

const char *ludo_node_text(const ludo_parsed_file *file, ludo_node_id id, size_t *length) {
    const ludo_ast_node *node = ludo_ast_get(&file->ast, id);
    if (node == NULL || node->token >= file->token_count) {
        *length = 0;
        return "";
    }
    const ludo_token *token = &file->tokens[node->token];
    *length = token->length;
    return file->source + token->offset;
}

static const char *text_of(const checker *c, ludo_node_id id, size_t *length) {
    return ludo_program_text(c->program, id, length);
}

static bool in_entry(const checker *c, ludo_node_id id) {
    return ludo_program_module(c->program, id) ==
           &c->program->modules[c->program->module_count - 1];
}

static module_scope *scope_of(const checker *c, ludo_node_id id) {
    return &c->scopes[ludo_program_module(c->program, id) - c->program->modules];
}

static bool named(const checker *c, ludo_node_id id, const char *name) {
    size_t length = 0;
    const char *text = text_of(c, id, &length);
    return length == strlen(name) && memcmp(text, name, length) == 0;
}

static bool same_name(const checker *c, ludo_node_id a, ludo_node_id b) {
    size_t la = 0;
    size_t lb = 0;
    const char *ta = text_of(c, a, &la);
    const char *tb = text_of(c, b, &lb);
    return la == lb && memcmp(ta, tb, la) == 0;
}

static ludo_token_kind token_kind(const checker *c, ludo_node_id id) {
    const ludo_token *token = ludo_program_token(c->program, id);
    return token != NULL ? token->kind : LUDO_TOK_EOF;
}

/* ---- Diagnostics ----------------------------------------------------------
   Codes live under bootstrap: until ch7 5.7 assigns the spec's (src/frontend
   AST.md). A message is its fixed text followed by the name it is about. */

/* Text that is not NUL-terminated, as a source's is not. */
typedef struct words {
    const char *text;
    size_t length;
} words;

static words words_of(const checker *c, ludo_node_id id) {
    words made = {0};
    made.text = text_of(c, id, &made.length);
    return made;
}

/* subject is quoted in the message; entity is ch7 7.1's field. */
static void report_text(checker *c, ludo_node_id at_node, const char *code, const char *message,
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
static words module_name(const checker *c, const ludo_module *module) {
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
static void report(checker *c, ludo_node_id at_node, const char *code, const char *message,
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
        name = module_name(c, module);
    }
    report_text(c, at_node, code, message, text, name);
}

/* ch7 6.3: the last error reported has a second place, and here it is. */
static void also_at(checker *c, ludo_span place, const char *note) {
    ludo_secondary *other = ludo_arena_alloc(c->arena, sizeof *other);
    if (other == NULL || c->exhausted || c->diagnostic_count == 0) {
        c->exhausted = true;
        return;
    }
    *other = (ludo_secondary){place, note};
    c->diagnostics[c->diagnostic_count - 1].secondary = other;
    c->diagnostics[c->diagnostic_count - 1].secondary_count = 1;
}

static void also(checker *c, ludo_node_id place, const char *note) {
    also_at(c, at(c, place)->span, note);
}

/* ---- Joined lines ----------------------------------------------------------
   A newline ends no statement (ch1 1.2), so a tail that starts with `{`, `(` or
   `-` continues the line above it. That is no error by itself. These find where
   it happened, for a program that is already wrong. */

#define JOINED_NOTE                                                                                \
    "this line was read as part of the one above: if it is the function's value, "                 \
    "write `return` before it"

/* Whether what follows the node is on a later line, and where that starts. */
static bool line_ends_after(const checker *c, ludo_node_id id, ludo_span *second) {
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
static bool is_sign(const checker *c, ludo_node_id id) {
    ludo_token_kind op = token_kind(c, id);
    return kind_of(c, id) == LUDO_AST_BINARY &&
           (op == LUDO_TOK_MINUS || op == LUDO_TOK_TILDE || op == LUDO_TOK_AMP);
}

/* The last call or sign at the end of a simple statement whose `(` or operator
   starts a line, no further than limit in the source. Nothing inside brackets
   counts, since no tail could start there. 0 where there is none. */
static ludo_node_id find_joined(const checker *c, ludo_node_id id, size_t limit,
                                ludo_span *second) {
    while (id != 0) {
        ludo_ast_kind kind = kind_of(c, id);
        if (kind == LUDO_AST_LET || kind == LUDO_AST_ASSIGN || kind == LUDO_AST_COMPOUND_ASSIGN ||
            kind == LUDO_AST_EXPR_STMT || kind == LUDO_AST_MODIFIER ||
            kind == LUDO_AST_BIND_CONDITION) {
            id = at(c, id)->last_child;
            continue;
        }
        if ((kind == LUDO_AST_CALL || is_sign(c, id)) && line_ends_after(c, first(c, id), second) &&
            second->offset <= limit) {
            return id;
        }
        if (kind == LUDO_AST_BINARY || kind == LUDO_AST_RESCUE) {
            ludo_node_id right = find_joined(c, at(c, id)->last_child, limit, second);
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
static bool report_joined(checker *c, ludo_node_id id) {
    ludo_span second = {0};
    ludo_node_id left = first(c, id);
    if (!line_ends_after(c, left, &second)) {
        return false;
    }
    ludo_node_id name = named_by(c, left);
    if (token_kind(c, name) != LUDO_TOK_IDENT) {
        name = c->decl;
    }
    /* No subject: the message ends in what to write, and a name after that
       would read as part of it. */
    report_text(c, left, "bootstrap:check-joined-lines",
                "two lines were read as one, because a newline ends no statement: if the second is "
                "the function's value, write `return` before it",
                (words){0}, words_of(c, name));
    also_at(c, second, "the second line continues the first from here");
    c->joined = id;
    return true;
}

/* `m := n` then `-m[0]`: a name with no meaning in its own initialiser, past a
   line's end there, was written as the next statement. */
static bool report_joined_name(checker *c, ludo_node_id name) {
    ludo_node_id bound = first(c, first(c, c->let));
    while (bound != 0 && !same_name(c, bound, name)) {
        bound = next(c, bound);
    }
    ludo_span second = {0};
    ludo_node_id id = bound != 0 ? find_joined(c, c->let, at(c, name)->span.offset, &second) : 0;
    return id != 0 && (id == c->joined || report_joined(c, id));
}

/* ---- Types --------------------------------------------------------------- */

static bool same_type(const ludo_type *a, const ludo_type *b) {
    if (a->kind != b->kind || a->decl != b->decl || a->inner != b->inner || a->error != b->error ||
        a->param_count != b->param_count || a->length != b->length || a->facade != b->facade ||
        a->extern_class != b->extern_class || a->marks != b->marks) {
        return false;
    }
    for (size_t i = 0; i < a->param_count; i++) {
        if (a->params[i] != b->params[i]) {
            return false;
        }
    }
    return true;
}

static ludo_type_id intern(checker *c, ludo_type type) {
    for (size_t i = LUDO_TYPE_FIXED_COUNT; i < c->type_count; i++) {
        if (same_type(&c->types[i], &type)) {
            return (ludo_type_id)i;
        }
    }
    if (type.param_count != 0) {
        ludo_type_id *params = ludo_arena_alloc(c->arena, type.param_count * sizeof *params);
        if (params == NULL) {
            c->exhausted = true;
            return LUDO_TYPE_ID_OF(LUDO_TYPE_INVALID);
        }
        memcpy(params, type.params, type.param_count * sizeof *params);
        type.params = params;
    }
    ludo_type *grown = grow(c, c->types, c->type_count, &c->type_capacity, sizeof *c->types);
    if (grown == NULL || c->type_count >= UINT32_MAX) {
        c->exhausted = true;
        return LUDO_TYPE_ID_OF(LUDO_TYPE_INVALID);
    }
    c->types = grown;
    c->types[c->type_count] = type;
    return (ludo_type_id)c->type_count++;
}

static ludo_type_id simple(ludo_type_kind kind) { return LUDO_TYPE_ID_OF(kind); }

static ludo_type_id wrap(checker *c, ludo_type_kind kind, ludo_type_id inner) {
    return intern(c, (ludo_type){.kind = kind, .inner = inner});
}

static const ludo_type *type_at(const checker *c, ludo_type_id id) { return &c->types[id]; }

static ludo_type_kind tkind(const checker *c, ludo_type_id id) { return c->types[id].kind; }

static ludo_type_id pending(checker *c) {
    c->pending = true;
    return simple(LUDO_TYPE_PENDING);
}

/* PENDING and INVALID satisfy everything: the first belongs to a later band,
   the second was already reported. */
static bool soft(const checker *c, ludo_type_id id) {
    ludo_type_kind kind = tkind(c, id);
    return kind == LUDO_TYPE_PENDING || kind == LUDO_TYPE_INVALID;
}

static bool is_integer(const checker *c, ludo_type_id id) {
    ludo_type_kind kind = tkind(c, id);
    return kind >= LUDO_TYPE_I8 && kind <= LUDO_TYPE_USIZE;
}

static bool is_float(const checker *c, ludo_type_id id) {
    ludo_type_kind kind = tkind(c, id);
    return kind == LUDO_TYPE_F32 || kind == LUDO_TYPE_F64;
}

static bool is_numeric(const checker *c, ludo_type_id id) {
    return is_integer(c, id) || is_float(c, id);
}

static bool is_numeric_distinct(const checker *c, ludo_type_id id) {
    const ludo_type *t = type_at(c, id);
    return t->kind == LUDO_TYPE_DISTINCT &&
           (t->decl == 0 || (at(c, t->decl)->flags & LUDO_AST_NUMERIC) != 0); /* ch6 3.7.1 */
}

/* A name put together for a message, cut where the room ends. */
typedef struct spelling {
    char text[128];
    size_t length;
} spelling;

static words spelled(const spelling *from) { return (words){from->text, from->length}; }

static void append(spelling *out, const char *text, size_t count) {
    for (size_t i = 0; i < count && out->length < sizeof out->text; i++) {
        out->text[out->length++] = text[i];
    }
}

static void append_number(spelling *out, uint64_t value) {
    char digits[20]; /* a uint64_t's */
    size_t start = sizeof digits;
    do {
        digits[--start] = (char)('0' + (int)(value % 10));
        value /= 10;
    } while (value != 0);
    append(out, digits + start, sizeof digits - start);
}

static void append_facade_type(spelling *out, ludo_facade_type id);

/* A type as a program spells it, cut at the buffer: `?Rock`, `[4]f32`. */
static void name_type(const ludo_checked_program *program, const ludo_type *types, ludo_type_id id,
                      spelling *out) {
    static const char *const fixed[] = {
        "",    "",    "",      "()",  "bool", "i8",   "i16",    "i32",    "i64",     "u8",    "u16",
        "u32", "u64", "usize", "f32", "f64",  "char", "string", "$.vec2", "$.ivec2", "Target"};
    ludo_type_id error = 0;
    const ludo_type *t = &types[id];
    while (t->kind == LUDO_TYPE_VIEW || t->kind == LUDO_TYPE_OPTIONAL ||
           t->kind == LUDO_TYPE_FALLIBLE || t->kind == LUDO_TYPE_ARRAY) {
        if (t->kind == LUDO_TYPE_FALLIBLE) {
            error = t->error;
        } else if (t->kind == LUDO_TYPE_ARRAY) {
            append(out, "[", 1);
            append_number(out, t->length);
            append(out, "]", 1);
        } else {
            bool view = t->kind == LUDO_TYPE_VIEW;
            append(out, view ? "[]" : "?", view ? 2 : 1);
        }
        id = t->inner;
        t = &types[id];
    }
    if (id < LUDO_TYPE_FIXED_COUNT) {
        append(out, fixed[id], strlen(fixed[id]));
    } else if (t->decl != 0) {
        size_t count = 0;
        const char *text = ludo_program_text(program, t->decl, &count);
        append(out, text, count);
    } else if (t->kind == LUDO_TYPE_FACADE || t->kind == LUDO_TYPE_DISTINCT) {
        append_facade_type(out, t->facade);
    } else if (t->kind == LUDO_TYPE_TEXTBUF) {
        append(out, "TextBuf[", 8);
        append_number(out, t->length);
        append(out, "]", 1);
    } else if (t->kind == LUDO_TYPE_LIST || t->kind == LUDO_TYPE_HANDLE) {
        bool list = t->kind == LUDO_TYPE_LIST;
        append(out, list ? "List[" : "Handle[", list ? 5 : 7);
        name_type(program, types, t->inner, out);
        append(out, "]", 1);
    } else {
        const char *text = t->kind == LUDO_TYPE_RANGE       ? "Range"
                           : t->kind == LUDO_TYPE_REV_RANGE ? "RevRange"
                           : t->kind == LUDO_TYPE_FN        ? "fn"
                           : t->kind == LUDO_TYPE_CHARS     ? "Iter[char]"
                                                            : "extern";
        append(out, text, strlen(text));
    }
    if (error != 0) {
        append(out, " rescue ", 8);
        name_type(program, types, error, out);
    }
}

static void type_name(const checker *c, ludo_type_id id, spelling *out) {
    name_type(c->program, c->types, id, out);
}

size_t ludo_type_name(const ludo_checked_program *program, ludo_type_id type, char *out,
                      size_t capacity) {
    spelling name = {0};
    name_type(program, program->types, type, &name);
    if (capacity != 0) {
        size_t fits = name.length < capacity ? name.length : capacity - 1;
        memcpy(out, name.text, fits);
        out[fits] = '\0';
    }
    return name.length;
}

/* For the clauses that say the error names the type. */
static void report_type(checker *c, ludo_node_id at_node, const char *code, const char *message,
                        ludo_type_id type) {
    spelling buffer = {0};
    type_name(c, type, &buffer);
    report_text(c, at_node, code, message, spelled(&buffer), spelled(&buffer));
}

/* A type with elements in place: what indexes, slices and iterates. */
static bool has_elements(const checker *c, ludo_type_id id) {
    ludo_type_kind kind = tkind(c, id);
    return kind == LUDO_TYPE_VIEW || kind == LUDO_TYPE_ARRAY || kind == LUDO_TYPE_LIST;
}

/* A value of this type is a view, or may hold one in its only payload. A view
   is stored nowhere else but in a text descriptor (ch3 6.3, 6.3.2), so this is
   every type that can dangle. */
static bool carries_view(const checker *c, ludo_type_id id) {
    const ludo_type *t = type_at(c, id);
    if (t->kind == LUDO_TYPE_GROUP) {
        for (size_t i = 0; i < t->param_count; i++) {
            if (carries_view(c, t->params[i])) {
                return true;
            }
        }
        return false;
    }
    while (t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_FALLIBLE) {
        t = type_at(c, t->inner);
    }
    return t->kind == LUDO_TYPE_VIEW || t->kind == LUDO_TYPE_CHARS ||
           (t->kind == LUDO_TYPE_FACADE && t->facade == LUDO_FACADE_TEXT_DESC);
}

/* A view itself, which is what can be a writable one. */
static bool is_view(const checker *c, ludo_type_id id) {
    while (tkind(c, id) == LUDO_TYPE_OPTIONAL || tkind(c, id) == LUDO_TYPE_FALLIBLE) {
        id = type_at(c, id)->inner;
    }
    return tkind(c, id) == LUDO_TYPE_VIEW;
}

static bool is_facade(const checker *c, ludo_type_id id, ludo_facade_type which) {
    return tkind(c, id) == LUDO_TYPE_FACADE && type_at(c, id)->facade == which;
}

/* ch2 17.2, 17.2.1: a string is usable as a []u8, or as a ?[]u8 (9.11), where
   a value is passed, returned or given to a descriptor, and nowhere else. */
static bool widens(const checker *c, ludo_type_id from, ludo_type_id to) {
    while (tkind(c, to) == LUDO_TYPE_OPTIONAL) {
        to = type_at(c, to)->inner;
    }
    return tkind(c, from) == LUDO_TYPE_STRING && tkind(c, to) == LUDO_TYPE_VIEW &&
           tkind(c, type_at(c, to)->inner) == LUDO_TYPE_U8;
}

/* ch2 9.11: T is usable where ?T is expected, by static type and without
   flattening, which the exact-match test above it preserves. ch3 6.1: an array
   or a List is usable where a view of its elements is. */
static bool assignable(checker *c, ludo_type_id from, ludo_type_id to) {
    if (from == to || soft(c, from) || soft(c, to)) {
        return true;
    }
    if (tkind(c, to) == LUDO_TYPE_VIEW) {
        return has_elements(c, from) && type_at(c, from)->inner == type_at(c, to)->inner;
    }
    if (tkind(c, to) == LUDO_TYPE_OPTIONAL) {
        return assignable(c, from, type_at(c, to)->inner);
    }
    /* ch6 4.3.8.1: a Color is one of Paint's two variants. */
    return is_facade(c, to, LUDO_FACADE_PAINT) && is_facade(c, from, LUDO_FACADE_COLOR);
}

/* ---- Names --------------------------------------------------------------- */

/* Prelude identifiers (ch1 2.6-2.9, ch3 9.11, 10.3) that mean something only
   where a rule here looks for them first, as `List` does in a type. Anywhere
   else, and for one no rule reads, such as `Map`, naming it is PENDING; naming
   an unknown identifier is an error. */
static const char *const unread_prelude[] = {
    "Range", "RevRange", "Allocator", "List", "Map", "TextBuf", "Handle", "Iter", "format", "char",
};

static bool in_unread_prelude(const checker *c, ludo_node_id id) {
    for (size_t i = 0; i < sizeof unread_prelude / sizeof unread_prelude[0]; i++) {
        if (named(c, id, unread_prelude[i])) {
            return true;
        }
    }
    return false;
}

static const struct {
    const char *name;
    ludo_type_kind kind;
} primitives[] = {
    {"bool", LUDO_TYPE_BOOL},     {"i8", LUDO_TYPE_I8},         {"i16", LUDO_TYPE_I16},
    {"i32", LUDO_TYPE_I32},       {"i64", LUDO_TYPE_I64},       {"u8", LUDO_TYPE_U8},
    {"u16", LUDO_TYPE_U16},       {"u32", LUDO_TYPE_U32},       {"u64", LUDO_TYPE_U64},
    {"usize", LUDO_TYPE_USIZE},   {"f32", LUDO_TYPE_F32},       {"f64", LUDO_TYPE_F64},
    {"string", LUDO_TYPE_STRING}, {"Target", LUDO_TYPE_TARGET},
};

static bool declares_name(ludo_ast_kind kind) {
    return kind == LUDO_AST_TYPE_DECL || kind == LUDO_AST_CONST || kind == LUDO_AST_FN ||
           kind == LUDO_AST_EXTERN_FN || kind == LUDO_AST_EXTERN_ITEM || kind == LUDO_AST_PERSIST;
}

/* What a module's top level holds that is not a declaration (ch1 4.2, 4.3). */
static bool is_statement(ludo_ast_kind kind) {
    return kind == LUDO_AST_LET || kind == LUDO_AST_ASSIGN || kind == LUDO_AST_COMPOUND_ASSIGN ||
           kind == LUDO_AST_EXPR_STMT || kind == LUDO_AST_TAIL || kind == LUDO_AST_RETURN ||
           kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE || kind == LUDO_AST_DEFER ||
           kind == LUDO_AST_MODIFIER || kind == LUDO_AST_IF || kind == LUDO_AST_WHILE ||
           kind == LUDO_AST_FOR || kind == LUDO_AST_UNSAFE || kind == LUDO_AST_MATCH;
}

/* The declaration of this name in the module that holds the node `within`. */
static ludo_node_id lookup_in(const checker *c, ludo_node_id within, ludo_node_id name) {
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

static ludo_node_id lookup_decl(const checker *c, ludo_node_id name) {
    return lookup_in(c, name, name);
}

/* The `use` binding a name refers to, in the module it is written in. */
static const ludo_binding *lookup_binding(const checker *c, ludo_node_id name) {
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

static bool is_public(const checker *c, ludo_node_id decl) {
    return (at(c, decl)->flags & LUDO_AST_PUBLIC) != 0;
}

/* module.name, without a report: the declaration, or 0 when receiver binds no
   module, the module declares no such name, or the name is not `pub`. */
static ludo_node_id find_qualified(const checker *c, ludo_node_id receiver, ludo_node_id name) {
    const ludo_binding *bound = lookup_binding(c, receiver);
    ludo_node_id decl = bound != NULL ? lookup_in(c, bound->module, name) : 0;
    return decl != 0 && is_public(c, decl) ? decl : 0;
}

/* module.name, where receiver binds a module (ch4 3.4.1, 5.5). name is the node
   whose token is the name, and the one an error is at. 0 when reported. */
static ludo_node_id qualified(checker *c, const ludo_binding *bound, ludo_node_id receiver,
                              ludo_node_id name) {
    if (bound->module == 0) {
        return 0; /* the use was reported */
    }
    c->facts[receiver].ref = LUDO_REF_MODULE;
    c->facts[receiver].target = bound->module;
    ludo_node_id decl = lookup_in(c, bound->module, name);
    if (decl == 0) {
        if (token_kind(c, name) == LUDO_TOK_IDENT) {
            report(c, name, "bootstrap:check-unknown-name", "this module declares no such name",
                   name);
        }
        return 0;
    }
    if (!is_public(c, decl)) {
        report(c, name, "bootstrap:check-private",
               "this is not `pub`, so only the module that declares it can name it", name);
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
        if (declares_name(ast->nodes[it].kind) && own == length && memcmp(text, name, own) == 0) {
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

static local *lookup_local(checker *c, ludo_node_id name) {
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

static ludo_node_id lookup_generic(const checker *c, ludo_node_id name) {
    for (ludo_node_id it = first(c, c->generics); it != 0; it = next(c, it)) {
        if (same_name(c, it, name)) {
            return it;
        }
    }
    return 0;
}

/* ---- Moves and origins (ch3 3, 7) -------------------------------------------
   The whole of the analysis: per local, the locals it derives from; per mark,
   move or rebinding, the deaths it causes. It reads the body once, in textual
   order, and no control flow decides an answer. There is no alias, range,
   column or lifetime reasoning here, and ch3 7.8 closes the list. */

static void record(checker *c, event_kind kind, ludo_node_id def, ludo_node_id node) {
    event *grown = grow(c, c->events, c->event_count, &c->event_capacity, sizeof *c->events);
    if (grown != NULL) {
        c->events = grown;
        c->events[c->event_count++] = (event){.kind = kind, .def = def, .node = node};
    }
}

static bool remember(checker *c, take **list, size_t *count, size_t *capacity, size_t index,
                     const local *before) {
    take *grown = grow(c, *list, *count, capacity, sizeof **list);
    if (grown == NULL) {
        return false;
    }
    *list = grown;
    grown[(*count)++] = (take){index, *before};
    return true;
}

/* What a view derives from. temporary: some part of it is a value no binding
   holds, so there is no origin to name. */
typedef struct origins {
    const ludo_node_id *ids;
    size_t count;
    bool temporary;
} origins;

static bool contains(const ludo_node_id *ids, size_t count, ludo_node_id id) {
    for (size_t i = 0; i < count; i++) {
        if (ids[i] == id) {
            return true;
        }
    }
    return false;
}

static origins unite(checker *c, origins a, origins b) {
    bool temporary = a.temporary || b.temporary;
    size_t fresh = 0;
    for (size_t i = 0; i < b.count; i++) {
        fresh += contains(a.ids, a.count, b.ids[i]) ? 0u : 1u;
    }
    if (fresh == 0) {
        return (origins){a.ids, a.count, temporary};
    }
    ludo_node_id *ids = ludo_arena_alloc(c->arena, (a.count + fresh) * sizeof *ids);
    if (ids == NULL) {
        c->exhausted = true;
        return a;
    }
    size_t count = a.count;
    if (count != 0) {
        memcpy(ids, a.ids, count * sizeof *ids);
    }
    for (size_t i = 0; i < b.count; i++) {
        if (!contains(a.ids, a.count, b.ids[i])) {
            ids[count++] = b.ids[i];
        }
    }
    return (origins){ids, count, temporary};
}

/* ch3 3.3: transitive, inferred from the declarations, never written. */
static bool move_only(checker *c, ludo_type_id id) {
    const ludo_type *t = type_at(c, id);
    while (t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_ARRAY) {
        t = type_at(c, t->inner);
    }
    if (t->kind == LUDO_TYPE_FALLIBLE) {
        return move_only(c, t->inner) || move_only(c, t->error);
    }
    if (t->kind == LUDO_TYPE_GROUP) {
        for (size_t i = 0; i < t->param_count; i++) {
            if (move_only(c, type_at(c, id)->params[i])) {
                return true;
            }
        }
        return false;
    }
    if (t->kind != LUDO_TYPE_STRUCT && t->kind != LUDO_TYPE_ENUM) {
        return t->kind == LUDO_TYPE_LIST;
    }
    struct settled *known = &c->settled[t->decl];
    if (known->move_state != UNKNOWN) {
        return known->move_only; /* WORKING is a cycle, reported by ch2 14.1 */
    }
    known->move_state = WORKING;
    ludo_node_id body = at(c, t->decl)->last_child;
    bool found = false;
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        if (kind_of(c, body) == LUDO_AST_STRUCT) {
            found = move_only(c, c->facts[part].type) || found;
            continue;
        }
        for (ludo_node_id it = first(c, part); it != 0; it = next(c, it)) {
            found = move_only(c, c->facts[it].type) || found;
        }
    }
    known->move_only = found;
    known->move_state = KNOWN;
    return found;
}

/* ch3 3.3: the error names the field that makes a struct move, and its path. */
static void move_path(checker *c, ludo_type_id type, spelling *out) {
    size_t depth = 0;
    while (tkind(c, type) == LUDO_TYPE_STRUCT && depth++ < 16) {
        ludo_node_id field = first(c, at(c, type_at(c, type)->decl)->last_child);
        while (field != 0 && !move_only(c, c->facts[field].type)) {
            field = next(c, field);
        }
        if (field == 0) {
            return;
        }
        size_t count = 0;
        const char *text = text_of(c, field, &count);
        append(out, ".", 1);
        append(out, text, count);
        type = c->facts[field].type;
    }
}

/* ch3 7.1 and 3.2: one report per death, at the use. */
static void explain_death(checker *c, local *entry, ludo_node_id node);

static void report_dead(checker *c, local *entry, ludo_node_id node) {
    explain_death(c, entry, node);
    also(c, entry->killer, "it died here"); /* ch7 6.3 */
}

static void explain_death(checker *c, local *entry, ludo_node_id node) {
    spelling buffer = {0};
    words killer = words_of(c, entry->killer);
    append(&buffer, killer.text, killer.length);
    words name = {entry->name, entry->length};
    if (name.length == 0) { /* the unnamed subject of a loop */
        name = words_of(c, c->decl);
    }
    entry->reported = true;
    if (entry->dead == DEAD_MOVED && !carries_view(c, entry->type)) {
        move_path(c, entry->type, &buffer);
        report_text(c, node, "bootstrap:check-moved",
                    "a container moves rather than copies, and this one was moved from",
                    spelled(&buffer), name);
    } else if (entry->dead == DEAD_MOVED) {
        report_text(c, node, "bootstrap:check-dead-view", "this view died when its origin moved",
                    spelled(&buffer), name);
    } else if (entry->dead == DEAD_REBOUND) {
        report_text(c, node, "bootstrap:check-dead-view",
                    "this view died when its origin was replaced", spelled(&buffer), name);
    } else if (entry->dead == DEAD_OUT_OF_SCOPE) {
        report_text(c, node, "bootstrap:check-dead-view",
                    "this view outlives the block that declares its origin", spelled(&buffer),
                    name);
    } else {
        append(&buffer, "!", 1);
        report_text(c, node, "bootstrap:check-dead-view",
                    "this view died at a mark on its origin; take it again after the mark",
                    spelled(&buffer), name);
    }
}

static void use_local(checker *c, local *entry, ludo_node_id node) {
    if (!entry->tracked) {
        return;
    }
    record(c, EVENT_USE, entry->def, node);
    if (entry->dead != ALIVE && !entry->reported) {
        report_dead(c, entry, node);
    }
}

/* Every view derived from def dies. No view is an origin (derive looks through
   it), so writing through a view kills nothing (ch3 7.4.2). */
static void kill(checker *c, ludo_node_id def, ludo_node_id node, death why) {
    record(c, EVENT_KILL, def, node);
    if (c->event_count != 0) {
        c->events[c->event_count - 1].why = why;
    }
    for (size_t i = 0; i < c->local_count; i++) {
        local *entry = &c->locals[i];
        if (entry->dead == ALIVE && contains(entry->origins, entry->origin_count, def)) {
            entry->dead = why;
            entry->killer = node;
            entry->dead_at = c->event_count;
        }
    }
}

/* ch3 7.2.1: reports the first use in events [from, to) of each local that is
   dead now, died after from, and was not taken again before that use. A take
   inside a block counts only until that block ends. */
static void replay(checker *c, size_t from, size_t to, size_t limit) {
    for (size_t i = 0; i < limit; i++) {
        local *entry = &c->locals[i];
        if (entry->dead == ALIVE || entry->reported || entry->dead_at < from) {
            continue;
        }
        size_t depth = 1;
        size_t taken = 0; /* the depth of the take in force, or 0 */
        for (size_t e = from; e < to; e++) {
            const event *it = &c->events[e];
            if (it->kind == EVENT_OPEN) {
                depth++;
            } else if (it->kind == EVENT_CLOSE) {
                depth -= depth > 1 ? 1u : 0u;
                taken = depth < taken ? 0 : taken;
            } else if (it->def == entry->def && it->kind == EVENT_TAKE) {
                taken = taken == 0 ? depth : taken;
            } else if (it->def == entry->def && it->kind == EVENT_USE && taken == 0) {
                report_dead(c, entry, it->node);
                break;
            }
        }
    }
}

/* ch3 7.2.1: what a mark or a move at the top of a loop's body does to a view
   the body took further down, which only the next turn shows. Walks the events
   [from, to) again for a local that is alive now, with the origins it has now:
   true when that turn leaves it dead, which is left in *entry. */
static bool dies_next_turn(checker *c, local *entry, size_t from, size_t to) {
    const size_t body = 2; /* the loop's own scope, and its block's */
    size_t depth = 1;
    size_t taken = 0;
    bool dead = false;
    for (size_t e = from; e < to; e++) {
        const event it = c->events[e];
        if (it.kind == EVENT_OPEN) {
            depth++;
        } else if (it.kind == EVENT_CLOSE) {
            depth -= depth > 1 ? 1u : 0u;
            taken = depth < taken ? 0 : taken;
        } else if (it.kind == EVENT_TAKE && it.def == entry->def) {
            if (depth <= body) {
                return false; /* every turn takes it again */
            }
            taken = taken == 0 ? depth : taken;
        } else if (it.kind == EVENT_KILL && taken == 0 && !dead &&
                   contains(entry->origins, entry->origin_count, it.def)) {
            dead = true;
            entry->dead = it.why;
            entry->killer = it.node;
            entry->dead_at = to;
        } else if (it.kind == EVENT_USE && it.def == entry->def && dead && taken == 0) {
            if (!entry->reported) {
                report_dead(c, entry, it.node);
            }
            return true;
        }
    }
    return dead && taken == 0;
}

/* The end of a turn: at a loop's end, or at a `continue`, which is on one path
   only, so what dies there is dead after the loop and not after the branch. */
static void end_turn(checker *c, bool jumps) {
    size_t end = c->event_count;
    replay(c, c->turn.start, end, c->turn.locals);
    for (size_t i = 0; i < c->turn.locals; i++) {
        local after = c->locals[i];
        if (after.dead != ALIVE || after.origin_count == 0) {
            continue;
        }
        bool dies = dies_next_turn(c, &after, c->turn.start, end);
        c->locals[i].reported = after.reported;
        if (dies && jumps) {
            (void)remember(c, &c->exits, &c->exit_count, &c->exit_capacity, i, &after);
        } else if (dies) {
            c->locals[i] = after;
        }
    }
}

static scope enter_scope(checker *c) {
    scope entered = {c->local_count, c->take_count, c->event_count};
    record(c, EVENT_OPEN, 0, 0);
    return entered;
}

static void leave_scope(checker *c, scope entered) {
    /* What the block took may not have been taken: a local dead before the
       block is dead after it, and one alive derives from either side. */
    while (c->take_count > entered.takes) {
        const take *undo = &c->takes[--c->take_count];
        if (undo->index >= entered.locals) {
            continue;
        }
        local *now = &c->locals[undo->index];
        origins both = unite(c, (origins){undo->before.origins, undo->before.origin_count, false},
                             (origins){now->origins, now->origin_count, false});
        now->origins = both.ids;
        now->origin_count = both.count;
        if (undo->before.dead != ALIVE && undo->before.dead_at <= entered.start) {
            now->dead = undo->before.dead;
            now->killer = undo->before.killer;
            now->dead_at = undo->before.dead_at;
            now->reported = undo->before.reported || now->reported;
        }
    }
    size_t end = c->local_count;
    c->local_count = entered.locals < end ? entered.locals : end;
    for (size_t i = entered.locals; i < end; i++) {
        kill(c, c->locals[i].def, c->locals[i].def, DEAD_OUT_OF_SCOPE); /* ch3 7.1.2 */
    }
    record(c, EVENT_CLOSE, 0, 0);
}

static loop enter_loop(checker *c) {
    loop enclosing = c->turn;
    c->turn = (loop){c->event_count, c->local_count, c->exit_count};
    c->loop_depth++;
    return enclosing;
}

static void leave_loop(checker *c, loop enclosing) {
    end_turn(c, false);
    while (c->exit_count > c->turn.exits) {
        const take *left = &c->exits[--c->exit_count];
        local *entry = &c->locals[left->index];
        if (entry->dead == ALIVE) { /* taken again, but after the `break` */
            entry->dead = left->before.dead;
            entry->killer = left->before.killer;
            entry->dead_at = c->event_count;
        }
    }
    c->turn = enclosing;
    c->loop_depth--;
}

/* A `break` or `continue`, as a statement or a rescue tail. */
static void check_jump(checker *c, ludo_node_id id) {
    if (c->loop_depth == 0) {
        report(c, id, "bootstrap:check-no-loop", "this is not inside a loop", 0);
        return;
    }
    if (kind_of(c, id) == LUDO_AST_CONTINUE) {
        end_turn(c, true);
        return;
    }
    for (size_t i = 0; i < c->turn.locals; i++) {
        const local *entry = &c->locals[i];
        if (entry->dead != ALIVE && entry->dead_at >= c->turn.start) {
            (void)remember(c, &c->exits, &c->exit_count, &c->exit_capacity, i, entry);
        }
    }
}

static void bind(checker *c, ludo_node_id def, ludo_type_id type, bool mutable_place,
                 bool parameter) {
    local *grown = grow(c, c->locals, c->local_count, &c->local_capacity, sizeof *c->locals);
    if (grown == NULL) {
        return;
    }
    c->locals = grown;
    size_t length = 0;
    const char *text = text_of(c, def, &length);
    c->locals[c->local_count++] = (local){.name = text,
                                          .length = length,
                                          .def = def,
                                          .type = type,
                                          .mutable_place = mutable_place,
                                          .parameter = parameter,
                                          .tracked = carries_view(c, type) || move_only(c, type)};
    c->facts[def].ref = LUDO_REF_BINDS;
    c->facts[def].type = type;
}

/* The local just bound derives from these. */
static void derives(checker *c, origins from) {
    if (c->local_count != 0) {
        c->locals[c->local_count - 1].origins = from.ids;
        c->locals[c->local_count - 1].origin_count = from.count;
    }
}

/* ---- Type expressions ---------------------------------------------------- */

static ludo_type_id resolve_type(checker *c, ludo_node_id id);
static ludo_type_id resolve_fallible(checker *c, ludo_node_id id);

static ludo_type_id nominal(checker *c, ludo_node_id decl) {
    ludo_node_id body = 0;
    for (ludo_node_id it = first(c, decl); it != 0; it = next(c, it)) {
        body = it;
    }
    ludo_ast_kind kind = kind_of(c, body);
    if (kind == LUDO_AST_INTERFACE) {
        return intern(c, (ludo_type){.kind = LUDO_TYPE_INTERFACE, .decl = decl});
    }
    if (child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS) != 0) {
        return pending(c); /* a generic struct or enum of the program's own */
    }
    if (kind == LUDO_AST_STRUCT) {
        return intern(c, (ludo_type){.kind = LUDO_TYPE_STRUCT, .decl = decl});
    }
    if (kind == LUDO_AST_ENUM) {
        return intern(c, (ludo_type){.kind = LUDO_TYPE_ENUM, .decl = decl});
    }
    if (kind == LUDO_AST_DISTINCT) {
        /* The base is settled after the type pass (settle_distinct). */
        return intern(c, (ludo_type){.kind = LUDO_TYPE_DISTINCT, .decl = decl});
    }
    if (kind == LUDO_AST_ERROR) {
        return simple(LUDO_TYPE_INVALID);
    }
    return pending(c); /* a type-expression body (an alias) */
}

/* ch2 6.4: an interface appears only in a constraint position. */
static ludo_type_id not_an_interface(checker *c, ludo_node_id decl, ludo_node_id head) {
    if (tkind(c, c->facts[decl].type) != LUDO_TYPE_INTERFACE) {
        return 0;
    }
    report(c, head, "bootstrap:check-interface-as-type",
           "an interface is a constraint only, never a type", head);
    return simple(LUDO_TYPE_INVALID);
}

static ludo_type_id resolve_head(checker *c, ludo_node_id id, ludo_node_id head);

/* ch3 6.3: a view is stored nowhere, and an element is a stored place. ch3
   9.7: nor is the frame's arena. */
static ludo_type_id stored(checker *c, ludo_node_id id, ludo_node_id subject, ludo_type_id type) {
    ludo_type_id held = tkind(c, type) == LUDO_TYPE_OPTIONAL ? type_at(c, type)->inner : type;
    if (is_facade(c, held, LUDO_FACADE_SCRATCH)) {
        report(c, id, "bootstrap:check-stored-scratch",
               "the frame's arena is never stored: take it as a parameter", subject);
        return simple(LUDO_TYPE_INVALID);
    }
    if (!carries_view(c, type)) {
        return type;
    }
    report(c, id, "bootstrap:check-stored-view",
           "a view is never stored: keep the container, or a handle, and take the view there",
           subject);
    return simple(LUDO_TYPE_INVALID);
}

static ludo_type_id resolve_text_buffer(checker *c, ludo_node_id head, ludo_node_id args);

/* A generic type applied to its arguments: List[T], Handle[T] and TextBuf[N]
   are the prelude's (ch3 4.3, 10.3, ch2 17.6); the rest are later bands'. */
static ludo_type_id resolve_applied(checker *c, ludo_node_id head, ludo_node_id args) {
    ludo_node_id decl = kind_of(c, head) == LUDO_AST_IDENT ? lookup_decl(c, head) : 0;
    if (kind_of(c, decl) == LUDO_AST_TYPE_DECL) {
        ludo_type_id refused = not_an_interface(c, decl, head);
        return refused != 0 ? refused : pending(c);
    }
    if (decl == 0 && lookup_binding(c, head) != NULL) {
        return resolve_head(c, head, head); /* a module applied: not a type */
    }
    if (decl == 0 && named(c, head, "TextBuf")) {
        return resolve_text_buffer(c, head, args);
    }
    bool list = named(c, head, "List");
    if (decl != 0 || kind_of(c, head) != LUDO_AST_IDENT || !(list || named(c, head, "Handle"))) {
        return pending(c); /* Map[K, V] */
    }
    ludo_node_id element = first(c, args);
    if (element == 0 || next(c, element) != 0) {
        report(c, head, "bootstrap:check-arity", "this type takes one type argument", head);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id inner = stored(c, element, 0, resolve_type(c, element));
    return soft(c, inner) ? inner : wrap(c, list ? LUDO_TYPE_LIST : LUDO_TYPE_HANDLE, inner);
}

/* ---- The root (ch6), whose tables are facades.c ---------------------------- */

static void append_facade_type(spelling *out, ludo_facade_type id) {
    const char *module = ludo_facade_types[id].module;
    if (module != NULL) {
        append(out, "$.", 2);
        append(out, module, strlen(module));
        append(out, ".", module[0] != '\0' ? 1 : 0);
    }
    append(out, ludo_facade_types[id].name, strlen(ludo_facade_types[id].name));
}

static ludo_type_id facade_type(checker *c, ludo_facade_type id) {
    ludo_type_kind base = ludo_facade_types[id].base;
    return intern(
        c, (ludo_type){.kind = base != LUDO_TYPE_NONE ? LUDO_TYPE_DISTINCT : LUDO_TYPE_FACADE,
                       .inner = simple(base),
                       .facade = id});
}

static ludo_type_id signature_type_of(checker *c, signature_type type) {
    if (type.kind == LUDO_TYPE_FACADE || type.kind == LUDO_TYPE_DISTINCT) {
        return facade_type(c, (ludo_facade_type)type.of);
    }
    if (type.kind == LUDO_TYPE_EXTERN) {
        return intern(
            c, (ludo_type){.kind = LUDO_TYPE_EXTERN, .extern_class = (ludo_extern_class)type.of});
    }
    if (type.kind == LUDO_TYPE_FALLIBLE) {
        ludo_type_id error = facade_type(c, (ludo_facade_type)type.of);
        return intern(c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE,
                                     .inner = simple(LUDO_TYPE_UNIT),
                                     .error = error});
    }
    if (type.kind == LUDO_TYPE_OPTIONAL) {
        return wrap(c, LUDO_TYPE_OPTIONAL,
                    wrap(c, LUDO_TYPE_VIEW, simple((ludo_type_kind)type.of)));
    }
    return type.kind < LUDO_TYPE_FIXED_COUNT ? simple(type.kind)
                                             : wrap(c, type.kind, simple((ludo_type_kind)type.of));
}

/* The type of this name in a module, the root ("") or the prelude (NULL), or 0. */
static ludo_type_id find_facade_type(checker *c, const char *module, ludo_node_id module_node,
                                     ludo_node_id name) {
    for (size_t i = 0; i < LUDO_FACADE_TYPE_COUNT; i++) {
        const char *own = ludo_facade_types[i].module;
        bool here = module_node != 0 ? own != NULL && own[0] != '\0' && named(c, module_node, own)
                                     : (own == NULL) == (module == NULL) &&
                                           (own == NULL || strcmp(own, module) == 0);
        if (here && named(c, name, ludo_facade_types[i].name)) {
            return facade_type(c, (ludo_facade_type)i);
        }
    }
    return 0;
}

/* The field of this name in a facade struct, with its type, or false. */
static bool find_facade_field(checker *c, ludo_facade_type owner, ludo_node_id name,
                              uint32_t *index, ludo_type_id *type) {
    uint32_t fields = ludo_facade_types[owner].required | ludo_facade_types[owner].defaulted;
    for (uint32_t i = 0; i < LUDO_FIELD_COUNT; i++) {
        if ((fields & ((uint32_t)1 << i)) != 0 && named(c, name, ludo_facade_fields[i].name)) {
            *index = i;
            *type = signature_type_of(c, ludo_facade_fields[i].type);
            if (owner == LUDO_FACADE_VOICE_PATCH) {
                *type = wrap(c, LUDO_TYPE_OPTIONAL, *type);
            }
            return true;
        }
    }
    return false;
}

static bool is_root(const checker *c, ludo_node_id id) { return kind_of(c, id) == LUDO_AST_ROOT; }

/* `$.Name` in type position. */
static ludo_type_id resolve_blessed(checker *c, ludo_node_id name) {
    if (named(c, name, "vec2")) {
        return simple(LUDO_TYPE_VEC2);
    }
    if (named(c, name, "ivec2")) {
        return simple(LUDO_TYPE_IVEC2);
    }
    ludo_type_id type = find_facade_type(c, "", 0, name);
    return type != 0 ? type : pending(c);
}

/* `$.module.Name` in type position. */
static ludo_type_id resolve_facade_type(checker *c, ludo_node_id module, ludo_node_id name) {
    if (named(c, module, "graphics") && (named(c, name, "Image") || named(c, name, "Font"))) {
        /* What an extern item of the class is (ch5 8.1), or a facade's own. */
        return signature_type_of(c, (signature_type){LUDO_TYPE_EXTERN, named(c, name, "Image")
                                                                           ? LUDO_EXTERN_IMAGE
                                                                           : LUDO_EXTERN_FONT});
    }
    ludo_type_id type = find_facade_type(c, NULL, module, name);
    return type != 0 ? type : pending(c);
}

/* module.Name in type position. args: it is applied to type arguments, and a
   generic type of a program's own is a later band's. */
static ludo_type_id resolve_qualified(checker *c, ludo_node_id id, ludo_node_id receiver,
                                      ludo_node_id name, bool args) {
    const ludo_binding *bound = lookup_binding(c, receiver);
    if (bound == NULL) {
        if (lookup_decl(c, receiver) == 0 && in_unread_prelude(c, receiver)) {
            return pending(c);
        }
        if (token_kind(c, receiver) == LUDO_TOK_IDENT) {
            report(c, receiver, "bootstrap:check-unknown-module",
                   "a type is qualified by a module this file uses", receiver);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_node_id decl = qualified(c, bound, receiver, name);
    if (decl == 0) {
        return simple(LUDO_TYPE_INVALID);
    }
    c->facts[id].ref = LUDO_REF_DECL;
    c->facts[id].target = decl;
    if (kind_of(c, decl) != LUDO_AST_TYPE_DECL) {
        report(c, name, "bootstrap:check-not-a-type", "this names a value, not a type", name);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id refused = not_an_interface(c, decl, name);
    return refused != 0 ? refused : args ? pending(c) : c->facts[decl].type;
}

static ludo_type_id resolve_named(checker *c, ludo_node_id id) {
    ludo_node_id head = first(c, id);
    ludo_node_id args = child_of_kind(c, id, LUDO_AST_GENERIC_ARGS);
    ludo_node_id name = head != 0 ? next(c, head) : 0;
    if (args != 0 && name == args) {
        return resolve_applied(c, head, args);
    }
    if (kind_of(c, head) == LUDO_AST_ROOT) {
        ludo_node_id second = name != 0 ? next(c, name) : 0;
        return name == 0 || (second != 0 && next(c, second) != 0) ? pending(c)
               : second == 0                                      ? resolve_blessed(c, name)
                             : resolve_facade_type(c, name, second);
    }
    if (head == 0) {
        return pending(c);
    }
    if (name == 0) {
        return resolve_head(c, id, head);
    }
    if (next(c, name) != args) {
        /* ch4 3.4.1: there is no nested spelling. The module declares no
           module, and what it does declare holds no further name. */
        if (resolve_qualified(c, id, head, name, false) != simple(LUDO_TYPE_INVALID)) {
            report(c, next(c, name), "bootstrap:check-unknown-name",
                   "this module declares no such name", next(c, name));
        }
        return simple(LUDO_TYPE_INVALID);
    }
    return resolve_qualified(c, id, head, name, args != 0);
}

/* One unqualified name in type position. A generic argument is written in
   the neutral bracket shape (ch1 9.8), so there it is a bare ident. */
static ludo_type_id resolve_head(checker *c, ludo_node_id id, ludo_node_id head) {
    ludo_node_id generic = lookup_generic(c, head);
    if (generic != 0) {
        c->facts[id].ref = LUDO_REF_GENERIC;
        c->facts[id].target = generic;
        return c->facts[generic].type;
    }
    ludo_node_id decl = lookup_decl(c, head);
    if (decl != 0 && kind_of(c, decl) == LUDO_AST_TYPE_DECL) {
        c->facts[id].ref = LUDO_REF_DECL;
        c->facts[id].target = decl;
        ludo_type_id refused = not_an_interface(c, decl, head);
        return refused != 0 ? refused : c->facts[decl].type;
    }
    if (decl != 0) {
        report(c, head, "bootstrap:check-not-a-type", "this names a value, not a type", head);
        return simple(LUDO_TYPE_INVALID);
    }
    const ludo_binding *bound = lookup_binding(c, head);
    if (bound != NULL) {
        if (bound->module != 0) {
            report(c, head, "bootstrap:check-not-a-type", "this names a module, not a type", head);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    for (size_t i = 0; i < sizeof primitives / sizeof primitives[0]; i++) {
        if (named(c, head, primitives[i].name)) {
            return simple(primitives[i].kind);
        }
    }
    ludo_type_id prelude = find_facade_type(c, NULL, 0, head);
    if (prelude != 0) {
        return prelude;
    }
    if (in_unread_prelude(c, head)) {
        return pending(c);
    }
    if (find_facade_type(c, "", 0, head) != 0) {
        report(c, head, "bootstrap:check-unknown-type",
               "a standard-library type is written with its `$.` path", head); /* ch6 12.4.3 */
        return simple(LUDO_TYPE_INVALID);
    }
    if (token_kind(c, head) != LUDO_TOK_IDENT) {
        return simple(LUDO_TYPE_INVALID); /* no name was read; reported by the parser */
    }
    report(c, head, "bootstrap:check-unknown-type", "no type has this name", head);
    return simple(LUDO_TYPE_INVALID);
}

static ludo_type_id resolve_fn_type(checker *c, ludo_node_id id) {
    ludo_node_id params = first(c, id);
    ludo_type_id buffer[16];
    uint32_t marks = 0;
    size_t count = 0;
    for (ludo_node_id it = first(c, params); it != 0; it = next(c, it)) {
        if (count == sizeof buffer / sizeof buffer[0]) {
            return pending(c);
        }
        marks |= kind_of(c, it) == LUDO_AST_MUTABLE_TYPE ? 1u << count : 0u;
        buffer[count++] = resolve_type(c, it);
    }
    ludo_node_id result = params != 0 ? next(c, params) : 0;
    ludo_type_id result_type = result != 0 ? resolve_type(c, result) : simple(LUDO_TYPE_UNIT);
    return intern(c, (ludo_type){.kind = LUDO_TYPE_FN,
                                 .inner = result_type,
                                 .params = buffer,
                                 .param_count = count,
                                 .marks = marks});
}

/* ch2 10.6, 10.6.0a, 10.6.1: the set named, or the file's one error set. */
static ludo_type_id resolve_fallible(checker *c, ludo_node_id id) {
    ludo_node_id success = first(c, id);
    ludo_node_id named_set = next(c, success);
    ludo_type_id inner = resolve_type(c, success);
    ludo_type_id error;
    if (named_set != 0) {
        error = resolve_type(c, named_set);
        bool closed = tkind(c, error) == LUDO_TYPE_FACADE &&
                      ludo_facade_types[type_at(c, error)->facade].variants != NULL;
        if (!soft(c, error) && tkind(c, error) != LUDO_TYPE_ENUM && !closed) {
            report(c, named_set, "bootstrap:check-not-an-error-set",
                   "an error set is a declared enum", named_set);
            return simple(LUDO_TYPE_INVALID);
        }
    } else if (scope_of(c, id)->prelude_error_set) {
        return pending(c); /* a bare `rescue` beside `rescue OutOfMemory` */
    } else if (scope_of(c, id)->error_set == 0) {
        report(c, id, "bootstrap:check-no-error-set",
               "no signature in this file names an error set for a bare `rescue` to denote", 0);
        return simple(LUDO_TYPE_INVALID);
    } else if (scope_of(c, id)->second_error_set != 0) {
        report(c, id, "bootstrap:check-ambiguous-error-set",
               "a bare `rescue` could denote either error set", scope_of(c, id)->error_set);
        report(c, id, "bootstrap:check-ambiguous-error-set",
               "a bare `rescue` could denote either error set", scope_of(c, id)->second_error_set);
        return simple(LUDO_TYPE_INVALID);
    } else {
        error = c->facts[scope_of(c, id)->error_set].type;
    }
    if (soft(c, inner) || soft(c, error)) {
        return soft(c, inner) ? inner : error;
    }
    if (inner == error) {
        report(c, id, "bootstrap:check-ambiguous-fallible",
               "the success and error types are the same, so a returned value is ambiguous",
               success);
        return simple(LUDO_TYPE_INVALID);
    }
    return intern(c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE, .inner = inner, .error = error});
}

static ludo_type_id check_expr(checker *c, ludo_node_id id, ludo_type_id expected);
static ludo_type_id check_constant(checker *c, ludo_node_id id, ludo_type_id expected);
static bool foldable(checker *c, ludo_node_id id);
static folded fold_constant(checker *c, ludo_node_id id, ludo_node_id decl);
static progress demand(checker *c, ludo_node_id decl);
static ludo_type_id demand_values(checker *c, ludo_type_id type);

static bool mentions_generic(const checker *c, ludo_node_id id) {
    if (kind_of(c, id) == LUDO_AST_IDENT && lookup_generic(c, id) != 0) {
        return true;
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (mentions_generic(c, it)) {
            return true;
        }
    }
    return false;
}

static bool names_pending(const checker *c, ludo_node_id id) {
    ludo_node_id decl = kind_of(c, id) == LUDO_AST_IDENT    ? lookup_decl(c, id)
                        : kind_of(c, id) == LUDO_AST_MEMBER ? find_qualified(c, first(c, id), id)
                                                            : 0;
    if (c->facts[decl].state == LUDO_CHECK_PENDING) {
        return true;
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (names_pending(c, it)) {
            return true;
        }
    }
    return false;
}

/* The N of [N]T and TextBuf[N]: a usize that folds (ch2 2.3, ch4 12.9), or a
   value parameter written bare (ch1 10.4), which is a later band's. Returns
   USIZE with *value set, or the type that says why there is none. */
static ludo_type_id resolve_length(checker *c, ludo_node_id length, uint64_t *value) {
    if (mentions_generic(c, length)) {
        if (kind_of(c, length) == LUDO_AST_IDENT) {
            return pending(c);
        }
        report(c, length, "bootstrap:check-value-parameter",
               "a value parameter is an array length only on its own", 0);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id type = check_constant(c, length, simple(LUDO_TYPE_USIZE));
    if (!foldable(c, length)) {
        report(c, length, "bootstrap:check-not-constant",
               "an array length folds from literals, constants and operators only", length);
        return simple(LUDO_TYPE_INVALID);
    }
    if (soft(c, type)) {
        return type;
    }
    if (type != simple(LUDO_TYPE_USIZE)) {
        report_type(c, length, "bootstrap:check-mismatch", "an array length is a usize", type);
        return simple(LUDO_TYPE_INVALID);
    }
    folded result = fold_constant(c, length, c->decl);
    if (!result.known) {
        /* Reported, here or at the constant, unless a constant is a later
           band's or is declared before the one it names. */
        return names_pending(c, length) ? pending(c) : simple(LUDO_TYPE_INVALID);
    }
    *value = result.bits;
    return type;
}

static ludo_type_id resolve_array(checker *c, ludo_node_id id) {
    ludo_node_id length = first(c, id);
    ludo_node_id element = next(c, length);
    uint64_t count = 0;
    if (element == 0) {
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id inner = stored(c, element, 0, resolve_type(c, element));
    ludo_type_id type = resolve_length(c, length, &count);
    if (soft(c, type) || soft(c, inner)) {
        return soft(c, type) ? type : inner;
    }
    return intern(c, (ludo_type){.kind = LUDO_TYPE_ARRAY, .inner = inner, .length = count});
}

/* ch2 17.6: a struct of bytes: [N]u8 and len: usize, both defaulted. */
static ludo_type_id resolve_text_buffer(checker *c, ludo_node_id head, ludo_node_id args) {
    ludo_node_id length = first(c, args);
    uint64_t count = 0;
    if (length == 0 || next(c, length) != 0) {
        report(c, head, "bootstrap:check-arity", "this type takes one length", head);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id type = resolve_length(c, length, &count);
    if (soft(c, type)) {
        return type;
    }
    ludo_type_id bytes = intern(
        c, (ludo_type){.kind = LUDO_TYPE_ARRAY, .inner = simple(LUDO_TYPE_U8), .length = count});
    return intern(c, (ludo_type){.kind = LUDO_TYPE_TEXTBUF, .inner = bytes, .length = count});
}

static ludo_type_id resolve_type(checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    ludo_type_id type;
    if (kind == LUDO_AST_NAMED_TYPE) {
        type = resolve_named(c, id);
    } else if (kind == LUDO_AST_ARRAY_TYPE) {
        type = resolve_array(c, id);
    } else if (kind == LUDO_AST_MEMBER && kind_of(c, first(c, id)) == LUDO_AST_ROOT) {
        type = resolve_blessed(c, id); /* ch1 9.8: a bracket argument is an expression shape */
    } else if (kind == LUDO_AST_MEMBER && kind_of(c, first(c, id)) == LUDO_AST_MEMBER &&
               is_root(c, first(c, first(c, id)))) {
        type = resolve_facade_type(c, first(c, id), id);
    } else if (kind == LUDO_AST_MEMBER && kind_of(c, first(c, id)) == LUDO_AST_IDENT) {
        type = resolve_qualified(c, id, first(c, id), id, false);
    } else if (kind == LUDO_AST_BRACKET && kind_of(c, first(c, id)) == LUDO_AST_MEMBER &&
               kind_of(c, first(c, first(c, id))) == LUDO_AST_IDENT) {
        type = resolve_qualified(c, id, first(c, first(c, id)), first(c, id), true);
    } else if (kind == LUDO_AST_BRACKET) {
        type = resolve_applied(c, first(c, id), next(c, first(c, id)));
    } else if (kind == LUDO_AST_OPTIONAL_TYPE || kind == LUDO_AST_VIEW_TYPE) {
        ludo_type_id inner = resolve_type(c, first(c, id));
        type =
            soft(c, inner)
                ? inner
                : wrap(c, kind == LUDO_AST_VIEW_TYPE ? LUDO_TYPE_VIEW : LUDO_TYPE_OPTIONAL, inner);
    } else if (kind == LUDO_AST_MUTABLE_TYPE) {
        /* ch2 12.1: !T and T are the same type; the place records the mark, or
           the fn type whose parameter it is (ch2 7.1.1). */
        type = resolve_type(c, first(c, id));
    } else if (kind == LUDO_AST_FN_TYPE) {
        type = resolve_fn_type(c, id);
    } else if (kind == LUDO_AST_FALLIBLE_TYPE) {
        type = resolve_fallible(c, id);
    } else if (kind == LUDO_AST_IDENT) {
        type = resolve_head(c, id, id);
    } else if (kind == LUDO_AST_ERROR) {
        type = simple(LUDO_TYPE_INVALID);
    } else {
        type = pending(c); /* raw pointers are the unsafe surface's */
    }
    c->facts[id].type = type;
    return type;
}

/* ---- Generics ------------------------------------------------------------ */

static size_t generic_index(const checker *c, ludo_node_id generics, ludo_node_id param) {
    size_t index = 0;
    for (ludo_node_id it = first(c, generics); it != 0; it = next(c, it), index++) {
        if (it == param) {
            return index;
        }
    }
    return SIZE_MAX;
}

/* The kinds that are one type built from one other. */
static bool one_inner(ludo_type_kind kind) {
    return kind == LUDO_TYPE_VIEW || kind == LUDO_TYPE_OPTIONAL || kind == LUDO_TYPE_ARRAY ||
           kind == LUDO_TYPE_LIST || kind == LUDO_TYPE_HANDLE || kind == LUDO_TYPE_RANGE ||
           kind == LUDO_TYPE_REV_RANGE;
}

static ludo_type_id substitute(checker *c, ludo_type_id type, ludo_node_id generics,
                               const ludo_type_id *args) {
    const ludo_type *t = type_at(c, type);
    if (t->kind == LUDO_TYPE_PARAM) {
        size_t index = generic_index(c, generics, t->decl);
        return index == SIZE_MAX ? type : args[index];
    }
    if (one_inner(t->kind)) {
        ludo_type copy = *t;
        copy.inner = substitute(c, t->inner, generics, args);
        return intern(c, copy);
    }
    if (t->kind == LUDO_TYPE_FALLIBLE) {
        ludo_type_id error = t->error;
        ludo_type_id inner = substitute(c, t->inner, generics, args);
        return intern(c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE, .inner = inner, .error = error});
    }
    if (t->kind != LUDO_TYPE_FN && t->kind != LUDO_TYPE_GROUP) {
        return type;
    }
    ludo_type_id params[16];
    ludo_type_kind kind = t->kind;
    size_t count = t->param_count;
    uint32_t marks = t->marks;
    ludo_type_id inner = kind == LUDO_TYPE_FN ? substitute(c, t->inner, generics, args) : 0;
    for (size_t i = 0; i < count; i++) {
        params[i] = substitute(c, type_at(c, type)->params[i], generics, args);
    }
    return intern(
        c,
        (ludo_type){
            .kind = kind, .inner = inner, .params = params, .param_count = count, .marks = marks});
}

static bool mentions_param(const checker *c, ludo_type_id type) {
    const ludo_type *t = type_at(c, type);
    if (t->kind == LUDO_TYPE_PARAM) {
        return true;
    }
    if (one_inner(t->kind) || t->kind == LUDO_TYPE_FN || t->kind == LUDO_TYPE_FALLIBLE ||
        t->kind == LUDO_TYPE_GROUP) {
        if (t->inner != 0 && mentions_param(c, t->inner)) {
            return true;
        }
        for (size_t i = 0; i < t->param_count; i++) {
            if (mentions_param(c, t->params[i])) {
                return true;
            }
        }
    }
    return false;
}

/* Binds the generic's parameters from one argument. False on a mismatch. */
static bool unify(checker *c, ludo_type_id param, ludo_type_id arg, ludo_node_id generics,
                  ludo_type_id *bound) {
    const ludo_type *p = type_at(c, param);
    if (soft(c, arg)) {
        return true;
    }
    if (p->kind == LUDO_TYPE_PARAM) {
        size_t index = generic_index(c, generics, p->decl);
        if (index == SIZE_MAX) {
            return param == arg;
        }
        if (bound[index] == 0) {
            bound[index] = arg;
        }
        return bound[index] == arg;
    }
    const ludo_type *a = type_at(c, arg);
    if (p->kind == LUDO_TYPE_OPTIONAL && a->kind != LUDO_TYPE_OPTIONAL) {
        return unify(c, p->inner, arg, generics, bound); /* ch2 9.11 injection */
    }
    if (p->kind == LUDO_TYPE_VIEW && has_elements(c, arg)) {
        return unify(c, p->inner, a->inner, generics, bound); /* ch3 6.1 */
    }
    if (p->kind != a->kind) {
        return false;
    }
    if (one_inner(p->kind)) {
        return p->length == a->length && unify(c, p->inner, a->inner, generics, bound);
    }
    if (p->kind == LUDO_TYPE_FALLIBLE) {
        return p->error == a->error && unify(c, p->inner, a->inner, generics, bound);
    }
    if (p->kind == LUDO_TYPE_FN) {
        if (p->param_count != a->param_count || p->marks != a->marks) {
            return false;
        }
        for (size_t i = 0; i < p->param_count; i++) {
            if (!unify(c, type_at(c, param)->params[i], type_at(c, arg)->params[i], generics,
                       bound)) {
                return false;
            }
        }
        return unify(c, type_at(c, param)->inner, type_at(c, arg)->inner, generics, bound);
    }
    return param == arg;
}

/* The instantiation cache (ch2 5.1, 5.3), keyed by (decl, type arguments).
   Types are interned, so argument lists compare by id. */
static uint32_t instantiate(checker *c, ludo_node_id decl, const ludo_type_id *args, size_t count,
                            ludo_type_id signature) {
    for (size_t i = 0; i < c->instance_count; i++) {
        const ludo_instance *entry = &c->instances[i];
        if (entry->decl == decl && entry->arg_count == count &&
            memcmp(entry->args, args, count * sizeof *args) == 0) {
            return (uint32_t)(i + 1);
        }
    }
    ludo_type_id *stored = ludo_arena_alloc(c->arena, count * sizeof *stored);
    ludo_instance *grown =
        grow(c, c->instances, c->instance_count, &c->instance_capacity, sizeof *c->instances);
    if (stored == NULL || grown == NULL || c->instance_count >= UINT32_MAX - 1) {
        c->exhausted = true;
        return 0;
    }
    memcpy(stored, args, count * sizeof *stored);
    c->instances = grown;
    c->instances[c->instance_count++] = (ludo_instance){decl, stored, count, signature};
    return (uint32_t)c->instance_count;
}

/* ---- Expressions ---------------------------------------------------------- */

static bool is_numeric_literal(const checker *c, ludo_node_id id) {
    if (kind_of(c, id) == LUDO_AST_GROUP) {
        return is_numeric_literal(c, first(c, id));
    }
    if (kind_of(c, id) == LUDO_AST_UNARY && token_kind(c, id) == LUDO_TOK_MINUS) {
        return is_numeric_literal(c, first(c, id));
    }
    ludo_token_kind token = kind_of(c, id) == LUDO_AST_LITERAL ? token_kind(c, id) : LUDO_TOK_EOF;
    return token == LUDO_TOK_INT || token == LUDO_TOK_FLOAT;
}

static bool literal_value(const checker *c, ludo_node_id id, uint64_t *value) {
    size_t length = 0;
    const char *text = text_of(c, id, &length);
    return ludo_literal_integer(text, length, value);
}

static uint64_t integer_max(ludo_type_kind kind) {
    static const uint64_t max[] = {INT8_MAX,   INT16_MAX,  INT32_MAX,  INT64_MAX, UINT8_MAX,
                                   UINT16_MAX, UINT32_MAX, UINT64_MAX, UINT64_MAX};
    if (kind < LUDO_TYPE_I8 || kind > LUDO_TYPE_USIZE) {
        return 0;
    }
    return max[(size_t)kind - (size_t)LUDO_TYPE_I8];
}

/* ch1 3.2: a numeric literal's type comes from its context, and no context is
   a compile error naming the ambiguity, never a silent pick. */
static ludo_type_id check_literal(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_token_kind token = token_kind(c, id);
    if (token == LUDO_TOK_KW_TRUE || token == LUDO_TOK_KW_FALSE) {
        return simple(LUDO_TYPE_BOOL);
    }
    if (token == LUDO_TOK_STRING) {
        return simple(LUDO_TYPE_STRING);
    }
    if (expected != 0 && tkind(c, expected) == LUDO_TYPE_OPTIONAL) {
        expected = type_at(c, expected)->inner; /* ch2 9.11: injected after typing */
    }
    if (expected != 0 && soft(c, expected)) {
        return expected;
    }
    if (expected == 0 || !(is_numeric(c, expected))) {
        if (expected == 0) {
            report(c, id, "bootstrap:check-ambiguous-literal",
                   "nothing here fixes this literal's type; annotate it", id);
        } else {
            report(c, id, "bootstrap:check-mismatch", "a numeric literal cannot have this type",
                   id);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    if (token == LUDO_TOK_FLOAT && !is_float(c, expected)) {
        report(c, id, "bootstrap:check-mismatch", "a float literal where an integer is expected",
               id);
        return simple(LUDO_TYPE_INVALID);
    }
    uint64_t value = 0;
    if (token == LUDO_TOK_INT && is_integer(c, expected) &&
        (!literal_value(c, id, &value) || value > integer_max(tkind(c, expected)))) {
        report(c, id, "bootstrap:check-literal-range", "this literal does not fit its type", id);
        return simple(LUDO_TYPE_INVALID);
    }
    return expected;
}

/* A top-level declaration read as a value, wherever it is declared. id is the
   expression that names it. */
static ludo_type_id check_decl_value(checker *c, ludo_node_id id, ludo_node_id decl) {
    c->facts[id].ref = LUDO_REF_DECL;
    c->facts[id].target = decl;
    ludo_ast_kind kind = kind_of(c, decl);
    if (kind == LUDO_AST_FN && child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS) != 0) {
        /* ch2 5.8: a generic becomes a value only when instantiated. */
        report(c, id, "bootstrap:check-generic-value",
               "a generic function is a value only with its type arguments",
               first(c, child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS)));
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind == LUDO_AST_TYPE_DECL) {
        report(c, id, "bootstrap:check-not-a-value", "this names a type, not a value", id);
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind == LUDO_AST_PERSIST) {
        /* ch5 4.2.5: where one may be named, it is a local (check_persist). */
        if (!c->constant && c->top_level) {
            report(c, id, "bootstrap:check-persist-scope",
                   "top level runs in order, and this `persist` is declared below", id);
        } else if (!c->constant) {
            report(c, id, "bootstrap:check-persist-scope",
                   "a function names no `persist`: take it as a parameter", id);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind == LUDO_AST_CONST && demand(c, decl) == WORKING) {
        return simple(LUDO_TYPE_INVALID); /* a cycle, which check_cycles reports */
    }
    if (c->facts[decl].type == 0 || kind == LUDO_AST_EXTERN_FN ||
        (kind == LUDO_AST_CONST && c->facts[decl].state == LUDO_CHECK_PENDING)) {
        return pending(c); /* extern fn is a later band's */
    }
    return c->facts[decl].type;
}

static ludo_type_id check_ident(checker *c, ludo_node_id id, ludo_type_id expected) {
    local *entry = lookup_local(c, id);
    if (entry != NULL) {
        c->facts[id].ref = entry->persistent ? LUDO_REF_DECL : LUDO_REF_LOCAL;
        c->facts[id].target = entry->def;
        use_local(c, entry, id);
        return entry->type;
    }
    ludo_node_id decl = lookup_decl(c, id);
    if (decl != 0) {
        return check_decl_value(c, id, decl);
    }
    const ludo_binding *bound = lookup_binding(c, id);
    if (bound != NULL) {
        if (bound->module != 0) {
            report(c, id, "bootstrap:check-not-a-value", "this names a module, not a value", id);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    if (named(c, id, "none")) {
        /* ch2 9.2: the prelude's nullary constructor for ?T, typed by context. */
        if (expected != 0 && tkind(c, expected) == LUDO_TYPE_OPTIONAL) {
            c->facts[id].ref = LUDO_REF_VARIANT;
            c->facts[id].index = 0;
            return expected;
        }
        if (expected != 0 && soft(c, expected)) {
            return expected;
        }
        report(c, id, "bootstrap:check-ambiguous-none", "nothing here fixes which ?T this is", id);
        return simple(LUDO_TYPE_INVALID);
    }
    if (named(c, id, "heap")) {
        if (c->persist != 0) {
            c->facts[id].ref = LUDO_REF_HEAP;
            return pending(c); /* passed on: Allocator has no methods here yet */
        }
        report(c, id, "bootstrap:check-heap",
               "`heap` is named only in a `persist` initialiser: take an allocator as a parameter",
               id); /* ch3 9.12, ch5 4.5.8 */
        return simple(LUDO_TYPE_INVALID);
    }
    if (in_unread_prelude(c, id)) {
        return pending(c);
    }
    if (!report_joined_name(c, id)) {
        report(c, id, "bootstrap:check-unknown-name", "nothing in scope has this name", id);
    }
    return simple(LUDO_TYPE_INVALID);
}

/* ch2 16.1-16.2: arithmetic on the primitives, on distinct numeric as ch2 3.2
   permits, and on the blessed math types; no user type gets an operator. */
static ludo_type_id arithmetic(checker *c, ludo_node_id at_node, ludo_token_kind op,
                               ludo_type_id left, ludo_type_id right) {
    if (soft(c, left) || soft(c, right)) {
        return soft(c, left) ? left : right;
    }
    if (left == right && is_numeric(c, left)) {
        return left;
    }
    if (tkind(c, left) == LUDO_TYPE_IVEC2 && right == left &&
        (op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS)) {
        return pending(c); /* ch2 16.1; no line of the program computes on one */
    }
    if (tkind(c, left) == LUDO_TYPE_VEC2) {
        if ((op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS) && right == left) {
            return left;
        }
        if (op == LUDO_TOK_STAR && tkind(c, right) == LUDO_TYPE_F32) {
            return left;
        }
    }
    if (is_numeric_distinct(c, left)) {
        if ((op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS) && right == left) {
            return left;
        }
        if (op == LUDO_TOK_STAR && right == type_at(c, left)->inner) {
            return left;
        }
    }
    report_type(c, at_node, "bootstrap:check-operator",
                "this operator is not defined on these types", left);
    ludo_span second = {0};
    if (is_sign(c, at_node) && line_ends_after(c, first(c, at_node), &second)) {
        also_at(c, second, JOINED_NOTE);
    }
    return simple(LUDO_TYPE_INVALID);
}

static bool comparable(const checker *c, ludo_type_id type, bool ordering) {
    if (is_numeric(c, type) || tkind(c, type) == LUDO_TYPE_CHAR ||
        tkind(c, type) == LUDO_TYPE_DISTINCT || tkind(c, type) == LUDO_TYPE_HANDLE) {
        return true; /* ch2 3.1, ch3 10.3: opaque types keep equality and ordering */
    }
    return !ordering && tkind(c, type) == LUDO_TYPE_BOOL;
}

static ludo_node_id payload_variant(const checker *c, ludo_node_id decl) {
    ludo_node_id it = first(c, child_of_kind(c, decl, LUDO_AST_ENUM));
    while (it != 0 && first(c, it) == 0) {
        it = next(c, it);
    }
    return it;
}

/* ch2 16.2.1: an enum without a payload has == and !=, one with a payload has
   neither, and no enum has an order. A distinct type over an enum compares as
   the enum does. False where type is no enum, and nothing was decided. */
static bool check_enum_comparison(checker *c, ludo_node_id id, ludo_type_id type, bool ordering) {
    ludo_type_id base = type;
    while (tkind(c, base) == LUDO_TYPE_DISTINCT) {
        base = type_at(c, base)->inner;
    }
    bool facade = tkind(c, base) == LUDO_TYPE_FACADE &&
                  ludo_facade_types[type_at(c, base)->facade].variants[0] != NULL;
    if (tkind(c, base) != LUDO_TYPE_ENUM && !facade) {
        return false;
    }
    if (ordering) {
        report_type(c, id, "bootstrap:check-operator",
                    "an enum has no order: only `==` and `!=` compare one", type);
        return true;
    }
    ludo_node_id carrier = facade ? 0 : payload_variant(c, type_at(c, base)->decl);
    if (carrier != 0) {
        report_type(c, id, "bootstrap:check-operator",
                    "`==` and `!=` take an enum without a payload: read this one with `match`",
                    type);
        also(c, carrier, "this variant carries a payload"); /* ch7 6.3 */
    }
    return true;
}

/* Checks a binary operation's operands so that a literal on either side is
   typed by the other (ch1 3.2). The scalar side of vec2 * k is f32. */
static void operands(checker *c, ludo_node_id left, ludo_node_id right, ludo_type_id expected,
                     ludo_token_kind op, ludo_type_id *lt, ludo_type_id *rt) {
    if (is_numeric_literal(c, left) && !is_numeric_literal(c, right)) {
        *rt = check_expr(c, right, 0);
        *lt = check_expr(c, left, *rt);
        return;
    }
    *lt = check_expr(c, left, expected);
    ludo_type_id hint = *lt;
    if (op == LUDO_TOK_STAR && tkind(c, *lt) == LUDO_TYPE_VEC2) {
        hint = simple(LUDO_TYPE_F32);
    } else if (op == LUDO_TOK_STAR && is_numeric_distinct(c, *lt)) {
        hint = type_at(c, *lt)->inner;
    }
    *rt = check_expr(c, right, hint);
}

static ludo_type_id check_binary(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id left = first(c, id);
    ludo_node_id right = next(c, left);
    ludo_token_kind op = token_kind(c, id);
    ludo_type_id lt;
    ludo_type_id rt;
    if (op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS || op == LUDO_TOK_STAR ||
        op == LUDO_TOK_SLASH || op == LUDO_TOK_PERCENT) {
        operands(c, left, right, expected, op, &lt, &rt);
        if ((op == LUDO_TOK_SLASH || op == LUDO_TOK_PERCENT) && !soft(c, lt) &&
            !is_numeric(c, lt)) {
            report_type(c, id, "bootstrap:check-operator",
                        "this operator is not defined on these types", lt);
            return simple(LUDO_TYPE_INVALID);
        }
        return arithmetic(c, id, op, lt, rt);
    }
    if (op == LUDO_TOK_EQ_EQ || op == LUDO_TOK_BANG_EQ || op == LUDO_TOK_LT ||
        op == LUDO_TOK_LT_EQ || op == LUDO_TOK_GT || op == LUDO_TOK_GT_EQ) {
        operands(c, left, right, 0, op, &lt, &rt);
        if (soft(c, lt) || soft(c, rt)) {
            return simple(LUDO_TYPE_BOOL);
        }
        if (lt != rt) {
            report(c, id, "bootstrap:check-mismatch", "the two sides have different types", id);
            return simple(LUDO_TYPE_BOOL);
        }
        bool ordering = op != LUDO_TOK_EQ_EQ && op != LUDO_TOK_BANG_EQ;
        if (tkind(c, lt) == LUDO_TYPE_PARAM) {
            /* ch2 5.5: an interface provides functions, never an operator. */
            report_type(c, id, "bootstrap:check-operator",
                        "this operator is not defined on these types", lt);
        } else if (!check_enum_comparison(c, id, lt, ordering) && !comparable(c, lt, ordering)) {
            (void)pending(c); /* equality on aggregates is not this band's */
        }
        return simple(LUDO_TYPE_BOOL);
    }
    if (op == LUDO_TOK_KW_AND) {
        lt = check_expr(c, left, simple(LUDO_TYPE_BOOL));
        rt = check_expr(c, right, simple(LUDO_TYPE_BOOL));
        if (!assignable(c, lt, simple(LUDO_TYPE_BOOL)) ||
            !assignable(c, rt, simple(LUDO_TYPE_BOOL))) {
            report_type(c, id, "bootstrap:check-condition", "`and` takes bool operands",
                        assignable(c, lt, simple(LUDO_TYPE_BOOL)) ? rt : lt);
        }
        return simple(LUDO_TYPE_BOOL);
    }
    if (op == LUDO_TOK_KW_OR) {
        lt = check_expr(c, left, 0);
        if (soft(c, lt)) {
            return lt;
        }
        if (tkind(c, lt) == LUDO_TYPE_FALLIBLE) {
            /* ch2 10.13: each word handles one thing. */
            report_type(c, left, "bootstrap:check-or-on-fallible",
                        "`or` handles absence; a fallible value is handled with `rescue`", lt);
            return simple(LUDO_TYPE_INVALID);
        }
        if (tkind(c, lt) == LUDO_TYPE_OPTIONAL) {
            /* ch2 9.8: a or b with a: ?T and b: T yields T. */
            ludo_type_id inner = type_at(c, lt)->inner;
            rt = check_expr(c, right, inner);
            if (!assignable(c, rt, inner)) {
                report(c, right, "bootstrap:check-mismatch",
                       "the fallback of `or` must have the optional's inner type", right);
            }
            return inner;
        }
        rt = check_expr(c, right, simple(LUDO_TYPE_BOOL));
        if (tkind(c, lt) != LUDO_TYPE_BOOL || !assignable(c, rt, simple(LUDO_TYPE_BOOL))) {
            report_type(c, id, "bootstrap:check-condition", "`or` takes bool or ?T operands",
                        tkind(c, lt) == LUDO_TYPE_BOOL ? rt : lt);
        }
        return simple(LUDO_TYPE_BOOL);
    }
    if (op == LUDO_TOK_AMP || op == LUDO_TOK_PIPE || op == LUDO_TOK_TILDE || op == LUDO_TOK_SHL ||
        op == LUDO_TOK_SHR) {
        operands(c, left, right, expected, op, &lt, &rt);
        if (soft(c, lt) || soft(c, rt)) {
            return soft(c, lt) ? lt : rt;
        }
        if (lt != rt || !is_integer(c, lt)) {
            report_type(c, id, "bootstrap:check-operator",
                        "bitwise operators take matching integers", is_integer(c, lt) ? rt : lt);
            return simple(LUDO_TYPE_INVALID);
        }
        return lt;
    }
    /* ch1 7.7.2: the range is an ordinary value, and what it yields is its
       bounds' integer type (ch3 12.3). */
    bool wanted = expected != 0 && (tkind(c, expected) == LUDO_TYPE_RANGE ||
                                    tkind(c, expected) == LUDO_TYPE_REV_RANGE);
    operands(c, left, right, wanted ? type_at(c, expected)->inner : 0, op, &lt, &rt);
    if (soft(c, lt) || soft(c, rt)) {
        return soft(c, lt) ? lt : rt;
    }
    if (lt != rt || !is_integer(c, lt)) {
        report_type(c, id, "bootstrap:check-operator", "a range takes two integers of one type",
                    is_integer(c, lt) ? rt : lt);
        return simple(LUDO_TYPE_INVALID);
    }
    return wrap(c, op == LUDO_TOK_RANGE ? LUDO_TYPE_RANGE : LUDO_TYPE_REV_RANGE, lt);
}

static ludo_node_id find_field(const checker *c, ludo_node_id decl, ludo_node_id name,
                               uint32_t *index) {
    ludo_node_id body = child_of_kind(c, decl, LUDO_AST_STRUCT);
    uint32_t i = 0;
    for (ludo_node_id it = first(c, body); it != 0; it = next(c, it), i++) {
        if (same_name(c, it, name)) {
            *index = i;
            return it;
        }
    }
    return 0;
}

static ludo_node_id find_variant(const checker *c, ludo_node_id decl, ludo_node_id name,
                                 uint32_t *index) {
    ludo_node_id body = child_of_kind(c, decl, LUDO_AST_ENUM);
    uint32_t i = 0;
    for (ludo_node_id it = first(c, body); it != 0; it = next(c, it), i++) {
        if (same_name(c, it, name)) {
            *index = i;
            return it;
        }
    }
    return 0;
}

/* Whether select_member has a value for this name that is not a function. */
static bool has_plain_field(checker *c, ludo_node_id name, ludo_type_id receiver) {
    const ludo_type *t = type_at(c, receiver);
    uint32_t index = 0;
    ludo_type_id type = 0;
    if (t->kind == LUDO_TYPE_STRUCT) {
        ludo_node_id field = find_field(c, t->decl, name, &index);
        return field != 0 && !soft(c, c->facts[field].type) &&
               tkind(c, c->facts[field].type) != LUDO_TYPE_FN;
    }
    if (t->kind == LUDO_TYPE_FACADE) {
        return find_facade_field(c, t->facade, name, &index, &type);
    }
    if (t->kind == LUDO_TYPE_VEC2 || t->kind == LUDO_TYPE_IVEC2) {
        return named(c, name, "x") || named(c, name, "y");
    }
    return (has_elements(c, receiver) || t->kind == LUDO_TYPE_TEXTBUF) && named(c, name, "len");
}

/* A field or component of a value of type receiver, named by the member
   node's token. */
static ludo_type_id select_member(checker *c, ludo_node_id id, ludo_type_id receiver) {
    ludo_type_kind kind = tkind(c, receiver);
    if (soft(c, receiver)) {
        return receiver;
    }
    if (kind == LUDO_TYPE_STRUCT) {
        uint32_t index = 0;
        ludo_node_id field = find_field(c, type_at(c, receiver)->decl, id, &index);
        if (field == 0) {
            /* ch2 1.5: no promotion. A UFCS callee never reaches here. */
            report(c, id, "bootstrap:check-unknown-field", "the type declares no such field", id);
            return simple(LUDO_TYPE_INVALID);
        }
        c->facts[id].ref = LUDO_REF_FIELD;
        c->facts[id].target = field;
        c->facts[id].index = index;
        return c->facts[field].type;
    }
    if (kind == LUDO_TYPE_FACADE && ludo_facade_types[type_at(c, receiver)->facade].required != 0) {
        uint32_t index = 0;
        ludo_type_id type = 0;
        if (find_facade_field(c, type_at(c, receiver)->facade, id, &index, &type)) {
            c->facts[id].ref = LUDO_REF_FIELD;
            c->facts[id].index = index;
            return type;
        }
        if (ludo_facade_types[type_at(c, receiver)->facade].open) {
            return pending(c);
        }
        report(c, id, "bootstrap:check-unknown-field", "the type declares no such field", id);
        return simple(LUDO_TYPE_INVALID);
    }
    if ((has_elements(c, receiver) || kind == LUDO_TYPE_TEXTBUF) && named(c, id, "len")) {
        c->facts[id].ref = LUDO_REF_LEN; /* ch3 6.10 */
        return simple(LUDO_TYPE_USIZE);
    }
    if ((kind == LUDO_TYPE_VEC2 || kind == LUDO_TYPE_IVEC2) &&
        (named(c, id, "x") || named(c, id, "y"))) {
        c->facts[id].ref = LUDO_REF_COMPONENT;
        c->facts[id].index = named(c, id, "x") ? 0u : 1u;
        return simple(kind == LUDO_TYPE_VEC2 ? LUDO_TYPE_F32 : LUDO_TYPE_I32);
    }
    if (kind == LUDO_TYPE_OPTIONAL) {
        /* ch2 9.10: ?T is never used where T is required. */
        report(c, id, "bootstrap:check-optional-as-value",
               "this is ?T: handle the absence with `?.`, `or` or a bind", id);
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind == LUDO_TYPE_PARAM) {
        /* ch2 5.5: an interface provides functions, never a field. */
        report(c, id, "bootstrap:check-unknown-field", "the type declares no such field", id);
        return simple(LUDO_TYPE_INVALID);
    }
    return pending(c); /* a buffer's bytes, a facade's own members */
}

/* The module binding an expression names, unless a nearer name shadows it. */
static const ludo_binding *module_receiver(checker *c, ludo_node_id receiver) {
    return kind_of(c, receiver) == LUDO_AST_IDENT && lookup_local(c, receiver) == NULL &&
                   lookup_decl(c, receiver) == 0
               ? lookup_binding(c, receiver)
               : NULL;
}

/* The receiver is a type name: Shape.point, or Shape.circle as a callee, and
   either through a module: shapes.Shape.point. */
static ludo_node_id type_receiver(checker *c, ludo_node_id receiver) {
    ludo_node_id decl = 0;
    if (kind_of(c, receiver) == LUDO_AST_MEMBER) {
        const ludo_binding *bound = module_receiver(c, first(c, receiver));
        decl = bound != NULL ? find_qualified(c, first(c, receiver), receiver) : 0;
        if (kind_of(c, decl) == LUDO_AST_TYPE_DECL) {
            c->facts[first(c, receiver)].ref = LUDO_REF_MODULE;
            c->facts[first(c, receiver)].target = bound->module;
        }
    } else if (kind_of(c, receiver) == LUDO_AST_IDENT && lookup_local(c, receiver) == NULL) {
        decl = lookup_decl(c, receiver);
    }
    return kind_of(c, decl) == LUDO_AST_TYPE_DECL ? decl : 0;
}

/* ch2 4.6.1: a variant is constructed qualified by its type. */
static ludo_type_id check_variant_ref(checker *c, ludo_node_id id, ludo_node_id decl, bool called) {
    ludo_type_id type = c->facts[decl].type;
    if (soft(c, type) || tkind(c, type) != LUDO_TYPE_ENUM) {
        return pending(c); /* an associated function: not in the program */
    }
    uint32_t index = 0;
    ludo_node_id variant = find_variant(c, decl, id, &index);
    if (variant == 0) {
        report(c, id, "bootstrap:check-unknown-variant", "the type declares no such variant", id);
        return simple(LUDO_TYPE_INVALID);
    }
    c->facts[id].ref = LUDO_REF_VARIANT;
    c->facts[id].target = variant;
    c->facts[id].index = index;
    if (!called && first(c, variant) != 0) {
        report(c, id, "bootstrap:check-arity", "this variant carries a payload", id);
        return simple(LUDO_TYPE_INVALID);
    }
    return type;
}

/* The callee or value `$.a` or `$.a.b...` starts at the root. */
static bool rooted(const checker *c, ludo_node_id id) {
    while (kind_of(c, id) == LUDO_AST_MEMBER) {
        id = first(c, id);
    }
    return is_root(c, id);
}

/* `$.graphics.Style.crisp`, `$.graphics.canvas_size` and `.x` of either. */
static ludo_type_id check_facade_value(checker *c, ludo_node_id id) {
    ludo_node_id name = first(c, id);
    ludo_node_id module = first(c, name);
    if (is_root(c, module)) { /* `name` is the module, `id` its member */
        for (uint32_t i = 0; i < ludo_facade_value_count; i++) {
            if (named(c, name, ludo_facade_values[i].module) &&
                named(c, id, ludo_facade_values[i].name)) {
                c->facts[id].ref = LUDO_REF_FACADE_VALUE;
                c->facts[id].index = i;
                return signature_type_of(c, ludo_facade_values[i].type);
            }
        }
        return pending(c);
    }
    if (kind_of(c, name) != LUDO_AST_MEMBER) {
        return pending(c);
    }
    ludo_type_id type = is_root(c, first(c, module)) ? find_facade_type(c, NULL, module, name) : 0;
    if (type == 0 || ludo_facade_types[type_at(c, type)->facade].variants == NULL) {
        type = check_expr(c, name, 0);
        return soft(c, type) ? type : select_member(c, id, type);
    }
    const char *const *variants = ludo_facade_types[type_at(c, type)->facade].variants;
    for (uint32_t i = 0; variants[i] != NULL; i++) {
        if (named(c, id, variants[i])) {
            c->facts[id].ref = LUDO_REF_FACADE_VARIANT;
            c->facts[id].index = i;
            return type;
        }
    }
    report(c, id, "bootstrap:check-unknown-variant", "the type declares no such variant", id);
    return simple(LUDO_TYPE_INVALID);
}

static ludo_type_id check_member(checker *c, ludo_node_id id) {
    ludo_node_id receiver = first(c, id);
    if (rooted(c, receiver)) {
        return check_facade_value(c, id);
    }
    ludo_node_id decl = type_receiver(c, receiver);
    if (decl != 0) {
        c->facts[receiver].ref = LUDO_REF_DECL;
        c->facts[receiver].target = decl;
        return check_variant_ref(c, id, decl, false);
    }
    const ludo_binding *bound = module_receiver(c, receiver);
    if (bound != NULL) {
        decl = qualified(c, bound, receiver, id);
        return decl != 0 ? check_decl_value(c, id, decl) : simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id type = check_expr(c, receiver, 0);
    if (c->chain[receiver] && !soft(c, type)) {
        /* Inside a ?. chain the link applies to the present value and the
           whole chain stays optional (ch2 9.8). */
        ludo_type_id link = select_member(c, id, type_at(c, type)->inner);
        c->chain[id] = true;
        return soft(c, link) ? link : wrap(c, LUDO_TYPE_OPTIONAL, link);
    }
    return select_member(c, id, type);
}

static ludo_type_id check_optional_member(checker *c, ludo_node_id id) {
    ludo_node_id receiver = first(c, id);
    ludo_type_id type = check_expr(c, receiver, 0);
    if (soft(c, type)) {
        return type;
    }
    if (tkind(c, type) != LUDO_TYPE_OPTIONAL) {
        report(c, id, "bootstrap:check-mismatch", "`?.` needs a ?T on its left", id);
        return simple(LUDO_TYPE_INVALID);
    }
    c->chain[id] = true;
    ludo_type_id link = select_member(c, id, type_at(c, type)->inner);
    return soft(c, link) ? link : wrap(c, LUDO_TYPE_OPTIONAL, link);
}

/* The root binding of a place: ident, through member, index and group. */
static ludo_node_id place_root(const checker *c, ludo_node_id id, bool *marked) {
    for (;;) {
        ludo_ast_kind kind = kind_of(c, id);
        if (kind == LUDO_AST_MARK) {
            *marked = true;
        } else if (kind == LUDO_AST_IDENT) {
            return id;
        } else if (kind != LUDO_AST_MEMBER && kind != LUDO_AST_BRACKET && kind != LUDO_AST_GROUP &&
                   kind != LUDO_AST_DEREF) {
            return 0;
        }
        id = first(c, id);
    }
}

/* ch5 2.6 */
static void report_constant(checker *c, ludo_node_id at_node, ludo_node_id name) {
    report(c, at_node, "bootstrap:check-immutable",
           "a top-level binding is a constant in the frame: keep what changes in a `persist`",
           name);
}

/* A const, of this module or of another, and no local that hides it. */
static bool names_const(checker *c, ludo_node_id id) {
    if (kind_of(c, id) == LUDO_AST_MEMBER) {
        const ludo_binding *bound = module_receiver(c, first(c, id));
        return bound != NULL && kind_of(c, lookup_in(c, bound->module, id)) == LUDO_AST_CONST;
    }
    return kind_of(c, id) == LUDO_AST_IDENT && lookup_local(c, id) == NULL &&
           kind_of(c, lookup_decl(c, id)) == LUDO_AST_CONST;
}

/* A mark (ch1 7.10) rides a root binding declared with ! (ch2 12.2). */
static ludo_type_id check_mark(checker *c, ludo_node_id id) {
    ludo_node_id operand = first(c, id);
    ludo_ast_kind kind = kind_of(c, operand);
    if (kind == LUDO_AST_MEMBER || kind == LUDO_AST_OPTIONAL_MEMBER || kind == LUDO_AST_BRACKET ||
        kind == LUDO_AST_DEREF) {
        /* ch1 7.10, 7.10a: the mark rides the root, before any other suffix. */
        bool marked = false;
        report(c, id, "bootstrap:check-misplaced-mark",
               "the mutation mark belongs on the root, before any other suffix",
               place_root(c, operand, &marked));
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id type = check_expr(c, operand, 0);
    if (soft(c, type)) {
        return type;
    }
    local *entry = kind_of(c, operand) == LUDO_AST_IDENT ? lookup_local(c, operand) : NULL;
    if (entry == NULL && names_const(c, operand)) {
        report(c, id, "bootstrap:check-immutable",
               "the mark needs a binding or parameter declared with !", operand);
        return simple(LUDO_TYPE_INVALID);
    }
    if (entry == NULL) {
        return pending(c); /* a mark on a call, say: no rule covers it */
    }
    if (entry->constant) {
        report_constant(c, id, operand);
    } else if (!entry->mutable_place) {
        report(c, id, "bootstrap:check-immutable",
               "the mark needs a binding or parameter declared with !", operand);
    }
    kill(c, entry->def, operand, DEAD_MARKED); /* ch3 7.1 */
    return type;
}

/* ch3 12.2: a loop is iterating this container. */
static void check_lent(checker *c, ludo_node_id at_node, const local *entry) {
    if (entry != NULL && contains(c->lent, c->lent_count, entry->def)) {
        report(c, at_node, "bootstrap:check-structural-iteration",
               "a loop is iterating this container, so its structure cannot change here",
               entry->def);
    }
}

/* What a rescue yields when the operand fails; not a value when it leaves. */
static bool yields(const checker *c, ludo_node_id tail) {
    ludo_ast_kind kind = kind_of(c, tail);
    return kind != LUDO_AST_RETURN && kind != LUDO_AST_BREAK && kind != LUDO_AST_CONTINUE &&
           kind != LUDO_AST_HANDLER;
}

/* `some(x)`: x, wrapped (ch2 9.2, 9.11). */
static bool is_some(const checker *c, ludo_node_id id) {
    ludo_node_id callee = first(c, id);
    return kind_of(c, id) == LUDO_AST_CALL && c->facts[callee].ref == LUDO_REF_VARIANT &&
           kind_of(c, callee) == LUDO_AST_IDENT;
}

/* The local at the root of a value read out of a place, moved. */
static void move_out(checker *c, ludo_node_id at_node, ludo_node_id root, bool through_view,
                     bool leaves) {
    local *entry = lookup_local(c, root);
    if (entry == NULL) {
        return;
    }
    if (entry->persistent && !through_view) {
        report(c, at_node, "bootstrap:check-move-out",
               "a container cannot move out of a `persist`, which every frame reads", entry->def);
        return;
    }
    /* ch3 3.1.1: a call that returns a view reads its first argument where it is. */
    bool lender = entry->def == c->receiver && carries_view(c, c->result);
    if (through_view || entry->constant || lender || (entry->parameter && entry->mutable_place)) {
        report(c, at_node, "bootstrap:check-move-out",
               "a container cannot move out of a place this function only borrows", entry->def);
        return;
    }
    if (!leaves) {
        check_lent(c, at_node, entry);
    }
    record(c, EVENT_MOVE, entry->def, root);
    if (entry->dead == ALIVE) {
        entry->dead = DEAD_MOVED;
        entry->killer = root;
        entry->dead_at = c->event_count;
        kill(c, entry->def, root, DEAD_MOVED);
    }
}

/* Every place a value may be read out of: through the suffixes, and through
   each form that hands its operand on (`some`, `or`, `rescue`). */
static void move_places(checker *c, ludo_node_id at_node, ludo_node_id id, bool through_view,
                        bool leaves) {
    for (;;) {
        ludo_ast_kind kind = kind_of(c, id);
        through_view = through_view || carries_view(c, c->facts[id].type);
        if (kind == LUDO_AST_IDENT) {
            move_out(c, at_node, id, through_view, leaves);
            return;
        }
        ludo_node_id operand = first(c, id);
        if (kind == LUDO_AST_RESCUE ||
            (kind == LUDO_AST_BINARY && token_kind(c, id) == LUDO_TOK_KW_OR)) {
            ludo_node_id other = next(c, operand);
            if (kind == LUDO_AST_BINARY || yields(c, other)) {
                move_places(c, at_node == id ? other : at_node, other, through_view, leaves);
            }
            at_node = at_node == id ? operand : at_node;
            id = operand;
        } else if (is_some(c, id)) {
            at_node = at_node == id ? next(c, operand) : at_node;
            id = next(c, operand);
        } else if (kind == LUDO_AST_MARK || kind == LUDO_AST_MEMBER || kind == LUDO_AST_BRACKET ||
                   kind == LUDO_AST_OPTIONAL_MEMBER || kind == LUDO_AST_GROUP) {
            id = operand;
        } else {
            return;
        }
    }
}

/* ch3 3.1.1: a container-holding value read out of a place moves, and the
   place's root goes with it. leaves: the value leaves the function here, so a
   loop that iterates the container does not go on. */
static void consume(checker *c, ludo_node_id id, ludo_type_id want, bool leaves) {
    if (move_only(c, c->facts[id].type) && !(want != 0 && carries_view(c, want))) {
        move_places(c, id, id, false, leaves);
    }
}

/* A call's arguments. ch2 13.1: `a.f(b)` passes a first, and a is no sibling of
   b in the tree. */
typedef struct arguments {
    ludo_node_id receiver; /* already checked, or 0 */
    ludo_node_id rest;
    size_t start; /* the event count before the receiver was */
} arguments;

static ludo_node_id first_argument(arguments args) {
    return args.receiver != 0 ? args.receiver : args.rest;
}

static ludo_node_id next_argument(const checker *c, arguments args, ludo_node_id it) {
    return it == args.receiver ? args.rest : next(c, it);
}

/* The arguments of a checked call. */
static arguments call_arguments(const checker *c, ludo_node_id call) {
    ludo_node_id callee = first(c, call);
    bool ufcs = c->facts[call].ref == LUDO_REF_UFCS;
    return (arguments){.receiver = ufcs ? first(c, callee) : 0, .rest = next(c, callee)};
}

/* ch3 7.4.1-7.4.3: what a checked expression's view derives from. */
static origins derive(checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    ludo_node_id child = first(c, id);
    if (tkind(c, c->facts[id].type) == LUDO_TYPE_STRING) {
        return (origins){0}; /* the blob, whatever holds it (ch2 17.1, ch3 6.7) */
    }
    if (kind == LUDO_AST_IDENT) {
        const local *entry = lookup_local(c, id);
        if (entry == NULL) {
            return (origins){0}; /* a constant: the blob (ch3 6.7) */
        }
        if (carries_view(c, entry->type) && !entry->parameter) {
            return (origins){entry->origins, entry->origin_count, false};
        }
        /* A view parameter stands for the container its caller named. */
        return unite(c, (origins){entry->origins, entry->origin_count, false},
                     (origins){&entry->def, 1, false});
    }
    if (kind == LUDO_AST_GROUP || kind == LUDO_AST_MARK || kind == LUDO_AST_BRACKET ||
        kind == LUDO_AST_OPTIONAL_MEMBER ||
        (kind == LUDO_AST_MEMBER && c->facts[id].ref != LUDO_REF_VARIANT)) {
        return derive(c, child);
    }
    if (kind == LUDO_AST_BINARY || kind == LUDO_AST_RESCUE) {
        origins left = derive(c, child);
        return unite(c, left, derive(c, next(c, child)));
    }
    if (kind == LUDO_AST_AGGREGATE && carries_view(c, c->facts[id].type)) {
        /* ch3 6.3.2: a text descriptor is as its text is. */
        for (ludo_node_id it = child; it != 0; it = next(c, it)) {
            if (kind_of(c, it) == LUDO_AST_NAMED_ITEM && carries_view(c, c->facts[it].type)) {
                return derive(c, first(c, it));
            }
        }
        return (origins){0};
    }
    if (kind == LUDO_AST_AGGREGATE) {
        return (origins){.temporary = true};
    }
    if (kind != LUDO_AST_CALL) {
        return (origins){0};
    }
    if (is_some(c, id)) {
        return derive(c, next(c, child));
    }
    arguments args = call_arguments(c, id);
    ludo_node_id receiver = first_argument(args);
    if (c->facts[child].ref == LUDO_REF_LIST_FROM ||
        (move_only(c, c->facts[id].type) &&
         is_facade(c, c->facts[receiver].type, LUDO_FACADE_SCRATCH))) {
        return derive(c, receiver); /* ch3 7.5, 9.7.1 */
    }
    if (!carries_view(c, c->facts[id].type)) {
        return (origins){.temporary = !soft(c, c->facts[id].type)};
    }
    /* ch3 6.5: a returned view derives from the receiver, the first argument.
       A generic may return a view it knows only as a T, so any argument may
       be where it came from. */
    origins from = {0};
    for (ludo_node_id it = receiver; it != 0; it = next_argument(c, args, it)) {
        from = unite(c, from, derive(c, it));
        if (c->facts[id].instance == 0) {
            break;
        }
    }
    return from;
}

/* ch3 7.5, 9.7.1: the arenas a container allocates from, of what it derives
   from. Only an arena is an origin a container keeps. */
static origins arenas(checker *c, origins from) {
    origins kept = {0};
    for (size_t i = 0; i < from.count; i++) {
        for (size_t k = 0; k < c->local_count; k++) {
            if (c->locals[k].def == from.ids[i] &&
                is_facade(c, c->locals[k].type, LUDO_FACADE_SCRATCH)) {
                kept = unite(c, kept, (origins){from.ids + i, 1, false});
            }
        }
    }
    return kept;
}

/* ch3 9.7.1: the value moves to where the frame's end cannot follow it. */
static void check_scratch_escape(checker *c, ludo_node_id value, ludo_type_id want) {
    if (move_only(c, c->facts[value].type) && !carries_view(c, want) &&
        arenas(c, derive(c, value)).count != 0) {
        while (is_some(c, value)) {
            value = next(c, first(c, value));
        }
        report(c, value, "bootstrap:check-scratch-escape",
               "a container allocated from `Scratch` ends with the call, so nothing else keeps it",
               value);
    }
}

/* ch3 6.8: a view is writable when the operand it derives from is marked. */
static bool writable(const checker *c, ludo_node_id id) {
    while (id != 0) {
        ludo_ast_kind kind = kind_of(c, id);
        if (kind == LUDO_AST_MARK) {
            return true;
        }
        if (kind == LUDO_AST_CALL) {
            id = first_argument(call_arguments(c, id));
        } else if (kind == LUDO_AST_MEMBER || kind == LUDO_AST_BRACKET || kind == LUDO_AST_GROUP) {
            id = first(c, id);
        } else {
            return false;
        }
    }
    return false;
}

/* One argument against its parameter. view_source: the call returns a view
   derived from this argument, which is therefore read and not moved. */
static void pass_argument(checker *c, ludo_node_id arg, ludo_type_id want, bool marked_param,
                          bool view_source) {
    if (marked_param) {
        /* ch1 7.10: a ! parameter is passed a marked place. */
        bool marked = false;
        ludo_node_id root = place_root(c, arg, &marked);
        bool given = tkind(c, want) == LUDO_TYPE_VIEW ? writable(c, arg) : root != 0 && marked;
        if (!given) {
            report(c, arg, "bootstrap:check-unmarked-mutation",
                   "a ! parameter takes a marked place: write the mark after the root", arg);
        }
        if (move_only(c, want)) {
            const local *entry = root != 0 ? lookup_local(c, root) : NULL;
            check_lent(c, arg, entry);
            if (entry != NULL) {
                record(c, EVENT_LEND, entry->def, root); /* ch3 7.3.1 */
            }
        }
    } else if (!view_source) {
        check_scratch_escape(c, arg, want);
        consume(c, arg, want, false);
    }
}

static bool marked_parameter(const checker *c, ludo_node_id param) {
    return kind_of(c, first(c, param)) == LUDO_AST_MUTABLE_TYPE;
}

/* ch3 7.3.1: value reads or writes a place under one of from, and events
   [begin, end) hand a container there on whole. True once reported. lends,
   moves: which ways of handing it on count. */
static bool check_handed(checker *c, ludo_node_id value, origins from, size_t begin, size_t end,
                         bool lends, bool moves) {
    for (size_t e = begin; e < end; e++) {
        const event it = c->events[e];
        if (((it.kind == EVENT_MOVE && moves) || (it.kind == EVENT_LEND && lends)) &&
            contains(from.ids, from.count, it.def)) {
            report(c, value, "bootstrap:check-dead-view",
                   "the same expression hands this container on whole, so nothing else in it reads "
                   "or writes the container",
                   it.node);
            also(c, it.node, "it is handed on here");
            return true;
        }
    }
    return false;
}

/* The view a checked expression made, read after what the expression around it
   evaluated since the event count `since`. */
static void check_view_kept(checker *c, ludo_node_id value, size_t since) {
    if (carries_view(c, c->facts[value].type)) {
        (void)check_handed(c, value, derive(c, value), since, c->event_count, true, true);
    }
}

/* What a call did with one argument, as event counts: evaluating it is
   [start, handed), and giving it to the callee is [handed, the next start). */
typedef struct handover {
    size_t start;
    size_t handed;
    bool view;   /* the callee reads or writes a place through it */
    bool marked; /* it is a `!` argument */
    bool whole;  /* and that place is a container itself */
} handover;

/* What the argument at it was passed as. */
static handover pass_to(checker *c, ludo_node_id it, ludo_type_id want, bool marked,
                        bool view_source, size_t start) {
    handover made = {.start = start,
                     .handed = c->event_count,
                     .view = carries_view(c, want) || carries_view(c, c->facts[it].type) ||
                             (view_source && move_only(c, want)),
                     .marked = marked,
                     .whole = marked && move_only(c, want)};
    pass_argument(c, it, want, marked, view_source);
    return made;
}

/* The callee runs after every argument, whichever is written first. So a bound
   view beside a mark on its origin is dead (ch3 7.3), and so is an unbound one,
   or a place lent, beside its container handed on whole (ch3 7.3.1). list ends
   with one more entry, for the end of the last argument. */
static void views_at_call(checker *c, arguments args, const handover *list) {
    size_t count = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it)) {
        count++;
    }
    size_t i = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        if (!list[i].view && !list[i].marked) {
            continue;
        }
        size_t before = c->diagnostic_count;
        if (list[i].view) {
            replay(c, list[i].start, list[i + 1].start, c->local_count);
        }
        bool marked = false;
        ludo_node_id root = list[i].view ? 0 : place_root(c, it, &marked);
        const local *entry = root != 0 ? lookup_local(c, root) : NULL;
        origins from = list[i].view    ? derive(c, it)
                       : entry != NULL ? (origins){&entry->def, 1, false}
                                       : (origins){0};
        for (size_t j = 0; j < count && c->diagnostic_count == before; j++) {
            /* An argument after a move reads what moved, which is reported. */
            if (j != i &&
                !check_handed(c, it, from, list[j].handed, list[j + 1].start, true, j > i) &&
                j > i) {
                (void)check_handed(c, it, from, list[j].start, list[j].handed, !list[i].whole,
                                   true);
            }
        }
        if (c->diagnostic_count != before) {
            return;
        }
    }
}

/* Only a parameter default (ch1 5.9) lets a call pass fewer arguments, and
   passing one is not built yet. */
static ludo_type_id missing_arguments(checker *c, ludo_node_id call, size_t count,
                                      ludo_node_id params_node) {
    ludo_node_id param = first(c, params_node);
    for (size_t i = 0; param != 0 && i < count; i++) {
        param = next(c, param);
    }
    for (; param != 0; param = next(c, param)) {
        if (next(c, first(c, param)) == 0) {
            break;
        }
    }
    if (params_node != 0 && param == 0) {
        return pending(c); /* every missing one has a default */
    }
    report(c, call, "bootstrap:check-arity", "this call passes too few arguments", call);
    return simple(LUDO_TYPE_INVALID);
}

/* What a call is checked against. A declared function and an interface member
   have params; a facade's row says the rest itself. */
typedef struct callable {
    const ludo_type *fn;
    ludo_node_id params;
    size_t optional; /* how many of the last parameters have a default */
} callable;

/* The type of one argument, given what it is wanted as. */
static ludo_type_id check_argument(checker *c, arguments args, ludo_node_id it, ludo_type_id want) {
    return it == args.receiver ? c->facts[it].type : check_expr(c, it, want);
}

/* A `!` argument is the caller's place itself, which nothing converts: only a
   container lent as a view has another type than its parameter (ch3 6.1). */
static bool same_place(const checker *c, ludo_type_id got, ludo_type_id want) {
    return got == want || tkind(c, want) == LUDO_TYPE_VIEW || soft(c, got) || soft(c, want);
}

static ludo_type_id check_args(checker *c, ludo_node_id call, arguments args, callable to) {
    const ludo_type *fn = to.fn;
    handover list[17] = {{0}};
    size_t count = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it)) {
        count++;
    }
    if (count + to.optional < fn->param_count) {
        return missing_arguments(c, call, count, to.params);
    }
    if (count > fn->param_count) {
        report(c, call, "bootstrap:check-arity", "this call passes too many arguments", call);
        return simple(LUDO_TYPE_INVALID);
    }
    size_t i = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        ludo_type_id want = fn->params[i];
        size_t start = it == args.receiver ? args.start : c->event_count;
        bool marked = (fn->marks >> i & 1u) != 0; /* ch2 7.1.1 */
        ludo_type_id got = check_argument(c, args, it, want);
        if (!widens(c, got, want) &&
            (!assignable(c, got, want) || (marked && !same_place(c, got, want)))) {
            report(c, it, "bootstrap:check-mismatch", "this argument has the wrong type", it);
        }
        list[i] = pass_to(c, it, want, marked, i == 0 && carries_view(c, fn->inner), start);
    }
    list[i].start = c->event_count;
    views_at_call(c, args, list);
    return fn->inner;
}

/* ---- Constraints and satisfaction (ch2 5.4, 5.5, 6.7) --------------------- */

enum { MAX_CONSTRAINT_ARGS = 16 };

/* A constraint is an interface applied to written arguments (ch2 6.7.3.1).
   Returns the interface's declaration, or 0 when it is a later band's or was
   reported; the arguments' types are left on their nodes' facts. One that named
   its interface keeps it as its target either way, so that a member's name is
   still known, and its own type is soft unless constraint_args may read it. */
static ludo_node_id resolve_constraint(checker *c, ludo_node_id id) {
    ludo_node_id head = first(c, id);
    ludo_node_id args = child_of_kind(c, id, LUDO_AST_GENERIC_ARGS);
    ludo_node_id name = head != 0 && next(c, head) != args ? next(c, head) : 0;
    if (kind_of(c, id) != LUDO_AST_NAMED_TYPE || kind_of(c, head) != LUDO_AST_IDENT ||
        (name != 0 && next(c, name) != args)) {
        (void)pending(c); /* an interface under `$.`: not in the program */
        return 0;
    }
    ludo_node_id decl;
    const ludo_binding *bound = name != 0 ? lookup_binding(c, head) : NULL;
    if (bound != NULL) {
        decl = qualified(c, bound, head, name);
        if (decl == 0) {
            return 0;
        }
        head = name;
    } else {
        decl = name == 0 ? lookup_decl(c, head) : 0;
    }
    if (kind_of(c, decl) != LUDO_AST_TYPE_DECL ||
        tkind(c, c->facts[decl].type) != LUDO_TYPE_INTERFACE) {
        report(c, head, "bootstrap:check-not-an-interface", "a constraint names an interface",
               head);
        return 0;
    }
    c->facts[id].ref = LUDO_REF_DECL;
    c->facts[id].target = decl;
    c->facts[id].type = simple(LUDO_TYPE_INVALID);
    size_t count = child_count(c, args);
    if (count != child_count(c, child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS))) {
        report(c, id, "bootstrap:check-arity",
               "the interface's arguments are written out, one per parameter", head);
        return 0;
    }
    if (count > MAX_CONSTRAINT_ARGS) {
        c->facts[id].type = pending(c);
        return 0;
    }
    c->facts[id].type = c->facts[decl].type;
    bool settled = true;
    for (ludo_node_id it = first(c, args); it != 0; it = next(c, it)) {
        settled = !soft(c, resolve_type(c, it)) && settled;
    }
    return settled ? decl : 0;
}

/* The written arguments of a resolved constraint, substituted: one for each of
   the interface's parameters, which is what substitute indexes. */
static size_t constraint_args(checker *c, ludo_node_id constraint, ludo_node_id generics,
                              const ludo_type_id *bound, ludo_type_id *out) {
    size_t count = 0;
    for (ludo_node_id it = first(c, child_of_kind(c, constraint, LUDO_AST_GENERIC_ARGS));
         it != 0 && count < MAX_CONSTRAINT_ARGS; it = next(c, it)) {
        ludo_type_id type = c->facts[it].type;
        out[count++] = bound != NULL ? substitute(c, type, generics, bound) : type;
    }
    return count;
}

static bool same_args(const ludo_type_id *a, size_t an, const ludo_type_id *b, size_t bn) {
    return an == bn && (an == 0 || memcmp(a, b, an * sizeof *a) == 0);
}

/* An impl in any module, for ch2 6.7.6 puts it beside its type; or -- for a type parameter -- the
   enclosing body's own constraint (ch2 5.2: the body is checked against its constraints). */
static bool satisfied(checker *c, ludo_node_id interface, const ludo_type_id *args, size_t count) {
    for (size_t i = 0; i < c->impl_count; i++) {
        const ludo_impl *impl = &c->impls[i];
        if (impl->interface == interface && same_args(impl->args, impl->arg_count, args, count)) {
            return true;
        }
    }
    for (ludo_node_id param = first(c, c->generics); param != 0; param = next(c, param)) {
        for (ludo_node_id k = first(c, child_of_kind(c, param, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(c, k)) {
            ludo_type_id own[MAX_CONSTRAINT_ARGS];
            size_t own_count = constraint_args(c, k, 0, NULL, own);
            if (c->facts[k].target == interface && same_args(own, own_count, args, count)) {
                return true;
            }
        }
    }
    return false;
}

/* ch2 5.5.1: a constraint member, named bare, shadows a module-level name. */
static ludo_node_id find_member(checker *c, ludo_node_id call, ludo_node_id name,
                                ludo_node_id *constraint, uint32_t *index) {
    ludo_node_id found = 0;
    for (ludo_node_id param = first(c, c->generics); param != 0; param = next(c, param)) {
        for (ludo_node_id k = first(c, child_of_kind(c, param, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(c, k)) {
            if (c->facts[k].ref != LUDO_REF_DECL) {
                continue;
            }
            ludo_node_id body = child_of_kind(c, c->facts[k].target, LUDO_AST_INTERFACE);
            uint32_t i = 0;
            for (ludo_node_id member = first(c, body); member != 0; member = next(c, member), i++) {
                if (!same_name(c, member, name)) {
                    continue;
                }
                if (found != 0) {
                    report(c, call, "bootstrap:check-ambiguous-member",
                           "two constraints provide this member", first(c, *constraint));
                    report(c, call, "bootstrap:check-ambiguous-member",
                           "two constraints provide this member", first(c, k));
                    return 0;
                }
                found = member;
                *constraint = k;
                *index = i;
            }
        }
    }
    return found;
}

static void check_item(checker *c, ludo_node_id value, ludo_type_id want);

static ludo_type_id check_member_call(checker *c, ludo_node_id call, ludo_node_id callee,
                                      ludo_node_id member, ludo_node_id constraint,
                                      uint32_t index) {
    if (soft(c, c->facts[member].type)) {
        return c->facts[member].type;
    }
    if (soft(c, c->facts[constraint].type)) {
        return c->facts[constraint].type;
    }
    ludo_node_id interface = c->facts[constraint].target;
    ludo_type_id args[MAX_CONSTRAINT_ARGS];
    (void)constraint_args(c, constraint, 0, NULL, args);
    ludo_type_id signature = substitute(c, c->facts[member].type,
                                        child_of_kind(c, interface, LUDO_AST_GENERIC_PARAMS), args);
    c->facts[callee].ref = LUDO_REF_MEMBER;
    c->facts[callee].target = constraint;
    c->facts[callee].index = index;
    c->facts[callee].type = signature;
    return check_args(c, call, (arguments){.rest = next(c, callee)},
                      (callable){.fn = type_at(c, signature),
                                 .params = child_of_kind(c, member, LUDO_AST_PARAMS)});
}

/* A value that ends with the call: a view, or the frame's arena (ch3 6.3, 9.7). */
static bool transient(const checker *c, ludo_type_id type) {
    ludo_type_id held = tkind(c, type) == LUDO_TYPE_OPTIONAL ? type_at(c, type)->inner : type;
    return carries_view(c, type) || is_facade(c, held, LUDO_FACADE_SCRATCH);
}

/* The bound type a value of this signature type would store, or 0. A parameter
   passed or returned as itself stores nothing. */
static ludo_type_id stores_transient(const checker *c, ludo_type_id type, ludo_node_id generics,
                                     const ludo_type_id *bound, bool stored_here) {
    const ludo_type *t = type_at(c, type);
    if (t->kind == LUDO_TYPE_PARAM) {
        size_t index = generic_index(c, generics, t->decl);
        return stored_here && index != SIZE_MAX && transient(c, bound[index]) ? bound[index] : 0;
    }
    if (t->kind == LUDO_TYPE_GROUP) {
        ludo_type_id found = 0;
        for (size_t i = 0; i < t->param_count && found == 0; i++) {
            found = stores_transient(c, t->params[i], generics, bound, stored_here);
        }
        return found;
    }
    bool wraps = t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_FALLIBLE;
    return wraps || one_inner(t->kind)
               ? stores_transient(c, t->inner, generics, bound, stored_here || !wraps)
               : 0;
}

/* What the type arguments make of the signature. ch3 6.3.3: a generic stores a
   view where its signature puts the parameter into an array, a container or a
   `!` parameter. And a `!` argument has its parameter's own type. */
static bool check_bound_places(checker *c, ludo_node_id call, arguments args, ludo_node_id decl,
                               ludo_type_id signature, const ludo_type_id *bound) {
    ludo_node_id generics = child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS);
    ludo_node_id parameter = first(c, child_of_kind(c, decl, LUDO_AST_PARAMS));
    const ludo_type *written = type_at(c, c->facts[decl].type);
    ludo_type_id kept = stores_transient(c, written->inner, generics, bound, false);
    size_t i = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        bool marked = marked_parameter(c, parameter);
        kept = kept != 0 ? kept : stores_transient(c, written->params[i], generics, bound, marked);
        if (marked && !same_place(c, c->facts[it].type, type_at(c, signature)->params[i])) {
            report(c, it, "bootstrap:check-mismatch", "this argument has the wrong type", it);
            return false;
        }
        parameter = next(c, parameter);
    }
    if (kept != 0) {
        report_type(c, call, "bootstrap:check-stored-view",
                    "this generic stores its type parameter, and a view is never stored", kept);
        return false;
    }
    return true;
}

/* ch3 3.3.1: a generic body copies a T, so no T stands for a type that moves.
   The rule reads the type arguments and never the body. */
static bool check_type_arguments(checker *c, ludo_node_id call, const ludo_type_id *bound,
                                 size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (move_only(c, bound[i])) {
            spelling name = {0};
            type_name(c, bound[i], &name);
            spelling path = name;
            move_path(c, bound[i], &path);
            report_text(c, call, "bootstrap:check-container-argument",
                        "a generic function copies its type parameter, and a container is never "
                        "copied",
                        spelled(&path), spelled(&name));
            return false;
        }
    }
    return true;
}

/* `[_] = v` (ch3 5.10.1). */
static bool is_fill_arm(const checker *c, ludo_node_id item) {
    return kind_of(c, item) == LUDO_AST_KEYED_ITEM &&
           kind_of(c, first(c, item)) == LUDO_AST_DISCARD;
}

/* A numeric literal, or arithmetic on nothing else: it takes its type from its
   context, and checking it records no event. */
static bool is_untyped(const checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    ludo_token_kind op = token_kind(c, id);
    if (kind == LUDO_AST_GROUP ||
        (kind == LUDO_AST_UNARY && (op == LUDO_TOK_MINUS || op == LUDO_TOK_TILDE))) {
        return is_untyped(c, first(c, id));
    }
    if (kind == LUDO_AST_BINARY &&
        (op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS || op == LUDO_TOK_STAR ||
         op == LUDO_TOK_SLASH || op == LUDO_TOK_PERCENT)) {
        return is_untyped(c, first(c, id)) && is_untyped(c, next(c, first(c, id)));
    }
    return is_numeric_literal(c, id);
}

static ludo_type_id without_optionals(const checker *c, ludo_type_id type) {
    while (tkind(c, type) == LUDO_TYPE_OPTIONAL) {
        type = type_at(c, type)->inner;
    }
    return type;
}

/* A bare `{...}` where the pattern says it builds elements. */
static bool is_element_literal(const checker *c, ludo_node_id id, ludo_type_id pattern) {
    ludo_type_kind kind = tkind(c, without_optionals(c, pattern));
    return kind_of(c, id) == LUDO_AST_AGGREGATE && (at(c, id)->flags & LUDO_AST_PREFIXED) == 0 &&
           (kind == LUDO_TYPE_VIEW || kind == LUDO_TYPE_ARRAY);
}

enum { MAX_TYPE_ARGUMENTS = 16 };

/* What a generic call's arguments have fixed so far (ch2 5.9). */
typedef struct inference {
    ludo_node_id generics;
    ludo_type_id bound[MAX_TYPE_ARGUMENTS];
    ludo_node_id untyped[MAX_TYPE_ARGUMENTS]; /* the first literal that waits for each */
    bool uncertain;                           /* an argument has a soft type */
} inference;

/* Reads what has a type of its own in one argument, in the order it is written,
   and leaves its literals for complete_argument. False where a type does not
   fit the pattern; at_node is then what does not. */
static bool infer_argument(checker *c, inference *from, ludo_node_id id, ludo_type_id pattern,
                           ludo_node_id *at_node) {
    if (is_untyped(c, id)) {
        const ludo_type *place = type_at(c, without_optionals(c, pattern));
        size_t index = place->kind == LUDO_TYPE_PARAM
                           ? generic_index(c, from->generics, place->decl)
                           : SIZE_MAX;
        if (index != SIZE_MAX && from->untyped[index] == 0) {
            from->untyped[index] = id;
        }
        return true;
    }
    if (is_element_literal(c, id, pattern)) {
        ludo_type_id element = type_at(c, without_optionals(c, pattern))->inner;
        for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
            ludo_ast_kind kind = kind_of(c, it);
            if (kind == LUDO_AST_NAMED_ITEM ||
                (kind == LUDO_AST_KEYED_ITEM && !is_fill_arm(c, it))) {
                return true; /* check_array_literal says what is wrong with it */
            }
            ludo_node_id value = kind == LUDO_AST_KEYED_ITEM ? next(c, first(c, it)) : it;
            if (!infer_argument(c, from, value, element, at_node)) {
                return false;
            }
        }
        return true;
    }
    ludo_type_id got = check_expr(c, id, 0);
    from->uncertain = from->uncertain || soft(c, got);
    *at_node = id;
    return unify(c, pattern, got, from->generics, from->bound);
}

/* Gives the literals of an argument the types the call fixed. */
static ludo_type_id complete_argument(checker *c, const inference *from, ludo_node_id id,
                                      ludo_type_id pattern) {
    ludo_type_id want = substitute(c, pattern, from->generics, from->bound);
    c->inferred = true;
    ludo_type_id got = check_expr(c, id, want);
    c->inferred = false;
    if (!assignable(c, got, want)) {
        report(c, id, "bootstrap:check-mismatch", "this argument does not fit the generic", id);
        return simple(LUDO_TYPE_INVALID);
    }
    return got;
}

/* Every type parameter is fixed, or it is reported. A soft one was reported, or
   is a later band's. */
static ludo_type_id check_inferred(checker *c, ludo_node_id call, const inference *from) {
    size_t i = 0;
    for (ludo_node_id it = first(c, from->generics); it != 0; it = next(c, it), i++) {
        if (from->bound[i] != 0) {
            continue;
        }
        if (from->uncertain) {
            return simple(LUDO_TYPE_INVALID);
        }
        if (from->untyped[i] != 0) {
            report(c, from->untyped[i], "bootstrap:check-ambiguous-literal",
                   "nothing in this call fixes this literal's type; write it with `as`",
                   from->untyped[i]);
        } else {
            report(c, call, "bootstrap:check-uninferred", "no argument fixes this type parameter",
                   it);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    return 0;
}

static ludo_type_id check_generic_call(checker *c, ludo_node_id call, arguments args,
                                       ludo_node_id decl) {
    ludo_node_id generics = child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS);
    inference from = {.generics = generics};
    const ludo_type_id *bound = from.bound;
    size_t count = child_count(c, generics);
    const ludo_type *fn = type_at(c, c->facts[decl].type);
    if (count > MAX_TYPE_ARGUMENTS || soft(c, c->facts[decl].type)) {
        return pending(c);
    }
    size_t passed = child_count(c, call) - (args.receiver != 0 ? 0u : 1u);
    if (passed != fn->param_count) {
        if (passed < fn->param_count) {
            return missing_arguments(c, call, passed, child_of_kind(c, decl, LUDO_AST_PARAMS));
        }
        report(c, call, "bootstrap:check-arity", "this call passes too many arguments", call);
        return simple(LUDO_TYPE_INVALID);
    }
    size_t i = 0;
    handover list[17] = {{0}};
    bool waits[17] = {false}; /* for the types that every argument fixes */
    ludo_node_id parameter = first(c, child_of_kind(c, decl, LUDO_AST_PARAMS));
    bool view_result = carries_view(c, fn->inner);
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        ludo_type_id want = type_at(c, c->facts[decl].type)->params[i];
        size_t start = it == args.receiver ? args.start : c->event_count;
        ludo_node_id misfit = it;
        bool open = mentions_param(c, want);
        bool fits;
        waits[i] =
            open && it != args.receiver && (is_untyped(c, it) || is_element_literal(c, it, want));
        if (open && it != args.receiver) {
            fits = infer_argument(c, &from, it, want, &misfit);
        } else {
            ludo_type_id got = check_argument(c, args, it, want);
            from.uncertain = from.uncertain || soft(c, got);
            fits = open ? unify(c, want, got, generics, from.bound)
                        : widens(c, got, want) || assignable(c, got, want);
        }
        if (!fits) {
            report(c, misfit, "bootstrap:check-mismatch", "this argument does not fit the generic",
                   misfit);
            return simple(LUDO_TYPE_INVALID);
        }
        list[i] = waits[i] ? (handover){.start = start, .handed = c->event_count}
                           : pass_to(c, it, want, marked_parameter(c, parameter),
                                     i == 0 && view_result, start);
        parameter = parameter != 0 ? next(c, parameter) : 0;
    }
    list[i].start = c->event_count;
    ludo_type_id unfixed = check_inferred(c, call, &from);
    if (unfixed != 0) {
        return unfixed;
    }
    for (i = 0; i < count; i++) {
        if (soft(c, bound[i])) {
            return bound[i];
        }
    }
    if (!check_type_arguments(c, call, bound, count)) {
        return simple(LUDO_TYPE_INVALID);
    }
    i = 0;
    parameter = first(c, child_of_kind(c, decl, LUDO_AST_PARAMS));
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        if (waits[i]) {
            ludo_type_id want = type_at(c, c->facts[decl].type)->params[i];
            const handover read = list[i];
            if (soft(c, complete_argument(c, &from, it, want))) {
                return simple(LUDO_TYPE_INVALID);
            }
            list[i] = pass_to(c, it, want, marked_parameter(c, parameter), i == 0 && view_result,
                              read.start);
            list[i].handed = read.handed;
        }
        parameter = parameter != 0 ? next(c, parameter) : 0;
    }
    views_at_call(c, args, list);
    /* ch2 5.4: every constraint, with the arguments substituted. */
    for (ludo_node_id param = first(c, generics); param != 0; param = next(c, param)) {
        for (ludo_node_id k = first(c, child_of_kind(c, param, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(c, k)) {
            if (c->facts[k].ref != LUDO_REF_DECL || soft(c, c->facts[k].type)) {
                continue;
            }
            ludo_type_id applied[MAX_CONSTRAINT_ARGS];
            size_t applied_count = constraint_args(c, k, generics, bound, applied);
            if (!satisfied(c, c->facts[k].target, applied, applied_count)) {
                report(c, call, "bootstrap:check-unsatisfied",
                       "the type argument does not satisfy this constraint", first(c, k));
                return simple(LUDO_TYPE_INVALID);
            }
        }
    }
    ludo_type_id signature = substitute(c, c->facts[decl].type, generics, bound);
    if (!check_bound_places(c, call, args, decl, signature, bound)) {
        return simple(LUDO_TYPE_INVALID);
    }
    c->facts[call].instance = instantiate(c, decl, bound, count, signature);
    return type_at(c, signature)->inner;
}

/* ch5 9.3.1, 9.4: once, as a statement of the entry file's top level, with the
   style written there, because the window opens with it before that runs. */
static void check_set_canvas(checker *c, ludo_node_id id, ludo_node_id callee, ludo_node_id style) {
    if (c->statement == 0 || kind_of(c, c->statement) != LUDO_AST_EXPR_STMT ||
        first(c, c->statement) != id) {
        report(c, id, "bootstrap:check-canvas-site",
               "the canvas is set by a statement of the entry file's top level, and nowhere else",
               callee);
        return;
    }
    if (c->canvas_call != 0) {
        report(c, id, "bootstrap:check-canvas-site", "the canvas is set once", callee);
        also(c, c->canvas_call, "it was set here");
        return;
    }
    c->canvas_call = id;
    if (style != 0 && !soft(c, c->facts[style].type) &&
        c->facts[style].ref != LUDO_REF_FACADE_VARIANT) {
        report(c, style, "bootstrap:check-canvas-style",
               "the window opens with this style before top level runs, so write it here", style);
    }
}

/* The call of one row of ludo_facade_calls. */
static ludo_type_id check_facade_row(checker *c, ludo_node_id id, size_t row, arguments args) {
    ludo_node_id callee = first(c, id);
    ludo_type_id params[4] = {0};
    for (size_t k = 0; k < ludo_facade_calls[row].count; k++) {
        params[k] = signature_type_of(c, ludo_facade_calls[row].params[k]);
    }
    ludo_type fn = {.kind = LUDO_TYPE_FN,
                    .inner = signature_type_of(c, ludo_facade_calls[row].result),
                    .params = params,
                    .param_count = ludo_facade_calls[row].count,
                    .marks = ludo_facade_calls[row].marked ? 1u : 0u};
    c->facts[callee].ref = ludo_facade_calls[row].ref;
    c->facts[callee].index = ludo_facade_calls[row].index;
    ludo_type_id result =
        check_args(c, id, args, (callable){.fn = &fn, .optional = ludo_facade_calls[row].optional});
    if (ludo_facade_calls[row].ref == LUDO_REF_FACADE &&
        ludo_facade_calls[row].index == LUDO_FACADE_SET_CANVAS) {
        check_set_canvas(c, id, callee, first_argument(args));
    }
    return result;
}

/* $.name(...) and $.module.name(...). */
static ludo_type_id check_facade_call(checker *c, ludo_node_id id, ludo_node_id callee,
                                      ludo_node_id args) {
    ludo_node_id receiver = first(c, callee);
    bool direct = is_root(c, receiver);
    for (size_t i = 0; i < ludo_facade_call_count; i++) {
        const char *module = ludo_facade_calls[i].module;
        if (named(c, callee, ludo_facade_calls[i].name) &&
            (module == NULL
                 ? direct
                 : !direct && is_root(c, first(c, receiver)) && named(c, receiver, module))) {
            return check_facade_row(c, id, i, (arguments){.rest = args});
        }
    }
    /* `$.graphics.canvas_size.f()` is a method of a value, not a call here. */
    return pending(c);
}

/* A call of a declared function, of this module, through a `use` or as a
   method. */
static ludo_type_id check_fn_call(checker *c, ludo_node_id id, ludo_node_id callee,
                                  ludo_node_id decl, arguments args) {
    c->facts[callee].ref = LUDO_REF_DECL;
    c->facts[callee].target = decl;
    if (c->facts[decl].type == 0) {
        /* A constant or a length is folding, before any signature is
           resolved, and no call folds: its caller reports it. */
        return simple(LUDO_TYPE_INVALID);
    }
    if (child_of_kind(c, decl, LUDO_AST_GENERIC_PARAMS) != 0) {
        return check_generic_call(c, id, args, decl);
    }
    if (soft(c, c->facts[decl].type)) {
        return c->facts[decl].type;
    }
    c->facts[callee].type = c->facts[decl].type;
    return check_args(c, id, args,
                      (callable){.fn = type_at(c, c->facts[decl].type),
                                 .params = child_of_kind(c, decl, LUDO_AST_PARAMS)});
}

/* A mandated container's or buffer's method takes at most one value, and hands
   back nothing, an element or a failure to allocate. */
typedef enum method_part { PART_NONE, PART_COUNT, PART_ELEMENT, PART_BYTES, PART_FAILURE } part;

typedef struct method {
    const char *name;
    part takes;
    part returns;
} method;

/* ch3 11.6, 11.7, 11.13. Each may change the list's structure, so each takes
   the receiver marked. */
static const method list_methods[] = {
    [LUDO_LIST_SWAP_REMOVE] = {"swap_remove", PART_COUNT, PART_ELEMENT},
    [LUDO_LIST_TRUNCATE] = {"truncate", PART_COUNT, PART_NONE},
    [LUDO_LIST_PUSH] = {"push", PART_ELEMENT, PART_FAILURE},
    [LUDO_LIST_RESERVE] = {"reserve", PART_COUNT, PART_FAILURE},
};

/* ch2 17.6, 17.6.1. */
static const method text_methods[] = {
    [LUDO_TEXT_APPEND] = {"append", PART_BYTES, PART_NONE},
    [LUDO_TEXT_CLEAR] = {"clear", PART_NONE, PART_NONE},
};

/* ch3 11.13.5, 11.13.8: names a reader expects and the spec declines. */
static const char *const declined_methods[] = {"clear", "retain", "swap", "with_capacity"};

static ludo_type_id method_part_type(checker *c, part which, ludo_type_id receiver) {
    if (which == PART_ELEMENT) {
        return type_at(c, receiver)->inner;
    }
    if (which == PART_FAILURE) {
        return signature_type_of(c,
                                 (signature_type){LUDO_TYPE_FALLIBLE, LUDO_FACADE_OUT_OF_MEMORY});
    }
    return which == PART_BYTES   ? wrap(c, LUDO_TYPE_VIEW, simple(LUDO_TYPE_U8))
           : which == PART_COUNT ? simple(LUDO_TYPE_USIZE)
                                 : simple(LUDO_TYPE_UNIT);
}

static ludo_type_id check_mandated_method(checker *c, ludo_node_id id, const method *methods,
                                          size_t count, ludo_ref_kind ref, arguments args) {
    ludo_node_id callee = first(c, id);
    ludo_type_id type = c->facts[args.receiver].type;
    for (size_t i = 0; i < count; i++) {
        if (!named(c, callee, methods[i].name)) {
            continue;
        }
        bool marked = false;
        ludo_node_id root = place_root(c, args.receiver, &marked);
        if (!marked) {
            report(c, args.receiver, "bootstrap:check-unmarked-mutation",
                   "this method changes its receiver: write the mark after the root", root);
        }
        ludo_type_id params[] = {method_part_type(c, methods[i].takes, type)};
        ludo_type fn = {.kind = LUDO_TYPE_FN,
                        .inner = method_part_type(c, methods[i].returns, type),
                        .params = params,
                        .param_count = methods[i].takes == PART_NONE ? 0u : 1u};
        c->facts[callee].ref = ref;
        c->facts[callee].index = (uint32_t)i;
        const local *entry = move_only(c, type) && root != 0 ? lookup_local(c, root) : NULL;
        check_lent(c, id, entry);
        ludo_node_id def = entry != NULL ? entry->def : 0;
        size_t since = c->event_count;
        ludo_type_id result =
            check_args(c, id, (arguments){.rest = args.rest}, (callable){.fn = &fn});
        if (def != 0) {
            /* A list inside a container is a place there, which an argument
               may have replaced. */
            bool inside = kind_of(c, first(c, args.receiver)) != LUDO_AST_IDENT;
            (void)check_handed(c, args.receiver, (origins){&def, 1, false}, since, c->event_count,
                               inside, true);
            record(c, EVENT_LEND, def, root);
        }
        return result;
    }
    return pending(c); /* items, insert, view, format, ...: not in the program */
}

/* ch2 13.1: the function of this name beside the receiver's type, wherever the
   call is written (ch2 13.2). */
static ludo_type_id check_ufcs(checker *c, ludo_node_id id, ludo_node_id decl, arguments args) {
    ludo_node_id callee = first(c, id);
    ludo_node_id fn = lookup_in(c, decl, callee);
    uint32_t index = 0;
    if (kind_of(c, fn) != LUDO_AST_FN) {
        if (find_field(c, decl, callee, &index) != 0) {
            return pending(c); /* a function held in a field, called: no clause spells it */
        }
        report(c, callee, "bootstrap:check-no-such-method",
               "the module that declares this type declares no function of this name", callee);
        return simple(LUDO_TYPE_INVALID);
    }
    if (scope_of(c, fn) != scope_of(c, id) && !is_public(c, fn)) {
        report(c, callee, "bootstrap:check-private",
               "this is not `pub`, so only the module that declares it can name it", callee);
        return simple(LUDO_TYPE_INVALID);
    }
    c->facts[id].ref = LUDO_REF_UFCS;
    return check_fn_call(c, id, callee, fn, args);
}

/* ch2 7.5: the name is a binding or a constant that holds a function. */
static bool names_function_value(checker *c, ludo_node_id name) {
    const local *entry = lookup_local(c, name);
    ludo_node_id decl = entry == NULL ? lookup_decl(c, name) : 0;
    ludo_type_id type = entry != NULL                        ? entry->type
                        : kind_of(c, decl) == LUDO_AST_CONST ? c->facts[decl].type
                                                             : 0;
    return tkind(c, type) == LUDO_TYPE_FN;
}

/* value.name(...). */
static ludo_type_id check_method_call(checker *c, ludo_node_id id, ludo_node_id callee,
                                      ludo_node_id rest) {
    ludo_node_id receiver = first(c, callee);
    if (is_numeric_literal(c, receiver)) {
        return pending(c); /* ch1 3.2: nothing here types it */
    }
    arguments args = {.receiver = receiver, .rest = rest, .start = c->event_count};
    ludo_type_id type = check_expr(c, receiver, 0);
    const ludo_type *t = type_at(c, type);
    if (soft(c, type)) {
        return type;
    }
    if (has_plain_field(c, callee, type) &&
        kind_of(c, lookup_in(c, t->decl, callee)) != LUDO_AST_FN && report_joined(c, id)) {
        return simple(LUDO_TYPE_INVALID);
    }
    bool nominal_type = t->kind == LUDO_TYPE_STRUCT || t->kind == LUDO_TYPE_ENUM ||
                        (t->kind == LUDO_TYPE_DISTINCT && t->decl != 0);
    if (names_function_value(c, callee) &&
        !(nominal_type && kind_of(c, lookup_in(c, t->decl, callee)) == LUDO_AST_FN)) {
        report(c, callee, "bootstrap:check-method-value",
               "a function value is called directly, `f(a, b)`, and never as a method", callee);
        return simple(LUDO_TYPE_INVALID);
    }
    if (nominal_type) {
        return check_ufcs(c, id, t->decl, args);
    }
    if (t->kind == LUDO_TYPE_LIST) {
        for (size_t i = 0; i < sizeof declined_methods / sizeof declined_methods[0]; i++) {
            if (named(c, callee, declined_methods[i])) {
                report(c, callee, "bootstrap:check-no-such-method",
                       "List has no such method: cull with `swap_remove`, empty with `truncate(0)`",
                       callee);
                return simple(LUDO_TYPE_INVALID);
            }
        }
        return check_mandated_method(c, id, list_methods,
                                     sizeof list_methods / sizeof list_methods[0],
                                     LUDO_REF_LIST_METHOD, args);
    }
    if (t->kind == LUDO_TYPE_TEXTBUF) {
        return check_mandated_method(c, id, text_methods,
                                     sizeof text_methods / sizeof text_methods[0],
                                     LUDO_REF_TEXT_METHOD, args);
    }
    if (named(c, callee, "chars") &&
        (t->kind == LUDO_TYPE_STRING ||
         (has_elements(c, type) && t->inner == simple(LUDO_TYPE_U8)))) {
        c->facts[callee].ref = LUDO_REF_CHARS; /* ch2 17.7 */
        c->facts[id].ref = LUDO_REF_UFCS;
        if (rest != 0) {
            report(c, id, "bootstrap:check-arity", "this call passes too many arguments", id);
            return simple(LUDO_TYPE_INVALID);
        }
        return wrap(c, LUDO_TYPE_CHARS, simple(LUDO_TYPE_CHAR));
    }
    /* ch6 1.7: a facade's function whose first parameter is this type. */
    for (size_t i = 0; i < ludo_facade_call_count; i++) {
        if (ludo_facade_calls[i].module != NULL && ludo_facade_calls[i].count != 0 &&
            named(c, callee, ludo_facade_calls[i].name) &&
            signature_type_of(c, ludo_facade_calls[i].params[0]) == type) {
            c->facts[id].ref = LUDO_REF_UFCS;
            return check_facade_row(c, id, i, args);
        }
    }
    return pending(c);
}

/* ch2 7.1: a function value is a non-capturing pointer, called directly. */
static ludo_type_id check_value_call(checker *c, ludo_node_id id, ludo_node_id callee,
                                     ludo_type_id type) {
    if (soft(c, type)) {
        return type;
    }
    if (tkind(c, type) != LUDO_TYPE_FN) {
        if (!report_joined(c, id)) {
            report(c, callee, "bootstrap:check-not-callable", "this is not a function", callee);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    return check_args(c, id, (arguments){.rest = next(c, callee)},
                      (callable){.fn = type_at(c, type)});
}

/* ch2 17.5: the literal's holes, `{}` and nothing else. */
static bool count_holes(checker *c, ludo_node_id literal, size_t *holes) {
    size_t length = 0;
    const char *source = text_of(c, literal, &length);
    uint8_t *text = ludo_arena_alloc(c->arena, length + 1);
    if (text == NULL) {
        c->exhausted = true;
        return false;
    }
    size_t used = ludo_literal_string(source, length, text);
    *holes = 0;
    for (size_t i = 0; ludo_format_hole(text, used, &i); i += 2) {
        ++*holes;
    }
    return true;
}

bool ludo_format_hole(const uint8_t *text, size_t length, size_t *at_byte) {
    for (; *at_byte + 1 < length; ++*at_byte) {
        if (text[*at_byte] == '{' && text[*at_byte + 1] == '}') {
            return true;
        }
    }
    return false;
}

/* format(dst!, "...", ...) (ch2 17.5). It is no value, so it is typed here. */
static ludo_type_id check_format(checker *c, ludo_node_id id, ludo_node_id dst) {
    ludo_node_id callee = first(c, id);
    ludo_node_id text = dst != 0 ? next(c, dst) : 0;
    ludo_type_id bytes = wrap(c, LUDO_TYPE_VIEW, simple(LUDO_TYPE_U8));
    if (text == 0) {
        report(c, id, "bootstrap:check-arity", "`format` takes a buffer and a format string",
               callee);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id got = check_expr(c, dst, bytes);
    if (!assignable(c, got, bytes)) {
        report(c, dst, "bootstrap:check-mismatch", "this argument has the wrong type", dst);
    } else {
        pass_argument(c, dst, bytes, true, true);
    }
    size_t holes = 0;
    if (kind_of(c, text) != LUDO_AST_LITERAL || token_kind(c, text) != LUDO_TOK_STRING) {
        report(c, text, "bootstrap:check-format",
               "the format string is a literal, so its holes are checked here", text);
        return bytes;
    }
    (void)check_expr(c, text, 0);
    if (!count_holes(c, text, &holes)) {
        return bytes;
    }
    size_t values = 0;
    size_t *ends = ludo_arena_alloc(c->arena, child_count(c, id) * sizeof *ends);
    if (ends == NULL) {
        c->exhausted = true;
        return bytes;
    }
    ends[0] = c->event_count;
    for (ludo_node_id it = next(c, text); it != 0; it = next(c, it), values++) {
        ludo_type_id type = check_expr(c, it, 0);
        ends[values + 1] = c->event_count;
        ludo_type_kind kind = tkind(c, type);
        if (!soft(c, type) && !is_numeric(c, type) && kind != LUDO_TYPE_BOOL &&
            kind != LUDO_TYPE_CHAR && kind != LUDO_TYPE_STRING &&
            !(has_elements(c, type) && type_at(c, type)->inner == simple(LUDO_TYPE_U8))) {
            report_type(c, it, "bootstrap:check-format",
                        "a hole takes an integer, a float, a bool, a char or text", type);
        }
    }
    check_view_kept(c, dst, ends[0]);
    size_t k = 1;
    for (ludo_node_id it = next(c, text); it != 0; it = next(c, it), k++) {
        check_view_kept(c, it, ends[k]);
    }
    if (holes != values) {
        report(c, id, "bootstrap:check-format",
               "the format string has a different number of `{}` holes from the values given",
               callee);
    }
    c->facts[callee].ref = LUDO_REF_FORMAT;
    return bytes;
}

/* The prelude's List, unless a nearer name is one. */
static bool names_list(checker *c, ludo_node_id id) {
    return kind_of(c, id) == LUDO_AST_IDENT && named(c, id, "List") &&
           lookup_local(c, id) == NULL && lookup_decl(c, id) == 0 && lookup_binding(c, id) == NULL;
}

/* The fields between a persist and a node of its initialiser: `.bag.items`.
   False when the node is not under id. */
static bool literal_path(const checker *c, ludo_node_id id, ludo_node_id target, spelling *out) {
    size_t before = out->length;
    if (kind_of(c, id) == LUDO_AST_NAMED_ITEM) {
        size_t count = 0;
        const char *text = text_of(c, id, &count);
        append(out, ".", 1);
        append(out, text, count);
    }
    if (id == target) {
        return true;
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (literal_path(c, it, target, out)) {
            return true;
        }
    }
    out->length = before;
    return false;
}

/* What List.from allocates from (ch3 9.12, ch5 4.5.7), or the type that says
   why it cannot. */
static ludo_type_id check_list_allocator(checker *c, ludo_node_id id, ludo_node_id allocator) {
    bool was_pending = c->pending;
    ludo_type_id from = check_expr(c, allocator, 0);
    if (tkind(c, from) == LUDO_TYPE_INVALID) {
        return from;
    }
    if (c->persist == 0) {
        if (soft(c, from)) {
            return from; /* an Allocator of the program's own */
        }
        if (!is_facade(c, from, LUDO_FACADE_SCRATCH)) {
            report_type(c, allocator, "bootstrap:check-mismatch",
                        "`List.from` allocates from an allocator", from);
            return simple(LUDO_TYPE_INVALID);
        }
        pass_argument(c, allocator, from, true, false); /* ch3 9.9 */
        return from;
    }
    if (c->facts[allocator].ref == LUDO_REF_HEAP) {
        c->pending = was_pending; /* heap is read here, whatever its type is */
        return simple(LUDO_TYPE_UNIT);
    }
    if (soft(c, from)) {
        return from;
    }
    /* ch3 9.10, ch5 4.5.7: the code behind it is the reloadable image's. */
    spelling path = {0};
    words name = words_of(c, c->persist);
    append(&path, name.text, name.length);
    (void)literal_path(c, c->persist, id, &path);
    report_text(c, allocator, "bootstrap:check-persist-allocator",
                "a `persist` container is backed by `heap`, not by an allocator of the "
                "program's own",
                spelled(&path), name);
    return simple(LUDO_TYPE_INVALID);
}

/* List.from(allocator, { ... }). In a `persist` initialiser it yields the List
   itself, because a failed allocation there is a fault (ch3 11.10, ch5 4.6.1);
   anywhere else it is fallible (ch3 11.6). */
static ludo_type_id check_list_from(checker *c, ludo_node_id id, ludo_node_id callee,
                                    ludo_type_id expected) {
    ludo_node_id allocator = next(c, callee);
    ludo_node_id made = allocator != 0 ? next(c, allocator) : 0;
    if (made == 0 || next(c, made) != 0) {
        report(c, id, "bootstrap:check-arity",
               "`List.from` takes an allocator and the first elements", callee);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id from = check_list_allocator(c, id, allocator);
    if (soft(c, from)) {
        return from;
    }
    c->facts[callee].ref = LUDO_REF_LIST_FROM;
    if (expected == 0 || tkind(c, expected) != LUDO_TYPE_LIST ||
        kind_of(c, made) != LUDO_AST_AGGREGATE || (at(c, made)->flags & LUDO_AST_PREFIXED) != 0) {
        return expected != 0 && soft(c, expected) ? expected : pending(c);
    }
    ludo_type_id element = type_at(c, expected)->inner;
    for (ludo_node_id item = first(c, made); item != 0; item = next(c, item)) {
        ludo_ast_kind kind = kind_of(c, item);
        if (kind == LUDO_AST_ERROR) {
            return simple(LUDO_TYPE_INVALID);
        }
        if (kind == LUDO_AST_NAMED_ITEM || kind == LUDO_AST_KEYED_ITEM) {
            report_type(c, item, "bootstrap:check-literal-item",
                        "a List's first elements are bare items, one each", expected);
            return simple(LUDO_TYPE_INVALID);
        }
        check_item(c, item, element);
    }
    c->facts[made].type = expected;
    if (c->persist != 0) {
        return expected;
    }
    ludo_type_id error = facade_type(c, LUDO_FACADE_OUT_OF_MEMORY);
    return intern(c, (ludo_type){.kind = LUDO_TYPE_FALLIBLE, .inner = expected, .error = error});
}

static ludo_type_id check_call(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id callee = first(c, id);
    ludo_node_id args = next(c, callee);
    if (kind_of(c, callee) == LUDO_AST_MEMBER) {
        ludo_node_id receiver = first(c, callee);
        if (rooted(c, receiver)) {
            return check_facade_call(c, id, callee, args);
        }
        if (names_list(c, receiver) && named(c, callee, "from")) {
            return check_list_from(c, id, callee, expected);
        }
        ludo_node_id decl = type_receiver(c, receiver);
        if (decl != 0) {
            c->facts[receiver].ref = LUDO_REF_DECL;
            c->facts[receiver].target = decl;
            ludo_type_id type = check_variant_ref(c, callee, decl, true);
            if (soft(c, type)) {
                return type;
            }
            ludo_node_id variant = c->facts[callee].target;
            ludo_type_id payload[16];
            size_t count = 0;
            for (ludo_node_id it = first(c, variant); it != 0; it = next(c, it)) {
                if (count == sizeof payload / sizeof payload[0]) {
                    return pending(c);
                }
                payload[count++] = c->facts[it].type;
            }
            if (count == 0 && report_joined(c, id)) {
                return simple(LUDO_TYPE_INVALID);
            }
            ludo_type ctor = {
                .kind = LUDO_TYPE_FN, .inner = type, .params = payload, .param_count = count};
            return check_args(c, id, (arguments){.rest = args}, (callable){.fn = &ctor});
        }
        const ludo_binding *bound = module_receiver(c, receiver);
        if (bound == NULL) {
            return check_method_call(c, id, callee, args);
        }
        decl = qualified(c, bound, receiver, callee);
        if (decl == 0) {
            return simple(LUDO_TYPE_INVALID);
        }
        return kind_of(c, decl) == LUDO_AST_FN
                   ? check_fn_call(c, id, callee, decl, (arguments){.rest = args})
                   : check_value_call(c, id, callee, check_decl_value(c, callee, decl));
    }
    if (kind_of(c, callee) == LUDO_AST_IDENT && lookup_local(c, callee) == NULL &&
        lookup_decl(c, callee) == 0 && named(c, callee, "some")) {
        /* ch2 9.2: the prelude constructor, written explicitly. */
        if (args == 0 || next(c, args) != 0) {
            report(c, id, "bootstrap:check-arity", "`some` takes exactly one value", callee);
            return simple(LUDO_TYPE_INVALID);
        }
        ludo_type_id inner = expected != 0 && tkind(c, expected) == LUDO_TYPE_OPTIONAL
                                 ? type_at(c, expected)->inner
                                 : 0;
        ludo_type_id got = check_expr(c, args, inner);
        c->facts[callee].ref = LUDO_REF_VARIANT;
        c->facts[callee].index = 1;
        return soft(c, got) ? got : wrap(c, LUDO_TYPE_OPTIONAL, got);
    }
    if (kind_of(c, callee) == LUDO_AST_IDENT && lookup_local(c, callee) == NULL &&
        c->generics != 0) {
        ludo_node_id constraint = 0;
        uint32_t index = 0;
        ludo_node_id member = find_member(c, id, callee, &constraint, &index);
        if (member != 0) {
            return check_member_call(c, id, callee, member, constraint, index);
        }
        if (constraint != 0) {
            return simple(LUDO_TYPE_INVALID); /* ambiguous, and reported */
        }
    }
    if (kind_of(c, callee) == LUDO_AST_IDENT && lookup_local(c, callee) == NULL) {
        ludo_node_id decl = lookup_decl(c, callee);
        if (kind_of(c, decl) == LUDO_AST_FN) {
            return check_fn_call(c, id, callee, decl, (arguments){.rest = args});
        }
        if (decl == 0 && lookup_binding(c, callee) == NULL && named(c, callee, "format")) {
            return check_format(c, id, args);
        }
        if (decl == 0 && in_unread_prelude(c, callee)) {
            return pending(c);
        }
    }
    if (kind_of(c, callee) == LUDO_AST_LITERAL && report_joined(c, id)) {
        return simple(LUDO_TYPE_INVALID);
    }
    if (kind_of(c, callee) != LUDO_AST_IDENT) {
        ludo_span second = {0};
        if (kind_of(c, callee) != LUDO_AST_OPTIONAL_MEMBER && line_ends_after(c, callee, &second)) {
            ludo_type_id type = check_expr(c, callee, 0);
            if (!soft(c, type) && tkind(c, type) != LUDO_TYPE_FN) {
                (void)report_joined(c, id);
                return simple(LUDO_TYPE_INVALID);
            }
        }
        return pending(c); /* calls through brackets, groups: later bands */
    }
    return check_value_call(c, id, callee, check_expr(c, callee, 0));
}

/* ch1 3.2.1: the literal under a `-` whose value is a signed type's least, one
   past its greatest. Its type, or 0 where it is any other operand. */
static ludo_type_id least_integer(checker *c, ludo_node_id operand, ludo_type_id expected) {
    while (expected != 0 && tkind(c, expected) == LUDO_TYPE_OPTIONAL) {
        expected = type_at(c, expected)->inner;
    }
    uint64_t value = 0;
    if (expected == 0 || tkind(c, expected) < LUDO_TYPE_I8 || tkind(c, expected) > LUDO_TYPE_I64 ||
        kind_of(c, operand) != LUDO_AST_LITERAL || token_kind(c, operand) != LUDO_TOK_INT ||
        !literal_value(c, operand, &value) || value != integer_max(tkind(c, expected)) + 1) {
        return 0;
    }
    c->facts[operand].type = expected;
    return expected;
}

static ludo_type_id check_unary(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id operand = first(c, id);
    ludo_token_kind op = token_kind(c, id);
    if (op == LUDO_TOK_KW_NOT) {
        ludo_type_id type = check_expr(c, operand, simple(LUDO_TYPE_BOOL));
        if (!assignable(c, type, simple(LUDO_TYPE_BOOL))) {
            report_type(c, id, "bootstrap:check-condition", "`not` takes a bool", type);
        }
        return simple(LUDO_TYPE_BOOL);
    }
    if (op == LUDO_TOK_MINUS || op == LUDO_TOK_TILDE) {
        ludo_type_id type = op == LUDO_TOK_MINUS ? least_integer(c, operand, expected) : 0;
        type = type != 0 ? type : check_expr(c, operand, expected);
        if (soft(c, type)) {
            return type;
        }
        ludo_type_kind k = tkind(c, type);
        bool signed_int = k >= LUDO_TYPE_I8 && k <= LUDO_TYPE_I64;
        bool ok = op == LUDO_TOK_MINUS ? signed_int || is_float(c, type) ||
                                             is_numeric_distinct(c, type) || k == LUDO_TYPE_VEC2
                                       : is_integer(c, type);
        if (!ok) {
            report_type(c, id, "bootstrap:check-operator",
                        "this operator is not defined on this type", type);
            return simple(LUDO_TYPE_INVALID);
        }
        return type;
    }
    return pending(c); /* &x is unsafe surface */
}

static void check_block(checker *c, ludo_node_id block);
static void check_exit(checker *c, ludo_node_id id);
static bool block_diverges(const checker *c, ludo_node_id block);

/* ch2 10.8-10.9, 10.13: the three tails, each yielding the success type. */
static ludo_type_id check_rescue(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id operand = first(c, id);
    ludo_node_id tail = next(c, operand);
    ludo_type_id type = check_expr(c, operand, expected);
    ludo_node_id call = operand;
    while (kind_of(c, call) == LUDO_AST_GROUP) {
        call = first(c, call);
    }
    if (c->persist != 0 && kind_of(c, call) == LUDO_AST_CALL &&
        c->facts[first(c, call)].ref == LUDO_REF_LIST_FROM) {
        /* ch3 11.10, ch5 4.6.3 */
        report(c, id, "bootstrap:check-persist-rescue",
               "an allocation that fails in a `persist` initialiser is a fault, so `rescue` "
               "handles nothing here",
               c->persist);
        return simple(LUDO_TYPE_INVALID);
    }
    if (soft(c, type)) {
        return type;
    }
    if (tkind(c, type) == LUDO_TYPE_OPTIONAL) {
        report_type(c, operand, "bootstrap:check-rescue-on-optional",
                    "`rescue` handles failure; this is ?T, handled with `or` or a bind", type);
        return simple(LUDO_TYPE_INVALID);
    }
    if (tkind(c, type) != LUDO_TYPE_FALLIBLE) {
        report(c, operand, "bootstrap:check-not-fallible",
               "`rescue` applies only where a fallible value is produced", operand);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id inner = type_at(c, type)->inner;
    ludo_type_id error = type_at(c, type)->error;
    ludo_ast_kind kind = kind_of(c, tail);
    if (kind == LUDO_AST_RETURN) {
        /* ch1 7.14.1: bare propagation; ch2 10.7: into the same set only. */
        if (c->top_level) {
            check_exit(c, tail);
            return inner;
        }
        if (soft(c, c->result) || tkind(c, c->result) == LUDO_TYPE_UNIT) {
            return inner; /* ch2 10.8.1: with nothing to return, it only leaves */
        }
        if (tkind(c, c->result) != LUDO_TYPE_FALLIBLE) {
            report(c, tail, "bootstrap:check-propagation",
                   "`rescue return` propagates the failure, so a function that returns a value "
                   "must be fallible",
                   0);
        } else if (type_at(c, c->result)->error != error) {
            report(c, operand, "bootstrap:check-error-set-mismatch",
                   "propagation keeps the error set; convert it explicitly", operand);
        }
    } else if (kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE) {
        check_jump(c, tail);
    } else if (kind == LUDO_AST_HANDLER) {
        scope outer = enter_scope(c);
        bind(c, tail, error, false, false);
        ludo_node_id block = first(c, tail);
        check_block(c, block);
        leave_scope(c, outer);
        if (!block_diverges(c, block)) {
            report(c, tail, "bootstrap:check-handler-falls-through",
                   "a handler block must diverge: it has no value to yield", tail);
        }
    } else {
        ludo_type_id got = check_expr(c, tail, inner);
        if (!assignable(c, got, inner)) {
            report(c, tail, "bootstrap:check-mismatch",
                   "the default does not have the success type", tail);
        }
    }
    return inner;
}

/* ---- Casts, indexing and literals ------------------------------------------ */

static bool names_char(const checker *c, ludo_node_id target) {
    return kind_of(c, target) == LUDO_AST_NAMED_TYPE && named(c, first(c, target), "char");
}

/* ch1 3.2.2: a literal under `as` has the target's type, or its base's where the
   target is a distinct number. */
static ludo_type_id check_literal_cast(checker *c, ludo_node_id id, ludo_node_id operand,
                                       ludo_type_id to) {
    if (soft(c, to)) {
        return to;
    }
    ludo_type_id base = tkind(c, to) == LUDO_TYPE_DISTINCT ? type_at(c, to)->inner : to;
    if (!is_numeric(c, base)) {
        report_type(c, id, "bootstrap:check-cast", "a numeric literal has no cast to this type",
                    to);
        return simple(LUDO_TYPE_INVALID);
    }
    return soft(c, check_expr(c, operand, base)) ? simple(LUDO_TYPE_INVALID) : to;
}

/* ch2 2.9: the legal pairs. Each is total, so none is a fault site. */
static ludo_type_id check_cast(checker *c, ludo_node_id id) {
    ludo_node_id operand = first(c, id);
    ludo_node_id target = next(c, operand);
    if (is_numeric_literal(c, operand)) {
        ludo_type_id type =
            names_char(c, target) ? simple(LUDO_TYPE_CHAR) : resolve_type(c, target);
        return check_literal_cast(c, id, operand, type);
    }
    ludo_type_id from = check_expr(c, operand, 0);
    if (names_char(c, target) && is_integer(c, from)) {
        report_type(c, id, "bootstrap:check-cast",
                    "an integer is not always a char: use `char.from_u32`, which yields ?char",
                    from);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id to = resolve_type(c, target);
    if (soft(c, from) || soft(c, to)) {
        return soft(c, from) ? from : to;
    }
    bool legal = (is_numeric(c, from) && is_numeric(c, to)) ||
                 (tkind(c, from) == LUDO_TYPE_CHAR && tkind(c, to) == LUDO_TYPE_U32) ||
                 (tkind(c, from) == LUDO_TYPE_DISTINCT && type_at(c, from)->inner == to) ||
                 (tkind(c, to) == LUDO_TYPE_DISTINCT && type_at(c, to)->inner == from) ||
                 (from == to && tkind(c, from) != LUDO_TYPE_BOOL);
    if (!legal) {
        report_type(c, id, "bootstrap:check-cast", "no cast exists from this type to that one",
                    from);
        return simple(LUDO_TYPE_INVALID);
    }
    return to;
}

static bool is_range(const checker *c, ludo_node_id id) {
    while (kind_of(c, id) == LUDO_AST_GROUP) {
        id = first(c, id);
    }
    return kind_of(c, id) == LUDO_AST_BINARY &&
           (token_kind(c, id) == LUDO_TOK_RANGE || token_kind(c, id) == LUDO_TOK_REV_RANGE);
}

/* xs[i] and xs[a..<b] (ch3 6.10-6.11). A declaration indexed is a constant's
   element, or a generic being instantiated, which is a later band's. A persist
   is a local where it may be named, and an error where it may not. */
static ludo_type_id check_index(checker *c, ludo_node_id id) {
    ludo_node_id base = first(c, id);
    ludo_node_id index = first(c, next(c, base));
    if (!names_const(c, base) &&
        ((kind_of(c, base) == LUDO_AST_IDENT && lookup_local(c, base) == NULL &&
          lookup_decl(c, base) != 0 && kind_of(c, lookup_decl(c, base)) != LUDO_AST_PERSIST) ||
         (kind_of(c, base) == LUDO_AST_MEMBER && module_receiver(c, first(c, base)) != NULL &&
          find_qualified(c, first(c, base), base) != 0))) {
        return pending(c);
    }
    ludo_type_id type = check_expr(c, base, 0);
    if (soft(c, type)) {
        return type;
    }
    if (tkind(c, type) == LUDO_TYPE_STRING) {
        return pending(c); /* comparing text: not in the program */
    }
    if (!has_elements(c, type)) {
        report_type(c, id, "bootstrap:check-index", "this type has no elements to index", type);
        return simple(LUDO_TYPE_INVALID);
    }
    if (index == 0 || next(c, index) != 0) {
        report(c, id, "bootstrap:check-index", "an index is one value", base);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id place = simple(LUDO_TYPE_USIZE);
    size_t since = c->event_count;
    ludo_type_id got =
        check_expr(c, index, is_range(c, index) ? wrap(c, LUDO_TYPE_RANGE, place) : place);
    check_view_kept(c, base, since);
    if (soft(c, got)) {
        return got;
    }
    if (tkind(c, got) == LUDO_TYPE_REV_RANGE) {
        /* ch1 7.7.3 */
        report(c, index, "bootstrap:check-index", "a descending range does not slice", base);
        return simple(LUDO_TYPE_INVALID);
    }
    if (tkind(c, got) == LUDO_TYPE_RANGE && type_at(c, got)->inner == place) {
        return wrap(c, LUDO_TYPE_VIEW, type_at(c, type)->inner);
    }
    if (got != place) {
        report_type(c, index, "bootstrap:check-index", "an index is a usize", /* ch2 2.3 */
                    tkind(c, got) == LUDO_TYPE_RANGE ? type_at(c, got)->inner : got);
        return simple(LUDO_TYPE_INVALID);
    }
    return type_at(c, type)->inner;
}

/* One item's value against the place it fills. */
static void check_item(checker *c, ludo_node_id value, ludo_type_id want) {
    ludo_type_id read = c->inferred ? c->facts[value].type : 0;
    ludo_type_id got = read != 0 ? read : check_expr(c, value, want);
    if (!widens(c, got, want) && !assignable(c, got, want)) {
        report(c, value, "bootstrap:check-mismatch", "this item does not have the type it fills",
               value);
    }
    check_scratch_escape(c, value, want);
    consume(c, value, want, false);
}

static void report_fill_arm(checker *c, ludo_node_id item, ludo_type_id type) {
    report_type(c, item, "bootstrap:check-fill-arm",
                "the fill arm `[_] = v` is for a fixed array only", type);
}

/* An item of a struct literal written `name = value`, or false once reported. */
static bool check_named_item(checker *c, ludo_node_id item, ludo_type_id type) {
    ludo_ast_kind kind = kind_of(c, item);
    if (kind == LUDO_AST_ERROR) {
        return false;
    }
    if (is_fill_arm(c, item)) {
        report_fill_arm(c, item, type);
        return false;
    }
    if (kind != LUDO_AST_NAMED_ITEM) {
        report_type(c, item, "bootstrap:check-literal-item",
                    "a struct literal names each field: `field = value`", type);
        return false;
    }
    return true;
}

static void check_repeated_item(checker *c, ludo_node_id begin, ludo_node_id item) {
    for (ludo_node_id it = begin; it != item; it = next(c, it)) {
        if (kind_of(c, it) == LUDO_AST_NAMED_ITEM && same_name(c, it, item)) {
            report(c, item, "bootstrap:check-duplicate", "this field is already written", item);
            return;
        }
    }
}

/* The literal of a facade's struct (ch6 4.5.3, 5.2.8), by the same rules. */
static void check_facade_literal(checker *c, ludo_node_id id, ludo_node_id item,
                                 ludo_type_id type) {
    ludo_facade_type owner = type_at(c, type)->facade;
    ludo_node_id begin = item;
    uint32_t written = 0;
    ludo_node_id text = 0; /* the one field that holds a view (ch3 6.3.2) */
    size_t taken = 0;      /* and the event count when it was read */
    for (; item != 0; item = next(c, item)) {
        uint32_t index = 0;
        ludo_type_id field = 0;
        if (!check_named_item(c, item, type)) {
            return;
        }
        if (!find_facade_field(c, owner, item, &index, &field)) {
            if (ludo_facade_types[owner].open) {
                (void)pending(c); /* an envelope, a filter, a clip */
            } else {
                report(c, item, "bootstrap:check-unknown-field", "the type declares no such field",
                       item);
            }
            (void)check_expr(c, first(c, item), simple(LUDO_TYPE_INVALID));
            continue;
        }
        check_repeated_item(c, begin, item);
        written |= (uint32_t)1 << index;
        c->facts[item].ref = LUDO_REF_FIELD;
        c->facts[item].index = index;
        c->facts[item].type = field;
        check_item(c, first(c, item), field);
        if (carries_view(c, field)) {
            text = first(c, item);
            taken = c->event_count;
        }
    }
    if (text != 0) {
        check_view_kept(c, text, taken);
    }
    for (size_t i = 0; i < LUDO_FIELD_COUNT; i++) {
        if ((ludo_facade_types[owner].required & ~written & ((uint32_t)1 << i)) != 0) {
            words field = {ludo_facade_fields[i].name, strlen(ludo_facade_fields[i].name)};
            report_text(c, id, "bootstrap:check-missing-field",
                        "this field has no default, so the literal writes it", field, field);
        }
    }
}

/* ch3 5.6, 5.7: named fields only, and only a defaulted one is left out. */
static void check_struct_literal(checker *c, ludo_node_id id, ludo_node_id item,
                                 ludo_type_id type) {
    ludo_node_id decl = type_at(c, type)->decl;
    ludo_node_id begin = item;
    for (; item != 0; item = next(c, item)) {
        if (!check_named_item(c, item, type)) {
            return;
        }
        uint32_t index = 0;
        ludo_node_id field = find_field(c, decl, item, &index);
        if (field == 0) {
            report(c, item, "bootstrap:check-unknown-field", "the type declares no such field",
                   item);
            (void)check_expr(c, first(c, item), simple(LUDO_TYPE_INVALID));
            continue;
        }
        check_repeated_item(c, begin, item);
        c->facts[item].ref = LUDO_REF_FIELD;
        c->facts[item].target = field;
        c->facts[item].index = index;
        c->facts[item].type = c->facts[field].type;
        check_item(c, first(c, item), c->facts[field].type);
    }
    for (ludo_node_id field = first(c, child_of_kind(c, decl, LUDO_AST_STRUCT)); field != 0;
         field = next(c, field)) {
        bool written = next(c, first(c, field)) != 0; /* its default is */
        for (ludo_node_id it = begin; it != 0 && !written; it = next(c, it)) {
            written = kind_of(c, it) == LUDO_AST_NAMED_ITEM && same_name(c, it, field);
        }
        if (!written) {
            report(c, id, "bootstrap:check-missing-field",
                   "this field has no default, so the literal writes it", field);
        }
    }
}

/* ch3 5.10-5.10.5: exactly N items, or fewer and a fill arm written last. */
static void check_array_literal(checker *c, ludo_node_id id, ludo_node_id item, ludo_type_id type) {
    ludo_type_id element = type_at(c, type)->inner;
    uint64_t length = type_at(c, type)->length;
    uint64_t count = 0;
    bool filled = false;
    for (; item != 0; item = next(c, item)) {
        ludo_ast_kind kind = kind_of(c, item);
        if (kind == LUDO_AST_ERROR) {
            return;
        }
        if (filled) {
            report_type(c, item, "bootstrap:check-fill-arm",
                        "the fill arm `[_] = v` is written once, and last", type);
            return;
        }
        if (is_fill_arm(c, item)) {
            filled = true;
            check_item(c, next(c, first(c, item)), element);
            if (move_only(c, element)) {
                report_type(c, item, "bootstrap:check-fill-arm",
                            "a container is not copied, so it cannot fill an array", element);
            }
            continue;
        }
        if (kind == LUDO_AST_KEYED_ITEM || kind == LUDO_AST_NAMED_ITEM) {
            report_type(c, item, "bootstrap:check-literal-item",
                        "an array literal takes bare items and one fill arm `[_] = v`", type);
            return;
        }
        count++;
        check_item(c, item, element);
    }
    if (count > length || (count < length && !filled)) {
        report_type(c, id, "bootstrap:check-literal-arity",
                    "the literal does not supply this many items; `[_] = v` fills the rest", type);
    }
}

/* ch3 6.3.4: a literal where a view is expected is an array of as many elements
   as it has items, which the view then lends. Its elements are stored places, so
   none is a view (ch3 6.3). */
static ludo_type_id check_viewed_literal(checker *c, ludo_node_id id, ludo_node_id item,
                                         ludo_type_id view) {
    uint64_t length = 0;
    ludo_type_id element = stored(c, id, 0, type_at(c, view)->inner);
    if (soft(c, element)) {
        return element;
    }
    for (ludo_node_id it = item; it != 0; it = next(c, it)) {
        if (is_fill_arm(c, it)) {
            report_fill_arm(c, it, view);
            return simple(LUDO_TYPE_INVALID);
        }
        length++;
    }
    ludo_type_id array =
        intern(c, (ludo_type){.kind = LUDO_TYPE_ARRAY, .inner = element, .length = length});
    check_array_literal(c, id, item, array);
    return array;
}

/* Whether what is written before a `{` names a value: a local or a constant, a
   part of one, or a variant. A name nothing declares is neither value nor type. */
static bool names_value(checker *c, ludo_node_id id) {
    size_t members = 0;
    ludo_node_id name = 0; /* the member next to the root */
    while (kind_of(c, id) == LUDO_AST_MEMBER || kind_of(c, id) == LUDO_AST_BRACKET) {
        if (kind_of(c, id) == LUDO_AST_MEMBER) {
            name = id;
            members++;
        }
        id = first(c, id);
    }
    if (kind_of(c, id) != LUDO_AST_IDENT) {
        return false;
    }
    if (lookup_local(c, id) != NULL) {
        return true;
    }
    ludo_node_id decl = lookup_decl(c, id);
    if (decl == 0) {
        decl = find_qualified(c, id, name);
        members -= decl != 0 ? 1u : 0u;
    }
    return decl != 0 && (members != 0 || kind_of(c, decl) != LUDO_AST_TYPE_DECL);
}

static ludo_type_id check_aggregate(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id item = first(c, id);
    ludo_type_id type = expected;
    if ((at(c, id)->flags & LUDO_AST_PREFIXED) != 0) {
        if (names_value(c, item) && report_joined(c, id)) {
            return simple(LUDO_TYPE_INVALID);
        }
        ludo_ast_kind prefix = kind_of(c, item);
        type = prefix == LUDO_AST_IDENT ||
                       (prefix == LUDO_AST_MEMBER && kind_of(c, first(c, item)) == LUDO_AST_IDENT)
                   ? resolve_type(c, item)
                   : pending(c);
        c->facts[item].type = type;
        item = next(c, item);
    }
    while (type != 0 && tkind(c, type) == LUDO_TYPE_OPTIONAL) {
        type = type_at(c, type)->inner; /* ch2 9.11: injected after typing */
    }
    if (type == 0) {
        /* ch3 5.3 */
        report(c, id, "bootstrap:check-untyped-literal",
               "nothing here fixes what this literal builds; annotate the binding", 0);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id unready = c->constant ? demand_values(c, type) : 0;
    if (unready != 0) {
        return unready;
    }
    ludo_type_kind kind = tkind(c, type);
    if (kind == LUDO_TYPE_STRUCT) {
        if (scope_of(c, id)->explicit_module && (at(c, id)->flags & LUDO_AST_PREFIXED) == 0) {
            /* ch1 11.3 entry 2. An array type has no name to ask for. */
            report_type(c, id, "bootstrap:check-explicit-literal",
                        "an #explicit module writes a struct literal's type name", type);
        }
        check_struct_literal(c, id, item, type);
    } else if (kind == LUDO_TYPE_ARRAY) {
        check_array_literal(c, id, item, type);
    } else if (kind == LUDO_TYPE_VIEW) {
        return check_viewed_literal(c, id, item, type);
    } else if (kind == LUDO_TYPE_LIST) {
        /* ch3 5.5 */
        report_type(c, id, "bootstrap:check-list-literal",
                    "a List needs an allocator: write `List.from(allocator, {...})`", type);
        return simple(LUDO_TYPE_INVALID);
    } else if (kind == LUDO_TYPE_FACADE &&
               (ludo_facade_types[type_at(c, type)->facade].required |
                ludo_facade_types[type_at(c, type)->facade].defaulted) != 0) {
        if (scope_of(c, id)->explicit_module) {
            return pending(c); /* ch1 11.3 asks for a name the grammar cannot put here */
        }
        check_facade_literal(c, id, item, type);
    } else if (is_facade(c, type, LUDO_FACADE_PAINT)) {
        return pending(c); /* a Texture's literal */
    } else if (kind == LUDO_TYPE_TEXTBUF && item == 0) {
        return type; /* ch2 17.6: both fields have a default */
    } else if (kind == LUDO_TYPE_TEXTBUF || kind == LUDO_TYPE_VEC2 || kind == LUDO_TYPE_IVEC2) {
        return pending(c); /* a buffer's fields: not in the program */
    } else if (!soft(c, type)) {
        report_type(c, id, "bootstrap:check-mismatch", "a `{...}` literal cannot build this type",
                    type);
        return simple(LUDO_TYPE_INVALID);
    }
    return type;
}

static ludo_type_id check_expr_kind(checker *c, ludo_node_id id, ludo_type_id expected) {
    switch (kind_of(c, id)) {
    case LUDO_AST_LITERAL:
        return check_literal(c, id, expected);
    case LUDO_AST_IDENT:
        return check_ident(c, id, expected);
    case LUDO_AST_GROUP:
        return check_expr(c, first(c, id), expected);
    case LUDO_AST_BINARY:
        return check_binary(c, id, expected);
    case LUDO_AST_UNARY:
        return check_unary(c, id, expected);
    case LUDO_AST_MEMBER:
        return check_member(c, id);
    case LUDO_AST_OPTIONAL_MEMBER:
        return check_optional_member(c, id);
    case LUDO_AST_CALL:
        return check_call(c, id, expected);
    case LUDO_AST_MARK:
        return check_mark(c, id);
    case LUDO_AST_RESCUE:
        return check_rescue(c, id, expected);
    case LUDO_AST_DISCARD:
        report(c, id, "bootstrap:check-discard-value", "`_` discards a value and is never one", id);
        return simple(LUDO_TYPE_INVALID);
    case LUDO_AST_ERROR:
        return simple(LUDO_TYPE_INVALID); /* reported by the parser */
    case LUDO_AST_CAST:
        return check_cast(c, id);
    case LUDO_AST_BRACKET:
        return check_index(c, id);
    case LUDO_AST_AGGREGATE:
        return check_aggregate(c, id, expected);
    case LUDO_AST_DEREF:
    case LUDO_AST_ROOT:
    case LUDO_AST_NAMED_ITEM:
    case LUDO_AST_KEYED_ITEM:
    case LUDO_AST_HANDLER:
    case LUDO_AST_FALLIBLE_TYPE:
    case LUDO_AST_MODULE:
    case LUDO_AST_EXPLICIT:
    case LUDO_AST_LIBRARY:
    case LUDO_AST_USE:
    case LUDO_AST_ATTRIBUTE:
    case LUDO_AST_TYPE_DECL:
    case LUDO_AST_CONST:
    case LUDO_AST_FN:
    case LUDO_AST_EXTERN_FN:
    case LUDO_AST_EXTERN_ITEM:
    case LUDO_AST_PERSIST:
    case LUDO_AST_FRAME:
    case LUDO_AST_IMPL:
    case LUDO_AST_GENERIC_PARAMS:
    case LUDO_AST_GENERIC_PARAM:
    case LUDO_AST_CONSTRAINTS:
    case LUDO_AST_PARAMS:
    case LUDO_AST_PARAM:
    case LUDO_AST_RETURNS:
    case LUDO_AST_STRUCT:
    case LUDO_AST_FIELD:
    case LUDO_AST_ENUM:
    case LUDO_AST_VARIANT:
    case LUDO_AST_DISTINCT:
    case LUDO_AST_INTERFACE:
    case LUDO_AST_FN_TYPE:
    case LUDO_AST_NAMED_TYPE:
    case LUDO_AST_GENERIC_ARGS:
    case LUDO_AST_OPTIONAL_TYPE:
    case LUDO_AST_POINTER_TYPE:
    case LUDO_AST_VIEW_TYPE:
    case LUDO_AST_ARRAY_TYPE:
    case LUDO_AST_MUTABLE_TYPE:
    case LUDO_AST_BLOCK:
    case LUDO_AST_LET:
    case LUDO_AST_BINDINGS:
    case LUDO_AST_ASSIGN:
    case LUDO_AST_COMPOUND_ASSIGN:
    case LUDO_AST_EXPR_STMT:
    case LUDO_AST_TAIL:
    case LUDO_AST_RETURN:
    case LUDO_AST_BREAK:
    case LUDO_AST_CONTINUE:
    case LUDO_AST_DEFER:
    case LUDO_AST_MODIFIER:
    case LUDO_AST_IF:
    case LUDO_AST_BRANCH:
    case LUDO_AST_WHILE:
    case LUDO_AST_FOR:
    case LUDO_AST_BIND_CONDITION:
    case LUDO_AST_UNSAFE:
    case LUDO_AST_MATCH:
    case LUDO_AST_ARM:
    case LUDO_AST_PATTERN_IDENT:
    case LUDO_AST_PATTERN_VARIANT:
    case LUDO_AST_PATTERN_QUALIFIED:
    case LUDO_AST_PATTERN_STRUCT:
    case LUDO_AST_PATTERN_FIELD:
    case LUDO_AST_PATTERN_LITERAL:
    case LUDO_AST_PATTERN_DISCARD:
        /* Dereferences and the bare $. root are later bands'. */
        return pending(c);
    }
    return pending(c);
}

/* An expression in one of the two places a returned group may appear. */
static ludo_type_id check_grouped(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_type_id type = check_expr_kind(c, id, expected);
    if (tkind(c, type) == LUDO_TYPE_PENDING) {
        c->pending = true; /* this declaration depends on what a later band decides */
    }
    c->facts[id].type = type;
    return type;
}

static ludo_type_id check_expr(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_type_id type = check_grouped(c, id, expected);
    if (tkind(c, type) == LUDO_TYPE_GROUP) {
        /* ch3 14.1-14.2 */
        report(c, id, "bootstrap:check-group",
               "a returned group has no type: destructure it, `a, b := f()`, or return it", id);
        type = simple(LUDO_TYPE_INVALID);
        c->facts[id].type = type;
    }
    return type;
}

/* ---- Statements ----------------------------------------------------------- */

static void check_statement(checker *c, ludo_node_id id);

static bool is_panic_call(const checker *c, ludo_node_id id) {
    if (kind_of(c, id) != LUDO_AST_CALL) {
        return false;
    }
    ludo_node_id callee = first(c, id);
    return kind_of(c, callee) == LUDO_AST_MEMBER && kind_of(c, first(c, callee)) == LUDO_AST_ROOT &&
           named(c, callee, "panic");
}

/* ch1 6.7.2: structural, never a walk into a nested block for a value. */
static bool diverges(const checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_RETURN || kind == LUDO_AST_ERROR) {
        return true; /* an error node was reported by the parser; not twice */
    }
    if (kind == LUDO_AST_BREAK || kind == LUDO_AST_CONTINUE) {
        return true; /* only inside a loop, which check-no-loop enforces */
    }
    if (kind == LUDO_AST_EXPR_STMT) {
        return is_panic_call(c, first(c, id));
    }
    if (kind == LUDO_AST_IF) {
        bool has_else = false;
        for (ludo_node_id branch = first(c, id); branch != 0; branch = next(c, branch)) {
            ludo_node_id head = first(c, branch);
            has_else = kind_of(c, head) == LUDO_AST_BLOCK;
            if (!block_diverges(c, has_else ? head : next(c, head))) {
                return false;
            }
        }
        return has_else;
    }
    if (kind == LUDO_AST_MATCH) {
        bool any = false;
        for (ludo_node_id arm = next(c, first(c, id)); arm != 0; arm = next(c, arm)) {
            any = true;
            if (!block_diverges(c, next(c, first(c, arm)))) {
                return false;
            }
        }
        return any;
    }
    return false; /* a loop never diverges, whatever its condition */
}

static bool block_diverges(const checker *c, ludo_node_id block) {
    ludo_node_id last = 0;
    for (ludo_node_id it = first(c, block); it != 0; it = next(c, it)) {
        last = it;
    }
    return last != 0 && diverges(c, last);
}

/* A condition that is an expression, not a bind. */
static void check_bool_condition(checker *c, ludo_node_id id) {
    ludo_type_id type = check_expr(c, id, simple(LUDO_TYPE_BOOL));
    if (!assignable(c, type, simple(LUDO_TYPE_BOOL))) {
        /* ch2 16.4: conditions are bool only, no truthiness. */
        report_type(c, id, "bootstrap:check-condition", "a condition must be bool", type);
    }
}

/* ch3 7.4.3: a bound view needs an origin that is still there afterwards. */
static origins bound_origins(checker *c, ludo_node_id init, ludo_type_id type) {
    if (soft(c, c->facts[init].type)) {
        return (origins){0};
    }
    if (!carries_view(c, type)) {
        return move_only(c, type) || is_facade(c, type, LUDO_FACADE_SCRATCH)
                   ? arenas(c, derive(c, init)) /* ch3 7.5 */
                   : (origins){0};
    }
    origins from = derive(c, init);
    if (from.temporary) {
        report(c, init, "bootstrap:check-temporary-view",
               "this view reads a value no binding holds; bind the value first", 0);
    }
    return from;
}

/* What a binding condition binds, read before the name is in scope. */
typedef struct condition_bind {
    ludo_node_id def; /* 0 for a plain bool condition, which binds nothing */
    ludo_type_id type;
    bool mutable_place;
    origins from;
} condition_bind;

/* ch2 9.8: `e := <?T>` binds e: T. The caller decides where e is in scope. */
static condition_bind check_condition(checker *c, ludo_node_id id) {
    if (kind_of(c, id) != LUDO_AST_BIND_CONDITION) {
        check_bool_condition(c, id);
        return (condition_bind){0};
    }
    ludo_node_id init = first(c, id);
    ludo_type_id type = check_expr(c, init, 0);
    condition_bind bound = {.def = id, .type = type};
    if (soft(c, type)) {
        return bound;
    }
    if (tkind(c, type) != LUDO_TYPE_OPTIONAL) {
        report_type(c, init, "bootstrap:check-condition", "a condition binds only from a ?T", type);
        bound.type = simple(LUDO_TYPE_INVALID);
        return bound;
    }
    bound.type = type_at(c, type)->inner;
    bound.mutable_place = is_view(c, bound.type) && writable(c, init); /* ch3 6.8 */
    bound.from = bound_origins(c, init, bound.type);
    consume(c, init, bound.type, false); /* ch3 3.1.1: the payload moves out */
    return bound;
}

static void bind_condition(checker *c, condition_bind bound) {
    if (bound.def != 0) {
        bind(c, bound.def, bound.type, bound.mutable_place, false);
        derives(c, bound.from);
    }
}

/* ch1 6.3, ch3 14.2-14.3: a returned group is taken apart whole. */
static void check_destructure(checker *c, ludo_node_id bindings, ludo_node_id init) {
    ludo_type_id type = check_grouped(c, init, 0);
    const ludo_type *group = type_at(c, type);
    bool grouped = group->kind == LUDO_TYPE_GROUP;
    if (!grouped && !soft(c, type)) {
        report(c, init, "bootstrap:check-group", "this yields one value, so it binds one name",
               init);
    } else if (grouped && child_count(c, bindings) != group->param_count) {
        report(c, bindings, "bootstrap:check-group",
               "destructuring names every returned value, or `_`", init);
        grouped = false;
    }
    ludo_type_id other = grouped || soft(c, type) ? type : simple(LUDO_TYPE_INVALID);
    size_t i = 0;
    for (ludo_node_id it = first(c, bindings); it != 0; it = next(c, it), i++) {
        ludo_type_id part = grouped ? group->params[i] : other;
        if (kind_of(c, it) == LUDO_AST_IDENT) {
            origins from = bound_origins(c, init, part);
            bind(c, it, part, is_view(c, part) && writable(c, init), false);
            derives(c, from);
        }
    }
}

/* Whether a value of this type holds one of kind, and by which fields. A
   type's parts are searched once per search, so a List of itself ends it. */
static bool reaches(checker *c, ludo_type_id type, ludo_type_kind kind, spelling *out) {
    const ludo_type *t = type_at(c, type);
    while (t->kind != kind && one_inner(t->kind) && t->kind != LUDO_TYPE_HANDLE) {
        t = type_at(c, t->inner);
    }
    if (t->kind == LUDO_TYPE_FALLIBLE) {
        return reaches(c, t->inner, kind, out) || reaches(c, t->error, kind, out);
    }
    if (t->kind == kind || (t->kind != LUDO_TYPE_STRUCT && t->kind != LUDO_TYPE_ENUM) ||
        c->settled[t->decl].searched == c->searches) {
        return t->kind == kind;
    }
    c->settled[t->decl].searched = c->searches;
    ludo_node_id body = at(c, t->decl)->last_child;
    bool field = kind_of(c, body) == LUDO_AST_STRUCT;
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        size_t before = out->length;
        size_t count = 0;
        const char *text = text_of(c, part, &count);
        append(out, ".", 1);
        append(out, text, count);
        for (ludo_node_id it = field ? part : first(c, part); it != 0;
             it = field ? 0 : next(c, it)) {
            if (reaches(c, c->facts[it].type, kind, out)) {
                return true;
            }
        }
        out->length = before;
    }
    return false;
}

/* Whether what name holds reaches one of kind; out is then its field path. */
static bool holds(checker *c, ludo_node_id name, ludo_type_id type, ludo_type_kind kind,
                  spelling *out) {
    words root = words_of(c, name);
    append(out, root.text, root.length);
    c->searches++;
    return reaches(c, type, kind, out);
}

/* ch5 3.7: neither a top-level binding nor a persist holds a Target. */
static ludo_type_id held(checker *c, ludo_node_id at_node, ludo_node_id name, ludo_type_id type) {
    spelling path = {0};
    if (!holds(c, name, type, LUDO_TYPE_TARGET, &path)) {
        return type;
    }
    report_text(c, at_node, "bootstrap:check-stored-target",
                "the runner lends a `Target` to one frame, so nothing outside it holds one",
                spelled(&path), words_of(c, name));
    return simple(LUDO_TYPE_INVALID);
}

static void check_binding(checker *c, ludo_node_id id) {
    ludo_node_id bindings = first(c, id);
    ludo_node_id type_node = next(c, bindings);
    ludo_node_id init = next(c, type_node);
    if (init == 0) {
        init = type_node;
        type_node = 0;
    }
    if (child_count(c, bindings) != 1) {
        if (type_node != 0) {
            (void)check_expr(c, init, 0);
            (void)pending(c); /* one annotation over several names: no such form */
            return;
        }
        check_destructure(c, bindings, init);
        return;
    }
    ludo_node_id name = first(c, bindings);
    ludo_type_id type;
    bool mutable_place = false;
    if (type_node != 0) {
        mutable_place = kind_of(c, type_node) == LUDO_AST_MUTABLE_TYPE;
        type = resolve_type(c, type_node);
        ludo_type_id got = check_expr(c, init, type);
        if (!assignable(c, got, type)) {
            report(c, init, "bootstrap:check-mismatch",
                   "the initialiser does not have the annotated type", name);
        } else if (mutable_place && is_view(c, type) && !writable(c, init)) {
            report(c, init, "bootstrap:check-unmarked-mutation",
                   "a writable view needs the mark after its origin's name", name);
        }
    } else {
        if (scope_of(c, id)->explicit_module && kind_of(c, name) == LUDO_AST_IDENT) {
            /* ch1 11.3 entry 1. A destructuring has no typed form to ask for. */
            report(c, name, "bootstrap:check-explicit-binding",
                   "an #explicit module writes every binding's type", name);
        }
        type = check_expr(c, init, 0);
        if (tkind(c, type) == LUDO_TYPE_UNIT) {
            report(c, init, "bootstrap:check-mismatch", "this call returns nothing to bind", name);
            type = simple(LUDO_TYPE_INVALID);
        }
        mutable_place = is_view(c, type) && writable(c, init); /* ch3 6.8 */
    }
    if (c->statement == id) {
        type = held(c, init, name, type);
    }
    origins from = bound_origins(c, init, type);
    consume(c, init, type, false);
    if (kind_of(c, name) == LUDO_AST_IDENT) {
        bind(c, name, type, mutable_place, false);
        derives(c, from);
    }
}

static void check_let(checker *c, ludo_node_id id) {
    ludo_node_id enclosing = c->let; /* a handler's block binds inside a binding */
    c->let = id;
    check_binding(c, id);
    c->let = enclosing;
}

/* ch5 4.1.4: a persist is a place that outlives the frame, not a local, so
   replacing it whole is a write into it. */
static void report_unmarked_persist(checker *c, ludo_node_id target) {
    report(c, target, "bootstrap:check-unmarked-mutation",
           "a `persist` outlives the frame, so replacing it needs the mark: `name! = value`",
           target);
}

/* Why this local cannot be rebound, unless it can. */
static void check_rebindable(checker *c, const local *entry, ludo_node_id target) {
    if (entry->persistent) {
        report_unmarked_persist(c, target);
    } else if (entry->constant) {
        report_constant(c, target, target);
    } else if (entry->element) {
        report(c, target, "bootstrap:check-immutable",
               "an element is written through its mark: `x! = value`", target);
    } else if (entry->parameter) {
        report(c, target, "bootstrap:check-immutable",
               "a parameter is never rebound; a ! parameter is written through its mark", target);
    }
}

/* ch2 12.2.1: a local is rebound whole without a mark; writing into a place
   needs the mark at its root, and a parameter is never rebound. */
static ludo_type_id check_target(checker *c, ludo_node_id target) {
    if (kind_of(c, target) == LUDO_AST_IDENT) {
        ludo_type_id type = check_expr(c, target, 0);
        local *entry = lookup_local(c, target);
        if (entry != NULL) {
            check_rebindable(c, entry, target);
        } else if (!soft(c, type)) {
            report(c, target, "bootstrap:check-immutable", "only a local binding is rebound",
                   target);
        }
        return type;
    }
    bool marked = false;
    ludo_node_id root = place_root(c, target, &marked);
    ludo_type_id type = check_expr(c, target, 0);
    if (soft(c, type)) {
        return type;
    }
    if (root == 0 || c->facts[target].ref == LUDO_REF_LEN ||
        (kind_of(c, target) == LUDO_AST_BRACKET && carries_view(c, type))) {
        /* A length and a slice are computed, not stored. */
        report(c, target, "bootstrap:check-not-a-place", "this cannot be assigned to", target);
    } else if (!marked) {
        report(c, target, "bootstrap:check-unmarked-mutation",
               "writing into a place needs the mark after its root", root);
    }
    return type;
}

/* name = value: the local is replaced whole (ch2 12.2.1), so what it held is
   gone and what derived from that dies (ch3 7.1.1), and it is alive again. */
static void check_rebind(checker *c, ludo_node_id target, ludo_node_id value) {
    const local *named_local = lookup_local(c, target);
    size_t index = (size_t)(named_local - c->locals);
    ludo_type_id type = named_local->type;
    c->facts[target].ref = named_local->persistent ? LUDO_REF_DECL : LUDO_REF_LOCAL;
    c->facts[target].target = named_local->def;
    c->facts[target].type = type;
    check_rebindable(c, named_local, target);
    ludo_type_id got = check_expr(c, value, type);
    if (!assignable(c, got, type)) {
        report(c, value, "bootstrap:check-mismatch", "the value does not have the place's type",
               value);
    }
    origins from = bound_origins(c, value, type);
    consume(c, value, type, false);
    local *entry = &c->locals[index];
    if (is_view(c, type) && entry->mutable_place && !writable(c, value) && !soft(c, got)) {
        report(c, value, "bootstrap:check-unmarked-mutation",
               "a writable view needs the mark after its origin's name", target);
    }
    check_lent(c, target, entry);
    if (entry->parameter) {
        return;
    }
    kill(c, entry->def, target, DEAD_REBOUND);
    if (entry->tracked && remember(c, &c->takes, &c->take_count, &c->take_capacity, index, entry)) {
        record(c, EVENT_TAKE, entry->def, target);
        entry->dead = ALIVE;
        entry->reported = false;
        entry->origins = from.ids;
        entry->origin_count = from.count;
    }
}

static void check_assign(checker *c, ludo_node_id id) {
    ludo_node_id target = first(c, id);
    ludo_node_id value = next(c, target);
    if (kind_of(c, target) == LUDO_AST_DISCARD) {
        (void)check_expr(c, value, 0); /* ch1 2.2: any value, must-use or not */
        return;
    }
    if (kind_of(c, id) == LUDO_AST_ASSIGN && kind_of(c, target) == LUDO_AST_IDENT &&
        lookup_local(c, target) != NULL) {
        check_rebind(c, target, value);
        return;
    }
    ludo_type_id type = check_target(c, target);
    if (kind_of(c, id) == LUDO_AST_COMPOUND_ASSIGN) {
        static const ludo_token_kind ops[] = {LUDO_TOK_PLUS, LUDO_TOK_MINUS, LUDO_TOK_STAR,
                                              LUDO_TOK_SLASH, LUDO_TOK_PERCENT};
        ludo_token_kind op = token_kind(c, id);
        size_t index = (size_t)op - (size_t)LUDO_TOK_PLUS_EQ;
        ludo_type_id hint = op == LUDO_TOK_STAR_EQ && tkind(c, type) == LUDO_TYPE_VEC2
                                ? simple(LUDO_TYPE_F32)
                                : type;
        ludo_type_id got = check_expr(c, value, hint);
        if (index < sizeof ops / sizeof ops[0]) {
            (void)arithmetic(c, id, ops[index], type, got); /* ch1 6.5: a = a op b */
        }
        return;
    }
    ludo_type_id got = check_expr(c, value, type);
    bool field = kind_of(c, target) == LUDO_AST_MEMBER;
    if (!(field && widens(c, got, type)) && !assignable(c, got, type)) {
        report(c, value, "bootstrap:check-mismatch", "the value does not have the place's type",
               value);
    }
    check_scratch_escape(c, value, type);
    consume(c, value, type, false);
    bool marked = false;
    ludo_node_id root = place_root(c, target, &marked);
    local *entry = root != 0 ? lookup_local(c, root) : NULL;
    if (move_only(c, type) || tkind(c, type) == LUDO_TYPE_ARRAY) {
        check_lent(c, target, entry);
    }
    if (entry != NULL && carries_view(c, type)) {
        /* ch3 6.3.2: a descriptor's text, replaced. */
        origins from = bound_origins(c, value, type);
        for (size_t i = 0; i < from.count && entry->parameter; i++) {
            if (from.ids[i] != entry->def) {
                report(c, value, "bootstrap:check-view-escape",
                       "the caller keeps what is written through a `!` parameter, so a view "
                       "written there derives from that parameter",
                       root); /* ch3 7.1.3 */
                break;
            }
        }
        origins both = unite(c, (origins){entry->origins, entry->origin_count, false}, from);
        entry->origins = both.ids;
        entry->origin_count = both.count;
    }
}

/* ch2 10.6.1: a fallible function returns its success or its error set, and
   the static type of the value picks which. */
static ludo_type_id return_hint(const checker *c) {
    return tkind(c, c->result) == LUDO_TYPE_FALLIBLE ? type_at(c, c->result)->inner : c->result;
}

static bool returnable(checker *c, ludo_type_id got) {
    if (tkind(c, c->result) == LUDO_TYPE_FALLIBLE && got != c->result) {
        const ludo_type *fallible = type_at(c, c->result);
        return got == fallible->error || widens(c, got, fallible->inner) ||
               assignable(c, got, fallible->inner);
    }
    return widens(c, got, c->result) || assignable(c, got, c->result);
}

/* ch3 6.5-6.7: what a function returns as a view derives from its receiver,
   its first parameter, or from the constant blob, which derives from none. */
static void check_returned_view(checker *c, ludo_node_id value, ludo_type_id want) {
    ludo_type_id got = c->facts[value].type;
    bool failure = tkind(c, c->result) == LUDO_TYPE_FALLIBLE && got == type_at(c, c->result)->error;
    bool arena = move_only(c, got) && !carries_view(c, want);
    if ((!carries_view(c, want) && !arena) || soft(c, got) || failure) {
        return;
    }
    origins from = derive(c, value);
    from = arena ? arenas(c, from) : from;
    bool allowed = !from.temporary;
    for (size_t i = 0; i < from.count; i++) {
        allowed = allowed && from.ids[i] == c->receiver;
    }
    if (!allowed && arena) {
        report(c, value, "bootstrap:check-scratch-escape",
               "a container allocated from `Scratch` is returned only when that is the receiver, "
               "the first parameter",
               0); /* ch3 9.7.1 */
    } else if (!allowed) {
        report(c, value, "bootstrap:check-view-return",
               "a returned view derives from the receiver, the first parameter", 0);
    }
}

/* What a `return` moved is gone with the function: the text after it runs only
   where it did not return. from: the event count before the return. */
static void forget_moves(checker *c, size_t from) {
    for (size_t i = 0; i < c->local_count; i++) {
        if (c->locals[i].dead == DEAD_MOVED && c->locals[i].dead_at > from) {
            c->locals[i].dead = ALIVE;
        }
    }
    for (size_t e = from; e < c->event_count; e++) {
        if (c->events[e].kind == EVENT_KILL && c->events[e].why == DEAD_MOVED) {
            c->events[e].def = 0;
        }
    }
}

/* The values of a `return`, or a body's tail. */
static void check_returned(checker *c, ludo_node_id id, ludo_node_id value) {
    if (tkind(c, c->result) == LUDO_TYPE_GROUP && next(c, value) == 0 &&
        kind_of(c, value) == LUDO_AST_CALL) {
        /* ch3 14.2: `return g()` hands a whole group on, unchanged. */
        ludo_type_id got = check_grouped(c, value, 0);
        if (got != c->result && !soft(c, got)) {
            report(c, value, "bootstrap:check-group",
                   "this function returns a group: write every value, or call one that returns it",
                   value);
        } else {
            check_returned_view(c, value, c->result);
        }
        return;
    }
    bool grouped = tkind(c, c->result) == LUDO_TYPE_GROUP;
    size_t count = 0;
    for (ludo_node_id it = value; it != 0; it = next(c, it)) {
        count++;
    }
    if (count != (grouped ? type_at(c, c->result)->param_count : 1) && !soft(c, c->result)) {
        report(c, id, "bootstrap:check-arity",
               "this returns a different number of values from the signature", 0);
        return;
    }
    size_t i = 0;
    size_t start = c->event_count;
    size_t ends[16] = {0}; /* a group has no more (resolve_returns) */
    for (ludo_node_id it = value; it != 0; it = next(c, it), i++) {
        ludo_type_id want = grouped ? type_at(c, c->result)->params[i] : return_hint(c);
        ludo_type_id got = check_expr(c, it, want);
        if (grouped ? !widens(c, got, want) && !assignable(c, got, want) : !returnable(c, got)) {
            report(c, it, "bootstrap:check-mismatch", "this is not the function's return type", it);
            continue;
        }
        check_returned_view(c, it, want);
        consume(c, it, want, true);
        ends[i] = c->event_count;
    }
    i = 0;
    for (ludo_node_id it = value; it != 0; it = next(c, it), i++) {
        if (ends[i] != 0) {
            check_view_kept(c, it, ends[i]);
        }
    }
    forget_moves(c, start);
}

/* ch5 2.2.1: no function encloses the top level. */
static void check_exit(checker *c, ludo_node_id id) {
    report(c, id, "bootstrap:check-top-level-return",
           "top level is in no function, so there is nothing to return from", 0);
}

static void check_return(checker *c, ludo_node_id id) {
    ludo_node_id value = first(c, id);
    if (c->top_level) {
        check_exit(c, id);
        return;
    }
    if (value == 0) {
        if (tkind(c, c->result) != LUDO_TYPE_UNIT && !soft(c, c->result)) {
            report(c, id, "bootstrap:check-mismatch", "this function returns a value", id);
        }
        return;
    }
    check_returned(c, id, value);
}

/* ---- Patterns and match --------------------------------------------------- */

typedef struct coverage {
    bool all;
    bool refutable_nested; /* a payload pattern that could fail: not decided here */
    uint64_t tags;         /* variants an earlier arm matches whole */
    uint64_t partial;      /* variants only a refutable payload pattern has met */
    bool unknown;          /* a bare name was refused: what it meant to cover is not known */
} coverage;

static void variant_payload(checker *c, ludo_type_id scrutinee, ludo_node_id variant,
                            ludo_type_id *payload, size_t *count) {
    *count = 0;
    if (tkind(c, scrutinee) == LUDO_TYPE_OPTIONAL) {
        payload[(*count)++] = type_at(c, scrutinee)->inner;
        return;
    }
    for (ludo_node_id it = first(c, variant); it != 0 && *count < 16; it = next(c, it)) {
        payload[(*count)++] = c->facts[it].type;
    }
}

static size_t variant_count(const checker *c, ludo_type_id scrutinee) {
    if (tkind(c, scrutinee) == LUDO_TYPE_OPTIONAL) {
        return 2;
    }
    return child_count(c, child_of_kind(c, type_at(c, scrutinee)->decl, LUDO_AST_ENUM));
}

/* The variant a pattern names in the scrutinee's type: none and some for ?T
   (ch2 9.2), otherwise the enum's own. */
static ludo_node_id pattern_variant(const checker *c, ludo_type_id scrutinee, ludo_node_id name,
                                    uint32_t *index, bool *found) {
    *found = false;
    if (tkind(c, scrutinee) == LUDO_TYPE_OPTIONAL) {
        if (named(c, name, "none") || named(c, name, "some")) {
            *found = true;
            *index = named(c, name, "none") ? 0u : 1u;
        }
        return 0;
    }
    ludo_node_id variant = find_variant(c, type_at(c, scrutinee)->decl, name, index);
    *found = variant != 0;
    return variant;
}

static bool sum_type(const checker *c, ludo_type_id type) {
    return tkind(c, type) == LUDO_TYPE_ENUM || tkind(c, type) == LUDO_TYPE_OPTIONAL;
}

/* Where a pattern stands, which decides what a bare name in it is (ch2 4.6). */
typedef enum pattern_place { WHOLE_ARM, INSIDE_PATTERN } pattern_place;

static void names_variant(checker *c, ludo_node_id id, ludo_node_id variant, uint32_t index) {
    c->facts[id].ref = LUDO_REF_VARIANT;
    c->facts[id].target = variant;
    c->facts[id].index = index;
}

/* A bare name is a variant as a whole arm and a binding inside a pattern
   (ch2 4.6, 4.6.2). One that is refused still binds, so its uses are not
   reported again. */
static bool check_bare_pattern(checker *c, ludo_node_id id, ludo_type_id type,
                               pattern_place place) {
    uint32_t index = 0;
    bool found = false;
    ludo_node_id variant = sum_type(c, type) ? pattern_variant(c, type, id, &index, &found) : 0;
    if (!found && place == INSIDE_PATTERN) {
        bind(c, id, type, false, false);
        return false;
    }
    bool optional = tkind(c, type) == LUDO_TYPE_OPTIONAL;
    if (found && (optional ? index == 1 : first(c, variant) != 0)) {
        report(c, id, "bootstrap:check-arity", "this variant carries a payload", id);
    } else if (found && place == WHOLE_ARM) {
        names_variant(c, id, variant, index);
        return true;
    } else if (found && optional) {
        report(c, id, "bootstrap:check-pattern-spelling",
               "`none` is not matched inside a pattern: bind the value, and match it on its own",
               id);
    } else if (found) {
        report(c, id, "bootstrap:check-pattern-spelling",
               "inside a pattern a bare name binds: qualify the variant with its type", id);
    } else if (sum_type(c, type)) {
        report(c, id, "bootstrap:check-unknown-variant",
               "the type declares no such variant, and a catch-all arm is `_`", id);
    } else if (!soft(c, type)) {
        report(c, id, "bootstrap:check-pattern-spelling",
               "a bare name as an arm is a variant, and this type has none: a catch-all arm is `_`",
               id);
    }
    bind(c, id, simple(LUDO_TYPE_INVALID), false, false);
    return true;
}

/* `Shape.point`: a variant without a payload, inside a pattern (ch2 4.6.3). */
static bool check_qualified_pattern(checker *c, ludo_node_id id, ludo_type_id type,
                                    pattern_place place) {
    ludo_node_id written = first(c, id);
    ludo_type_id owner = resolve_type(c, written);
    if (soft(c, owner) || soft(c, type)) {
        return true;
    }
    if (owner != type || tkind(c, type) != LUDO_TYPE_ENUM) {
        report(c, id, "bootstrap:check-mismatch", "this names a variant of another type", id);
        return true;
    }
    uint32_t index = 0;
    ludo_node_id variant = find_variant(c, type_at(c, type)->decl, id, &index);
    if (variant == 0) {
        report(c, id, "bootstrap:check-unknown-variant", "the type declares no such variant", id);
        return true;
    }
    names_variant(c, id, variant, index);
    if (next(c, written) != 0) {
        report(c, id, "bootstrap:check-pattern-spelling",
               "a variant with a payload is written without its type", id);
    } else if (first(c, variant) != 0) {
        report(c, id, "bootstrap:check-arity", "this variant carries a payload", id);
    } else if (place == WHOLE_ARM) {
        report(c, id, "bootstrap:check-pattern-spelling",
               "a whole arm names its variant without the type", id);
    }
    return true;
}

/* Binds what a pattern binds and returns whether it can fail. */
static bool check_pattern(checker *c, ludo_node_id id, ludo_type_id type, pattern_place place) {
    c->facts[id].type = type;
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_PATTERN_DISCARD) {
        return false;
    }
    if (kind == LUDO_AST_PATTERN_IDENT) {
        return check_bare_pattern(c, id, type, place);
    }
    if (kind == LUDO_AST_PATTERN_QUALIFIED) {
        return check_qualified_pattern(c, id, type, place);
    }
    if (kind != LUDO_AST_PATTERN_VARIANT) {
        if (kind != LUDO_AST_ERROR) {
            (void)pending(c); /* literal and struct patterns: not in the program */
        }
        return true;
    }
    uint32_t index = 0;
    bool found = false;
    if (!sum_type(c, type)) {
        if (!soft(c, type)) {
            report(c, id, "bootstrap:check-mismatch", "a variant pattern on a non-sum type", id);
        }
        return true;
    }
    ludo_node_id variant = pattern_variant(c, type, id, &index, &found);
    if (!found) {
        report(c, id, "bootstrap:check-unknown-variant", "the type declares no such variant", id);
        return true;
    }
    names_variant(c, id, variant, index);
    ludo_type_id payload[16];
    size_t count = 0;
    variant_payload(c, type, variant, payload, &count);
    if (tkind(c, type) == LUDO_TYPE_OPTIONAL && index == 0) {
        count = 0;
    }
    if (child_count(c, id) != count) {
        report(c, id, "bootstrap:check-arity", "the pattern does not match the payload", id);
        return true;
    }
    size_t i = 0;
    bool refutable = false;
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it), i++) {
        refutable = check_pattern(c, it, payload[i], INSIDE_PATTERN) || refutable;
    }
    c->nested[id] = refutable;
    return true;
}

static void name_uncovered(checker *c, ludo_node_id match, ludo_type_id type, uint64_t tags) {
    if (tkind(c, type) == LUDO_TYPE_OPTIONAL) {
        static const char *const variants[] = {"none", "some"};
        for (size_t i = 0; i < 2; i++) {
            if ((tags & ((uint64_t)1 << i)) == 0) {
                report_text(c, match, "bootstrap:check-non-exhaustive",
                            "the match does not cover a variant", (words){variants[i], 4},
                            (words){variants[i], 4});
            }
        }
        return;
    }
    uint32_t index = 0;
    ludo_node_id body = child_of_kind(c, type_at(c, type)->decl, LUDO_AST_ENUM);
    for (ludo_node_id it = first(c, body); it != 0; it = next(c, it), index++) {
        if (index < 64 && (tags & ((uint64_t)1 << index)) == 0) {
            /* ch2 4.3: the error names the uncovered variants, one each. */
            report(c, match, "bootstrap:check-non-exhaustive",
                   "the match does not cover this variant", it);
        }
    }
}

/* ch2 4.5.1: an arm the earlier arms already cover is a compile error. Decided
   at the depth exhaustiveness is: a variant met only by a refutable payload
   pattern leaves the question to the band that decides nested patterns. */
static void check_reachable(checker *c, const coverage *covered, ludo_node_id pattern,
                            bool refutable, uint64_t full) {
    if (covered->all) {
        report(c, pattern, "bootstrap:check-unreachable-arm",
               "an earlier `_` arm matches every value", pattern);
        return;
    }
    if (!refutable) {
        if ((covered->tags & full) == full) {
            report(c, pattern, "bootstrap:check-unreachable-arm",
                   "the earlier arms cover every variant, so this arm never runs", pattern);
        } else if (((covered->tags | covered->partial) & full) == full) {
            (void)pending(c); /* whether the partial arms cover the rest is nested */
        }
        return;
    }
    if (c->facts[pattern].ref != LUDO_REF_VARIANT || c->facts[pattern].index >= 64) {
        return;
    }
    uint64_t tag = (uint64_t)1 << c->facts[pattern].index;
    if ((covered->tags & tag) != 0) {
        report(c, pattern, "bootstrap:check-unreachable-arm",
               "an earlier arm already matches every value of this variant", pattern);
    } else if ((covered->partial & tag) != 0) {
        (void)pending(c); /* two payload patterns on one variant: nested */
    }
}

static void check_match(checker *c, ludo_node_id id) {
    ludo_node_id scrutinee = first(c, id);
    ludo_type_id type = check_expr(c, scrutinee, 0);
    bool decided = sum_type(c, type);
    if (!decided && !soft(c, type)) {
        (void)pending(c); /* matching on integers or structs: not in the program */
    }
    origins matched = carries_view(c, type) ? derive(c, scrutinee)
                      : move_only(c, type)  ? arenas(c, derive(c, scrutinee))
                                            : (origins){0};
    size_t count = decided ? variant_count(c, type) : 0;
    uint64_t full = count >= 64 ? UINT64_MAX : (((uint64_t)1 << count) - 1);
    coverage covered = {0};
    for (ludo_node_id arm = next(c, scrutinee); arm != 0; arm = next(c, arm)) {
        ludo_node_id pattern = first(c, arm);
        scope outer = enter_scope(c);
        /* A facade's enum has variants, which this band does not read. */
        bool bare = kind_of(c, pattern) == LUDO_AST_PATTERN_IDENT;
        bool known = decided || (bare && tkind(c, type) != LUDO_TYPE_FACADE);
        bool refutable =
            check_pattern(c, pattern, known ? type : simple(LUDO_TYPE_PENDING), WHOLE_ARM);
        for (size_t i = outer.locals; i < c->local_count; i++) {
            bool moves = move_only(c, c->locals[i].type);
            if (moves || carries_view(c, c->locals[i].type)) {
                c->locals[i].origins = matched.ids;
                c->locals[i].origin_count = matched.count;
            }
            if (moves) {
                consume(c, scrutinee, 0, false); /* ch3 3.1.1: the payload moves out */
            }
        }
        if (decided && kind_of(c, pattern) != LUDO_AST_ERROR) {
            check_reachable(c, &covered, pattern, refutable, full);
        }
        if (!refutable) {
            covered.all = true;
        } else if (c->facts[pattern].ref == LUDO_REF_BINDS) {
            covered.unknown = true;
        } else if (c->facts[pattern].ref == LUDO_REF_VARIANT) {
            if (kind_of(c, pattern) == LUDO_AST_PATTERN_VARIANT && c->nested[pattern]) {
                covered.refutable_nested = true;
                if (c->facts[pattern].index < 64) {
                    covered.partial |= (uint64_t)1 << c->facts[pattern].index;
                }
            } else if (c->facts[pattern].index < 64) {
                covered.tags |= (uint64_t)1 << c->facts[pattern].index;
            }
        }
        check_block(c, next(c, pattern));
        leave_scope(c, outer);
    }
    if (!decided || covered.all || covered.unknown) {
        return;
    }
    if ((covered.tags & full) != full) {
        if (covered.refutable_nested) {
            (void)pending(c); /* nested exhaustiveness is not decided in this band */
            return;
        }
        name_uncovered(c, id, type, covered.tags);
    }
}

/* The container a loop's subject names, when a loop over it lends it. */
static bool lend(checker *c, ludo_node_id subject, ludo_type_id type) {
    bool marked = false;
    ludo_node_id root = place_root(c, subject, &marked);
    const local *entry = root != 0 ? lookup_local(c, root) : NULL;
    if (entry == NULL || (tkind(c, type) != LUDO_TYPE_ARRAY && tkind(c, type) != LUDO_TYPE_LIST)) {
        return false;
    }
    ludo_node_id *grown = grow(c, c->lent, c->lent_count, &c->lent_capacity, sizeof *c->lent);
    if (grown == NULL) {
        return false;
    }
    c->lent = grown;
    c->lent[c->lent_count++] = entry->def;
    return true;
}

static void check_for(checker *c, ludo_node_id id) {
    ludo_node_id bindings = first(c, id);
    ludo_node_id subject = next(c, bindings);
    ludo_node_id block = next(c, subject);
    ludo_type_id type = check_expr(c, subject, 0);
    bool range = tkind(c, type) == LUDO_TYPE_RANGE || tkind(c, type) == LUDO_TYPE_REV_RANGE;
    scope outer = enter_scope(c);
    ludo_type_id element = simple(LUDO_TYPE_PENDING);
    bool places = has_elements(c, type) && writable(c, subject); /* ch3 12.2 */
    if ((range || has_elements(c, type) || tkind(c, type) == LUDO_TYPE_CHARS) &&
        child_count(c, bindings) == 1 && (places || !move_only(c, type_at(c, type)->inner))) {
        element = type_at(c, type)->inner;
    } else {
        /* Pairwise iteration is not in the program, and no clause says what
           `for x in xs` binds when an x cannot be copied. */
        (void)pending(c);
    }
    origins origin = places ? derive(c, subject) : (origins){0};
    c->facts[id].index = places ? 1 : 0;
    size_t held = c->local_count;
    if (carries_view(c, type)) {
        /* ch3 7.2.1: every turn reads the subject, so it is held as a local
           with no name while the body runs. */
        origins from = derive(c, subject);
        bind(c, id, type, false, false);
        c->facts[id] = (ludo_node_fact){0};
        if (c->local_count != held) {
            c->locals[held].length = 0;
        }
        derives(c, from);
    }
    bool lent = lend(c, subject, type);
    loop enclosing = enter_loop(c); /* each turn binds its own element */
    for (ludo_node_id it = first(c, bindings); it != 0; it = next(c, it)) {
        if (kind_of(c, it) == LUDO_AST_IDENT) {
            size_t before = c->local_count;
            bind(c, it, element, places, places);
            if (places && c->local_count != before) {
                c->locals[before].element = true;
                c->locals[before].tracked = true; /* a view of the element */
                derives(c, origin);
            }
        }
    }
    check_block(c, block);
    leave_loop(c, enclosing);
    c->lent_count -= lent ? 1u : 0u;
    if (carries_view(c, type) && held < c->local_count && c->locals[held].dead != ALIVE) {
        report_dead(c, &c->locals[held], subject);
    }
    leave_scope(c, outer);
}

static void check_if(checker *c, ludo_node_id id) {
    for (ludo_node_id branch = first(c, id); branch != 0; branch = next(c, branch)) {
        ludo_node_id head = first(c, branch);
        scope outer = enter_scope(c);
        if (kind_of(c, head) != LUDO_AST_BLOCK) {
            bind_condition(c, check_condition(c, head));
            head = next(c, head);
        }
        check_block(c, head);
        leave_scope(c, outer);
    }
}

/* ch1 6.13-6.14, ch2 9.8: a bound name is in scope where the check succeeded,
   which is the statement under `if` and what follows it under `unless`. */
static void check_modifier(checker *c, ludo_node_id id) {
    ludo_node_id statement = first(c, id);
    bool runs_when_bound = token_kind(c, id) == LUDO_TOK_KW_IF;
    condition_bind bound = check_condition(c, next(c, statement));
    scope outer = enter_scope(c); /* the statement may not run (ch3 7.2.1) */
    if (runs_when_bound) {
        bind_condition(c, bound);
    }
    check_statement(c, statement);
    leave_scope(c, outer);
    if (bound.def != 0 && !diverges(c, statement)) {
        report(c, statement, "bootstrap:check-modifier-falls-through",
               "a statement whose modifier binds a name must diverge", bound.def);
    }
    if (!runs_when_bound) {
        bind_condition(c, bound);
    }
}

static void check_statement(checker *c, ludo_node_id id) {
    switch (kind_of(c, id)) {
    case LUDO_AST_LET:
        check_let(c, id);
        return;
    case LUDO_AST_ASSIGN:
    case LUDO_AST_COMPOUND_ASSIGN:
        check_assign(c, id);
        return;
    case LUDO_AST_EXPR_STMT:
        if (tkind(c, check_expr(c, first(c, id), 0)) == LUDO_TYPE_FALLIBLE) {
            /* ch2 10.11, ch3 15.3: discarding costs one token. */
            report(c, id, "bootstrap:check-unused-fallible",
                   "a fallible value is handled, propagated, or discarded with `_ =`",
                   first(c, id));
        }
        return;
    case LUDO_AST_TAIL: {
        ludo_node_id value = first(c, id);
        if (is_panic_call(c, value)) {
            (void)check_expr(c, value, 0); /* ch6 12.2.6: it yields no value to return */
            return;
        }
        if (tkind(c, c->result) == LUDO_TYPE_UNIT &&
            tkind(c, check_expr(c, value, c->result)) == LUDO_TYPE_FALLIBLE) {
            report(c, id, "bootstrap:check-unused-fallible",
                   "a fallible value is handled, propagated, or discarded with `_ =`", value);
        } else if (tkind(c, c->result) != LUDO_TYPE_UNIT) {
            check_returned(c, id, value);
        } else if (!returnable(c, c->facts[value].type)) {
            report(c, value, "bootstrap:check-mismatch", "this is not the function's return type",
                   value);
        }
        return;
    }
    case LUDO_AST_RETURN:
        check_return(c, id);
        return;
    case LUDO_AST_MODIFIER:
        check_modifier(c, id);
        return;
    case LUDO_AST_IF:
        check_if(c, id);
        return;
    case LUDO_AST_WHILE: {
        ludo_node_id condition = first(c, id);
        scope outer = enter_scope(c);
        loop enclosing = enter_loop(c); /* the condition is read every turn */
        bind_condition(c, check_condition(c, condition));
        check_block(c, next(c, condition));
        leave_loop(c, enclosing);
        leave_scope(c, outer);
        return;
    }
    case LUDO_AST_FOR:
        check_for(c, id);
        return;
    case LUDO_AST_MATCH:
        check_match(c, id);
        return;
    case LUDO_AST_BREAK:
    case LUDO_AST_CONTINUE:
        check_jump(c, id);
        return;
    case LUDO_AST_ERROR:
        return;
    case LUDO_AST_DEFER:
    case LUDO_AST_UNSAFE:
    case LUDO_AST_BLOCK:
    case LUDO_AST_MODULE:
    case LUDO_AST_EXPLICIT:
    case LUDO_AST_LIBRARY:
    case LUDO_AST_USE:
    case LUDO_AST_ATTRIBUTE:
    case LUDO_AST_TYPE_DECL:
    case LUDO_AST_CONST:
    case LUDO_AST_FN:
    case LUDO_AST_EXTERN_FN:
    case LUDO_AST_EXTERN_ITEM:
    case LUDO_AST_PERSIST:
    case LUDO_AST_FRAME:
    case LUDO_AST_IMPL:
    case LUDO_AST_GENERIC_PARAMS:
    case LUDO_AST_GENERIC_PARAM:
    case LUDO_AST_CONSTRAINTS:
    case LUDO_AST_PARAMS:
    case LUDO_AST_PARAM:
    case LUDO_AST_RETURNS:
    case LUDO_AST_STRUCT:
    case LUDO_AST_FIELD:
    case LUDO_AST_ENUM:
    case LUDO_AST_VARIANT:
    case LUDO_AST_DISTINCT:
    case LUDO_AST_INTERFACE:
    case LUDO_AST_FN_TYPE:
    case LUDO_AST_NAMED_TYPE:
    case LUDO_AST_GENERIC_ARGS:
    case LUDO_AST_OPTIONAL_TYPE:
    case LUDO_AST_POINTER_TYPE:
    case LUDO_AST_VIEW_TYPE:
    case LUDO_AST_ARRAY_TYPE:
    case LUDO_AST_MUTABLE_TYPE:
    case LUDO_AST_FALLIBLE_TYPE:
    case LUDO_AST_BINDINGS:
    case LUDO_AST_BRANCH:
    case LUDO_AST_BIND_CONDITION:
    case LUDO_AST_ARM:
    case LUDO_AST_PATTERN_IDENT:
    case LUDO_AST_PATTERN_VARIANT:
    case LUDO_AST_PATTERN_QUALIFIED:
    case LUDO_AST_PATTERN_STRUCT:
    case LUDO_AST_PATTERN_FIELD:
    case LUDO_AST_PATTERN_LITERAL:
    case LUDO_AST_PATTERN_DISCARD:
    case LUDO_AST_IDENT:
    case LUDO_AST_ROOT:
    case LUDO_AST_DISCARD:
    case LUDO_AST_LITERAL:
    case LUDO_AST_UNARY:
    case LUDO_AST_BINARY:
    case LUDO_AST_CAST:
    case LUDO_AST_MEMBER:
    case LUDO_AST_OPTIONAL_MEMBER:
    case LUDO_AST_CALL:
    case LUDO_AST_BRACKET:
    case LUDO_AST_MARK:
    case LUDO_AST_DEREF:
    case LUDO_AST_GROUP:
    case LUDO_AST_AGGREGATE:
    case LUDO_AST_NAMED_ITEM:
    case LUDO_AST_KEYED_ITEM:
    case LUDO_AST_RESCUE:
    case LUDO_AST_HANDLER:
        (void)pending(c); /* defer and unsafe are later bands' */
        return;
    }
}

static void check_block(checker *c, ludo_node_id block) {
    scope outer = enter_scope(c);
    for (ludo_node_id it = first(c, block); it != 0 && !c->exhausted; it = next(c, it)) {
        check_statement(c, it);
    }
    leave_scope(c, outer);
}

/* ---- Declarations --------------------------------------------------------- */

/* Constants first, because an array length in a type folds from them, and
   before those the distinct types a constant may have; then the types, so a
   signature may name one declared below it. A constant may be built from a type
   whose lengths read other constants, so within these two passes a declaration
   is settled when it is first read (demand). Then the signatures every body
   reads; then the impls, which match signatures and which a call's constraints
   are checked against; then the bodies. */
typedef enum pass {
    PASS_DISTINCTS,
    PASS_CONSTANTS,
    PASS_TYPES,
    PASS_SIGNATURES,
    PASS_IMPLS,
    PASS_BODIES
} pass;

/* An element or a field of a constant, at any depth. */
static bool reads_const(checker *c, ludo_node_id id) {
    while (!names_const(c, id)) {
        ludo_ast_kind kind = kind_of(c, id);
        if (kind != LUDO_AST_BRACKET && kind != LUDO_AST_MEMBER && kind != LUDO_AST_GROUP) {
            return false;
        }
        id = first(c, id);
    }
    return true;
}

/* The receiver of such a read is of this kind, or its own error says why not. */
static bool receives(const checker *c, ludo_node_id receiver, ludo_type_kind kind) {
    ludo_type_id type = c->facts[receiver].type;
    return type == 0 || soft(c, type) || tkind(c, type) == kind;
}

/* ch4 12.2's floor, checked structurally: literals, constants, arithmetic,
   comparison, bitwise operators, casts, and reads of an element, a field or an
   array's length, and nothing else. An array or struct literal is unfolded's:
   it is no operand, and no length or alignment. */
static bool foldable(checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_MEMBER) {
        /* ch4 13.3: another module's constant. A use or a name that was
           reported is not reported again as no constant. */
        ludo_node_id receiver = first(c, id);
        const ludo_binding *bound = module_receiver(c, receiver);
        ludo_node_id decl = bound != NULL ? lookup_in(c, bound->module, id) : 0;
        return bound != NULL ? decl == 0 || kind_of(c, decl) == LUDO_AST_CONST
                             : reads_const(c, id) && foldable(c, receiver) &&
                                   (receives(c, receiver, LUDO_TYPE_STRUCT) ||
                                    receives(c, receiver, LUDO_TYPE_ARRAY));
    }
    if (kind == LUDO_AST_BRACKET) {
        ludo_node_id receiver = first(c, id);
        ludo_node_id index = first(c, next(c, receiver));
        return reads_const(c, id) && foldable(c, receiver) &&
               receives(c, receiver, LUDO_TYPE_ARRAY) && index != 0 && next(c, index) == 0 &&
               !is_range(c, index) && foldable(c, index);
    }
    if (kind == LUDO_AST_LITERAL || kind == LUDO_AST_ERROR) {
        return true;
    }
    if (kind == LUDO_AST_IDENT) {
        const ludo_binding *bound = module_receiver(c, id);
        return (lookup_local(c, id) == NULL && kind_of(c, lookup_decl(c, id)) == LUDO_AST_CONST) ||
               (bound != NULL && bound->module == 0);
    }
    if (kind == LUDO_AST_CAST) {
        return foldable(c, first(c, id));
    }
    if (kind != LUDO_AST_GROUP && kind != LUDO_AST_UNARY && kind != LUDO_AST_BINARY) {
        return false;
    }
    if (kind == LUDO_AST_BINARY && token_kind(c, id) == LUDO_TOK_KW_OR &&
        tkind(c, c->facts[first(c, id)].type) == LUDO_TYPE_OPTIONAL) {
        return false; /* it picks between two values, which no operator of 12.2 does */
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (!foldable(c, it)) {
            return false;
        }
    }
    return true;
}

/* ch4 12.2.1: the default a struct literal takes for a field it leaves out, or 0. */
static ludo_node_id default_taken(const checker *c, ludo_node_id literal, ludo_node_id field) {
    for (ludo_node_id it = first(c, literal); it != 0; it = next(c, it)) {
        if (kind_of(c, it) == LUDO_AST_NAMED_ITEM && same_name(c, it, field)) {
            return 0;
        }
    }
    return next(c, first(c, field));
}

/* The first field of the struct a literal builds, or 0 where it builds none. */
static ludo_node_id fields_built(const checker *c, ludo_node_id literal) {
    const ludo_type *t = type_at(c, c->facts[literal].type);
    return t->kind == LUDO_TYPE_STRUCT ? first(c, child_of_kind(c, t->decl, LUDO_AST_STRUCT)) : 0;
}

static ludo_node_id unfolded(checker *c, ludo_node_id id, ludo_node_id *field);

/* ch1 5.3: a field default is an expression typed by the field. */
static void check_default(checker *c, ludo_node_id field, ludo_node_id value) {
    ludo_type_id type = c->facts[field].type;
    ludo_type_id got = check_expr(c, value, type);
    if (!assignable(c, got, type)) {
        report(c, value, "bootstrap:check-mismatch", "the default does not have the field's type",
               field);
    }
}

/* A default folds once, however many constants take it, and so is reported
   once. One that is met again before it is KNOWN does not fold, or is inside
   itself, which a zero-length array allows. One that could fold is checked
   here, before the bodies: it calls nothing, so it needs no signature. */
static bool default_folds(checker *c, ludo_node_id owner, ludo_node_id field, ludo_node_id value) {
    ludo_node_id inner = 0;
    if (c->demands[field] != UNKNOWN) {
        return c->demands[field] == KNOWN;
    }
    c->demands[field] = WORKING;
    if (unfolded(c, value, &inner) != 0) {
        return false;
    }
    ludo_node_id decl = c->decl;
    bool waiting = c->pending;
    c->decl = owner;
    c->pending = false;
    check_default(c, field, value);
    if (c->pending) {
        c->facts[owner].state = LUDO_CHECK_PENDING;
    }
    c->decl = decl;
    c->pending = c->pending || waiting;
    if (unfolded(c, value, &inner) != 0) {
        return false;
    }
    (void)fold_constant(c, value, field);
    c->demands[field] = KNOWN;
    return true;
}

/* What keeps a const initialiser from folding (ch4 12.2, 12.2.1), or 0: an
   item, or a literal that takes a default which does not fold, with its
   field. Before the initialiser is checked its literals have no types, so then
   this is about its shape alone. */
static ludo_node_id unfolded(checker *c, ludo_node_id id, ludo_node_id *field) {
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_GROUP || kind == LUDO_AST_CAST) {
        return unfolded(c, first(c, id), field);
    }
    if (kind != LUDO_AST_AGGREGATE) {
        return foldable(c, id) ? 0 : id;
    }
    ludo_node_id item = first(c, id);
    if ((at(c, id)->flags & LUDO_AST_PREFIXED) != 0) {
        item = next(c, item);
    }
    for (; item != 0; item = next(c, item)) {
        ludo_node_id value = kind_of(c, item) == LUDO_AST_NAMED_ITEM   ? first(c, item)
                             : kind_of(c, item) == LUDO_AST_KEYED_ITEM ? next(c, first(c, item))
                                                                       : item;
        ludo_node_id found = unfolded(c, value, field);
        if (found != 0) {
            return found;
        }
    }
    for (ludo_node_id it = fields_built(c, id); it != 0; it = next(c, it)) {
        ludo_node_id value = default_taken(c, id, it);
        if (value != 0 && !default_folds(c, type_at(c, c->facts[id].type)->decl, it, value)) {
            *field = it;
            return id;
        }
    }
    return 0;
}

/* What a number of this type is made of: a distinct one is its base's bits. */
static ludo_type_id number_of(const checker *c, ludo_type_id type) {
    return tkind(c, type) == LUDO_TYPE_DISTINCT ? type_at(c, type)->inner : type;
}

/* ch2 2.9.8: a cast that loses information fails the build. It is lossy when
   casting back does not return the value. */
static folded fold_cast(checker *c, ludo_node_id id, ludo_node_id decl) {
    static const folded unknown = {0};
    ludo_type_id from = number_of(c, c->facts[first(c, id)].type);
    ludo_type_id to = number_of(c, c->facts[id].type);
    folded value = fold_constant(c, first(c, id), decl);
    if (!value.known || !is_numeric(c, from) || !is_numeric(c, to)) {
        return (folded){.literal = value.literal};
    }
    folded cast = {.known = true};
    if (ludo_number_cast(tkind(c, from), tkind(c, to), value.bits, value.number, &cast.bits,
                         &cast.number)) {
        return cast;
    }
    report(c, id, "bootstrap:check-constant-cast", "this cast loses information in a constant",
           decl);
    return unknown;
}

/* ch4 12.2.2: what the constant's own literal wrote there, folded when it was. */
static folded fold_read(checker *c, ludo_node_id id, ludo_node_id decl) {
    static const folded unknown = {0};
    ludo_node_id receiver = first(c, id);
    ludo_node_id literal = fold_constant(c, receiver, decl).literal;
    const ludo_type *t = type_at(c, c->facts[literal].type);
    ludo_node_id item = first(c, literal);
    if (kind_of(c, id) == LUDO_AST_MEMBER) {
        ludo_node_id field = c->facts[id].target;
        if (c->facts[id].ref == LUDO_REF_LEN && literal != 0) {
            return (folded){.known = true, .bits = t->length};
        }
        if (c->facts[id].ref != LUDO_REF_FIELD || t->kind != LUDO_TYPE_STRUCT) {
            return unknown;
        }
        while (item != 0 && !(kind_of(c, item) == LUDO_AST_NAMED_ITEM && same_name(c, item, id))) {
            item = next(c, item);
        }
        return c->constants[item != 0 ? item : next(c, first(c, field))];
    }
    folded index = fold_constant(c, first(c, next(c, receiver)), decl);
    if (!index.known || t->kind != LUDO_TYPE_ARRAY) {
        return unknown;
    }
    if (index.bits >= t->length) {
        report(c, id, "bootstrap:check-constant-bounds",
               "this index is past the end of a constant array", decl);
        return unknown;
    }
    for (uint64_t i = 0; i < index.bits && item != 0 && kind_of(c, item) != LUDO_AST_KEYED_ITEM;
         i++) {
        item = next(c, item);
    }
    return c->constants[item];
}

/* ch4 12.9: an ill-defined operation fails the build. Folds the numbers and
   reports what does not fold; an operand's failure is found even where the
   result is not a number (`1 / 0 == n`). */
static folded fold_kind(checker *c, ludo_node_id id, ludo_node_id decl) {
    static const folded unknown = {0};
    ludo_ast_kind kind = kind_of(c, id);
    ludo_type_id made_of = number_of(c, c->facts[id].type);
    ludo_type_kind type = tkind(c, made_of);
    bool whole = is_integer(c, made_of);
    bool typed = is_numeric(c, made_of);
    folded value = {.known = typed};
    if (kind == LUDO_AST_GROUP) {
        return fold_constant(c, first(c, id), decl);
    }
    if (kind == LUDO_AST_CAST) {
        return fold_cast(c, id, decl);
    }
    if (kind == LUDO_AST_LITERAL && typed && !whole) {
        uint64_t bits = 0;
        size_t length = 0;
        const char *text = text_of(c, id, &length);
        value.number = token_kind(c, id) == LUDO_TOK_FLOAT ? ludo_literal_float(text, length)
                       : literal_value(c, id, &bits)       ? (double)bits
                                                           : HUGE_VAL;
        value.number = type == LUDO_TYPE_F32 ? (double)(float)value.number : value.number;
        return value;
    }
    if (kind == LUDO_AST_LITERAL) {
        return typed && literal_value(c, id, &value.bits) ? value : unknown;
    }
    if (kind == LUDO_AST_IDENT || kind == LUDO_AST_MEMBER || kind == LUDO_AST_BRACKET) {
        if (c->facts[id].ref == LUDO_REF_DECL) {
            value = c->constants[c->facts[id].target];
        } else {
            value = kind == LUDO_AST_IDENT ? unknown : fold_read(c, id, decl);
        }
        value.known = value.known && typed;
        return value;
    }
    if (kind == LUDO_AST_NAMED_ITEM || kind == LUDO_AST_KEYED_ITEM) {
        return fold_constant(c, at(c, id)->last_child, decl);
    }
    if (kind == LUDO_AST_AGGREGATE) {
        /* What each item holds is kept for a read of it. Its defaults have folded. */
        for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
            (void)fold_constant(c, it, decl);
        }
        return (folded){.literal = id};
    }
    if (kind != LUDO_AST_UNARY && kind != LUDO_AST_BINARY) {
        return unknown;
    }
    ludo_token_kind op = token_kind(c, id);
    folded left = fold_constant(c, first(c, id), decl);
    folded right = left;
    if (kind == LUDO_AST_BINARY) {
        right = fold_constant(c, next(c, first(c, id)), decl);
    } else if (!whole) {
        value.number = -left.number;
        value.known = value.known && left.known;
        return value;
    } else if (op == LUDO_TOK_MINUS && kind_of(c, first(c, id)) == LUDO_AST_LITERAL) {
        value.bits = 0 - left.bits; /* ch1 3.2.1: in range, or it was reported */
        return left.known ? value : unknown;
    } else if (op == LUDO_TOK_MINUS) {
        left.bits = 0;
    } else {
        left.bits = type <= LUDO_TYPE_I64 ? UINT64_MAX : integer_max(type);
    }
    if (!typed || !left.known || !right.known) {
        return unknown;
    }
    if (!whole) {
        value.number = ludo_float_op(type, op, left.number, right.number);
        return value;
    }
    ludo_integer_status status = ludo_integer_op(type, op, left.bits, right.bits, &value.bits);
    if (status == LUDO_INTEGER_DIVISION_BY_ZERO) {
        report(c, id, "bootstrap:check-constant-division", "this constant divides by zero", decl);
    } else if (status == LUDO_INTEGER_OVERFLOW) {
        report(c, id, "bootstrap:check-constant-overflow", "this constant overflows its type",
               decl);
    }
    return status == LUDO_INTEGER_OK ? value : unknown;
}

static folded fold_constant(checker *c, ludo_node_id id, ludo_node_id decl) {
    folded value = fold_kind(c, id, decl);
    c->constants[id] = value;
    return value;
}

/* A constant position: foldable says what names cannot be there, once. */
static ludo_type_id check_constant(checker *c, ludo_node_id id, ludo_type_id expected) {
    bool within = c->constant;
    c->constant = true;
    ludo_type_id type = check_expr(c, id, expected);
    c->constant = within;
    return type;
}

/* ch4 12.2, 12.9. id is the declaration, init its initialiser, checked, and want
   the type it is annotated with, or 0. */
static void fold_const(checker *c, ludo_node_id id, ludo_node_id init, ludo_type_id want) {
    ludo_node_id field = 0;
    ludo_node_id blame = unfolded(c, init, &field);
    if (field != 0) {
        report(c, blame, "bootstrap:check-not-constant",
               "this field is left out, and its default is not constant", field);
        also(c, field, "its default is written here");
    } else if (blame != 0) {
        report(c, blame, "bootstrap:check-not-constant",
               "a const initialiser folds from literals, constants and operators only", id);
    } else if (carries_view(c, want) && has_elements(c, c->facts[init].type)) {
        report(c, init, "bootstrap:check-not-constant",
               "a view of a constant is not constant: write the array's type", id); /* 12.2.2 */
    } else {
        c->constants[id] = fold_constant(c, init, id);
    }
}

/* ch1 5.6.1: the annotation, or the initialiser's own type. */
static void check_const(checker *c, ludo_node_id id) {
    ludo_node_id init = at(c, id)->last_child;
    ludo_type_id type = first(c, id) != init ? resolve_type(c, first(c, id)) : 0;
    ludo_type_id got = check_constant(c, init, type);
    if (type != 0 && !assignable(c, got, type)) {
        report(c, init, "bootstrap:check-mismatch",
               "the initialiser does not have the annotated type", id);
    }
    fold_const(c, id, init, type);
    c->facts[id].type = type != 0 ? type : got;
}

static void check_type_decl(checker *c, ludo_node_id id, pass which);

/* Settles a const or a type declaration the first time something reads it.
   WORKING: it is being settled, so what reads it here is what it waits for.
   UNKNOWN: it is out of reach, and its reader is pending. */
static progress demand(checker *c, ludo_node_id decl) {
    if (c->demands[decl] != UNKNOWN || !c->demanding || c->demand_depth == MAX_DEMANDS) {
        return c->demands[decl];
    }
    ludo_node_id reader = c->decl;
    ludo_node_id generics = c->generics;
    bool waiting = c->pending;
    c->demands[decl] = WORKING;
    c->demand_depth++;
    c->decl = decl;
    c->generics = 0;
    c->pending = c->facts[decl].state == LUDO_CHECK_PENDING;
    if (kind_of(c, decl) == LUDO_AST_CONST) {
        check_const(c, decl);
    } else {
        check_type_decl(c, decl, PASS_TYPES);
    }
    c->facts[decl].state = c->pending || c->facts[decl].state == LUDO_CHECK_PENDING
                               ? LUDO_CHECK_PENDING
                               : LUDO_CHECK_CHECKED;
    c->decl = reader;
    c->generics = generics;
    c->pending = waiting;
    c->demand_depth--;
    c->demands[decl] = KNOWN;
    return KNOWN;
}

/* A literal is checked against the fields of every type it may hold by value,
   so those are settled first. 0, or the type that says why they are not. */
static ludo_type_id demand_values(checker *c, ludo_type_id type) {
    while (tkind(c, type) == LUDO_TYPE_OPTIONAL || tkind(c, type) == LUDO_TYPE_ARRAY) {
        type = type_at(c, type)->inner;
    }
    ludo_type_kind kind = tkind(c, type);
    ludo_node_id decl = type_at(c, type)->decl;
    if ((kind != LUDO_TYPE_STRUCT && kind != LUDO_TYPE_ENUM) ||
        c->settled[decl].parts_state != UNKNOWN) {
        return 0;
    }
    progress state = demand(c, decl);
    if (state != KNOWN) {
        /* WORKING is a cycle, which check_cycles reports */
        return state == WORKING ? simple(LUDO_TYPE_INVALID) : pending(c);
    }
    c->settled[decl].parts_state = WORKING;
    ludo_node_id body = at(c, decl)->last_child;
    ludo_type_id unready = 0;
    for (ludo_node_id part = first(c, body); part != 0 && unready == 0; part = next(c, part)) {
        if (kind == LUDO_TYPE_STRUCT) {
            unready = demand_values(c, c->facts[part].type);
            continue;
        }
        for (ludo_node_id it = first(c, part); it != 0 && unready == 0; it = next(c, it)) {
            unready = demand_values(c, c->facts[it].type);
        }
    }
    c->settled[decl].parts_state = unready == 0 ? KNOWN : UNKNOWN;
    return unready;
}

/* A value parameter's annotation is `usize` (ch2 5.7), as TextBuf[N] has. */
static bool value_parameter(const checker *c, ludo_node_id param) {
    ludo_node_id constraint = first(c, child_of_kind(c, param, LUDO_AST_CONSTRAINTS));
    return constraint != 0 && named(c, first(c, constraint), "usize");
}

/* Each type parameter is opaque (ch2 5.2), and its constraints are resolved
   against the parameters already in scope. */
static void check_generic_params(checker *c, ludo_node_id generics) {
    c->generics = generics;
    for (ludo_node_id it = first(c, generics); it != 0; it = next(c, it)) {
        c->facts[it].type = value_parameter(c, it)
                                ? pending(c)
                                : intern(c, (ludo_type){.kind = LUDO_TYPE_PARAM, .decl = it});
    }
    for (ludo_node_id it = first(c, generics); it != 0; it = next(c, it)) {
        if (value_parameter(c, it)) {
            continue;
        }
        for (ludo_node_id k = first(c, child_of_kind(c, it, LUDO_AST_CONSTRAINTS)); k != 0;
             k = next(c, k)) {
            (void)resolve_constraint(c, k);
        }
    }
}

static void check_signature(checker *c, ludo_node_id id);

static void check_fn_signature(checker *c, ludo_node_id id) {
    check_generic_params(c, child_of_kind(c, id, LUDO_AST_GENERIC_PARAMS));
    check_signature(c, id);
}

/* A signature's result: one type, or the group `-> A, B` returns (ch3 14). */
static ludo_type_id resolve_returns(checker *c, ludo_node_id returns, bool receiver) {
    ludo_type_id parts[16];
    size_t count = 0;
    ludo_type_id unsettled = 0;
    for (ludo_node_id it = first(c, returns); it != 0; it = next(c, it)) {
        if (count == sizeof parts / sizeof parts[0]) {
            return pending(c);
        }
        ludo_type_id type = resolve_type(c, it);
        if (carries_view(c, type) && kind_of(c, it) == LUDO_AST_MUTABLE_TYPE) {
            /* ch3 6.8 */
            report(c, it, "bootstrap:check-view-return",
                   "a returned view is writable when the caller marks the receiver, so drop the !",
                   0);
            type = simple(LUDO_TYPE_INVALID);
        } else if (carries_view(c, type) && !receiver) {
            report(c, it, "bootstrap:check-view-return",
                   "a function with no receiver to derive from cannot return a view", 0);
            type = simple(LUDO_TYPE_INVALID);
        }
        unsettled = soft(c, type) ? type : unsettled;
        parts[count++] = type;
    }
    if (unsettled != 0 || count == 1) {
        return unsettled != 0 ? unsettled : parts[0];
    }
    for (size_t i = 0; i < count; i++) {
        if (tkind(c, parts[i]) == LUDO_TYPE_FALLIBLE) {
            return pending(c); /* a group is never the error channel (ch3 14.4) */
        }
    }
    return intern(c, (ludo_type){.kind = LUDO_TYPE_GROUP, .params = parts, .param_count = count});
}

/* The FN type of a declaration or an interface member, against the generics
   in scope. */
static void check_signature(checker *c, ludo_node_id id) {
    ludo_type_id params[16];
    uint32_t marks = 0;
    size_t count = 0;
    for (ludo_node_id it = first(c, child_of_kind(c, id, LUDO_AST_PARAMS)); it != 0;
         it = next(c, it)) {
        if (count == sizeof params / sizeof params[0]) {
            c->facts[id].type = pending(c);
            return;
        }
        ludo_type_id type = resolve_type(c, first(c, it));
        c->facts[it].type = type;
        marks |= marked_parameter(c, it) ? 1u << count : 0u;
        params[count++] = type;
    }
    ludo_node_id returns = child_of_kind(c, id, LUDO_AST_RETURNS);
    ludo_type_id result =
        returns != 0 ? resolve_returns(c, returns, count != 0) : simple(LUDO_TYPE_UNIT);
    c->facts[id].type = intern(c, (ludo_type){.kind = LUDO_TYPE_FN,
                                              .inner = result,
                                              .params = params,
                                              .param_count = count,
                                              .marks = marks});
}

static void begin_body(checker *c) {
    c->local_count = 0;
    c->event_count = 0;
    c->take_count = 0;
    c->exit_count = 0;
    c->lent_count = 0;
    c->turn = (loop){0};
}

/* ch1 6.7.2. Where the last statement ran on into the line that was to be the
   function's value, and that is reported, no value is missing. */
static void report_missing_return(checker *c, ludo_node_id id, ludo_node_id last) {
    ludo_ast_kind kind = kind_of(c, last);
    bool simple_statement = kind == LUDO_AST_LET || kind == LUDO_AST_ASSIGN ||
                            kind == LUDO_AST_COMPOUND_ASSIGN || kind == LUDO_AST_EXPR_STMT ||
                            kind == LUDO_AST_MODIFIER;
    if (simple_statement && c->joined != 0 &&
        at(c, c->joined)->span.offset >= at(c, last)->span.offset &&
        at(c, c->joined)->span.file == at(c, last)->span.file) {
        return;
    }
    report(c, id, "bootstrap:check-missing-return",
           "this function can reach its end without returning a value", id);
    ludo_span second = {0};
    if (simple_statement && find_joined(c, last, SIZE_MAX, &second) != 0) {
        also_at(c, second, JOINED_NOTE);
    }
}

static void check_fn_body(checker *c, ludo_node_id id) {
    ludo_node_id block = child_of_kind(c, id, LUDO_AST_BLOCK);
    c->generics = child_of_kind(c, id, LUDO_AST_GENERIC_PARAMS);
    c->result = type_at(c, c->facts[id].type)->kind == LUDO_TYPE_FN
                    ? type_at(c, c->facts[id].type)->inner
                    : simple(LUDO_TYPE_PENDING);
    begin_body(c);
    c->receiver = first(c, child_of_kind(c, id, LUDO_AST_PARAMS));
    for (ludo_node_id it = c->receiver; it != 0; it = next(c, it)) {
        bind(c, it, c->facts[it].type, kind_of(c, first(c, it)) == LUDO_AST_MUTABLE_TYPE, true);
    }
    check_block(c, block);
    ludo_node_id last = 0;
    for (ludo_node_id it = first(c, block); it != 0; it = next(c, it)) {
        last = it;
    }
    if (tkind(c, c->result) != LUDO_TYPE_UNIT && !soft(c, c->result) &&
        kind_of(c, last) != LUDO_AST_TAIL && !(last != 0 && diverges(c, last))) {
        report_missing_return(c, id, last);
    }
    c->local_count = 0;
}

/* ch2 6.7.1-6.7.2: members are signatures over the interface's own
   parameters, with no receiver. */
static void check_interface(checker *c, ludo_node_id id, ludo_node_id body) {
    check_generic_params(c, child_of_kind(c, id, LUDO_AST_GENERIC_PARAMS));
    for (ludo_node_id member = first(c, body); member != 0; member = next(c, member)) {
        if (child_of_kind(c, member, LUDO_AST_GENERIC_PARAMS) != 0) {
            c->facts[member].type = pending(c); /* a generic member: not in the program */
            continue;
        }
        check_signature(c, member);
    }
}

/* ch2 6.7.3: each member is discharged by the module-level fn of the same
   name whose signature is the member's with the arguments substituted. */
static void discharge(checker *c, ludo_node_id id, ludo_node_id constraint) {
    ludo_node_id interface = resolve_constraint(c, constraint);
    if (interface == 0) {
        return;
    }
    ludo_type_id args[MAX_CONSTRAINT_ARGS];
    size_t count = constraint_args(c, constraint, 0, NULL, args);
    if (satisfied(c, interface, args, count)) {
        report(c, constraint, "bootstrap:check-duplicate", "this satisfaction is already declared",
               first(c, constraint));
        return;
    }
    ludo_node_id body = child_of_kind(c, interface, LUDO_AST_INTERFACE);
    ludo_node_id generics = child_of_kind(c, interface, LUDO_AST_GENERIC_PARAMS);
    size_t members = child_count(c, body);
    ludo_type_id *stored = ludo_arena_alloc(c->arena, (count + 1) * sizeof *stored);
    ludo_node_id *fns = ludo_arena_alloc(c->arena, (members + 1) * sizeof *fns);
    ludo_impl *grown = grow(c, c->impls, c->impl_count, &c->impl_capacity, sizeof *c->impls);
    if (stored == NULL || fns == NULL || grown == NULL) {
        c->exhausted = true;
        return;
    }
    c->impls = grown;
    memcpy(stored, args, count * sizeof *stored);
    size_t i = 0;
    bool complete = true;
    for (ludo_node_id member = first(c, body); member != 0; member = next(c, member), i++) {
        fns[i] = 0;
        if (soft(c, c->facts[member].type)) {
            complete = false;
            (void)pending(c);
            continue;
        }
        ludo_type_id want = substitute(c, c->facts[member].type, generics, args);
        ludo_node_id fn = lookup_in(c, id, member);
        if (kind_of(c, fn) != LUDO_AST_FN || child_of_kind(c, fn, LUDO_AST_GENERIC_PARAMS) != 0 ||
            c->facts[fn].type != want) {
            report(c, id, "bootstrap:check-unsatisfied",
                   "no module-level fn discharges this member with its signature", member);
            complete = false;
            continue;
        }
        fns[i] = fn;
    }
    if (complete) {
        c->impls[c->impl_count++] = (ludo_impl){id, interface, stored, count, fns, members};
    }
}

static void check_impl(checker *c, ludo_node_id id) {
    ludo_node_id target = first(c, id);
    c->generics = 0;
    ludo_type_id type = resolve_type(c, target);
    if (soft(c, type)) {
        return;
    }
    ludo_type_kind kind = tkind(c, type);
    if ((kind != LUDO_TYPE_STRUCT && kind != LUDO_TYPE_ENUM && kind != LUDO_TYPE_DISTINCT) ||
        type_at(c, type)->decl == 0 || scope_of(c, type_at(c, type)->decl) != scope_of(c, id)) {
        /* ch2 6.7.6: the impl lives with the type's declaration. */
        report(c, target, "bootstrap:check-orphan-impl",
               "an impl names a type this module declares", at(c, target)->last_child);
        return;
    }
    for (ludo_node_id k = first(c, next(c, target)); k != 0; k = next(c, k)) {
        discharge(c, id, k);
    }
}

/* The type's own #align included, which only raises it. ch3 8.2, 8.5: C's rule for a struct, the
   widest variant and the tag for a sum type. Where the spec fixes no representation the two bounds
   differ. */
static alignment align_of(checker *c, ludo_type_id id) {
    static const uint8_t fixed[] = {
        [LUDO_TYPE_UNIT] = 1, [LUDO_TYPE_BOOL] = 1, [LUDO_TYPE_I8] = 1,    [LUDO_TYPE_I16] = 2,
        [LUDO_TYPE_I32] = 4,  [LUDO_TYPE_I64] = 8,  [LUDO_TYPE_U8] = 1,    [LUDO_TYPE_U16] = 2,
        [LUDO_TYPE_U32] = 4,  [LUDO_TYPE_U64] = 8,  [LUDO_TYPE_F32] = 4,   [LUDO_TYPE_F64] = 8,
        [LUDO_TYPE_CHAR] = 4, [LUDO_TYPE_VEC2] = 4, [LUDO_TYPE_IVEC2] = 4,
    };
    alignment most = {1, 1};
    const ludo_type *t = type_at(c, id);
    while (t->kind == LUDO_TYPE_ARRAY || t->kind == LUDO_TYPE_OPTIONAL ||
           t->kind == LUDO_TYPE_DISTINCT) {
        t = type_at(c, t->inner); /* an optional's tag is one byte */
    }
    if (t->kind < sizeof fixed / sizeof fixed[0] && fixed[t->kind] != 0) {
        return (alignment){fixed[t->kind], fixed[t->kind]};
    }
    if (t->kind != LUDO_TYPE_STRUCT && t->kind != LUDO_TYPE_ENUM) {
        /* usize is an address wide (ch1 2.4), and TextBuf holds one; the
           others have no fixed form. */
        return t->kind == LUDO_TYPE_USIZE || t->kind == LUDO_TYPE_TEXTBUF ? (alignment){4, 8}
                                                                          : (alignment){1, 16};
    }
    struct settled *known = &c->settled[t->decl];
    if (known->align_state != UNKNOWN) {
        return known->align_state == KNOWN ? known->align : most;
    }
    known->align_state = WORKING;
    ludo_node_id body = at(c, t->decl)->last_child;
    if (kind_of(c, body) == LUDO_AST_ENUM) {
        size_t variants = child_count(c, body);
        most.low = variants <= 256 ? 1 : variants <= 65536 ? 2 : 4;
        most.high = most.low;
    }
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        bool field = kind_of(c, body) == LUDO_AST_STRUCT;
        for (ludo_node_id it = field ? part : first(c, part); it != 0;
             it = field ? 0 : next(c, it)) {
            alignment one = align_of(c, c->facts[it].type);
            most.low = one.low > most.low ? one.low : most.low;
            most.high = one.high > most.high ? one.high : most.high;
        }
    }
    for (ludo_node_id it = first(c, t->decl); kind_of(c, it) == LUDO_AST_ATTRIBUTE;
         it = next(c, it)) {
        ludo_node_id value = first(c, it);
        uint64_t bits = 0;
        if (kind_of(c, value) == LUDO_AST_IDENT) {
            bits = c->constants[lookup_decl(c, value)].bits;
        } else if (kind_of(c, value) == LUDO_AST_MEMBER) {
            bits = c->constants[find_qualified(c, first(c, value), value)].bits;
        } else if (kind_of(c, value) == LUDO_AST_LITERAL) {
            (void)literal_value(c, value, &bits);
        }
        if (named(c, it, "align") && bits > most.low) {
            most.low = bits;
            most.high = bits > most.high ? bits : most.high;
        }
    }
    known->align = most;
    known->align_state = KNOWN;
    return most;
}

/* ch3 8.3.1: the error names the type and the value. */
static void check_align(checker *c, ludo_node_id decl) {
    for (ludo_node_id it = first(c, decl); kind_of(c, it) == LUDO_AST_ATTRIBUTE; it = next(c, it)) {
        ludo_node_id value = first(c, it);
        if (!named(c, it, "align")) {
            continue; /* reported by check_attributes */
        }
        if (value == 0 || next(c, value) != 0) {
            report(c, it, "bootstrap:check-align", "#align takes one constant", decl);
            continue;
        }
        ludo_type_id type = check_constant(c, value, simple(LUDO_TYPE_USIZE));
        folded n = {0};
        if (soft(c, type)) {
            continue;
        }
        if (is_integer(c, type) && foldable(c, value)) {
            n = fold_constant(c, value, decl);
        }
        if (!n.known || n.bits == 0 || (n.bits & (n.bits - 1)) != 0) {
            report_text(c, it, "bootstrap:check-align", "#align takes a constant power of two",
                        words_of(c, value), words_of(c, decl));
            continue;
        }
        alignment natural = align_of(c, c->facts[decl].type);
        if (n.bits < natural.low) {
            report_text(c, it, "bootstrap:check-align",
                        "#align cannot lower the type's natural alignment", words_of(c, value),
                        words_of(c, decl));
        } else if (n.bits < natural.high) {
            (void)pending(c); /* a field whose representation no clause fixes */
        }
    }
}

static void check_type_decl(checker *c, ludo_node_id id, pass which) {
    ludo_node_id body = 0;
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        body = it;
    }
    ludo_ast_kind kind = kind_of(c, body);
    if (child_of_kind(c, id, LUDO_AST_GENERIC_PARAMS) != 0 ||
        (kind != LUDO_AST_STRUCT && kind != LUDO_AST_ENUM && kind != LUDO_AST_DISTINCT)) {
        (void)pending(c); /* generic types and aliases: not in the program yet */
        return;
    }
    if (which == PASS_BODIES) {
        check_align(c, id);
    }
    if (which == PASS_DISTINCTS && kind == LUDO_AST_DISTINCT) {
        (void)resolve_type(c, first(c, body));
        return;
    }
    if (which == PASS_TYPES && kind == LUDO_AST_ENUM) {
        for (ludo_node_id variant = first(c, body); variant != 0; variant = next(c, variant)) {
            for (ludo_node_id payload = first(c, variant); payload != 0;
                 payload = next(c, payload)) {
                /* ch3 6.3: a payload is stored as a field is. */
                c->facts[payload].type = stored(c, payload, variant, resolve_type(c, payload));
            }
        }
        return;
    }
    if (kind != LUDO_AST_STRUCT || which == PASS_DISTINCTS) {
        return;
    }
    for (ludo_node_id field = first(c, body); field != 0; field = next(c, field)) {
        if (which == PASS_TYPES) {
            c->facts[field].type = stored(c, field, field, resolve_type(c, first(c, field)));
            continue;
        }
        ludo_node_id fallback = next(c, first(c, field));
        if (fallback != 0 && c->facts[fallback].type == 0) {
            check_default(c, field, fallback); /* unless a constant took it */
        }
    }
}

/* An asset may be declared in any module, and its content is its library's own
   (ch5 8.1, 8.2, ch4 3.6). A storage slot has a name and no path (ch6 8.1,
   8.2), and is the entry file's (ch6 8.2.1): it is state, as a persist is. */
static void check_extern_source(checker *c, ludo_node_id id, ludo_node_id path, bool storage) {
    const ludo_module *module = ludo_program_module(c->program, id);
    if (storage && path != 0) {
        report(c, path, "bootstrap:check-extern-path", "a storage slot has a name and no path", id);
    } else if (!storage && path == 0) {
        report(c, id, "bootstrap:check-extern-path", "an asset names the file its bytes are in",
               id);
    } else if (storage && !in_entry(c, id)) {
        report(c, id, "bootstrap:check-module-storage",
               "a storage slot outlives the program, so only the entry file declares one", id);
    } else if (path != 0 &&
               ludo_asset_crosses_library(c->session, module->file, id - module->base)) {
        report(c, path, "bootstrap:check-library-boundary",
               "an asset's path stays inside its library, which carries its own content", id);
    }
}

/* ch1 5.14: the classes are image, font, shader and storage. */
static void check_extern_item(checker *c, ludo_node_id id) {
    static const struct {
        const char *name;
        ludo_extern_class class_id;
    } classes[] = {{"image", LUDO_EXTERN_IMAGE},
                   {"font", LUDO_EXTERN_FONT},
                   {"shader", LUDO_EXTERN_SHADER},
                   {"storage", LUDO_EXTERN_STORAGE}};
    ludo_node_id class_name = first(c, id);
    ludo_node_id path = next(c, class_name);
    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        if (named(c, class_name, classes[i].name)) {
            check_extern_source(c, id, path, classes[i].class_id == LUDO_EXTERN_STORAGE);
            c->facts[id].type = intern(
                c, (ludo_type){.kind = LUDO_TYPE_EXTERN, .extern_class = classes[i].class_id});
            return;
        }
    }
    report(c, class_name, "bootstrap:check-extern-class",
           "an extern item is an image, font, shader or storage", class_name);
    c->facts[id].type = simple(LUDO_TYPE_INVALID);
}

/* ch1 12.2: the set is closed, and each name marks one kind of declaration. */
static void check_attributes(checker *c, ludo_node_id id) {
    bool is_type = kind_of(c, id) == LUDO_AST_TYPE_DECL;
    if (!is_type && kind_of(c, id) != LUDO_AST_FN) {
        return; /* reported by the parser */
    }
    for (ludo_node_id it = first(c, id); kind_of(c, it) == LUDO_AST_ATTRIBUTE; it = next(c, it)) {
        if (is_type ? !named(c, it, "align")
                    : !named(c, it, "vertex") && !named(c, it, "fragment")) {
            report(c, it, "bootstrap:check-unknown-attribute",
                   "no attribute of this name marks this declaration", it);
        }
    }
}

/* ch5 4.2-4.6. From here to the end of the top level, and in the frame, the
   name is a local that is never rebound without its mark, and whose value is
   the declaration's own cell. */
static void check_persist(checker *c, ludo_node_id id) {
    ludo_node_id type_node = first(c, id);
    ludo_node_id init = type_node != 0 ? next(c, type_node) : 0;
    ludo_type_id type = held(c, type_node, id, resolve_type(c, type_node));
    spelling path = {0};
    if (holds(c, id, type, LUDO_TYPE_FN, &path)) {
        report_text(c, type_node, "bootstrap:check-persist-function",
                    "a `persist` holds no function: a reload replaces the code it points at",
                    spelled(&path), words_of(c, id));
        type = simple(LUDO_TYPE_INVALID); /* ch5 4.5.3 */
    }
    type = stored(c, type_node, id, type); /* ch3 6.3 */
    if (init == 0) {
        report(c, id, "bootstrap:check-persist-initialiser",
               "a `persist` declaration carries an initialiser", id); /* ch5 4.3.1 */
    } else if (tkind(c, type) != LUDO_TYPE_INVALID) {
        c->persist = id;
        ludo_type_id got = check_expr(c, init, type);
        if (!assignable(c, got, type)) {
            report(c, init, "bootstrap:check-mismatch",
                   "the initialiser does not have the annotated type", id);
        }
        consume(c, init, type, false);
        c->persist = 0;
    }
    bind(c, id, type, kind_of(c, type_node) == LUDO_AST_MUTABLE_TYPE, true);
    if (c->local_count != 0) {
        c->locals[c->local_count - 1].persistent = true;
    }
    c->facts[id].ref = LUDO_REF_NONE; /* a declaration, not a slot of a frame */
}

/* ch5 3.4: exactly `screen: !Target, scratch: !Scratch`, names included. */
static void check_frame_parameters(checker *c, ludo_node_id id) {
    static const char *const names[] = {"screen", "scratch"};
    const ludo_type_id types[] = {simple(LUDO_TYPE_TARGET), facade_type(c, LUDO_FACADE_SCRATCH)};
    ludo_node_id params = child_of_kind(c, id, LUDO_AST_PARAMS);
    ludo_node_id wrong = 0;
    size_t count = 0;
    for (ludo_node_id it = first(c, params); it != 0; it = next(c, it), count++) {
        c->facts[it].type = resolve_type(c, first(c, it));
        bool right =
            count < 2 && named(c, it, names[count]) && marked_parameter(c, it) &&
            (c->facts[it].type == types[count] || tkind(c, c->facts[it].type) == LUDO_TYPE_INVALID);
        wrong = wrong == 0 && !right ? it : wrong;
    }
    if (wrong != 0 || count != 2) {
        report(c, wrong != 0 ? wrong : id, "bootstrap:check-frame-parameters",
               "the frame entry takes exactly `screen: !Target, scratch: !Scratch`", wrong);
    }
}

/* ch5 3: the frame entry, with what the top level left in scope. It runs again
   and again, so its body is a loop's to the deaths in it, and to nothing else:
   a `break` has no loop here. */
static void check_frame(checker *c, ludo_node_id id) {
    c->decl = id;
    c->pending = false;
    for (size_t i = 0; i < c->local_count; i++) {
        c->locals[i].constant = !c->locals[i].persistent; /* ch5 2.6 */
    }
    check_frame_parameters(c, id);
    loop enclosing = enter_loop(c);
    size_t depth = c->loop_depth;
    c->loop_depth = 0;
    for (ludo_node_id it = first(c, child_of_kind(c, id, LUDO_AST_PARAMS)); it != 0;
         it = next(c, it)) {
        bind(c, it, c->facts[it].type, marked_parameter(c, it), true);
    }
    check_block(c, child_of_kind(c, id, LUDO_AST_BLOCK));
    c->loop_depth = depth;
    leave_loop(c, enclosing);
    c->facts[id].state = c->pending ? LUDO_CHECK_PENDING : LUDO_CHECK_CHECKED;
}

/* ch5 3.2: at most one. */
static void check_one_frame(checker *c, ludo_node_id id) {
    if (c->frame == 0) {
        c->frame = id;
        return;
    }
    c->decl = id;
    report(c, id, "bootstrap:check-duplicate", "a program declares one frame entry", 0);
    also(c, c->frame, "it is declared here");
}

/* ch5 2.2: the entry file's top level is one body, read in source order. */
static void check_top_level(checker *c) {
    const ludo_module *entry = &c->program->modules[c->program->module_count - 1];
    begin_body(c);
    c->top_level = true;
    c->result = simple(LUDO_TYPE_UNIT);
    c->receiver = 0;
    c->generics = 0;
    for (ludo_node_id it = first(c, entry->base + entry->file->ast.root); it != 0 && !c->exhausted;
         it = next(c, it)) {
        bool persist = kind_of(c, it) == LUDO_AST_PERSIST;
        if (kind_of(c, it) == LUDO_AST_FRAME) {
            check_one_frame(c, it);
        }
        if (!persist && !is_statement(kind_of(c, it))) {
            continue;
        }
        c->decl = it;
        c->pending = false;
        if (persist) {
            check_persist(c, it);
        } else {
            c->statement = it;
            check_statement(c, it);
            c->statement = 0;
        }
        c->facts[it].state = c->pending ? LUDO_CHECK_PENDING : LUDO_CHECK_CHECKED;
    }
    c->top_level = false;
    if (c->frame != 0 && !c->exhausted) {
        check_frame(c, c->frame);
    }
    c->local_count = 0;
}

/* ch5 2.3, 4.2.1: what runs, and what lasts, is the entry file's. */
static void check_imported_item(checker *c, ludo_node_id id) {
    if (kind_of(c, id) == LUDO_AST_FRAME) {
        report(c, id, "bootstrap:check-module-frame",
               "only the entry file declares the frame entry", 0); /* ch5 3.3 */
        return;
    }
    if (kind_of(c, id) == LUDO_AST_PERSIST) {
        report(c, id, "bootstrap:check-module-persist",
               "only the entry file declares a `persist`: take the state as a parameter", id);
        return;
    }
    words name = module_name(c, ludo_program_module(c->program, id));
    report_text(c, id, "bootstrap:check-module-statement",
                "a module that is used never runs, so it holds no statement", name, name);
}

static void check_decl(checker *c, ludo_node_id id, pass which) {
    ludo_ast_kind kind = kind_of(c, id);
    c->decl = id;
    if (kind == LUDO_AST_PERSIST || kind == LUDO_AST_FRAME || is_statement(kind)) {
        /* The entry file's are one body (check_top_level). */
        if (which == PASS_BODIES && !in_entry(c, id)) {
            check_imported_item(c, id);
        }
        c->facts[id].state = LUDO_CHECK_CHECKED;
        return;
    }
    if (kind == LUDO_AST_ERROR || kind == LUDO_AST_EXPLICIT || kind == LUDO_AST_LIBRARY ||
        kind == LUDO_AST_ATTRIBUTE || kind == LUDO_AST_USE) {
        c->facts[id].state = LUDO_CHECK_NOT_A_DECLARATION;
        return;
    }
    ludo_node_id body = at(c, id)->last_child;
    if (which == PASS_TYPES) {
        check_attributes(c, id);
    }
    if ((which == PASS_CONSTANTS && kind == LUDO_AST_CONST) ||
        (which == PASS_TYPES && kind == LUDO_AST_TYPE_DECL &&
         kind_of(c, body) != LUDO_AST_INTERFACE)) {
        (void)demand(c, id);
        return;
    }
    c->pending = c->facts[id].state == LUDO_CHECK_PENDING;
    c->generics = 0;
    if (kind == LUDO_AST_TYPE_DECL && kind_of(c, body) == LUDO_AST_INTERFACE) {
        if (which == PASS_SIGNATURES) {
            check_interface(c, id, body);
        }
    } else if (kind == LUDO_AST_TYPE_DECL) {
        if (which == PASS_DISTINCTS || which == PASS_BODIES) {
            check_type_decl(c, id, which);
        }
    } else if (kind == LUDO_AST_IMPL) {
        if (which == PASS_IMPLS) {
            check_impl(c, id);
        }
    } else if (kind == LUDO_AST_FN) {
        if (which == PASS_SIGNATURES) {
            check_fn_signature(c, id);
        } else if (which == PASS_BODIES) {
            check_fn_body(c, id);
        }
    } else if (kind == LUDO_AST_EXTERN_ITEM) {
        if (which == PASS_TYPES) {
            check_extern_item(c, id);
        }
    } else if (kind != LUDO_AST_CONST) {
        /* extern fn is the C boundary's. */
        (void)pending(c);
    }
    c->facts[id].state = c->pending ? LUDO_CHECK_PENDING : LUDO_CHECK_CHECKED;
}

/* ch4 4.4: one use binds one name. Reports a use that resolves to nothing. */
static void collect_use(checker *c, const ludo_session *session, const ludo_module *module,
                        ludo_node_id id) {
    resolved_use use = ludo_resolve_use(session, module->file, id - module->base);
    words key = words_of(c, id);
    if (key.length > 2) { /* but of `""`, the entity is what was written */
        key = (words){key.text + 1, key.length - 2};
    }
    if (use.status == USE_NO_LIBRARY) {
        /* ch4 7.2, 7.8: no second place to look, and no guess at the name. */
        report_text(c, id, "bootstrap:check-unknown-library",
                    "the mapping has no library of this name", key, key);
    } else if (use.status == USE_NO_FILE) {
        report_text(c, id, "bootstrap:check-unknown-file", "no file is at this path", key,
                    key); /* ch4 3.5 */
    } else if (use.status == USE_NO_EXTENSION) {
        report_text(c, id, "bootstrap:check-path-form",
                    "a path names a file with its `.ludo` extension", key, key);
    } else if (use.status == USE_BAD_STEM) {
        report_text(c, id, "bootstrap:check-path-form",
                    "the file's stem is not an identifier, so it cannot be bound", key, key);
    } else if (use.status == USE_CROSSES_LIBRARY) {
        report_text(c, id, "bootstrap:check-library-boundary",
                    "a path stays inside its library: reach a library by its name", key,
                    key); /* ch4 3.2 */
    }
    if (use.length == 0) {
        return;
    }
    ludo_node_id target = 0;
    if (use.status == USE_RESOLVED) {
        const ludo_module *named_module =
            &c->program->modules[c->program->module_of_file[use.target->id] - 1];
        target = named_module->base + use.target->ast.root;
        c->facts[id].ref = LUDO_REF_MODULE;
        c->facts[id].target = target;
    }
    char *name = ludo_arena_alloc(c->arena, use.length);
    ludo_binding *grown =
        grow(c, c->bindings, c->binding_count, &c->binding_capacity, sizeof *c->bindings);
    if (name == NULL || grown == NULL) {
        c->exhausted = true;
        return;
    }
    for (size_t i = 0; i < use.length; i++) {
        name[i] = use.name[i] == '-' ? '_' : use.name[i]; /* an unresolved key (ch4 7.2.1) */
    }
    c->bindings = grown;
    c->bindings[c->binding_count++] = (ludo_binding){name, use.length, target};
}

/* What each name of the module is, uses first: a declaration that takes a
   module's name is the duplicate, wherever the `use` line is. */
static void collect(checker *c, const ludo_session *session, size_t index) {
    const ludo_module *module = &c->program->modules[index];
    module_scope *scope = &c->scopes[index];
    ludo_node_id root = module->base + module->file->ast.root;
    scope->explicit_module = child_of_kind(c, root, LUDO_AST_EXPLICIT) != 0;
    scope->first_binding = scope->binding_end = c->binding_count;
    scope->first_decl = scope->decl_end = c->decl_count;
    for (ludo_node_id it = first(c, root); it != 0 && !c->exhausted; it = next(c, it)) {
        if (kind_of(c, it) != LUDO_AST_USE) {
            continue;
        }
        collect_use(c, session, module, it);
        if (c->binding_count == scope->binding_end) {
            continue;
        }
        const ludo_binding *last = &c->bindings[c->binding_count - 1];
        for (size_t i = scope->first_binding; i < scope->binding_end; i++) {
            if (c->bindings[i].length == last->length &&
                memcmp(c->bindings[i].name, last->name, last->length) == 0) {
                report_text(c, it, "bootstrap:check-duplicate", "this name is already declared",
                            (words){last->name, last->length}, (words){last->name, last->length});
                c->binding_count--;
                break;
            }
        }
        scope->binding_end = c->binding_count;
    }
    for (ludo_node_id it = first(c, root); it != 0 && !c->exhausted; it = next(c, it)) {
        if (!declares_name(kind_of(c, it))) {
            continue;
        }
        size_t length = 0;
        const char *text = text_of(c, it, &length);
        bool bound = false;
        for (size_t i = scope->first_binding; i < scope->binding_end && length != 0; i++) {
            bound = bound || (c->bindings[i].length == length &&
                              memcmp(c->bindings[i].name, text, length) == 0);
        }
        if (bound || lookup_decl(c, it) != 0) {
            report(c, it, "bootstrap:check-duplicate", "this name is already declared", it);
            continue;
        }
        ludo_node_id *grown = grow(c, c->decls, c->decl_count, &c->decl_capacity, sizeof *c->decls);
        if (grown == NULL) {
            return;
        }
        c->decls = grown;
        c->decls[c->decl_count++] = it;
        scope->decl_end = c->decl_count;
    }
}

static void collect_types(checker *c) {
    /* Nominal types exist before any signature names them, in any order. A
       distinct's base is resolved by the signature pass that follows. */
    for (size_t i = 0; i < c->decl_count; i++) {
        ludo_node_id decl = c->decls[i];
        if (kind_of(c, decl) == LUDO_AST_TYPE_DECL) {
            c->pending = false;
            c->facts[decl].type = nominal(c, decl);
            c->facts[decl].state = c->pending ? LUDO_CHECK_PENDING : LUDO_CHECK_CHECKED;
        }
    }
}

/* ch2 10.6.0a: every enum a signature names after `rescue`. A fallible type
   inside a block is a local's annotation, not a signature. */
static void find_error_sets(checker *c, ludo_node_id id, bool in_block) {
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        ludo_ast_kind kind = kind_of(c, it);
        ludo_node_id set = kind == LUDO_AST_FALLIBLE_TYPE ? next(c, first(c, it)) : 0;
        ludo_node_id head = first(c, set);
        ludo_node_id name = head != 0 ? next(c, head) : 0;
        if (!in_block && kind_of(c, set) == LUDO_AST_NAMED_TYPE &&
            (is_root(c, head) ||
             (name == 0 && lookup_decl(c, head) == 0 && find_facade_type(c, NULL, 0, head) != 0))) {
            scope_of(c, id)->prelude_error_set = true;
        }
        if (!in_block && kind_of(c, set) == LUDO_AST_NAMED_TYPE &&
            kind_of(c, head) == LUDO_AST_IDENT && (name == 0 || next(c, name) == 0)) {
            ludo_node_id decl = name == 0 ? lookup_decl(c, head) : find_qualified(c, head, name);
            module_scope *scope = scope_of(c, id);
            if (kind_of(c, decl) == LUDO_AST_TYPE_DECL &&
                tkind(c, c->facts[decl].type) == LUDO_TYPE_ENUM) {
                if (scope->error_set == 0) {
                    scope->error_set = decl;
                } else if (decl != scope->error_set && scope->second_error_set == 0) {
                    scope->second_error_set = decl;
                }
            }
        }
        find_error_sets(c, it, in_block || kind == LUDO_AST_BLOCK);
    }
}

/* A distinct's inner was not known when collect interned it. */
static void settle_distinct(checker *c) {
    for (size_t i = 0; i < c->decl_count; i++) {
        ludo_node_id decl = c->decls[i];
        ludo_type_id type = c->facts[decl].type;
        if (kind_of(c, decl) == LUDO_AST_TYPE_DECL && tkind(c, type) == LUDO_TYPE_DISTINCT) {
            ludo_node_id body = 0;
            for (ludo_node_id it = first(c, decl); it != 0; it = next(c, it)) {
                body = it;
            }
            c->types[type].inner = c->facts[first(c, body)].type;
        }
    }
}

/* What one declaration cannot exist without. For a type, the types it holds by
   value. For a constant, the constants its annotation, its initialiser and the
   defaults that takes read, and those in the lengths of the types it is built
   from. */
typedef struct dependencies {
    ludo_node_id root;
    ludo_node_id *seen;   /* per declaration, and per field: the root that last reached it */
    ludo_node_id *origin; /* per declaration: the root's part that reached it */
    ludo_node_id *queue;
    size_t count;
} dependencies;

static void depend(dependencies *s, ludo_node_id decl, ludo_node_id origin) {
    if (s->seen[decl] != s->root) {
        s->seen[decl] = s->root;
        s->origin[decl] = origin;
        s->queue[s->count++] = decl;
    }
}

/* An array of no elements holds none by value, but a constant that is one is
   still built from its element's type. */
static void depend_on_type(const checker *c, dependencies *s, ludo_type_id type,
                           ludo_node_id origin) {
    bool constant = kind_of(c, s->root) == LUDO_AST_CONST;
    while (tkind(c, type) == LUDO_TYPE_OPTIONAL || tkind(c, type) == LUDO_TYPE_FALLIBLE ||
           (tkind(c, type) == LUDO_TYPE_ARRAY && (constant || type_at(c, type)->length != 0))) {
        if (tkind(c, type) == LUDO_TYPE_FALLIBLE) {
            depend_on_type(c, s, type_at(c, type)->error, origin);
        }
        type = type_at(c, type)->inner;
    }
    ludo_type_kind kind = tkind(c, type);
    if (kind == LUDO_TYPE_STRUCT || kind == LUDO_TYPE_ENUM ||
        (kind == LUDO_TYPE_DISTINCT && type_at(c, type)->decl != 0)) {
        depend(s, type_at(c, type)->decl, origin);
    } /* a view, a List, a Handle or a fn holds none of its type by value */
}

/* origin is 0 inside the root's own declaration, where each name is its own. */
static void depend_on_constants(const checker *c, dependencies *s, ludo_node_id id,
                                ludo_node_id origin) {
    if (c->facts[id].ref == LUDO_REF_DECL && kind_of(c, c->facts[id].target) == LUDO_AST_CONST) {
        depend(s, c->facts[id].target, origin != 0 ? origin : id);
    }
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        depend_on_constants(c, s, it, origin);
    }
    if (kind_of(c, id) == LUDO_AST_AGGREGATE && (at(c, id)->flags & LUDO_AST_PREFIXED) != 0) {
        depend_on_type(c, s, c->facts[first(c, id)].type, origin != 0 ? origin : id);
    }
    for (ludo_node_id field = kind_of(c, id) == LUDO_AST_AGGREGATE ? fields_built(c, id) : 0;
         field != 0; field = next(c, field)) {
        ludo_node_id value = default_taken(c, id, field);
        if (value != 0 && s->seen[field] != s->root) {
            s->seen[field] = s->root;
            depend_on_constants(c, s, value, origin != 0 ? origin : id);
        }
    }
}

/* A constant waits for its type, and a type for the constants in its lengths. A
   default is no part of that: a constant waits for those it takes. */
static void depend_on_lengths(const checker *c, dependencies *s, ludo_node_id body,
                              ludo_node_id origin) {
    bool fields = kind_of(c, body) == LUDO_AST_STRUCT;
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        depend_on_constants(c, s, fields ? first(c, part) : part, origin);
    }
}

static void depend_on_parts(const checker *c, dependencies *s, ludo_node_id decl) {
    ludo_node_id origin = decl == s->root ? 0 : s->origin[decl];
    ludo_node_id body = at(c, decl)->last_child;
    ludo_ast_kind kind = kind_of(c, body);
    if (kind_of(c, decl) == LUDO_AST_CONST) {
        for (ludo_node_id it = first(c, decl); it != 0; it = next(c, it)) {
            depend_on_constants(c, s, it, origin);
        }
        depend_on_type(c, s, c->facts[decl].type, origin != 0 ? origin : body);
        return;
    }
    if (kind_of(c, s->root) == LUDO_AST_CONST) {
        depend_on_lengths(c, s, body, origin);
    }
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        ludo_node_id by = origin != 0 ? origin : part;
        if (kind == LUDO_AST_ENUM) {
            for (ludo_node_id it = first(c, part); it != 0; it = next(c, it)) {
                depend_on_type(c, s, c->facts[it].type, by);
            }
        } else if (kind == LUDO_AST_STRUCT || kind == LUDO_AST_DISTINCT) {
            depend_on_type(c, s, c->facts[part].type, by);
        }
    }
}

/* ch2 14.1 for types, ch4 12.3.1 for constants. Reported once per declaration
   on the cycle, at the part that closes it, so the errors together name the
   cycle. Breadth-first, so a long chain costs no native stack. */
static void check_cycles(checker *c, ludo_ast_kind of) {
    size_t nodes = c->ast->count;
    dependencies s = {.seen = ludo_arena_alloc(c->arena, nodes * sizeof *s.seen),
                      .origin = ludo_arena_alloc(c->arena, nodes * sizeof *s.origin),
                      .queue = ludo_arena_alloc(c->arena, (c->decl_count + 1) * sizeof *s.queue)};
    if (s.seen == NULL || s.origin == NULL || s.queue == NULL) {
        c->exhausted = true;
        return;
    }
    memset(s.seen, 0, nodes * sizeof *s.seen);
    for (size_t i = 0; i < c->decl_count; i++) {
        s.root = c->decls[i];
        if (kind_of(c, s.root) != of) {
            continue;
        }
        s.count = 0;
        depend_on_parts(c, &s, s.root);
        for (size_t done = 0; done < s.count && s.seen[s.root] != s.root; done++) {
            depend_on_parts(c, &s, s.queue[done]);
        }
        if (s.seen[s.root] != s.root) {
            continue;
        }
        c->decl = s.root;
        if (of == LUDO_AST_CONST) {
            report(c, s.origin[s.root], "bootstrap:check-constant-cycle",
                   "this constant depends on itself", s.root);
        } else {
            report(c, s.origin[s.root], "bootstrap:check-self-inclusion",
                   "this type contains itself by value", s.root);
        }
    }
}

static void run_pass(checker *c, pass which) {
    for (size_t m = 0; m < c->program->module_count; m++) {
        const ludo_module *module = &c->program->modules[m];
        for (ludo_node_id it = first(c, module->base + module->file->ast.root);
             it != 0 && !c->exhausted; it = next(c, it)) {
            if (which < PASS_SIGNATURES || c->facts[it].state != LUDO_CHECK_NOT_A_DECLARATION) {
                check_decl(c, it, which);
            }
        }
    }
}

static bool take_parse_diagnostics(checker *c) {
    for (size_t m = 0; m < c->program->module_count; m++) {
        const ludo_parsed_file *file = c->program->modules[m].file;
        for (size_t i = 0; i < file->diagnostic_count; i++) {
            ludo_diagnostic *grown = grow(c, c->diagnostics, c->diagnostic_count,
                                          &c->diagnostic_capacity, sizeof *c->diagnostics);
            if (grown == NULL) {
                return false;
            }
            c->diagnostics = grown;
            c->diagnostics[c->diagnostic_count++] = file->diagnostics[i];
        }
    }
    return true;
}

ludo_frontend_status ludo_check_program(ludo_session *session, const ludo_parsed_file *entry,
                                        const ludo_checked_program **out) {
    *out = NULL;
    ludo_arena *arena = &session->check_arena;
    ludo_checked_program *checked = ludo_arena_alloc(arena, sizeof *checked);
    if (checked == NULL || !ludo_link_program(session, entry, checked)) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }
    checker c = {.arena = arena, .session = session, .program = checked, .ast = &checked->ast};
    size_t nodes = checked->ast.count;
    c.facts = nodes <= SIZE_MAX / sizeof *c.facts
                  ? ludo_arena_alloc(c.arena, nodes * sizeof *c.facts)
                  : NULL;
    c.scopes = ludo_arena_alloc(c.arena, checked->module_count * sizeof *c.scopes);
    c.chain = ludo_arena_alloc(c.arena, nodes * sizeof *c.chain);
    c.nested = ludo_arena_alloc(c.arena, nodes * sizeof *c.nested);
    c.types = ludo_arena_alloc(c.arena, 64 * sizeof *c.types);
    c.constants = ludo_arena_alloc(c.arena, nodes * sizeof *c.constants);
    c.demands = ludo_arena_alloc(c.arena, nodes * sizeof *c.demands);
    c.settled = ludo_arena_alloc(c.arena, nodes * sizeof *c.settled);
    if (c.facts == NULL || c.scopes == NULL || c.chain == NULL || c.nested == NULL ||
        c.types == NULL || c.constants == NULL || c.demands == NULL || c.settled == NULL) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }
    memset(c.facts, 0, nodes * sizeof *c.facts);
    memset(c.scopes, 0, checked->module_count * sizeof *c.scopes);
    memset(c.chain, 0, nodes * sizeof *c.chain);
    memset(c.nested, 0, nodes * sizeof *c.nested);
    memset(c.settled, 0, nodes * sizeof *c.settled);
    memset(c.constants, 0, nodes * sizeof *c.constants);
    memset(c.demands, 0, nodes * sizeof *c.demands);
    c.type_capacity = 64;
    for (size_t i = 0; i < LUDO_TYPE_FIXED_COUNT; i++) {
        c.types[i] = (ludo_type){.kind = (ludo_type_kind)i};
    }
    c.type_count = LUDO_TYPE_FIXED_COUNT;
    if (!take_parse_diagnostics(&c)) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }

    for (size_t m = 0; m < checked->module_count; m++) {
        collect(&c, session, m);
    }
    collect_types(&c);
    for (size_t m = 0; m < checked->module_count && !c.exhausted; m++) {
        find_error_sets(&c, checked->modules[m].base + checked->modules[m].file->ast.root, false);
    }
    run_pass(&c, PASS_DISTINCTS);
    settle_distinct(&c);
    c.demanding = true;
    run_pass(&c, PASS_CONSTANTS);
    run_pass(&c, PASS_TYPES);
    if (!c.exhausted) {
        check_cycles(&c, LUDO_AST_TYPE_DECL);
    }
    run_pass(&c, PASS_SIGNATURES);
    run_pass(&c, PASS_IMPLS);
    run_pass(&c, PASS_BODIES);
    if (!c.exhausted) {
        check_top_level(&c);
    }
    if (!c.exhausted) {
        check_cycles(&c, LUDO_AST_CONST);
    }
    if (c.exhausted) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }
    const module_scope *own = &c.scopes[checked->module_count - 1];
    checked->bindings = c.binding_count != 0 ? c.bindings + own->first_binding : NULL;
    checked->binding_count = own->binding_end - own->first_binding;
    checked->types = c.types;
    checked->type_count = c.type_count;
    checked->facts = c.facts;
    checked->instances = c.instances;
    checked->instance_count = c.instance_count;
    checked->impls = c.impls;
    checked->impl_count = c.impl_count;
    checked->diagnostics = c.diagnostics;
    checked->diagnostic_count = c.diagnostic_count;
    *out = checked;
    return LUDO_FRONTEND_OK;
}
