/* The runner (ch5): `ludo FILE.ludo`, over the SDL3 host. It owns the turn of the loop,
   which is latch, one call of the frame entry, one image. */
#include "run.h"

#include "ludo_platform.h"
#include "report.h"
#include "runner.h"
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

/* ---- Opening ------------------------------------------------------------------------ */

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
    const char *kept = ludo_arena_text(&r->arena, directory, strlen(directory));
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
                                         .folder = r->folder,
                                         .refused = note_the_call,
                                         .context = r,
                                         .output = stdout,
                                         .log = isatty(STDERR_FILENO) ? stderr : NULL};
    if (!ludo_platform_open(&config, &r->platform)) {
        return host_failed("cannot open the window", ludo_platform_error());
    }
    return start_program(r);
}

/* ch5 1.8.1: a tool starts on a folder, any other program starts on none, and a browser has none to
   give. */
static int check_folder(const runner *r, run_files files) {
    const bool is_tool = ludo_program_folder(r->now->checked) != 0;
    if (is_tool && files == RUN_FILES_BY_NAME) {
        return report_browser_tool(r->path);
    }
    if (is_tool && r->folder == NULL) {
        (void)fprintf(stderr, "ludo: %s is a tool, and works in a folder: ludo tool %s FOLDER\n",
                      r->path, r->path);
        return HOST_FAILED;
    }
    if (!is_tool && r->folder != NULL) {
        (void)fprintf(stderr, "ludo: %s declares no folder, so it is no tool: ludo %s\n", r->path,
                      r->path);
        return HOST_FAILED;
    }
    if (is_tool && !ludo_platform_is_folder(r->folder)) {
        return host_failed("there is no folder", r->folder);
    }
    return RAN;
}

static int open_program(runner *r, run_files files) {
    int result = read_version(r, &r->now);
    if (result == RAN) {
        result = check_folder(r, files);
    }
    if (result != RAN) {
        return result;
    }
    (void)setvbuf(stdout, NULL, BY_LINE, BUFSIZ); /* $.print is read as it happens */
    const int ready = report_stop(r, r->engine->open(r->now->checked, &r->running));
    return ready == RAN ? open_host(r, files) : ready; /* refused before there is a window */
}

runner *run_open(const char *path, const char *folder, uint64_t frames, run_files files,
                 const engine *on) {
    ludo_arena arena = {0};
    runner *r = ludo_arena_alloc(&arena, sizeof *r);
    if (r == NULL) {
        (void)exhausted();
        return NULL;
    }
    *r = (runner){.arena = arena, .engine = on, .frames = frames};
    r->images.watches = on->reload != NULL;
    r->path = ludo_arena_text(&r->arena, path, strlen(path));
    r->folder = folder != NULL ? ludo_arena_text(&r->arena, folder, strlen(folder)) : NULL;
    r->status = r->path != NULL && (r->folder != NULL || folder == NULL) ? open_program(r, files)
                                                                         : exhausted();
    r->over = r->status != RAN || r->now->frame == 0;
    if (r->over) {
        let_go(r);
    }
    return r;
}

run_reloads run_reloaded(const runner *r) { return r != NULL ? r->reloads : (run_reloads){0}; }

/* ---- The loop ---------------------------------------------------------------------- */

static bool end(runner *r, int status) {
    r->over = true;
    r->status = status;
    if (!r->paused) { /* the fault has seen to it */
        let_go(r);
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
    if (!begin_turn(&r->pace, ludo_platform_picture_time())) {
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
            let_go(r);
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
    show_nothing(&r->wrongs.refusal);
    show_nothing(&r->wrongs.pictures);
    show_nothing(&r->wrongs.lost);
    show_nothing(&r->banner);
    show_nothing(&r->pause);
    /* The runner itself lives in this arena. Do not touch it after release. */
    ludo_arena arena = r->arena;
    ludo_arena_destroy(&arena);
    return status;
}

int run(const char *path, const char *folder, uint64_t frames, const engine *on) {
    runner *r = run_open(path, folder, frames, RUN_FILES_BY_PATH, on);
    while (run_turn(r)) {
        ludo_platform_wait_until(next_turn(&r->pace));
    }
    return run_close(r);
}
