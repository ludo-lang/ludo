/* The pause that a fault, or a call the host cannot do, comes to (ch5 6.3.2), and all that is over
   the picture. */
#include "runner.h"

#include <stdio.h>

shown_source source_of(const runner *r, const version *v) {
    return (shown_source){v->program.session, r->path};
}

/* Not with a frame limit: nobody is there to close it. */
bool pauses(const runner *r) {
    return r->engine->reload != NULL && r->frames == 0 && r->now->frame != 0;
}

/* Over the last picture, while the run is paused: why it is, and why the last save is no fix. */
static void show_the_pause(runner *r) {
    char message[160];
    ludo_diagnostic found;
    bool known = r->refused[0] != '\0';
    if (known) {
        found = describe_unsupported(r->now, r->refused, r->refused_at, message, sizeof message);
    } else {
        known = r->engine->report(r->running, &found);
    }
    if (known) {
        show_pause(&r->pause, &r->wrongs, source_of(r, r->now), &found);
    }
}

void show_all(runner *r) {
    show_nothing(&r->wrongs.pictures);
    for (size_t i = 0; i < r->images.count; i++) {
        const image_file *file = &r->images.items[i];
        if (file->in_use && file->id != LUDO_HANDLE_NONE && file->problem != NULL) {
            add_picture(&r->wrongs.pictures, r->path, file->path, file->problem);
        }
    }
    show_banner(&r->banner, &r->wrongs);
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

void go_on(runner *r) {
    r->paused = false;
    r->refused[0] = '\0';
}

int settle(runner *r, ludo_interp_status status) {
    const int result = report_stop(r, status);
    if (status != LUDO_INTERP_FAULT || result != STOPPED || !pauses(r)) {
        return result;
    }
    wait_for_a_fix(r);
    return RAN;
}

/* The frame is not shown, as one that faulted is not. */
bool pauses_on(runner *r, const char *unsupported) {
    if (unsupported == NULL || !pauses(r)) {
        return false;
    }
    (void)report_unsupported(r->now, unsupported, r->refused_at);
    (void)snprintf(r->refused, sizeof r->refused, "%s", unsupported);
    wait_for_a_fix(r);
    return true;
}
