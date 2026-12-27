/* The CLI. Owns the filesystem, the terminal and the process; one consumer of
   frontend/ among several (ADR-0020). */
#include "load.h"
#include "ludo_frontend.h"
#include "ludo_interp.h"
#include "report.h"
#include "run.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Token text as one dump line can carry it: tabs, control bytes and the
   backslash escaped, everything else -- UTF-8 included -- verbatim. */
static void print_text(const char *text, size_t len) {
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '\\') {
            (void)fputs("\\\\", stdout);
        } else if (c == '\t') {
            (void)fputs("\\t", stdout);
        } else if (c < 0x20 || c == 0x7F) {
            (void)printf("\\x%02X", c);
        } else {
            (void)putchar(c);
        }
    }
}

/* The token dump (#141): one significant token or comment per line, and no
   positions, so an edit to the source diffs as exactly the tokens it changed.
   Whitespace is left out; the tiling it belongs to is the fuzz target's to
   check, not a reviewer's. Exits 1 if any token carries a lex error. */
static int dump_tokens(const char *path) {
    ludo_arena arena = {0};
    size_t len = 0;
    char *src = read_file(&arena, path, &len);
    if (src == NULL) {
        (void)fprintf(stderr, "ludo: cannot read %s\n", path);
        ludo_arena_destroy(&arena);
        return 2;
    }
    int status = 0;
    ludo_lexer lexer;
    ludo_lexer_init(&lexer, src, len);
    for (;;) {
        ludo_token t = ludo_lex_next(&lexer);
        if (t.kind == LUDO_TOK_EOF) {
            break;
        }
        if (t.kind == LUDO_TOK_WHITESPACE) {
            continue;
        }
        (void)fputs(ludo_token_kind_name(t.kind), stdout);
        if (!ludo_token_kind_has_fixed_spelling(t.kind)) {
            (void)putchar(' ');
            print_text(src + t.offset, t.length);
        }
        if (t.error != LUDO_LEX_OK) {
            (void)printf("  !%s", ludo_lex_error_name(t.error));
            status = 1;
        }
        (void)putchar('\n');
    }
    ludo_arena_destroy(&arena);
    return status;
}

/* Traversal is iterative: long left-associated expressions do not consume the
   driver's native stack. Parent/sibling links are file-local node ids. */
static bool print_ast(const ludo_parsed_file *file) {
    typedef struct visit {
        ludo_node_id id;
        size_t depth;
    } visit;
    if (file->ast.count > SIZE_MAX / sizeof(visit)) {
        return false;
    }
    visit *stack = malloc(file->ast.count * sizeof *stack); /* ludo-allow-malloc */
    if (stack == NULL) {
        return false;
    }
    size_t count = 1;
    stack[0] = (visit){file->ast.root, 0};
    while (count != 0) {
        visit current = stack[--count];
        const ludo_ast_node *node = ludo_ast_get(&file->ast, current.id);
        for (size_t i = 0; i < current.depth; i++) {
            (void)fputs("  ", stdout);
        }
        (void)fputs(ludo_ast_kind_name(node->kind), stdout);
        if (node->flags != 0) {
            (void)printf(" flags=%u", node->flags);
        }
        if (ludo_ast_kind_has_token_text(node->kind) && node->token < file->token_count) {
            ludo_token token = file->tokens[node->token];
            (void)putchar(' ');
            print_text(file->source + token.offset, token.length);
        }
        (void)putchar('\n');
        if (node->next_sibling != 0) {
            stack[count++] = (visit){node->next_sibling, current.depth};
        }
        if (node->first_child != 0) {
            stack[count++] = (visit){node->first_child, current.depth + 1};
        }
    }
    free(stack); /* ludo-allow-malloc */
    return !ferror(stdout);
}

static int dump_ast(const char *path) {
    ludo_arena arena = {0};
    size_t length = 0;
    char *source = read_file(&arena, path, &length);
    if (source == NULL) {
        (void)fprintf(stderr, "ludo: cannot read %s\n", path);
        ludo_arena_destroy(&arena);
        return 2;
    }
    ludo_session *session = NULL;
    const ludo_parsed_file *file = NULL;
    int status = 2;
    if (ludo_session_create(&session) == LUDO_FRONTEND_OK &&
        ludo_parse_file(session, path, source, length, &file) == LUDO_FRONTEND_OK) {
        status = print_ast(file) ? (file->diagnostic_count == 0 ? 0 : 1) : 2;
        if (!print_diagnostics(session, file->diagnostics, file->diagnostic_count)) {
            status = 2;
        }
    } else {
        (void)fputs("ludo: parser resource exhausted\n", stderr);
    }
    ludo_session_destroy(session);
    ludo_arena_destroy(&arena);
    return status;
}

/* Check the program an entry file starts: diagnostics to stderr as NDJSON, then
   one line per top-level declaration a later band still owns, the entry file's
   first and any other module's under its file. Exit 0 clean, 1 with source
   diagnostics, 2 on a host failure. */
static int check(const char *path) {
    loaded_program program;
    const ludo_checked_program *checked = NULL;
    int status = load_and_check(path, &program, &checked);
    if (status == 0) {
        status = checked->diagnostic_count == 0 ? 0 : 1;
        if (!print_diagnostics(program.session, checked->diagnostics, checked->diagnostic_count)) {
            status = 2;
        }
        for (size_t m = checked->module_count; m-- != 0;) {
            const ludo_module *module = &checked->modules[m];
            const ludo_ast *ast = &module->file->ast;
            for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
                 it = ast->nodes[it].next_sibling) {
                if (checked->facts[module->base + it].state != LUDO_CHECK_PENDING) {
                    continue;
                }
                size_t name_length = 0;
                const char *name = ludo_node_text(module->file, it, &name_length);
                (void)printf("pending %s ", ludo_ast_kind_name(ast->nodes[it].kind));
                print_text(name, name_length);
                if (module->file != program.entry) {
                    (void)printf(" in %s", module->file->name);
                }
                (void)putchar('\n');
            }
        }
    }
    unload_program(&program);
    return status;
}

/* Whether a run is sure to stop because this build does not know part of the program: a font
   or a shader, or something of top level or the frame that `check` calls pending. A pending
   function stops one only if it is called, which nobody knows here. */
static bool can_start(const ludo_checked_program *checked) {
    for (size_t m = 0; m < checked->module_count; m++) {
        const ludo_module *module = &checked->modules[m];
        const ludo_ast *ast = &module->file->ast;
        for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
             it = ast->nodes[it].next_sibling) {
            const ludo_node_fact *fact = &checked->facts[module->base + it];
            const ludo_ast_kind kind = ast->nodes[it].kind;
            const ludo_extern_class class_id = checked->types[fact->type].extern_class;
            if (kind == LUDO_AST_EXTERN_ITEM && class_id != LUDO_EXTERN_IMAGE &&
                class_id != LUDO_EXTERN_STORAGE) {
                return false;
            }
            if (module->file == checked->file && fact->state == LUDO_CHECK_PENDING &&
                kind != LUDO_AST_FN && kind != LUDO_AST_EXTERN_FN && kind != LUDO_AST_TYPE_DECL &&
                kind != LUDO_AST_CONST && kind != LUDO_AST_IMPL) {
                return false;
            }
        }
    }
    return true;
}

/* The fault the runner would stop with (ch5 8.4), found without running. */
static bool print_missing(const loaded_program *program, const ludo_checked_program *checked,
                          ludo_node_id item, const char *path, ludo_arena *arena) {
    static const char format[] = "cannot load %s: it is not there, or cannot be read";
    const size_t size = sizeof format + strlen(path);
    size_t length = 0;
    const char *text = ludo_program_text(checked, item, &length);
    char *message = ludo_arena_alloc(arena, size);
    char *entity = ludo_arena_alloc(arena, length + 1);
    if (message == NULL || entity == NULL) {
        return false;
    }
    (void)snprintf(message, size, format, path);
    memcpy(entity, text, length);
    entity[length] = '\0';
    const ludo_fault_report fault = {.kind = "asset-resolution-failure", .path = path};
    return print_diagnostics(program->session,
                             &(ludo_diagnostic){.code = "bootstrap:fault-asset",
                                                .message = message,
                                                .primary = checked->ast.nodes[item].span,
                                                .entity = entity,
                                                .producer = LUDO_PRODUCER_FAULT,
                                                .fault = &fault},
                             1);
}

/* The files a program is made of, for whoever copies it (#228): every module its `use` lines
   reach and every image one of those declares, each path ended by a NUL. A file the loader
   only looked in for a `library` line is not one: without it, what is listed still means the
   same. Nothing is listed unless the program can start. Exits as `check` does. */
static int list_files(const char *path) {
    loaded_program program;
    const ludo_checked_program *checked = NULL;
    ludo_arena images = {0}; /* their bytes, read to see that they can be */
    int status = load_and_check(path, &program, &checked);
    if (status == 0 && checked->diagnostic_count != 0) {
        status = print_diagnostics(program.session, checked->diagnostics, checked->diagnostic_count)
                     ? 1
                     : 2;
    } else if (status == 0 && !can_start(checked)) {
        (void)fprintf(stderr,
                      "ludo: this build cannot run all of %s yet: `ludo check` lists the "
                      "declarations it leaves out, and it loads no font or shader\n",
                      path);
        status = 2;
    }
    if (status != 0) {
        goto done;
    }
    const char **assets = ludo_arena_alloc(&program.arena, checked->ast.count * sizeof *assets);
    size_t count = 0;
    for (ludo_node_id it = 1; assets != NULL && it < checked->ast.count; it++) {
        if (checked->ast.nodes[it].kind != LUDO_AST_EXTERN_ITEM ||
            checked->types[checked->facts[it].type].extern_class != LUDO_EXTERN_IMAGE) {
            continue;
        }
        size_t length = 0;
        const char *asset = asset_path(&program.arena, checked, it);
        if (asset == NULL) {
            assets = NULL;
        } else if (read_file(&images, asset, &length) != NULL) {
            assets[count++] = asset;
        } else if (print_missing(&program, checked, it, asset, &program.arena)) {
            status = 1;
        } else {
            assets = NULL;
        }
    }
    if (assets == NULL) {
        (void)fputs("ludo: out of memory\n", stderr);
        status = 2;
    }
    if (status != 0) {
        goto done;
    }
    for (size_t m = checked->module_count; m-- != 0;) { /* the entry file first */
        (void)fputs(checked->modules[m].file->name, stdout);
        (void)putchar('\0');
    }
    for (size_t i = 0; i < count; i++) {
        (void)fputs(assets[i], stdout);
        (void)putchar('\0');
    }
    status = fflush(stdout) == 0 && !ferror(stdout) ? 0 : 2;
done:
    ludo_arena_destroy(&images);
    unload_program(&program);
    return status;
}

static const char *interp_status_name(ludo_interp_status status) {
    switch (status) {
    case LUDO_INTERP_OK:
        return "ok";
    case LUDO_INTERP_OUT_OF_MEMORY:
        return "out of memory";
    case LUDO_INTERP_FAULT:
        return "fault";
    case LUDO_INTERP_UNCHECKED:
        return "unchecked";
    case LUDO_INTERP_BAD_ARGUMENT:
        return "bad argument";
    }
    return "unknown";
}

/* ch5 8.3 has driver/ resolve every declared asset before top level runs. A
   headless run opens no file -- the stub host draws and decodes nothing -- so
   resolving a name is minting it an id. What a declared asset is on disk is
   the runner's question, not this one's. */
typedef struct bindings {
    ludo_image_binding *images;
    size_t image_count;
    ludo_storage_binding *slots;
    size_t slot_count;
    char **names;
    size_t name_count;
} bindings;

static void bindings_free(bindings *b) {
    for (size_t i = 0; i < b->name_count; i++) {
        free(b->names[i]); /* ludo-allow-malloc */
    }
    free(b->names);  /* ludo-allow-malloc */
    free(b->images); /* ludo-allow-malloc */
    free(b->slots);  /* ludo-allow-malloc */
}

static bool bindings_resolve(const ludo_checked_program *checked, bindings *b) {
    const ludo_ast *ast = &checked->ast;
    size_t externs = 0;
    for (ludo_node_id it = 1; it < ast->count; it++) {
        externs += ast->nodes[it].kind == LUDO_AST_EXTERN_ITEM ? 1u : 0u;
    }
    *b = (bindings){0};
    size_t room = externs != 0 ? externs : 1u;
    b->images = malloc(room * sizeof *b->images); /* ludo-allow-malloc */
    b->slots = malloc(room * sizeof *b->slots);   /* ludo-allow-malloc */
    b->names = calloc(room, sizeof *b->names);    /* ludo-allow-malloc */
    if (b->images == NULL || b->slots == NULL || b->names == NULL) {
        return false;
    }
    /* Every module's: any of them may declare an asset (ch5 8.2). */
    for (ludo_node_id it = 1; it < ast->count; it++) {
        const ludo_node_fact *fact = &checked->facts[it];
        if (ast->nodes[it].kind != LUDO_AST_EXTERN_ITEM || fact->state != LUDO_CHECK_CHECKED) {
            continue;
        }
        size_t length = 0;
        const char *text = ludo_program_text(checked, it, &length);
        char *name = malloc(length + 1); /* ludo-allow-malloc */
        if (name == NULL) {
            return false;
        }
        memcpy(name, text, length);
        name[length] = '\0';
        b->names[b->name_count++] = name;
        ludo_extern_class class_id = checked->types[fact->type].extern_class;
        if (class_id == LUDO_EXTERN_IMAGE) {
            b->images[b->image_count] =
                (ludo_image_binding){.name = name, .id = (uint32_t)b->image_count + 1u, .decl = it};
            b->image_count++;
        } else if (class_id == LUDO_EXTERN_STORAGE) {
            b->slots[b->slot_count] =
                (ludo_storage_binding){name, (uint32_t)b->slot_count + 1u, it};
            b->slot_count++;
        }
        /* A font or a shader gets no binding, and the evaluator refuses to load
           one: the reference program declares neither. */
    }
    return true;
}

typedef struct report {
    const ludo_parsed_file *file; /* the module whose tree is being walked */
    size_t regions;
} report;

/* One line per region: where it starts, what it is, and how many nodes in it
   never ran. Line and column are 1-based, the column in bytes. */
static void print_region(void *context, ludo_node_id id, size_t unreached) {
    report *r = context;
    const ludo_parsed_file *file = r->file;
    const ludo_ast_node *node = &file->ast.nodes[id];
    size_t line = 1;
    size_t column = 1;
    for (size_t i = 0; i < node->span.offset && i < file->length; i++) {
        if (file->source[i] == '\n') {
            line++;
            column = 1;
        } else {
            column++;
        }
    }
    (void)printf("unreached %s:%zu:%zu %s", file->name, line, column,
                 ludo_ast_kind_name(node->kind));
    if (ludo_ast_kind_has_token_text(node->kind) && node->token < file->token_count) {
        ludo_token token = file->tokens[node->token];
        (void)putchar(' ');
        print_text(file->source + token.offset, token.length);
    }
    (void)printf(" (%zu node%s)\n", unreached, unreached == 1 ? "" : "s");
    r->regions++;
}

/* Two seconds of frames and one more. One frame cannot tell a persist that
   survives from one that is re-initialised (#134), and reference.ludo does
   some of its work once a second: the 61st turn is the first to see what the
   60th left. */
enum { COVERAGE_TURNS = 121 };

/* Runs the program against every stub table and unions what it executed. */
static bool run_tables(const ludo_checked_program *checked, const bindings *b, bool *executed,
                       ludo_arena *arena) {
    size_t nodes = checked->ast.count;
    for (size_t t = 0; t < LUDO_STUB_TABLE_COUNT; t++) {
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_interp *in = NULL;
        ludo_stub_host(&state, &host, ludo_stub_tables[t]);
        state.memory = arena;
        ludo_stub_constants(&constants);
        constants.style = ludo_program_style(checked);
        constants.images = b->images;
        constants.image_count = b->image_count;
        constants.storage_slots = b->slots;
        constants.storage_slot_count = b->slot_count;
        ludo_interp_status status = ludo_interp_create(checked, &host, &constants, &in);
        (void)printf("run %s: top level %s", ludo_stub_tables[t]->name, interp_status_name(status));
        if (in == NULL) {
            (void)putchar('\n');
            return false;
        }
        int turns = 0;
        while (status == LUDO_INTERP_OK && turns < COVERAGE_TURNS) {
            turns++;
            status = ludo_interp_frame(in, ludo_stub_frame(&state));
            ludo_stub_next_frame(&state);
        }
        if (turns != 0) {
            (void)printf("; %d frames, the last %s", turns, interp_status_name(status));
        }
        (void)putchar('\n');
        const bool *bits = ludo_interp_executed(in);
        for (size_t n = 0; n < nodes; n++) {
            executed[n] = executed[n] || bits[n];
        }
        ludo_interp_destroy(in);
    }
    return true;
}

/* #49's hole-finder (#139): run headless against every stub table, union the
   execution bits, and print what never ran. A report, not a gate: it exits 0
   whatever it finds, 1 if the program has diagnostics and cannot run, 2 on a
   host failure or a malformed exempt list. */
static int coverage(const char *path, const char *exempt_path) {
    ludo_arena arena = {0};
    size_t exempt_length = 0;
    char *exempt_text = read_file(&arena, exempt_path, &exempt_length);
    ludo_coverage_exempt exempt;
    size_t bad_line = 0;
    if (exempt_text == NULL) {
        (void)fprintf(stderr, "ludo: cannot read %s\n", exempt_path);
        ludo_arena_destroy(&arena);
        return 2;
    }
    if (!ludo_coverage_exempt_parse(exempt_text, exempt_length, &exempt, &bad_line)) {
        (void)fprintf(stderr, "%s:%zu: not `node|subtree <kind> <reason>`\n", exempt_path,
                      bad_line);
        ludo_arena_destroy(&arena);
        return 2;
    }
    loaded_program program;
    const ludo_checked_program *checked = NULL;
    bindings b = {0};
    bool *executed = NULL;
    ludo_node_id *stack = NULL;
    int status = load_and_check(path, &program, &checked);
    if (status != 0) {
        goto done;
    }
    if (checked->diagnostic_count != 0) {
        status = print_diagnostics(program.session, checked->diagnostics, checked->diagnostic_count)
                     ? 1
                     : 2;
        goto done;
    }
    status = 2;
    executed = calloc(checked->ast.count, sizeof *executed); /* ludo-allow-malloc */
    stack = malloc(checked->ast.count * sizeof *stack);      /* ludo-allow-malloc */
    if (executed == NULL || stack == NULL || !bindings_resolve(checked, &b) ||
        !run_tables(checked, &b, executed, &arena)) {
        (void)fputs("ludo: interpreter resource exhausted\n", stderr);
        goto done;
    }
    report r = {NULL, 0};
    size_t total = 0;
    for (size_t m = checked->module_count; m-- != 0;) { /* the entry file first */
        const ludo_module *module = &checked->modules[m];
        r.file = module->file;
        total += ludo_coverage_unreached(&module->file->ast, executed + module->base, &exempt,
                                         module->file->ast.root, stack, print_region, &r);
    }
    (void)printf("%zu unreached node%s in %zu region%s\n", total, total == 1 ? "" : "s", r.regions,
                 r.regions == 1 ? "" : "s");
    status = ferror(stdout) ? 2 : 0;
done:
    bindings_free(&b);
    free(stack);    /* ludo-allow-malloc */
    free(executed); /* ludo-allow-malloc */
    unload_program(&program);
    ludo_arena_destroy(&arena);
    return status;
}

/* `ludo main.ludo` runs it: the bare command is the runner (ch5 1.2). What is
   before the file is the runner's; `--frames N` stops it after N of them, which is
   how a run with nobody at it ends. False when this is no such command. */
static bool run_command(int argc, char **argv, int *status) {
    unsigned long long frames = 0;
    if (argc == 4 && strcmp(argv[1], "--frames") == 0) {
        char *end = argv[2];
        frames = argv[2][0] >= '1' && argv[2][0] <= '9' ? strtoull(argv[2], &end, 10) : 0;
        if (frames == 0 || *end != '\0') {
            return false;
        }
    } else if (argc != 2) {
        return false;
    }
    const char *path = argv[argc - 1];
    size_t length = strlen(path);
    if (length < 5 || strcmp(path + length - 5, ".ludo") != 0) {
        return false;
    }
    *status = run(path, frames);
    return true;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "tokens") == 0) {
        return dump_tokens(argv[2]);
    }
    if (argc == 3 && strcmp(argv[1], "ast") == 0) {
        return dump_ast(argv[2]);
    }
    if (argc == 3 && strcmp(argv[1], "check") == 0) {
        return check(argv[2]);
    }
    if (argc == 3 && strcmp(argv[1], "files") == 0) {
        return list_files(argv[2]);
    }
    if (argc == 4 && strcmp(argv[1], "coverage") == 0) {
        return coverage(argv[2], argv[3]);
    }
    int status = 0;
    if (run_command(argc, argv, &status)) {
        return status;
    }
    if (argc != 1) {
        (void)fputs("usage: ludo [--frames N] FILE.ludo\n"
                    "       ludo tokens FILE | ast FILE | check FILE | files FILE\n"
                    "       ludo coverage FILE EXEMPT\n",
                    stderr);
        return 2;
    }
    (void)printf("ludo %s (interp %s)\n", ludo_frontend_version(), ludo_interp_version());
    return 0;
}
