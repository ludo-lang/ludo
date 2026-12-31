/* What the parts of the checker share. Private to the checker: only check.c and
   the check_*.c files include it.

   The checker is one recursive walk over one `checker`, cut by subject:

     check.c             the passes, and what each name of a module is
     check_decl.c        declarations: signatures, bodies, types, the top level
     check_const.c       what folds, settling on first read, and cycles
     check_stmt.c        statements, bindings and loops
     check_match.c       `match` and its patterns
     check_expr.c        an expression by its kind; names, members and marks
     check_operators.c   literals, operators and casts
     check_literals.c    `{...}`: structs, arrays and descriptors
     check_calls.c       calls, of whatever is called
     check_containers.c  what the language gives List and TextBuf
     check_generics.c    interfaces, inference and instances
     check_type_expr.c   a type as it is written, and the types of `$.`
     check_views.c       what an expression moves, lends and derives from
     check_moves.c       which locals are still alive
     check_types.c       the type table, and questions about one type
     check_names.c       what a name denotes, and the tables that find by a hash
     check_early.c       what top level reads that only a frame has
     check_report.c      diagnostics, and lines read as one

   What comes after the checker (interp/, and a lowering step) reads none of
   this. Its input is the ludo_checked_program of ludo_frontend.h, and
   ludo_check_program (check.c) is the one place that publishes into it:

     published   types, facts, instances, impls, bindings, diagnostics
     dropped     everything else below: locals, events, scopes, and the values
                 constants folded to

   So what a later step needs and cannot find there is a field to publish, not
   a reason to include this header.

   A function here is named ludo_check_, because it has external linkage. The
   small ones every part calls are inline and keep a short name. The comment
   that says what a function decides is at its definition. */
#ifndef LUDO_CHECKER_H
#define LUDO_CHECKER_H

#include "facades.h"
#include "session.h"

#include <stdint.h>
#include <string.h>

/* ---- State ------------------------------------------------------------------ */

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
   number and y for a vec2, and for an array or a struct the literal that builds it. Neither known
   nor a literal also covers what the fold does not compute: bools, and anything a later band types.
 */
typedef struct folded {
    bool known;
    uint64_t bits;
    double number;
    double y;
    ludo_node_id literal;
} folded;

/* Finds an item of an array by what it holds, without reading the others: the
   items' hashes and places, open to the next free slot. */
typedef struct lookup_slot {
    uint64_t hash;
    size_t item; /* 1 + its index in the array, or 0: free */
} lookup_slot;

typedef struct lookup_table {
    lookup_slot *slots;
    size_t capacity; /* a power of two, or 0 */
    size_t count;
} lookup_table;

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
    lookup_table type_index; /* types, but for the fixed ones */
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
    lookup_table decl_names; /* decls, by module and name */
    ludo_binding *bindings;  /* the names `use` lines bind */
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
    ludo_node_id persist;      /* the persist whose initialiser is being checked, or 0 */
    ludo_node_id statement;    /* the top-level statement being checked, or 0 */
    ludo_node_id loop_subject; /* of the `for` read last: the one place for `pairs()` */
    ludo_node_id canvas_call;  /* the program's one set_canvas, once it is read */
    ludo_node_id folder;       /* the program's one folder, once it is read */
    ludo_node_id frame;        /* the program's one frame entry, once it is read */
    size_t searches;

    ludo_node_id let;    /* the `:=` or typed binding whose initialiser is being checked, or 0 */
    ludo_node_id joined; /* the last expression reported for running over a line's end, or 0 */

    bool constant; /* checking what must fold, which reports a name that cannot */
    bool inferred; /* completing an argument whose typed items infer_argument read */
    bool pending;  /* the declaration being checked reached a later band */
    bool exhausted;

    /* What the PENDING declarations wait for. A PENDING type's length is one more than the
       index of the construct that it stands for, or 0. */
    ludo_waiting *waiting;
    size_t waiting_count;
    size_t waiting_capacity;
} checker;

/* ---- Memory and the tree ---------------------------------------------------- */

static inline void *grow(checker *c, void *items, size_t count, size_t *capacity, size_t size) {
    void *room = ludo_arena_grow(c->arena, items, count, capacity, size);
    c->exhausted = c->exhausted || room == NULL;
    return room;
}

#define HASH_START UINT64_C(14695981039346656037)

/* FNV-1a, a value at a time. */
static inline uint64_t hash_with(uint64_t hash, uint64_t value) {
    return (hash ^ value) * UINT64_C(1099511628211);
}

/* The next item that was added with this hash, or SIZE_MAX. *probe starts at 0. An item
   that has the hash may still be another one, so the caller compares. In check_names.c. */
size_t ludo_check_table_next(const lookup_table *table, uint64_t hash, size_t *probe);
void ludo_check_table_add(checker *c, lookup_table *table, uint64_t hash, size_t item);

static inline const ludo_ast_node *at(const checker *c, ludo_node_id id) {
    return &c->ast->nodes[id];
}

static inline ludo_ast_kind kind_of(const checker *c, ludo_node_id id) {
    return id == 0 ? LUDO_AST_ERROR : at(c, id)->kind;
}

static inline ludo_node_id first(const checker *c, ludo_node_id id) {
    return id == 0 ? 0 : at(c, id)->first_child;
}

static inline ludo_node_id next(const checker *c, ludo_node_id id) {
    return at(c, id)->next_sibling;
}

static inline ludo_node_id child_of_kind(const checker *c, ludo_node_id id, ludo_ast_kind kind) {
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        if (kind_of(c, it) == kind) {
            return it;
        }
    }
    return 0;
}

static inline size_t child_count(const checker *c, ludo_node_id id) {
    size_t count = 0;
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
        count++;
    }
    return count;
}

static inline const char *text_of(const checker *c, ludo_node_id id, size_t *length) {
    return ludo_program_text(c->program, id, length);
}

static inline ludo_token_kind token_kind(const checker *c, ludo_node_id id) {
    const ludo_token *token = ludo_program_token(c->program, id);
    return token != NULL ? token->kind : LUDO_TOK_EOF;
}

static inline bool named(const checker *c, ludo_node_id id, const char *name) {
    size_t length = 0;
    const char *text = text_of(c, id, &length);
    return length == strlen(name) && memcmp(text, name, length) == 0;
}

static inline bool same_name(const checker *c, ludo_node_id a, ludo_node_id b) {
    size_t la = 0;
    size_t lb = 0;
    const char *ta = text_of(c, a, &la);
    const char *tb = text_of(c, b, &lb);
    return la == lb && memcmp(ta, tb, la) == 0;
}

static inline bool in_entry(const checker *c, ludo_node_id id) {
    return ludo_program_module(c->program, id) ==
           &c->program->modules[c->program->module_count - 1];
}

static inline module_scope *scope_of(const checker *c, ludo_node_id id) {
    return &c->scopes[ludo_program_module(c->program, id) - c->program->modules];
}

static inline bool is_root(const checker *c, ludo_node_id id) {
    return kind_of(c, id) == LUDO_AST_ROOT;
}

/* ---- Diagnostics: check_report.c -------------------------------------------- */

/* Text that is not NUL-terminated, as a source's is not. */
typedef struct words {
    const char *text;
    size_t length;
} words;

static inline words words_of(const checker *c, ludo_node_id id) {
    words made = {0};
    made.text = text_of(c, id, &made.length);
    return made;
}

void ludo_check_report_text(checker *c, ludo_node_id at_node, const char *code, const char *message,
                            words subject, words entity);
void ludo_check_report(checker *c, ludo_node_id at_node, const char *code, const char *message,
                       ludo_node_id subject);
void ludo_check_also_at(checker *c, ludo_span place, const char *note);
void ludo_check_also(checker *c, ludo_node_id place, const char *note);
words ludo_check_module_name(const checker *c, const ludo_module *module);

#define JOINED_NOTE                                                                                \
    "this line was read as part of the one above: if it is the function's value, "                 \
    "write `return` before it"

/* Two lines read as one: each report returns false where that did not happen. */
bool ludo_check_line_ends_after(const checker *c, ludo_node_id id, ludo_span *second);
bool ludo_check_is_sign(const checker *c, ludo_node_id id);
ludo_node_id ludo_check_find_joined(const checker *c, ludo_node_id id, size_t limit,
                                    ludo_span *second);
bool ludo_check_report_joined(checker *c, ludo_node_id id);
bool ludo_check_report_joined_name(checker *c, ludo_node_id name);

/* ---- Types: check_types.c --------------------------------------------------- */

/* Two type ids are equal exactly when the types are, so a type is made by
   ludo_check_intern or ludo_check_wrap and by nothing else. */
ludo_type_id ludo_check_intern(checker *c, ludo_type type);
ludo_type_id ludo_check_wrap(checker *c, ludo_type_kind kind, ludo_type_id inner);

static inline ludo_type_id simple(ludo_type_kind kind) { return LUDO_TYPE_ID_OF(kind); }

static inline const ludo_type *type_at(const checker *c, ludo_type_id id) { return &c->types[id]; }

static inline ludo_type_kind tkind(const checker *c, ludo_type_id id) { return c->types[id].kind; }

/* PENDING and INVALID satisfy everything: the first belongs to a later band,
   the second was already reported. */
static inline bool soft(const checker *c, ludo_type_id id) {
    ludo_type_kind kind = tkind(c, id);
    return kind == LUDO_TYPE_PENDING || kind == LUDO_TYPE_INVALID;
}

static inline bool is_integer(const checker *c, ludo_type_id id) {
    ludo_type_kind kind = tkind(c, id);
    return kind >= LUDO_TYPE_I8 && kind <= LUDO_TYPE_USIZE;
}

static inline bool is_float(const checker *c, ludo_type_id id) {
    ludo_type_kind kind = tkind(c, id);
    return kind == LUDO_TYPE_F32 || kind == LUDO_TYPE_F64;
}

static inline bool is_numeric(const checker *c, ludo_type_id id) {
    return is_integer(c, id) || is_float(c, id);
}

/* A quantity (ch2 3.2), of the program or of the language (ch6 3.7.1), over a number. */
static inline bool is_numeric_distinct(const checker *c, ludo_type_id id) {
    const ludo_type *t = type_at(c, id);
    if (t->kind != LUDO_TYPE_DISTINCT || !is_numeric(c, t->inner)) {
        return false;
    }
    const ludo_node_id body = child_of_kind(c, t->decl, LUDO_AST_DISTINCT);
    return t->decl == 0 || (at(c, body)->flags & LUDO_AST_NUMERIC) != 0;
}

/* A type with elements in place: what indexes, slices and iterates. */
static inline bool has_elements(const checker *c, ludo_type_id id) {
    ludo_type_kind kind = tkind(c, id);
    return kind == LUDO_TYPE_VIEW || kind == LUDO_TYPE_ARRAY || kind == LUDO_TYPE_LIST;
}

/* A `string` is read as its bytes are (ch2 17.2.2), and is no container of them. */
static inline bool reads_items(const checker *c, ludo_type_id id) {
    return has_elements(c, id) || tkind(c, id) == LUDO_TYPE_STRING;
}

static inline bool is_facade(const checker *c, ludo_type_id id, ludo_facade_type which) {
    return tkind(c, id) == LUDO_TYPE_FACADE && type_at(c, id)->facade == which;
}

/* The kinds that are one type built from one other. */
static inline bool one_inner(ludo_type_kind kind) {
    return kind == LUDO_TYPE_VIEW || kind == LUDO_TYPE_OPTIONAL || kind == LUDO_TYPE_ARRAY ||
           kind == LUDO_TYPE_LIST || kind == LUDO_TYPE_HANDLE || kind == LUDO_TYPE_RANGE ||
           kind == LUDO_TYPE_REV_RANGE;
}

bool ludo_check_carries_view(const checker *c, ludo_type_id id);
bool ludo_check_is_view(const checker *c, ludo_type_id id);
bool ludo_check_widens(const checker *c, ludo_type_id from, ludo_type_id to);
bool ludo_check_assignable(checker *c, ludo_type_id from, ludo_type_id to);

/* A name put together for a message, cut where the room ends. */
typedef struct spelling {
    char text[128];
    size_t length;
} spelling;

static inline words spelled(const spelling *from) { return (words){from->text, from->length}; }

void ludo_check_append(spelling *out, const char *text, size_t count);
void ludo_check_type_name(const checker *c, ludo_type_id id, spelling *out);
void ludo_check_report_type(checker *c, ludo_node_id at_node, const char *code, const char *message,
                            ludo_type_id type);

/* ---- Names: check_names.c --------------------------------------------------- */

local *ludo_check_lookup_local(checker *c, ludo_node_id name);
void ludo_check_add_decl(checker *c, ludo_node_id decl);
ludo_node_id ludo_check_lookup_in(const checker *c, ludo_node_id within, ludo_node_id name);
ludo_node_id ludo_check_lookup_decl(const checker *c, ludo_node_id name);
const ludo_binding *ludo_check_lookup_binding(const checker *c, ludo_node_id name);
ludo_node_id ludo_check_lookup_generic(const checker *c, ludo_node_id name);
ludo_node_id ludo_check_find_qualified(const checker *c, ludo_node_id receiver, ludo_node_id name);
ludo_node_id ludo_check_qualified(checker *c, const ludo_binding *bound, ludo_node_id receiver,
                                  ludo_node_id name);
bool ludo_check_is_public(const checker *c, ludo_node_id decl);
bool ludo_check_declares_name(ludo_ast_kind kind);
bool ludo_check_is_statement(ludo_ast_kind kind);
bool ludo_check_in_unread_prelude(const checker *c, ludo_node_id id);

/* ---- Which locals are alive: check_moves.c ---------------------------------- */

/* What a view derives from. temporary: some part of it is a value no binding
   holds, so there is no origin to name. */
typedef struct origins {
    const ludo_node_id *ids;
    size_t count;
    bool temporary;
} origins;

bool ludo_check_contains(const ludo_node_id *ids, size_t count, ludo_node_id id);
origins ludo_check_unite(checker *c, origins a, origins b);
/* A local comes into scope with ludo_check_bind, and ludo_check_derives says what its view is of.
 */
void ludo_check_bind(checker *c, ludo_node_id def, ludo_type_id type, bool mutable_place,
                     bool parameter);
void ludo_check_derives(checker *c, origins from);
void ludo_check_use_local(checker *c, local *entry, ludo_node_id node);
void ludo_check_kill(checker *c, ludo_node_id def, ludo_node_id node, death why);
void ludo_check_record(checker *c, event_kind kind, ludo_node_id def, ludo_node_id node);
bool ludo_check_remember(checker *c, take **list, size_t *count, size_t *capacity, size_t index,
                         const local *before);
void ludo_check_replay(checker *c, size_t from, size_t to, size_t limit);
void ludo_check_report_dead(checker *c, local *entry, ludo_node_id node);
/* Each enter's result goes to its leave. */
scope ludo_check_enter_scope(checker *c);
void ludo_check_leave_scope(checker *c, scope entered);
loop ludo_check_enter_loop(checker *c);
void ludo_check_leave_loop(checker *c, loop enclosing);
void ludo_check_jump(checker *c, ludo_node_id id);
bool ludo_check_move_only(checker *c, ludo_type_id id);
void ludo_check_move_path(checker *c, ludo_type_id type, spelling *out);

/* ---- What an expression moves, lends and derives from: check_views.c --------
   These read the facts of an expression, so it has been checked before. */

/* A call's arguments. ch2 13.1: `a.f(b)` passes a first, and a is no sibling of
   b in the tree. */
typedef struct arguments {
    ludo_node_id receiver; /* already checked, or 0 */
    ludo_node_id rest;
    size_t start; /* the event count before the receiver was */
} arguments;

static inline ludo_node_id first_argument(arguments args) {
    return args.receiver != 0 ? args.receiver : args.rest;
}

static inline ludo_node_id next_argument(const checker *c, arguments args, ludo_node_id it) {
    return it == args.receiver ? args.rest : next(c, it);
}

void ludo_check_consume(checker *c, ludo_node_id id, ludo_type_id want, bool leaves);
origins ludo_check_derive(checker *c, ludo_node_id id);
origins ludo_check_arenas(checker *c, origins from);
void ludo_check_scratch_escape(checker *c, ludo_node_id value, ludo_type_id want);
bool ludo_check_writable(const checker *c, ludo_node_id id);
bool ludo_check_reads_string(const checker *c, ludo_node_id id);
bool ludo_check_report_string_written(checker *c, ludo_node_id value);
void ludo_check_lent(checker *c, ludo_node_id at_node, const local *entry);
bool ludo_check_marked_parameter(const checker *c, ludo_node_id param);
void ludo_check_pass_argument(checker *c, ludo_node_id arg, ludo_type_id want, bool marked_param,
                              bool view_source);
void ludo_check_view_kept(checker *c, ludo_node_id value, size_t since);
bool ludo_check_handed(checker *c, ludo_node_id value, origins from, size_t begin, size_t end,
                       bool lends, bool moves);

/* What a call did with one argument, as event counts: evaluating it is
   [start, handed), and giving it to the callee is [handed, the next start). */
typedef struct handover {
    size_t start;
    size_t handed;
    bool view;   /* the callee reads or writes a place through it */
    bool marked; /* it is a `!` argument */
    bool whole;  /* and that place is a container itself */
} handover;

handover ludo_check_pass_to(checker *c, ludo_node_id it, ludo_type_id want, bool marked,
                            bool view_source, size_t start);
void ludo_check_views_at_call(checker *c, arguments args, const handover *list);

/* ---- Types as they are written: check_type_expr.c --------------------------- */

ludo_type_id ludo_check_resolve_type(checker *c, ludo_node_id id);
ludo_type_id ludo_check_nominal(checker *c, ludo_node_id decl);
/* ---- What is not read yet: check_pending.c ----------------------------------- */

/* Each leaves c->decl waiting for the construct at id, and returns a PENDING type that says so.
   What it is called is `what`, or `before` and then a name in backticks: one that is given, a
   type's, or a path as the program writes it, `$.time.now`. */
ludo_type_id ludo_check_pending(checker *c, ludo_node_id id, const char *what);
ludo_type_id ludo_check_pending_named(checker *c, ludo_node_id id, const char *before, words name);
ludo_type_id ludo_check_pending_type(checker *c, ludo_node_id id, const char *before,
                                     ludo_type_id type);
ludo_type_id ludo_check_pending_path(checker *c, ludo_node_id id, const char *before,
                                     ludo_node_id path);
/* For what decl waits for, or for decl itself. */
ludo_type_id ludo_check_pending_with(checker *c, ludo_node_id id, ludo_node_id decl);
/* id has this PENDING type, which another declaration may have given it. */
void ludo_check_pending_use(checker *c, ludo_node_id id, ludo_type_id type);

ludo_type_id ludo_check_stored(checker *c, ludo_node_id id, ludo_node_id subject,
                               ludo_type_id type);
/* `$.`, whose tables are facades.c. */
ludo_type_id ludo_check_facade_type(checker *c, ludo_facade_type id);
ludo_type_id ludo_check_signature_type_of(checker *c, ludo_signature_type type);
ludo_type_id ludo_check_find_facade_type(checker *c, const char *module, ludo_node_id module_node,
                                         ludo_node_id name);
bool ludo_check_find_facade_field(checker *c, ludo_facade_type owner, ludo_node_id name,
                                  uint32_t *index, ludo_type_id *type);
void ludo_check_append_facade_type(spelling *out, ludo_facade_type id);

/* ---- Constraints and generics: check_generics.c ----------------------------- */

ludo_node_id ludo_check_resolve_constraint(checker *c, ludo_node_id id);
ludo_node_id ludo_check_find_member(checker *c, ludo_node_id call, ludo_node_id name,
                                    ludo_node_id *constraint, uint32_t *index);
ludo_type_id ludo_check_member_call(checker *c, ludo_node_id call, ludo_node_id callee,
                                    ludo_node_id member, ludo_node_id constraint, uint32_t index);
ludo_type_id ludo_check_generic_call(checker *c, ludo_node_id call, arguments args,
                                     ludo_node_id decl);
void ludo_check_interface(checker *c, ludo_node_id id, ludo_node_id body);
void ludo_check_impl(checker *c, ludo_node_id id);

/* ---- Expressions ------------------------------------------------------------ */

/* expected is the type the place wants, or 0: it types a literal, and an
   expression that has another type is not an error yet. The type is returned
   and is in the node's fact. */
ludo_type_id ludo_check_expr(checker *c, ludo_node_id id, ludo_type_id expected);
ludo_type_id ludo_check_grouped(checker *c, ludo_node_id id, ludo_type_id expected);
ludo_type_id ludo_check_decl_value(checker *c, ludo_node_id id, ludo_node_id decl);
ludo_node_id ludo_check_find_field(const checker *c, ludo_node_id decl, ludo_node_id name,
                                   uint32_t *index);
ludo_node_id ludo_check_find_variant(const checker *c, ludo_node_id decl, ludo_node_id name,
                                     uint32_t *index);
bool ludo_check_has_plain_field(checker *c, ludo_node_id name, ludo_type_id receiver);
ludo_type_id ludo_check_variant_ref(checker *c, ludo_node_id id, ludo_node_id decl, bool called);
bool ludo_check_names_generic(checker *c, ludo_node_id base);
const ludo_binding *ludo_check_module_receiver(checker *c, ludo_node_id receiver);
ludo_node_id ludo_check_type_receiver(checker *c, ludo_node_id receiver);
bool ludo_check_rooted(const checker *c, ludo_node_id id);
ludo_node_id ludo_check_place_root(const checker *c, ludo_node_id id, bool *marked);
bool ludo_check_report_channel_written(checker *c, ludo_node_id place);
bool ludo_check_names_const(checker *c, ludo_node_id id);
bool ludo_check_names_none(checker *c, ludo_node_id id);
bool ludo_check_calls_some(checker *c, ludo_node_id id);
ludo_type_id ludo_check_facade_enum(checker *c, ludo_node_id id);
uint32_t ludo_check_facade_value(const checker *c, ludo_node_id id);
void ludo_check_report_constant(checker *c, ludo_node_id at_node, ludo_node_id name);
bool ludo_check_is_range(const checker *c, ludo_node_id id);

/* check_operators.c */
ludo_type_id ludo_check_literal(checker *c, ludo_node_id id, ludo_type_id expected);
ludo_type_id ludo_check_binary(checker *c, ludo_node_id id, ludo_type_id expected);
ludo_type_id ludo_check_unary(checker *c, ludo_node_id id, ludo_type_id expected);
ludo_type_id ludo_check_cast(checker *c, ludo_node_id id);
ludo_type_id ludo_check_scalar_of(const checker *c, ludo_type_id type);
ludo_type_id ludo_check_arithmetic(checker *c, ludo_node_id at_node, ludo_token_kind op,
                                   ludo_type_id left, ludo_type_id right);
bool ludo_check_is_numeric_literal(const checker *c, ludo_node_id id);
bool ludo_check_literal_value(const checker *c, ludo_node_id id, uint64_t *value);
uint64_t ludo_check_integer_max(ludo_type_kind kind);

/* check_literals.c */
ludo_type_id ludo_check_aggregate(checker *c, ludo_node_id id, ludo_type_id expected);
void ludo_check_item(checker *c, ludo_node_id value, ludo_type_id want);
bool ludo_check_is_fill_arm(const checker *c, ludo_node_id item);

/* check_calls.c */

/* What a call is checked against. A declared function and an interface member
   have params; a facade's row says the rest itself. */
typedef struct callable {
    const ludo_type *fn;
    ludo_node_id params;
    size_t optional; /* how many of the last parameters have a default */
} callable;

ludo_type_id ludo_check_call(checker *c, ludo_node_id id, ludo_type_id expected);
ludo_type_id ludo_check_args(checker *c, ludo_node_id call, arguments args, callable to);
ludo_type_id ludo_check_argument(checker *c, arguments args, ludo_node_id it, ludo_type_id want);
ludo_type_id ludo_check_missing_arguments(checker *c, ludo_node_id call, size_t count,
                                          ludo_node_id params_node);
bool ludo_check_same_place(const checker *c, ludo_type_id got, ludo_type_id want);

/* check_containers.c */
ludo_type_id ludo_check_list_method(checker *c, ludo_node_id id, arguments args);
ludo_type_id ludo_check_text_method(checker *c, ludo_node_id id, arguments args);
ludo_type_id ludo_check_list_from(checker *c, ludo_node_id id, ludo_node_id callee,
                                  ludo_type_id expected);
bool ludo_check_names_list(checker *c, ludo_node_id id);
ludo_type_id ludo_check_format(checker *c, ludo_node_id id, ludo_node_id dst);

/* ---- Statements: check_stmt.c, check_match.c -------------------------------- */

void ludo_check_block(checker *c, ludo_node_id block);
void ludo_check_statement(checker *c, ludo_node_id id);
void ludo_check_exit(checker *c, ludo_node_id id);
void ludo_check_match(checker *c, ludo_node_id id);
bool ludo_check_diverges(const checker *c, ludo_node_id id);
bool ludo_check_block_diverges(const checker *c, ludo_node_id block);
ludo_type_id ludo_check_held(checker *c, ludo_node_id at_node, ludo_node_id name,
                             ludo_type_id type);
bool ludo_check_holds(checker *c, ludo_node_id name, ludo_type_id type, ludo_type_kind kind,
                      spelling *out);

/* ---- Constants, and what settles on first read: check_const.c --------------- */

ludo_type_id ludo_check_constant(checker *c, ludo_node_id id, ludo_type_id expected);
folded ludo_check_fold_constant(checker *c, ludo_node_id id, ludo_node_id decl);
const uint8_t *ludo_check_string_bytes(checker *c, ludo_node_id literal, size_t *count);
bool ludo_check_foldable(checker *c, ludo_node_id id);
void ludo_check_default(checker *c, ludo_node_id field, ludo_node_id value);
ludo_node_id ludo_check_default_taken(const checker *c, ludo_node_id literal, ludo_node_id field);
ludo_node_id ludo_check_fields_built(const checker *c, ludo_node_id literal);
progress ludo_check_demand(checker *c, ludo_node_id decl);
ludo_type_id ludo_check_demand_values(checker *c, ludo_type_id type);
void ludo_check_cycles(checker *c, ludo_ast_kind of);

/* ---- Declarations: check_decl.c --------------------------------------------- */

/* Constants first, because an array length in a type folds from them, and
   before those the distinct types a constant may have; then the types, so a
   signature may name one declared below it. A constant may be built from a type
   whose lengths read other constants, so within these two passes a declaration
   is settled when it is first read (ludo_check_demand). Then the signatures every body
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

void ludo_check_decl(checker *c, ludo_node_id id, pass which);
void ludo_check_type_decl(checker *c, ludo_node_id id, pass which);
void ludo_check_signature(checker *c, ludo_node_id id);
void ludo_check_generic_params(checker *c, ludo_node_id generics);
void ludo_check_top_level(checker *c);

/* ---- What top level may not read: check_early.c ------------------------------ */

void ludo_check_before_the_frame(checker *c, const ludo_checked_program *program);

#endif /* LUDO_CHECKER_H */
