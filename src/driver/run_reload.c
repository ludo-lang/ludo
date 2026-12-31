/* What a save does to the run, of a source or of an image, and F5 (ch5 5, 8.6). */
#include "runner.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Why a version that checks cannot follow the one that plays, or NULL. */
static const char *cannot_follow(const runner *r, const version *next) {
    const version *now = r->now;
    if (next->frame == 0) {
        return "go on without a `frame`";
    }
    if (ludo_program_style(next->checked) != ludo_program_style(now->checked)) {
        return "change the canvas's style while the program runs";
    }
    if (ludo_program_folder(next->checked) != 0 && r->folder == NULL) {
        return "become a tool while the program runs: `ludo tool` starts one";
    }
    return NULL;
}

/* Reports why next cannot play, in the terminal and over the picture. */
static bool refuse(runner *r, version *next, const ludo_diagnostic *why) {
    (void)print_one(next, why);
    show_refusal(&r->wrongs.refusal, source_of(r, next), why);
    return false;
}

static bool refuse_exhausted(runner *r) {
    (void)exhausted();
    show_text(&r->wrongs.refusal, r->path, NULL, NULL);
    return false;
}

static bool refuse_to_follow(runner *r, version *next, const char *why) {
    char message[160];
    const ludo_diagnostic found = describe_unsupported(next, why, 0, message, sizeof message);
    return refuse(r, next, &found);
}

/* Whether next plays now. If not, the reason is reported and nothing has changed. */
static bool follow(runner *r, version *next) {
    const char *why = cannot_follow(r, next);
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

/* What the new version, which plays now, did not take over of the old one's `persist`. */
static void tell_what_was_lost(runner *r) {
    ludo_diagnostic found;
    show_nothing(&r->wrongs.lost);
    for (size_t i = 0; r->engine->notice(r->running, i, &found); i++) {
        (void)print_one(r->now, &found);
        add_lost(&r->wrongs.lost, source_of(r, r->now), &found);
    }
}

/* ---- Another version, or the same from its beginning --------------------------------------- */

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
    show_nothing(&r->wrongs.lost); /* everything is new now */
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
        show_refusal(&r->wrongs.refusal, source_of(r, v), first);
    } else if (v != NULL && v->program.message != NULL) {
        show_text(&r->wrongs.refusal, r->path, v->program.path, v->program.message);
    } else {
        show_text(&r->wrongs.refusal, r->path, NULL, NULL);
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
        tell_what_was_lost(r);
        use_images(r);
        use_text(r);
        go_on(r); /* with the state that the fault left (ch5 6.2.3) */
        return true;
    }
    const char *why = cannot_follow(r, next);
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
        show_nothing(&r->wrongs.refusal);
    }
    drop_version(next);
    show_all(r);
    return result;
}

/* The program that plays, or is paused, from its beginning, for F5 or for an image that
   it did not start without. A banner stays, because the last save still does not play. */
int restart(runner *r) {
    bool plays = false;
    const int result = start_over(r, r->now, &plays);
    show_all(r);
    return result;
}

/* The first frame of a reload is on the screen. */
void time_reload(runner *r) {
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

/* The sources go first: that may read an image. */
int follow_saves(runner *r) {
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
