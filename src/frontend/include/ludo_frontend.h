/* The frontend's umbrella header. One per library, ludo_ prefix on everything
   exported, no varargs, no errno (#130). Lexer, per-file session parsing and
   diagnostic values are embeddable without ambient I/O. */
#ifndef LUDO_FRONTEND_H
#define LUDO_FRONTEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ludo_arena.h"
#include "ludo_ast.h"
#include "ludo_types.h"

/* Compile-time identity of the library, so the gate has something to link. */
const char *ludo_frontend_version(void);

/* ---- The lexer (#141) -------------------------------------------------------

   A pull lexer over a buffer the caller owns: it allocates nothing, copies
   nothing and keeps no state outside the ludo_lexer the caller holds, so the
   session that will own an arena (#130) can store tokens however it likes.

   It is total. Every byte of the input lands in exactly one token, in order,
   and the tokens tile the buffer with no gap and no overlap -- the span
   property #130 paid for, and the invariant the fuzz target checks. A problem
   in the source never stops it: the offending bytes become a token carrying a
   ludo_lex_error, and the parser turns that into a ch7 diagnostic.

   Trivia rides the token stream, never the AST (#130): whitespace and comments
   are tokens like any other, and ludo_token_kind_is_trivia says which. */

/* Grouped: the kinds whose text varies, then the core keywords (grammar.ebnf
   Keyword), the type-sublanguage keywords (TypeKeyword), and the punctuation
   every quoted terminal of grammar.ebnf §1 and §2 spells. */
typedef enum ludo_token_kind {
    LUDO_TOK_EOF,
    LUDO_TOK_WHITESPACE,
    LUDO_TOK_COMMENT,
    LUDO_TOK_IDENT,
    LUDO_TOK_INT,
    LUDO_TOK_FLOAT,
    LUDO_TOK_STRING,
    /* Bytes that start no token: one Unicode scalar, or one byte of malformed
       UTF-8. Always carries an error. */
    LUDO_TOK_ERROR,

    LUDO_TOK_KW_AND,
    LUDO_TOK_KW_AS,
    LUDO_TOK_KW_BREAK,
    LUDO_TOK_KW_CONST,
    LUDO_TOK_KW_CONTINUE,
    LUDO_TOK_KW_DEFER,
    LUDO_TOK_KW_DO,
    LUDO_TOK_KW_ELSE,
    LUDO_TOK_KW_ELSEIF,
    LUDO_TOK_KW_END,
    LUDO_TOK_KW_EXTERN,
    LUDO_TOK_KW_FALSE,
    LUDO_TOK_KW_FN,
    LUDO_TOK_KW_FOR,
    LUDO_TOK_KW_FRAME,
    LUDO_TOK_KW_IF,
    LUDO_TOK_KW_IMPL,
    LUDO_TOK_KW_IN,
    LUDO_TOK_KW_LIBRARY,
    LUDO_TOK_KW_MATCH,
    LUDO_TOK_KW_NOT,
    LUDO_TOK_KW_OR,
    LUDO_TOK_KW_PERSIST,
    LUDO_TOK_KW_PUB,
    LUDO_TOK_KW_RESCUE,
    LUDO_TOK_KW_RETURN,
    LUDO_TOK_KW_THEN,
    LUDO_TOK_KW_TRUE,
    LUDO_TOK_KW_TYPE,
    LUDO_TOK_KW_UNLESS,
    LUDO_TOK_KW_UNSAFE,
    LUDO_TOK_KW_USE,
    LUDO_TOK_KW_WHILE,

    LUDO_TOK_KW_DISTINCT,
    LUDO_TOK_KW_ENUM,
    LUDO_TOK_KW_INTERFACE,
    LUDO_TOK_KW_NUMERIC,
    LUDO_TOK_KW_STRUCT,

    LUDO_TOK_UNDERSCORE,   /* _      the discard token, not an identifier (ch1 §2.2) */
    LUDO_TOK_DOLLAR,       /* $      the reserved stdlib root (ch1 §2.5) */
    LUDO_TOK_HASH,         /* #      attributes and #explicit (ch1 §12.1, §13.5) */
    LUDO_TOK_LPAREN,       /* ( */
    LUDO_TOK_RPAREN,       /* ) */
    LUDO_TOK_LBRACKET,     /* [ */
    LUDO_TOK_RBRACKET,     /* ] */
    LUDO_TOK_LBRACE,       /* { */
    LUDO_TOK_RBRACE,       /* } */
    LUDO_TOK_COMMA,        /* , */
    LUDO_TOK_DOT,          /* . */
    LUDO_TOK_COLON,        /* : */
    LUDO_TOK_QUESTION,     /* ? */
    LUDO_TOK_BANG,         /* ! */
    LUDO_TOK_CARET,        /* ^ */
    LUDO_TOK_AMP,          /* & */
    LUDO_TOK_PIPE,         /* | */
    LUDO_TOK_TILDE,        /* ~ */
    LUDO_TOK_PLUS,         /* + */
    LUDO_TOK_MINUS,        /* - */
    LUDO_TOK_STAR,         /* * */
    LUDO_TOK_SLASH,        /* / */
    LUDO_TOK_PERCENT,      /* % */
    LUDO_TOK_EQ,           /* = */
    LUDO_TOK_LT,           /* < */
    LUDO_TOK_GT,           /* > */
    LUDO_TOK_EQ_EQ,        /* == */
    LUDO_TOK_BANG_EQ,      /* != */
    LUDO_TOK_LT_EQ,        /* <= */
    LUDO_TOK_GT_EQ,        /* >= */
    LUDO_TOK_SHL,          /* << */
    LUDO_TOK_SHR,          /* >> */
    LUDO_TOK_PLUS_EQ,      /* += */
    LUDO_TOK_MINUS_EQ,     /* -= */
    LUDO_TOK_STAR_EQ,      /* *= */
    LUDO_TOK_SLASH_EQ,     /* /= */
    LUDO_TOK_PERCENT_EQ,   /* %= */
    LUDO_TOK_COLON_EQ,     /* := */
    LUDO_TOK_ARROW,        /* -> */
    LUDO_TOK_QUESTION_DOT, /* ?. */
    LUDO_TOK_RANGE,        /* ..<    ascending range (ch1 §7.7) */
    LUDO_TOK_REV_RANGE     /* >..    descending range (ch1 §7.7.1) */
} ludo_token_kind;

/* What went wrong in a token's bytes. A token records the first problem it
   met; the rest of the token is still consumed, so lexing resumes at a sane
   boundary. The ch7 codes these become are unassigned (ch7 §5.7). */
typedef enum ludo_lex_error {
    LUDO_LEX_OK,
    LUDO_LEX_INVALID_UTF8,        /* ch1 §1.1: the file MUST be well-formed UTF-8 */
    LUDO_LEX_UNEXPECTED_CHAR,     /* a scalar that begins no token */
    LUDO_LEX_UNTERMINATED_STRING, /* hit a newline or the end (ch1 §3.4) */
    LUDO_LEX_BAD_ESCAPE,          /* not in grammar.ebnf Escape, or not a scalar value */
    LUDO_LEX_MALFORMED_NUMBER     /* bad digits, or a letter run glued on (grammar §3.3) */
} ludo_lex_error;

/* A span is a byte offset and length into the caller's buffer, which is the
   ch7 §6.1 location shape. The text is never copied. */
typedef struct ludo_token {
    ludo_token_kind kind;
    ludo_lex_error error;
    size_t offset;
    size_t length;
} ludo_token;

typedef struct ludo_lexer {
    const char *src;
    size_t len;
    size_t pos;
} ludo_lexer;

/* The buffer must outlive every token read from it. It need not be
   NUL-terminated and may contain NULs. */
void ludo_lexer_init(ludo_lexer *lexer, const char *src, size_t len);

/* The next token. At the end it returns LUDO_TOK_EOF with length 0, at offset
   len, and keeps returning it. */
ludo_token ludo_lex_next(ludo_lexer *lexer);

bool ludo_token_kind_is_trivia(ludo_token_kind kind);

/* For a kind with one spelling, that spelling ("fn", "..<"); otherwise a
   lowercase name ("ident", "string"). */
const char *ludo_token_kind_name(ludo_token_kind kind);

/* True when the kind always has exactly the text ludo_token_kind_name gives. */
bool ludo_token_kind_has_fixed_spelling(ludo_token_kind kind);

const char *ludo_lex_error_name(ludo_lex_error error);

/* ---- Per-file parsing in a session (#130, #142) ----------------------------
   Source and display-name buffers are borrowed until session_destroy. The
   session mints file ids and owns a separate arena for each parsed file.
   Parsing returns OK even for bad source: inspect diagnostics/error nodes.
   On a host resource failure *out is NULL and no partial file is published. */
typedef struct ludo_session ludo_session;

typedef enum ludo_frontend_status {
    LUDO_FRONTEND_OK,
    LUDO_FRONTEND_OUT_OF_MEMORY,
    LUDO_FRONTEND_RESOURCE_LIMIT, /* bounded native parse stack exhausted */
    LUDO_FRONTEND_MISUSE          /* ludo_session_supply was handed no mapping (#130) */
} ludo_frontend_status;

/* ch7 6.2: a second place the error is about, with what it is. */
typedef struct ludo_secondary {
    ludo_span span;
    const char *note;
} ludo_secondary;

/* ch7 2.2, and 4.1. A note is never a message of its own: it is a ludo_secondary. */
typedef enum ludo_producer {
    LUDO_PRODUCER_COMPILE,
    LUDO_PRODUCER_FAULT,
    LUDO_PRODUCER_RUN /* the runner, of a program that is running (ch7 2.2.1) */
} ludo_producer;

typedef enum ludo_severity { LUDO_SEVERITY_ERROR, LUDO_SEVERITY_WARNING } ludo_severity;

/* What ch5 6.5.1 has a fault report carry past what every message does. It is
   the evaluator's to fill in; what a kind does not have is NULL or empty. */
typedef struct ludo_fault_value {
    const char *name; /* "index", "length", "left" */
    uint64_t bits;    /* sign-extended if is_signed */
    bool is_signed;
} ludo_fault_value;

typedef struct ludo_fault_call {
    ludo_span span; /* the call */
    const char *callee;
    size_t left_out; /* calls between this one and the next that the report leaves out */
} ludo_fault_call;

typedef struct ludo_fault_persist {
    const char *name;
    const char *type;
} ludo_fault_persist;

typedef struct ludo_fault_report {
    const char *kind;      /* one of ch5 6.5.1's eight */
    uint64_t frame;        /* from 1; 0 is before the first frame */
    const char *operation; /* an arithmetic fault's, as the program spells it */
    const ludo_fault_value *values;
    size_t value_count;
    const char *expression;       /* a failed assert's condition, as written */
    const char *text;             /* an assert's or a panic's message */
    const char *path;             /* the file an asset was looked for at */
    const char *type;             /* of the persist that could not be allocated */
    const char *callee;           /* the function that a call could not start */
    const ludo_fault_call *calls; /* innermost first; the last is in the frame entry */
    size_t call_count;            /* or in top level */
    const ludo_fault_persist *persists;
    size_t persist_count;
} ludo_fault_report;

typedef struct ludo_diagnostic {
    const char *code;
    const char *message;
    ludo_span primary;
    const char *entity;              /* ch7 7.1: what the error is about; NULL for lex and parse */
    const ludo_secondary *secondary; /* ch7 6.3: a two-place error's other place */
    size_t secondary_count;
    ludo_severity severity;
    ludo_producer producer;
    const ludo_fault_report *fault; /* a FAULT's, and NULL otherwise */
} ludo_diagnostic;

typedef struct ludo_parsed_file {
    ludo_source_id id;
    const char *name;
    const char *source;
    size_t length;
    const ludo_token *tokens;
    size_t token_count; /* includes trivia and final EOF */
    ludo_ast ast;
    const ludo_diagnostic *diagnostics;
    size_t diagnostic_count;
} ludo_parsed_file;

ludo_frontend_status ludo_session_create(ludo_session **out);
void ludo_session_destroy(ludo_session *session);
ludo_frontend_status ludo_parse_file(ludo_session *session, const char *name, const char *source,
                                     size_t length, const ludo_parsed_file **out);

/* ---- The module mapping (ch4 7, #130) --------------------------------------
   The caller parses every file the program may reach, then says where each one
   sits and what each path reference names, before anything is checked (ch4
   7.1). The library holds nothing it could open and never sees a path: a
   directory is an index, a path reference is the node that wrote it, and a
   file's stem, which only a path has, comes as a name.

   What a directory claims is read from its files' own `library` lines, so the
   caller decides no rule. */
typedef struct ludo_directory {
    size_t parent; /* 1 + the nearest enclosing directory supplied, or 0 */
    bool in_libs;  /* reachable by name, if one of its files claims one (ch4 8.2) */
} ludo_directory;

/* The file a `use "./..."` names (ch4 3.4). One with no entry names no file. */
typedef struct ludo_path_target {
    ludo_source_id from;
    ludo_node_id use;
    ludo_source_id target;
} ludo_path_target;

/* The directory an asset's path leads to (ch5 8.2): 1 + its index. An extern
   item with no entry is not judged against ch4 3.6. */
typedef struct ludo_asset_target {
    ludo_source_id from;
    ludo_node_id item;
    size_t directory;
} ludo_asset_target;

typedef struct ludo_module_mapping {
    const ludo_directory *directories;
    size_t directory_count;
    const size_t *directory_of; /* by source id - 1: 1 + the file's directory */
    /* By source id - 1: what a diagnostic calls the module (ch7 7.1), as a
       `use` would bind it. NULL: each file's name, as ludo_parse_file had it. */
    const char *const *module_names;
    size_t file_count;
    const ludo_path_target *paths;
    size_t path_count;
    const ludo_asset_target *assets;
    size_t asset_count;
} ludo_module_mapping;

/* At most once per session, after its files are parsed and before a check. The
   arrays are borrowed until session_destroy. MISUSE when the mapping is not
   one: two libraries claim one root name (ch4 7.4), or one directory carries
   two claims (ch4 2.2.2); *diagnostics then holds one two-place error for each
   and nothing is supplied. MISUSE with no diagnostic is an index out of range
   or a second call. A session with no mapping has no library and no path. */
ludo_frontend_status ludo_session_supply(ludo_session *session, const ludo_module_mapping *mapping,
                                         const ludo_diagnostic **diagnostics, size_t *count);

/* ---- Checking a program (#143, #146) ---------------------------------------
   The program is the entry file and every module its `use` lines reach. A file
   the session holds and no `use` reaches is not checked.

   The modules' nodes are read as one table: node n of a module is node
   base + n of the program, so one id names a declaration wherever it is and
   the entry file's ids are its own. The facts table is indexed by it, and
   holds what the tree deliberately does not: types, referents, instances.

   Every top-level declaration is collected first, then each body is checked
   against the signatures. Program errors are diagnostics, appended after the
   modules' parse ones; a declaration a later band checks is PENDING, and is
   never an error. */
typedef struct ludo_module {
    const ludo_parsed_file *file;
    ludo_node_id base;
} ludo_module;

/* A name a `use` binds in its file (ch4 4.4). module is the module's root node,
   or 0 when the use did not resolve, which is reported once, at the use. */
typedef struct ludo_binding {
    const char *name;
    size_t length;
    ludo_node_id module;
} ludo_binding;

/* A construct that a declaration is PENDING for. */
typedef struct ludo_waiting {
    ludo_node_id decl; /* the declaration that waits */
    ludo_node_id node; /* the construct, in this declaration or in one that it uses */
    const char *what;  /* its name to the program's author: "`defer`" */
} ludo_waiting;

struct ludo_checked_program {
    const ludo_parsed_file *file; /* the entry file */
    /* A module comes after the ones it uses, unless they use it back; the
       entry file is last. */
    const ludo_module *modules;
    size_t module_count;
    ludo_ast ast;                 /* every module's nodes; root is the entry file's */
    const ludo_binding *bindings; /* the entry file's */
    size_t binding_count;
    const ludo_type *types;
    size_t type_count;           /* includes slot 0 */
    const ludo_node_fact *facts; /* ast.count entries */
    const ludo_instance *instances;
    size_t instance_count;
    const ludo_impl *impls;
    size_t impl_count;
    const ludo_waiting *waiting; /* the first of a declaration is what it is said to wait for */
    size_t waiting_count;
    const ludo_diagnostic *diagnostics; /* parse diagnostics, then check ones */
    size_t diagnostic_count;
    const size_t *module_of_file; /* by source id: 1 + the module's index, or 0 */
};

/* OK even for a bad program: inspect diagnostics. Owned by the session. */
ludo_frontend_status ludo_check_program(ludo_session *session, const ludo_parsed_file *entry,
                                        const ludo_checked_program **out);

/* The declaration a name reaches from the entry file, or 0: `advance`, or
   `hud.squared` through its `use`. Names are compared bytewise. This is a
   host's lookup, so a declaration that is not `pub` is found too. */
ludo_node_id ludo_checked_lookup(const ludo_checked_program *checked, const char *name,
                                 size_t name_length);

/* ---- The types under `$.` (ch6) ---------------------------------------------- */

/* A type a facade's signature names: a fixed kind, a FACADE or DISTINCT whose
   `of` is a ludo_facade_type, an EXTERN whose `of` is its class, a FALLIBLE
   that yields nothing or the error set `of`, an OPTIONAL of the
   fixed `of`, of a view of it where that is U8 or of a Voice where it is FACADE, or another kind
   over it. */
typedef struct ludo_signature_type {
    ludo_type_kind kind;
    uint32_t of;
} ludo_signature_type;

typedef struct ludo_facade_type_row {
    const char *module; /* NULL in the prelude, "" in the root itself */
    const char *name;
    const char *const *variants; /* or NULL; in the order of the host's enum (ludo_interp.h) */
    uint64_t required;           /* a struct's fields: those a literal writes, */
    uint64_t defaulted;          /* and those it may leave out */
    ludo_type_kind base;         /* a quantity's (ch6 3.7.1) */
    bool open;                   /* the spec gives it more fields than are built */
} ludo_facade_type_row;
extern const ludo_facade_type_row ludo_facade_types[LUDO_FACADE_TYPE_COUNT];

typedef struct ludo_facade_field_row {
    const char *name;
    ludo_signature_type type;
} ludo_facade_field_row;
extern const ludo_facade_field_row ludo_facade_fields[LUDO_FIELD_COUNT];

/* A set of fields, as a type's row has them: this field's bit. */
static inline uint64_t ludo_facade_field_bit(uint32_t field) { return (uint64_t)1 << field; }

/* Whether the field is a `?T` of its row's type: each of a VoicePatch (ch6 5.2.5), and a voice's
   filter and hold (ch6 5.2.8.1). */
static inline bool ludo_facade_field_is_optional(ludo_facade_type owner, uint32_t field) {
    return owner == LUDO_FACADE_VOICE_PATCH || field == (uint32_t)LUDO_FIELD_FILTER ||
           field == (uint32_t)LUDO_FIELD_HOLD;
}

/* ---- The nodes of a program --------------------------------------------------- */

/* The module a program node is in, and the node's token, or NULL. */
const ludo_module *ludo_program_module(const ludo_checked_program *program, ludo_node_id id);
/* The declaration at the top of its file that a node is in, which a message is said to be about
   (ch7 7.1), or 0. */
ludo_node_id ludo_program_declaration(const ludo_checked_program *program, ludo_node_id node);
const ludo_token *ludo_program_token(const ludo_checked_program *program, ludo_node_id id);

/* A literal's value as written, from its token's text: an integer's magnitude
   (false if it does not fit 64 bits; the checker already rejected it), and the
   nearest f64 to a float, or with single the nearest f32. A float may have any
   number of digits, and one too large for its type is infinity. */
bool ludo_literal_integer(const char *text, size_t length, uint64_t *value);
double ludo_literal_float(const char *text, size_t length, bool single);

/* The bytes a string literal denotes (ch1 3.4, 3.5), its escapes read. text is
   the token's, quotes included; out has room for length bytes, which is more
   than any literal needs. Returns how many were written. */
size_t ludo_literal_string(const char *text, size_t length, uint8_t *out);

/* The scalar at bytes[*at], which must be in range, stepping *at past it. An
   invalid sequence reads as one U+FFFD per maximal subpart (ch2 17.8.1). */
uint32_t ludo_utf8_decode(const uint8_t *bytes, size_t length, size_t *at);

/* A scalar value's UTF-8 (ch1 1.1), into out's four bytes. Returns how many. */
size_t ludo_encode_scalar(uint32_t scalar, uint8_t *out);

/* The next `{}` of a format string's bytes at or after *at (ch2 17.5), and
   false when there is none. The checker counts these and the evaluator fills
   them, so what a hole is is decided once. */
bool ludo_format_hole(const uint8_t *text, size_t length, size_t *at);

/* One integer operation at a primitive integer type (ch2 8.3), shared by the
   constant folder and the evaluator so the two cannot disagree (ch4 12.10).
   Operands and *out are the value's bits, sign-extended for a signed type;
   op is an arithmetic, bitwise or shift token. */
typedef enum ludo_integer_status {
    LUDO_INTEGER_OK,
    LUDO_INTEGER_OVERFLOW,
    LUDO_INTEGER_DIVISION_BY_ZERO
} ludo_integer_status;

ludo_integer_status ludo_integer_op(ludo_type_kind kind, ludo_token_kind op, uint64_t a, uint64_t b,
                                    uint64_t *out);

/* Float arithmetic at the type's own width, exactly as written (ch2 2.5). */
double ludo_float_op(ludo_type_kind kind, ludo_token_kind op, double a, double b);

/* One cast between two primitive numbers (ch2 2.9.1-2.9.4): bits is read or
   written for an integer, number for a float. Total; the result says whether
   casting back returns the value, which a constant's must (ch2 2.9.8). */
bool ludo_number_cast(ludo_type_kind from, ludo_type_kind to, uint64_t bits, double number,
                      uint64_t *out_bits, double *out_number);

/* The text of a node's token: a declaration's name, a literal, an operator. */
const char *ludo_node_text(const ludo_parsed_file *file, ludo_node_id id, size_t *length);
const char *ludo_program_text(const ludo_checked_program *program, ludo_node_id id, size_t *length);

/* A type as a program spells it: `?Rock`, `[4]f32`. Returns its length, and
   writes what fits of it, with a NUL. */
size_t ludo_type_name(const ludo_checked_program *program, ludo_type_id type, char *out,
                      size_t capacity);

/* ---- Instances of generics (ch2 5.1) ---- */

/* A checked program whose type table grows by the types that only an instance of a generic has.
   An id of the checker's stays what it is, and a type still has one id. */
typedef struct ludo_instance_types {
    ludo_checked_program program; /* the checker's, but for its types: use this one instead */
    ludo_type *types;             /* the program's */
    size_t capacity;
    ludo_arena *arena;
    bool failed; /* there was no memory for a type */
} ludo_instance_types;

/* False when there is no memory. */
bool ludo_instance_types_open(ludo_instance_types *of, const ludo_checked_program *program,
                              ludo_arena *arena);
/* A type of a generic body, where args stand for the parameters of generics, its generic-params.
   args NULL: the type as it is. */
ludo_type_id ludo_instance_type(ludo_instance_types *of, ludo_type_id type, ludo_node_id generics,
                                const ludo_type_id *args);
/* The impl that a constraint of the generic has for these arguments (ch2 6.7.3), or NULL. */
const ludo_impl *ludo_instance_impl(ludo_instance_types *of, ludo_node_id constraint,
                                    ludo_node_id generics, const ludo_type_id *args);

/* The file with this id, or NULL; a NULL session has none. */
const ludo_parsed_file *ludo_session_file(const ludo_session *session, ludo_source_id id);

/* A single ch7 envelope, without newline or NUL. Returns the
   required size; writes only if capacity suffices (NULL/0 queries the size).
   A NULL entity is omitted, never invented (ch7 7.4), and bytes that are not
   UTF-8 are written as U+FFFD. Each location's file is its id with the name the
   caller parsed it under; a NULL session leaves the name out. The driver owns
   the stream. */
size_t ludo_diagnostic_json(const ludo_session *session, const ludo_diagnostic *diagnostic,
                            char *buffer, size_t capacity);

#endif /* LUDO_FRONTEND_H */
