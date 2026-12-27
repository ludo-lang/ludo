/* The runner (ch5): `ludo FILE.ludo`, over the SDL3 host. It owns the turn of the loop,
   which is latch, one call of the frame entry, one image. */
#include "run.h"

#include "images.h"
#include "ludo_platform.h"
#include "report.h"
#include "shown.h"
#include "turn.h"
#include "watch.h"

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

/* The program as one save left it. A reload makes another, and then one of the two goes. */
typedef struct version {
    ludo_arena arena; /* this struct and the bindings */
    loaded_program program;
    const ludo_checked_program *checked;
    ludo_node_id frame;
    ludo_host_constants constants;
} version;

/* A slot that the host has opened for the program, by its name. It stays open for the session, so
   a reload asks for it once only (ch6 8.12). */
typedef struct opened {
    const char *name;
    uint32_t id;
} opened;

typedef struct opened_list {
    opened *items;
    size_t count;
    size_t capacity;
} opened_list;

struct runner {
    ludo_arena arena; /* this struct, and what the host was given and has opened */
    const char *path; /* the entry file, as the user wrote it */
    version *now;     /* the one that plays */
    ludo_platform *platform;
    ludo_host host;
    ludo_host_constants constants; /* the host's, without what a version declares */
    image_files images;
    opened_list slots;
    bool storage_reported;
    const engine *engine;
    void *running; /* the engine's, or NULL */
    watch watch;
    uint64_t saved; /* when the last save was that was acted on */
    run_reloads reloads;
    bool reload_unseen;      /* no frame since the last one was shown */
    shown_text refusal;      /* why the last save does not play (#244) */
    shown_text pictures;     /* which images could not be read again (#252) */
    shown_text banner;       /* the text of both */
    bool begun;              /* the top level has come to its end, so every `persist` has a value */
    bool paused;             /* on a fault (ch5 6.3.2): no frame is run until a save or F5 */
    ludo_node_id refused_at; /* the call that this frame's first unsupported request is of, or 0 */
    char refused[128];       /* what that was, when it is why the run is paused, or empty (#171) */
    bool f5;                 /* pressed in the last frame: the next turn starts the program again */
    shown_text pause;        /* how that came, and the banner's text (#250) */
    levels down;
    pace pace;
    uint64_t frames; /* 0: no limit */
    uint64_t taken;
    bool over;
    int status; /* once over */
};

static int host_failed(const char *what, const char *why) {
    (void)fprintf(stderr, "ludo: %s%s%s\n", what, why != NULL ? ": " : "", why != NULL ? why : "");
    return HOST_FAILED;
}

static const char NO_MEMORY[] = "out of memory";

static int exhausted(void) { return host_failed(NO_MEMORY, NULL); }

/* ---- Before the window ------------------------------------------------------------ */

/* Whether anything of the program's outlives it: its window or a slot. */
static bool keeps_files(const version *v) {
    bool keeps = v->frame != 0;
    for (ludo_node_id it = 1; !keeps && it < v->checked->ast.count; it++) {
        const ludo_node_fact *fact = &v->checked->facts[it];
        keeps = v->checked->ast.nodes[it].kind == LUDO_AST_EXTERN_ITEM &&
                fact->state == LUDO_CHECK_CHECKED &&
                v->checked->types[fact->type].extern_class == LUDO_EXTERN_STORAGE;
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
static bool name_directory(ludo_arena *arena, const char *path, run_files files, char *out,
                           size_t capacity) {
    uint64_t hash = 14695981039346656037u;
    for (const char *it = files == RUN_FILES_BY_PATH ? path : ""; *it != '\0'; it++) {
        hash = (hash ^ (unsigned char)*it) * 1099511628211u;
    }
    const char *stem = stem_of(arena, path);
    return stem != NULL &&
           snprintf(out, capacity, "%.64s-%016llx", stem, (unsigned long long)hash) < (int)capacity;
}

/* ---- What the program declares (ch5 8.3) ------------------------------------------- */

static const char *copied(ludo_arena *arena, const char *text, size_t length) {
    char *made = ludo_arena_alloc(arena, length + 1);
    if (made != NULL) {
        memcpy(made, text, length);
        made[length] = '\0';
    }
    return made;
}

static const char *text_at(version *v, ludo_node_id node) {
    size_t length = 0;
    const char *text = ludo_program_text(v->checked, node, &length);
    return copied(&v->arena, text, length);
}

static uint32_t opened_before(const opened_list *list, const char *name) {
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->items[i].name, name) == 0) {
            return list->items[i].id;
        }
    }
    return LUDO_HANDLE_NONE;
}

static bool remember(runner *r, opened_list *list, const char *name, uint32_t id) {
    opened *items =
        ludo_arena_grow(&r->arena, list->items, list->count, &list->capacity, sizeof *items);
    const char *kept = copied(&r->arena, name, strlen(name));
    if (items == NULL || kept == NULL) {
        return false;
    }
    list->items = items;
    items[list->count++] = (opened){.name = kept, .id = id};
    return true;
}

/* An image that does not load is still bound, to no id: the evaluator is what faults
   on it, in ch5 2.4's order, and the binding says what to report. One that the version that plays
   has too is not read here, so it stays when its file has gone (ch5 8.7, 8.8). One that only an
   earlier version had is, if its file was saved since. */
static bool bind_image(runner *r, version *v, const char *name, ludo_node_id item,
                       ludo_image_binding *out) {
    const char *path = asset_path(&v->arena, v->checked, item);
    image_file *file = path != NULL ? image_at(&r->images, path) : NULL;
    if (file == NULL) {
        return false;
    }
    *out = (ludo_image_binding){.name = name, .decl = item, .path = path};
    out->id = file->id;
    if (file->id == LUDO_HANDLE_NONE || (file->behind && !file->in_use)) {
        file->wanted = !image_read(&r->images, file, r->platform);
        out->id = file->wanted ? LUDO_HANDLE_NONE : file->id;
    }
    out->problem = file->problem;
    return true;
}

static bool bind_slot(runner *r, const char *name, ludo_node_id item, ludo_storage_binding *out) {
    *out = (ludo_storage_binding){.name = name, .decl = item};
    out->id = opened_before(&r->slots, name);
    if (out->id != LUDO_HANDLE_NONE) {
        return true;
    }
    out->id = ludo_platform_open_slot(r->platform, name);
    return out->id != LUDO_HANDLE_NONE && remember(r, &r->slots, name, out->id);
}

static bool bind_declared(runner *r, version *v) {
    const ludo_ast *ast = &v->checked->ast;
    size_t count = 0;
    for (ludo_node_id it = 1; it < ast->count; it++) {
        count += ast->nodes[it].kind == LUDO_AST_EXTERN_ITEM ? 1u : 0u;
    }
    ludo_image_binding *images = ludo_arena_alloc(&v->arena, (count + 1) * sizeof *images);
    ludo_storage_binding *slots = ludo_arena_alloc(&v->arena, (count + 1) * sizeof *slots);
    if (images == NULL || slots == NULL) {
        return false;
    }
    v->constants = r->constants;
    for (ludo_node_id it = 1; it < ast->count; it++) {
        const ludo_node_fact *fact = &v->checked->facts[it];
        if (ast->nodes[it].kind != LUDO_AST_EXTERN_ITEM || fact->state != LUDO_CHECK_CHECKED) {
            continue;
        }
        const char *name = text_at(v, it);
        ludo_extern_class class_id = v->checked->types[fact->type].extern_class;
        if (name == NULL) {
            return false;
        }
        if (class_id == LUDO_EXTERN_IMAGE) {
            if (!bind_image(r, v, name, it, &images[v->constants.image_count++])) {
                return false;
            }
        } else if (class_id == LUDO_EXTERN_STORAGE) {
            if (!bind_slot(r, name, it, &slots[v->constants.storage_slot_count++])) {
                return false;
            }
        }
    }
    v->constants.images = images;
    v->constants.storage_slots = slots;
    return true;
}

/* ---- What is reported ---------------------------------------------------------------- */

static int print_one(const version *v, const ludo_diagnostic *diagnostic) {
    return print_diagnostics(v->program.session, diagnostic, 1) ? STOPPED : exhausted();
}

/* Where the slot is declared, or one that is, when its own declaration has gone. */
static ludo_node_id slot_item(const version *v, ludo_storage_id slot) {
    const ludo_host_constants *of = &v->constants;
    ludo_node_id item = of->storage_slot_count != 0 ? of->storage_slots[0].decl : 0;
    for (size_t i = 0; i < of->storage_slot_count; i++) {
        item = of->storage_slots[i].id == slot ? of->storage_slots[i].decl : item;
    }
    return item;
}

/* The first failure, once: the disk that refused one write refuses the next. The
   program goes on (ch6 8.11), so it is a warning. */
static void report_storage(runner *r) {
    ludo_storage_id slot = LUDO_HANDLE_NONE;
    const char *why = ludo_platform_storage_failure(r->platform, &slot);
    const ludo_node_id item = slot_item(r->now, slot);
    if (why == NULL || r->storage_reported || item == 0) {
        return;
    }
    r->storage_reported = true;
    (void)print_one(r->now, &(ludo_diagnostic){.code = "bootstrap:run-storage",
                                               .message = why,
                                               .primary = r->now->checked->ast.nodes[item].span,
                                               .entity = text_at(r->now, item),
                                               .producer = LUDO_PRODUCER_RUN,
                                               .severity = LUDO_SEVERITY_WARNING});
}

/* For a run that is over: a fault keeps what was saved before it (ch6 8.16). Not left to
   run_close, which never comes in a browser. */
static void settle_storage(runner *r) {
    if (r->platform != NULL) {
        ludo_platform_flush(r->platform);
        report_storage(r);
    }
}

/* What the host was asked for and does not do yet stops the run (#171): a picture with
   something missing is not one to judge the program by. place is the call, or 0 where it is not
   known, and then it is the frame entry. message is the room for the text. */
static ludo_diagnostic unsupported(version *v, const char *what, ludo_node_id place, char *message,
                                   size_t size) {
    const ludo_module *entry = &v->checked->modules[v->checked->module_count - 1];
    const ludo_node_id frame = v->frame != 0 ? v->frame : entry->base + entry->file->ast.root;
    const ludo_node_id decl = place != 0 ? ludo_program_declaration(v->checked, place) : 0;
    const char *entity = decl != 0 ? text_at(v, decl) : NULL;
    (void)snprintf(message, size, "this build cannot do this yet: %s", what);
    return (ludo_diagnostic){.code = "bootstrap:run-unsupported",
                             .message = message,
                             .primary = v->checked->ast.nodes[place != 0 ? place : frame].span,
                             .entity = entity != NULL ? entity : "frame",
                             .producer = LUDO_PRODUCER_RUN};
}

static int report_unsupported(version *v, const char *what, ludo_node_id place) {
    char message[160];
    const ludo_diagnostic found = unsupported(v, what, place, message, sizeof message);
    return print_one(v, &found);
}

static int report_stop(runner *r, ludo_interp_status status) {
    ludo_diagnostic found;
    switch (status) {
    case LUDO_INTERP_OK:
        return RAN;
    case LUDO_INTERP_FAULT:
        return r->engine->report(r->running, &found) ? print_one(r->now, &found) : exhausted();
    case LUDO_INTERP_OUT_OF_MEMORY:
        return exhausted();
    case LUDO_INTERP_UNCHECKED:
        if (r->engine->report(r->running, &found)) {
            (void)print_one(r->now, &found);
            return HOST_FAILED;
        }
        return host_failed("this build cannot run all of the program yet; `ludo check` lists "
                           "the declarations it leaves out",
                           NULL);
    case LUDO_INTERP_BAD_ARGUMENT:
        break;
    }
    return host_failed("the host is incomplete", NULL);
}

/* ---- Pausing (ch5 6.3.2) ---------------------------------------------------------------- */

/* Whether a fault leaves the window open. Not with a frame limit: nobody is there to close it. */
static bool pauses(const runner *r) {
    return r->engine->reload != NULL && r->frames == 0 && r->now->frame != 0;
}

/* Over the last picture, while the run is paused: why it is, and why the last save is no fix. */
static void show_the_pause(runner *r) {
    char message[160];
    ludo_diagnostic found;
    bool known = r->refused[0] != '\0';
    if (known) {
        found = unsupported(r->now, r->refused, r->refused_at, message, sizeof message);
    } else {
        known = r->engine->report(r->running, &found);
    }
    if (known) {
        show_pause(&r->pause, &r->refusal, &r->pictures, r->now->program.session, r->path, &found);
    }
}

/* Makes what is over the picture anew: call it when a save was refused or not, when another version
   plays, and when an image was read. */
static void show_all(runner *r) {
    show_nothing(&r->pictures);
    for (size_t i = 0; i < r->images.count; i++) {
        const image_file *file = &r->images.items[i];
        if (file->in_use && file->id != LUDO_HANDLE_NONE && file->problem != NULL) {
            add_picture(&r->pictures, r->path, file->path, file->problem);
        }
    }
    show_banner(&r->banner, &r->refusal, &r->pictures);
    if (r->paused) {
        show_the_pause(r);
    }
}

static void wait_for_a_fix(runner *r) {
    settle_storage(r);
    r->paused = true;
    r->reload_unseen = false; /* it is what stopped it that is seen */
    show_the_pause(r);
}

/* From now on frames are run again. */
static void go_on(runner *r) {
    r->paused = false;
    r->refused[0] = '\0';
}

/* Reports a call of the engine that may have stopped. RAN when the run goes on, paused or not. */
static int settle(runner *r, ludo_interp_status status) {
    const int result = report_stop(r, status);
    if (status != LUDO_INTERP_FAULT || result != STOPPED || !pauses(r)) {
        return result;
    }
    wait_for_a_fix(r);
    return RAN;
}

/* The binding of an image at this path, or NULL. */
static const ludo_image_binding *bound_to(const version *v, const char *path) {
    for (size_t i = 0; i < v->constants.image_count; i++) {
        if (strcmp(v->constants.images[i].path, path) == 0) {
            return &v->constants.images[i];
        }
    }
    return NULL;
}

/* After r->now came to be another version, or was bound again. */
static void use_images(runner *r) {
    for (size_t i = 0; i < r->images.count; i++) {
        image_file *file = &r->images.items[i];
        file->in_use = bound_to(r->now, file->path) != NULL;
    }
}

/* ---- A version ------------------------------------------------------------------------ */

static void drop_version(version *v) {
    if (v == NULL) {
        return;
    }
    unload_program(&v->program);
    ludo_arena arena = v->arena; /* it is in there itself */
    ludo_arena_destroy(&arena);
}

/* Its folder may still come. */
static bool lacks_a_library(const ludo_checked_program *checked) {
    for (size_t i = 0; i < checked->diagnostic_count; i++) {
        if (strcmp(checked->diagnostics[i].code, "bootstrap:check-unknown-library") == 0) {
            return true;
        }
    }
    return false;
}

/* Reads and checks the program as it is on the disk now, and from here on watches the files
   it came to, whatever becomes of it: one with a mistake may be mended in a file that no
   version before it had. RAN, or what went wrong, which is then reported. */
static int read_version(runner *r, version **out) {
    ludo_arena arena = {0};
    version *v = ludo_arena_alloc(&arena, sizeof *v);
    *out = v;
    if (v == NULL) {
        return exhausted();
    }
    *v = (version){.arena = arena};
    watch_nothing(&r->watch);
    const load_observer observer = {watch_file, watch_folder, &r->watch};
    const int result = load_and_check(r->path, r->engine->reload != NULL ? &observer : NULL,
                                      &v->program, &v->checked);
    if (result != 0) {
        return result;
    }
    r->watch.folders = lacks_a_library(v->checked);
    if (v->checked->diagnostic_count != 0) {
        return print_diagnostics(v->program.session, v->checked->diagnostics,
                                 v->checked->diagnostic_count)
                   ? STOPPED
                   : exhausted();
    }
    v->frame = find_frame(v->checked);
    return RAN;
}

/* ---- Opening ------------------------------------------------------------------------ */

static int start_program(runner *r) {
    ludo_platform_wire(r->platform, &r->host, &r->constants);
    if (!bind_declared(r, r->now)) {
        return exhausted();
    }
    use_images(r);
    /* `smooth` is refused as the window opens, before there is a frame to stop after. */
    const char *unsupported = ludo_platform_unsupported(r->platform);
    if (unsupported != NULL && r->now->frame != 0) {
        return report_unsupported(r->now, unsupported, 0);
    }
    const ludo_interp_status status = r->engine->start(r->running, &r->host, &r->now->constants);
    r->begun = status == LUDO_INTERP_OK;
    return settle(r, status);
}

/* The host's, in the middle of a call that it cannot do. */
static void note_the_call(void *context) {
    runner *r = context;
    r->refused_at = r->engine->host_call(r->running);
}

static int open_host(runner *r, run_files files) {
    enum { NAME = 96, PATH = 4096 };
    char name[NAME];
    char directory[PATH] = "";
    const char *entry = r->now->program.entry_path;
    if (!name_directory(&r->arena, entry, files, name, sizeof name)) {
        return exhausted();
    }
    if (keeps_files(r->now) && !ludo_platform_user_directory(name, directory, sizeof directory)) {
        return host_failed("no directory for the program's files", ludo_platform_error());
    }
    /* The host keeps what it is given, and a reload does not open it again. */
    const char *kept = copied(&r->arena, directory, strlen(directory));
    const char *window_file = join_path(&r->arena, directory, "window", 6);
    const char *title = stem_of(&r->arena, entry);
    if (kept == NULL || window_file == NULL || title == NULL) {
        return exhausted();
    }
    /* What the host says for itself is no ch7 message, and ch7 11.1 keeps such lines out
       of a stream something is reading. */
    const ludo_platform_config config = {.title = title,
                                         .windowed = r->now->frame != 0,
                                         .window_file = window_file,
                                         .style = ludo_program_style(r->now->checked),
                                         .keeps_picture = pauses(r),
                                         .storage_directory = kept,
                                         .refused = note_the_call,
                                         .context = r,
                                         .output = stdout,
                                         .log = isatty(STDERR_FILENO) ? stderr : NULL};
    if (!ludo_platform_open(&config, &r->platform)) {
        return host_failed("cannot open the window", ludo_platform_error());
    }
    return start_program(r);
}

static int open_program(runner *r, run_files files) {
    const int result = read_version(r, &r->now);
    if (result != RAN) {
        return result;
    }
    (void)setvbuf(stdout, NULL, BY_LINE, BUFSIZ); /* $.print is read as it happens */
    const int ready = report_stop(r, r->engine->open(r->now->checked, &r->running));
    return ready == RAN ? open_host(r, files) : ready; /* refused before there is a window */
}

runner *run_open(const char *path, uint64_t frames, run_files files, const engine *on) {
    ludo_arena arena = {0};
    runner *r = ludo_arena_alloc(&arena, sizeof *r);
    if (r == NULL) {
        (void)exhausted();
        return NULL;
    }
    *r = (runner){.arena = arena, .engine = on, .frames = frames};
    r->images.watches = on->reload != NULL;
    r->path = copied(&r->arena, path, strlen(path));
    r->status = r->path != NULL ? open_program(r, files) : exhausted();
    r->over = r->status != RAN || r->now->frame == 0;
    if (r->over) {
        settle_storage(r);
    }
    return r;
}

/* ---- Reloading (ch5 5) ----------------------------------------------------------------- */

/* Why a version that checks cannot follow the one that plays, or NULL. */
static const char *cannot_follow(const version *now, const version *next) {
    if (next->frame == 0) {
        return "go on without a `frame`";
    }
    if (ludo_program_style(next->checked) != ludo_program_style(now->checked)) {
        return "change the canvas's style while the program runs";
    }
    return NULL;
}

/* Reports why next cannot play, in the terminal and over the picture. */
static bool refuse(runner *r, version *next, const ludo_diagnostic *why) {
    (void)print_one(next, why);
    show_refusal(&r->refusal, next->program.session, r->path, why);
    return false;
}

static bool refuse_exhausted(runner *r) {
    (void)exhausted();
    show_text(&r->refusal, r->path, NULL, NO_MEMORY);
    return false;
}

static bool refuse_to_follow(runner *r, version *next, const char *why) {
    char message[160];
    const ludo_diagnostic found = unsupported(next, why, 0, message, sizeof message);
    return refuse(r, next, &found);
}

/* Whether next plays now. If not, the reason is reported and nothing has changed. */
static bool follow(runner *r, version *next) {
    const char *why = cannot_follow(r->now, next);
    if (why != NULL) {
        return refuse_to_follow(r, next, why);
    }
    if (!bind_declared(r, next)) {
        return refuse_exhausted(r);
    }
    ludo_diagnostic found;
    const ludo_interp_status status =
        r->engine->reload(r->running, next->checked, &next->constants, &found);
    if (status == LUDO_INTERP_OK) {
        return true;
    }
    return found.code != NULL ? refuse(r, next, &found) : refuse_exhausted(r);
}

/* ---- Starting again ---------------------------------------------------------------------- */

/* Starts a version from its beginning in the place of the run there is, with nothing of that:
   every `persist` is new. What the host has open stays, saved slots too. RAN when the run goes
   on, also as it was, if the engine refuses the version: that is then reported. */
static int start_over(runner *r, version *with, bool *plays) {
    void *running = NULL;
    const ludo_interp_status status = r->engine->open(with->checked, &running);
    *plays = status == LUDO_INTERP_OK;
    if (!*plays) {
        ludo_diagnostic found;
        if (status == LUDO_INTERP_UNCHECKED && r->engine->report(running, &found)) {
            (void)refuse(r, with, &found);
        } else {
            (void)refuse_exhausted(r);
        }
        r->engine->stop(running);
        return RAN;
    }
    r->engine->stop(r->running);
    r->running = running;
    r->now = with;
    go_on(r);
    ludo_platform_restart(r->platform);
    return start_program(r);
}

/* The first message of a version that read_version has reported, or of none at all. */
static void show_first(runner *r, const version *v) {
    const ludo_diagnostic *first = NULL;
    if (v != NULL && v->program.diagnostic_count != 0) {
        first = &v->program.diagnostics[0];
    } else if (v != NULL && v->checked != NULL && v->checked->diagnostic_count != 0) {
        first = &v->checked->diagnostics[0];
    }
    if (first != NULL) {
        show_refusal(&r->refusal, v->program.session, r->path, first);
    } else if (v != NULL && v->program.message != NULL) {
        show_text(&r->refusal, r->path, v->program.path, v->program.message);
    } else {
        show_text(&r->refusal, r->path, NULL, NO_MEMORY);
    }
}

/* Whether next plays now, from the state the program has. A program that never came to the end of
   its top level has none: an initialiser that did not run has left no value behind, so the version
   that mends it starts from its beginning (ch5 6.2.6). */
static bool take_over(runner *r, version *next, int *result) {
    *result = RAN;
    if (r->begun) {
        if (!follow(r, next)) {
            return false;
        }
        r->now = next;
        use_images(r);
        go_on(r); /* with the state that the fault left (ch5 6.2.3) */
        return true;
    }
    const char *why = cannot_follow(r->now, next);
    if (why != NULL) {
        return refuse_to_follow(r, next, why);
    }
    bool plays = false;
    *result = start_over(r, next, &plays);
    return plays;
}

/* After a save, between two frames. One that cannot play leaves the old code playing, or paused,
   and says why once (ch5 5.6), and over the picture until one does. RAN when the run goes on. */
static int reload(runner *r) {
    for (size_t i = 0; i < r->images.count; i++) {
        r->images.items[i].wanted = false; /* bind_image says what this version lacks */
    }
    version *next = NULL;
    version *old = r->now;
    int result = RAN;
    const bool reads = read_version(r, &next) == RAN;
    if (!reads) {
        show_first(r, next);
    }
    if (reads && take_over(r, next, &result)) {
        next = old;
        r->reload_unseen = !r->paused;
        show_nothing(&r->refusal);
    }
    drop_version(next);
    show_all(r);
    return result;
}

/* The program that plays, or is paused, from its beginning, for F5 or for an image that
   it did not start without. A banner stays, because the last save still does not play. */
static int restart(runner *r) {
    bool plays = false;
    const int result = start_over(r, r->now, &plays);
    show_all(r);
    return result;
}

/* The first frame of a reload is on the screen. */
static void time_reload(runner *r) {
    if (!r->reload_unseen) {
        return;
    }
    const uint64_t now = ludo_platform_now();
    r->reload_unseen = false;
    r->reloads.count++;
    r->reloads.save_to_screen = now > r->saved ? now - r->saved : 0;
    if (isatty(STDERR_FILENO)) { /* no ch7 message, as the host's log is none */
        (void)fprintf(stderr, "ludo: reloaded, %.1f ms from save to screen\n",
                      (double)r->reloads.save_to_screen / 1e6);
    }
}

run_reloads run_reloaded(const runner *r) { return r != NULL ? r->reloads : (run_reloads){0}; }

/* ---- An image that was saved (ch5 8.6) --------------------------------------------------- */

/* ch5 8.7: an error, and no fault. */
static void report_image(runner *r, const image_file *file) {
    static const char SAYS[] = "cannot load %s: %s; the last good picture stays";
    const ludo_image_binding *image = bound_to(r->now, file->path);
    const size_t size = sizeof SAYS + strlen(file->path) + strlen(file->problem);
    ludo_arena arena = {0};
    char *message = ludo_arena_alloc(&arena, size);
    if (message == NULL) {
        (void)exhausted();
        return;
    }
    (void)snprintf(message, size, SAYS, file->path, file->problem);
    (void)print_one(r->now,
                    &(ludo_diagnostic){.code = "bootstrap:run-image",
                                       .message = message,
                                       .primary = r->now->checked->ast.nodes[image->decl].span,
                                       .entity = image->name,
                                       .producer = LUDO_PRODUCER_RUN});
    ludo_arena_destroy(&arena);
}

/* What the images that were saved ask for. RAN when the run goes on. While it is paused the last
   picture stays as it was drawn, and the new image is seen in the next frame that is. */
static int follow_images(runner *r) {
    bool any = false;
    bool wanted = false;
    bool lacked = false; /* by the version that plays: its top level faulted there (ch5 8.4) */
    for (size_t i = 0; i < r->images.count; i++) {
        image_file *file = &r->images.items[i];
        if (!file->saved) {
            continue;
        }
        file->saved = false;
        file->behind = true;
        wanted |= file->wanted;
        if (file->in_use && file->id == LUDO_HANDLE_NONE) {
            lacked = true;
        } else if (file->in_use) {
            any = true;
            if (!image_read(&r->images, file, r->platform)) {
                report_image(r, file);
            }
        }
    }
    if (any) {
        show_all(r);
    }
    if (lacked) {
        return restart(r);
    }
    /* A source that is being written is a save too, which comes to the image by itself. */
    if (!wanted || r->watch.unsettled) {
        return RAN;
    }
    r->saved = r->images.watch.saved;
    return reload(r);
}

/* Looks for saves, and does what they ask for. The sources go first: that may read an image. */
static int follow_saves(runner *r) {
    const uint64_t now = ludo_platform_now();
    images_look(&r->images, now);
    if (watch_look(&r->watch, now)) {
        r->saved = r->watch.saved;
        const int result = reload(r);
        if (result != RAN) {
            return result;
        }
    }
    return follow_images(r);
}

/* ---- The loop ---------------------------------------------------------------------- */

static bool end(runner *r, int status) {
    r->over = true;
    r->status = status;
    if (!r->paused) { /* the fault has seen to it */
        settle_storage(r);
    }
    return false;
}

static bool end_unshown(runner *r) {
    return end(r, host_failed("cannot show the frame", ludo_platform_error()));
}

static bool show_paused(runner *r) {
    const ludo_overlay overlay = overlay_of(&r->pause);
    return ludo_platform_present_last(r->platform, &overlay) || end_unshown(r);
}

/* Whether the run is paused now, because the frame that has just run asked for what the host
   cannot do. It is not shown, as one that faulted is not. */
static bool pauses_on(runner *r, const char *unsupported) {
    if (unsupported == NULL || !pauses(r)) {
        return false;
    }
    (void)report_unsupported(r->now, unsupported, r->refused_at);
    (void)snprintf(r->refused, sizeof r->refused, "%s", unsupported);
    wait_for_a_fix(r);
    return true;
}

/* A frame that stopped is not shown: one image is one *returned* frame (ch5 10.3). */
static bool play_frame(runner *r, const ludo_frame_input *input) {
    r->refused_at = 0;
    const int result = settle(r, r->engine->frame(r->running, input));
    if (result != RAN) {
        return end(r, result);
    }
    const char *unsupported = ludo_platform_unsupported(r->platform);
    if (r->paused || pauses_on(r, unsupported)) {
        return show_paused(r);
    }
    const ludo_overlay overlay = overlay_of(&r->banner);
    if (!ludo_platform_present(r->platform, &overlay)) {
        return end_unshown(r);
    }
    time_reload(r);
    report_storage(r);
    if (unsupported != NULL) {
        return end(r, report_unsupported(r->now, unsupported, r->refused_at));
    }
    return true;
}

bool run_turn(runner *r) {
    if (r == NULL || r->over) {
        return false;
    }
    if (r->frames != 0 && r->taken == r->frames) {
        return end(r, RAN);
    }
    if (r->engine->reload != NULL) {
        const int result = follow_saves(r);
        if (result != RAN) {
            return end(r, result);
        }
    }
    if (!begin_turn(&r->pace, ludo_platform_now())) {
        return true;
    }
    if (r->f5) {
        r->f5 = false;
        const int result = restart(r);
        if (result != RAN) {
            return end(r, result);
        }
    }
    r->taken++;
    ludo_frame_input input;
    if (!ludo_platform_begin_frame(r->platform, &input)) {
        return end(r, r->paused ? STOPPED : RAN);
    }
    find_edges(&r->down, &input);
    /* The frame that has the press is the program's own, as it is in release (ch8 P8). */
    r->f5 = r->engine->reload != NULL && input.keys.pressed[LUDO_KEY_F5];
    return r->paused ? show_paused(r) : play_frame(r, &input);
}

ludo_platform *run_platform(const runner *r) { return r != NULL ? r->platform : NULL; }

int run_status(const runner *r) {
    if (r == NULL) {
        return HOST_FAILED;
    }
    return r->paused && !r->over ? STOPPED : r->status;
}

int run_close(runner *r) {
    const int status = run_status(r);
    if (r == NULL) {
        return status;
    }
    if (r->platform != NULL) {
        if (!r->over && !r->paused) {
            settle_storage(r);
        }
    }
    if (r->running != NULL) {
        r->engine->stop(r->running);
    }
    if (r->platform != NULL) {
        ludo_platform_close(r->platform);
    }
    drop_version(r->now);
    watch_end(&r->watch);
    images_end(&r->images);
    show_nothing(&r->refusal);
    show_nothing(&r->pictures);
    show_nothing(&r->banner);
    show_nothing(&r->pause);
    /* The runner itself lives in this arena. Do not touch it after release. */
    ludo_arena arena = r->arena;
    ludo_arena_destroy(&arena);
    return status;
}

int run(const char *path, uint64_t frames, const engine *on) {
    runner *r = run_open(path, frames, RUN_FILES_BY_PATH, on);
    while (run_turn(r)) {
        ludo_platform_wait_until(next_turn(&r->pace));
    }
    return run_close(r);
}
