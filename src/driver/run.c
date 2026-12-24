/* The runner (ch5): `ludo FILE.ludo`, over the SDL3 host. It owns the frame loop,
   which is latch, one call of the frame entry, one image, wait. */
#include "run.h"

#include "ludo_interp.h"
#include "ludo_platform.h"
#include "report.h"
#include "turn.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Windows' C library takes _IOLBF and buffers in full. */
#ifdef _WIN32
enum { BY_LINE = _IONBF };
#else
enum { BY_LINE = _IOLBF };
#endif

enum { RAN = 0, STOPPED = 1, HOST_FAILED = 2 };

typedef struct runner {
    loaded_program program;
    const ludo_checked_program *checked;
    ludo_arena arena; /* the bindings, and the paths the host was given */
    ludo_node_id frame;
    ludo_platform *platform;
    ludo_host host;
    ludo_host_constants constants;
    ludo_node_id *slots; /* by storage id - 1: its declaration */
    size_t slot_count;
    bool storage_reported;
} runner;

static int host_failed(const char *what, const char *why) {
    (void)fprintf(stderr, "ludo: %s%s%s\n", what, why != NULL ? ": " : "", why != NULL ? why : "");
    return HOST_FAILED;
}

static int exhausted(void) { return host_failed("out of memory", NULL); }

/* ---- Before the window ------------------------------------------------------------ */

/* Whether anything of the program's outlives it: its window or a slot. */
static bool keeps_files(const runner *r) {
    bool keeps = r->frame != 0;
    for (ludo_node_id it = 1; !keeps && it < r->checked->ast.count; it++) {
        const ludo_node_fact *fact = &r->checked->facts[it];
        keeps = r->checked->ast.nodes[it].kind == LUDO_AST_EXTERN_ITEM &&
                fact->state == LUDO_CHECK_CHECKED &&
                r->checked->types[fact->type].extern_class == LUDO_EXTERN_STORAGE;
    }
    return keeps;
}

static ludo_node_id find_frame(const ludo_checked_program *checked) {
    const ludo_module *entry = &checked->modules[checked->module_count - 1];
    const ludo_ast_node *nodes = checked->ast.nodes;
    ludo_node_id it = nodes[entry->base + entry->file->ast.root].first_child;
    while (it != 0 && nodes[it].kind != LUDO_AST_FRAME) {
        it = nodes[it].next_sibling;
    }
    return it;
}

/* One directory name per entry file: its stem for a person to read, and a hash of its
   path, because most of them are called main.ludo. FNV-1a. */
static bool name_directory(ludo_arena *arena, const char *path, char *out, size_t capacity) {
    uint64_t hash = 14695981039346656037u;
    for (const char *it = path; *it != '\0'; it++) {
        hash = (hash ^ (unsigned char)*it) * 1099511628211u;
    }
    const char *stem = stem_of(arena, path);
    return stem != NULL &&
           snprintf(out, capacity, "%.64s-%016llx", stem, (unsigned long long)hash) < (int)capacity;
}

/* ---- What the program declares (ch5 8.3) ------------------------------------------- */

static const char *text_at(runner *r, ludo_node_id node) {
    size_t length = 0;
    const char *text = ludo_program_text(r->checked, node, &length);
    char *made = ludo_arena_alloc(&r->arena, length + 1);
    if (made != NULL) {
        memcpy(made, text, length);
        made[length] = '\0';
    }
    return made;
}

/* The path in the declaration, from the directory of the file that has it (ch5 8.2). */
static const char *asset_path(runner *r, ludo_node_id item) {
    ludo_node_id literal = r->checked->ast.nodes[item].first_child;
    while (literal != 0 && r->checked->ast.nodes[literal].kind != LUDO_AST_LITERAL) {
        literal = r->checked->ast.nodes[literal].next_sibling;
    }
    size_t length = 0;
    const char *text = ludo_program_text(r->checked, literal, &length);
    uint8_t *bytes = ludo_arena_alloc(&r->arena, length + 1);
    const char *beside = parent_of(&r->arena, ludo_program_module(r->checked, item)->file->name);
    if (bytes == NULL || beside == NULL) {
        return NULL;
    }
    length = ludo_literal_string(text, length, bytes);
    return join_path(&r->arena, beside, (const char *)bytes, length);
}

/* An image that does not load is still bound, to no id: the evaluator is what faults
   on it, in ch5 2.4's order, and the binding says what to report. */
static bool bind_image(runner *r, const char *name, ludo_node_id item, ludo_image_binding *out) {
    const char *path = asset_path(r, item);
    if (path == NULL) {
        return false;
    }
    *out = (ludo_image_binding){.name = name, .decl = item, .path = path};
    out->id = ludo_platform_load_image(r->platform, path);
    if (out->id == LUDO_HANDLE_NONE) {
        const char *why = ludo_platform_error();
        char *copy = ludo_arena_alloc(&r->arena, strlen(why) + 1);
        if (copy == NULL) {
            return false;
        }
        memcpy(copy, why, strlen(why) + 1);
        out->problem = copy;
    }
    return true;
}

static bool bind_declared(runner *r) {
    const ludo_ast *ast = &r->checked->ast;
    size_t count = 0;
    for (ludo_node_id it = 1; it < ast->count; it++) {
        count += ast->nodes[it].kind == LUDO_AST_EXTERN_ITEM ? 1u : 0u;
    }
    ludo_image_binding *images = ludo_arena_alloc(&r->arena, (count + 1) * sizeof *images);
    ludo_storage_binding *slots = ludo_arena_alloc(&r->arena, (count + 1) * sizeof *slots);
    r->slots = ludo_arena_alloc(&r->arena, (count + 1) * sizeof *r->slots);
    if (images == NULL || slots == NULL || r->slots == NULL) {
        return false;
    }
    for (ludo_node_id it = 1; it < ast->count; it++) {
        const ludo_node_fact *fact = &r->checked->facts[it];
        if (ast->nodes[it].kind != LUDO_AST_EXTERN_ITEM || fact->state != LUDO_CHECK_CHECKED) {
            continue;
        }
        const char *name = text_at(r, it);
        ludo_extern_class class_id = r->checked->types[fact->type].extern_class;
        if (name == NULL) {
            return false;
        }
        if (class_id == LUDO_EXTERN_IMAGE) {
            if (!bind_image(r, name, it, &images[r->constants.image_count++])) {
                return false;
            }
        } else if (class_id == LUDO_EXTERN_STORAGE) {
            ludo_storage_id id = ludo_platform_open_slot(r->platform, name);
            if (id == LUDO_HANDLE_NONE) {
                return false;
            }
            slots[r->constants.storage_slot_count++] =
                (ludo_storage_binding){.name = name, .id = id, .decl = it};
            r->slots[r->slot_count++] = it;
        }
    }
    r->constants.images = images;
    r->constants.storage_slots = slots;
    return true;
}

/* ---- What is reported ---------------------------------------------------------------- */

static int print_one(const runner *r, const ludo_diagnostic *diagnostic) {
    return print_diagnostics(r->program.session, diagnostic, 1) ? STOPPED : exhausted();
}

/* The first failure, once: the disk that refused one write refuses the next. The
   program goes on (ch6 8.11), so it is a warning. */
static void report_storage(runner *r) {
    ludo_storage_id slot = LUDO_HANDLE_NONE;
    const char *why = ludo_platform_storage_failure(r->platform, &slot);
    if (why == NULL || r->storage_reported || r->slot_count == 0) {
        return;
    }
    r->storage_reported = true;
    const ludo_node_id item = r->slots[slot != LUDO_HANDLE_NONE ? slot - 1 : 0];
    (void)print_one(r, &(ludo_diagnostic){.code = "bootstrap:run-storage",
                                          .message = why,
                                          .primary = r->checked->ast.nodes[item].span,
                                          .entity = text_at(r, item),
                                          .producer = LUDO_PRODUCER_RUN,
                                          .severity = LUDO_SEVERITY_WARNING});
}

/* What the host was asked for and does not do yet stops the run (#171): a picture with
   something missing is not one to judge the program by. The host does not know which
   call it was, so the place is the frame entry. */
static int report_unsupported(runner *r, const char *what) {
    char message[160];
    (void)snprintf(message, sizeof message, "this build cannot do this yet: %s", what);
    return print_one(r, &(ludo_diagnostic){.code = "bootstrap:run-unsupported",
                                           .message = message,
                                           .primary = r->checked->ast.nodes[r->frame].span,
                                           .entity = "frame",
                                           .producer = LUDO_PRODUCER_RUN});
}

static int report_stop(runner *r, ludo_interp *in, ludo_interp_status status) {
    ludo_diagnostic fault;
    switch (status) {
    case LUDO_INTERP_OK:
        return RAN;
    case LUDO_INTERP_FAULT:
        return ludo_interp_fault_report(in, &fault) ? print_one(r, &fault) : exhausted();
    case LUDO_INTERP_OUT_OF_MEMORY:
        return exhausted();
    case LUDO_INTERP_UNCHECKED:
        return host_failed("this build cannot run all of the program yet; `ludo check` lists "
                           "the declarations it leaves out",
                           NULL);
    case LUDO_INTERP_BAD_ARGUMENT:
        break;
    }
    return host_failed("the host is incomplete", NULL);
}

/* ---- The loop ---------------------------------------------------------------------- */

/* A frame that stopped is not shown: one image is one *returned* frame (ch5 10.3). */
static int play(runner *r, ludo_interp *in, uint64_t frames) {
    uint16_t down[LUDO_PLAYER_COUNT] = {0};
    ludo_frame_input input;
    pace turns = {.start = ludo_platform_now()};
    for (uint64_t turn = 0; frames == 0 || turn < frames; turn++) {
        if (!ludo_platform_begin_frame(r->platform, &input)) {
            break;
        }
        find_edges(down, &input);
        ludo_interp_status status = ludo_interp_frame(in, &input);
        if (status != LUDO_INTERP_OK) {
            return report_stop(r, in, status);
        }
        if (!ludo_platform_present(r->platform)) {
            return host_failed("cannot show the frame", ludo_platform_error());
        }
        report_storage(r);
        const char *unsupported = ludo_platform_unsupported(r->platform);
        if (unsupported != NULL) {
            return report_unsupported(r, unsupported);
        }
        ludo_platform_wait_until(next_turn(&turns, ludo_platform_now()));
    }
    return RAN;
}

static int run_open(runner *r, uint64_t frames) {
    ludo_platform_wire(r->platform, &r->host, &r->constants);
    if (!bind_declared(r)) {
        return exhausted();
    }
    /* `smooth` is refused as the window opens, before there is a frame to stop after. */
    const char *unsupported = ludo_platform_unsupported(r->platform);
    if (unsupported != NULL && r->frame != 0) {
        return report_unsupported(r, unsupported);
    }
    ludo_interp *in = NULL;
    ludo_interp_status status = ludo_interp_create(r->checked, &r->host, &r->constants, &in);
    int result = status == LUDO_INTERP_OK && r->frame != 0 ? play(r, in, frames)
                                                           : report_stop(r, in, status);
    ludo_platform_flush(r->platform); /* a fault keeps what was saved before it (ch6 8.16) */
    report_storage(r);
    ludo_interp_destroy(in);
    return result;
}

static int open_and_run(runner *r, uint64_t frames) {
    enum { NAME = 96, PATH = 4096 };
    char name[NAME];
    char directory[PATH] = "";
    if (!name_directory(&r->arena, r->program.entry_path, name, sizeof name)) {
        return exhausted();
    }
    if (keeps_files(r) && !ludo_platform_user_directory(name, directory, sizeof directory)) {
        return host_failed("no directory for the program's files", ludo_platform_error());
    }
    const char *window_file = join_path(&r->arena, directory, "window", 6);
    const char *title = stem_of(&r->arena, r->program.entry_path);
    if (window_file == NULL || title == NULL) {
        return exhausted();
    }
    /* What the host says for itself is no ch7 message, and ch7 11.1 keeps such lines out
       of a stream something is reading. */
    const ludo_platform_config config = {.title = title,
                                         .windowed = r->frame != 0,
                                         .window_file = window_file,
                                         .style = ludo_program_style(r->checked),
                                         .storage_directory = directory,
                                         .output = stdout,
                                         .log = isatty(STDERR_FILENO) ? stderr : NULL};
    if (!ludo_platform_open(&config, &r->platform)) {
        return host_failed("cannot open the window", ludo_platform_error());
    }
    int result = run_open(r, frames);
    ludo_platform_close(r->platform);
    return result;
}

int run(const char *path, uint64_t frames) {
    runner r = {0};
    int result = load_and_check(path, &r.program, &r.checked);
    if (result == 0 && r.checked->diagnostic_count != 0) {
        result = print_diagnostics(r.program.session, r.checked->diagnostics,
                                   r.checked->diagnostic_count)
                     ? STOPPED
                     : exhausted();
    } else if (result == 0) {
        (void)setvbuf(stdout, NULL, BY_LINE, BUFSIZ); /* $.print is read as it happens */
        r.frame = find_frame(r.checked);
        result = open_and_run(&r, frames);
    }
    unload_program(&r.program);
    ludo_arena_destroy(&r.arena);
    return result;
}
