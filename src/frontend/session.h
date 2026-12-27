/* The session's private layout, shared by the parser and the checker. Not part
   of the public surface: consumers hold an opaque ludo_session (#130). */
#ifndef LUDO_SESSION_H
#define LUDO_SESSION_H

#include "ludo_arena.h"
#include "ludo_frontend.h"

typedef struct parsed_unit {
    ludo_parsed_file file;
    ludo_arena arena;
    struct parsed_unit *next;
} parsed_unit;

/* A directory whose files carry a `library` line (ch4 2.1). */
typedef struct library {
    const char *name;
    size_t length;
    const ludo_parsed_file *root; /* ch4 2.2.1: the file with the line */
    ludo_node_id line;
    size_t directory;
} library;

struct ludo_session {
    ludo_arena arena;
    parsed_unit *files;
    size_t count;
    /* Every checked file's tables. Checking publishes into its own arena so a
       parse arena stays exactly what the parser wrote. */
    ludo_arena check_arena;
    bool supplied;
    ludo_module_mapping mapping;
    const library *libraries; /* one per claim, reachable by name or not */
    size_t library_count;
};

/* What one `use` names (ch4 3, 7). name is the identifier it binds: the
   library's own claim or the path's stem, and what it would have bound when the
   use does not resolve; empty when nothing says. */
typedef enum use_status {
    USE_RESOLVED,
    USE_UNREAD, /* no key was read; reported by the parser */
    USE_NO_LIBRARY,
    USE_NO_FILE,
    USE_NO_EXTENSION,
    USE_BAD_STEM,
    USE_CROSSES_LIBRARY
} use_status;

typedef struct resolved_use {
    use_status status;
    const ludo_parsed_file *target;
    const char *name;
    size_t length;
} resolved_use;

/* use is the file's own node id. */
resolved_use ludo_resolve_use(const ludo_session *session, const ludo_parsed_file *file,
                              ludo_node_id use);

/* ch4 3.6: whether the path of this extern item leaves the library, or the
   program, that its file is in. item is the file's own node id. */
bool ludo_asset_crosses_library(const ludo_session *session, const ludo_parsed_file *file,
                                ludo_node_id item);

/* ch4 7.2.1: a key spells a claim with `-` where the claim has `_`. */
bool ludo_key_names(const char *key, size_t key_length, const char *claim, size_t claim_length);

/* Whether two entries of a type table are one type, with their inner types from the same table. */
bool ludo_same_type(const ludo_type *a, const ludo_type *b);

/* Fills program's modules and node table from the entry file. false: no memory. */
bool ludo_link_program(ludo_session *session, const ludo_parsed_file *entry,
                       ludo_checked_program *program);

#endif /* LUDO_SESSION_H */
