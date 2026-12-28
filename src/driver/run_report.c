/* What the runner says in the terminal, and the status that each comes to. */
#include "report.h"
#include "runner.h"

#include <stdio.h>

int host_failed(const char *what, const char *why) {
    (void)fprintf(stderr, "ludo: %s%s%s\n", what, why != NULL ? ": " : "", why != NULL ? why : "");
    return HOST_FAILED;
}

int exhausted(void) { return host_failed("out of memory", NULL); }

int print_one(const version *v, const ludo_diagnostic *diagnostic) {
    return print_diagnostics(v->program.session, diagnostic, 1) ? STOPPED : exhausted();
}

static const char *text_at(version *v, ludo_node_id node) {
    size_t length = 0;
    const char *text = ludo_program_text(v->checked, node, &length);
    return ludo_arena_text(&v->arena, text, length);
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
void report_storage(runner *r) {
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

/* A fault keeps what was saved before it (ch6 8.16), and the player gets the pointer back (ch6
   6.4.11.4). Not left to run_close, which never comes in a browser. */
void let_go(runner *r) {
    if (r->platform != NULL) {
        ludo_platform_flush(r->platform);
        ludo_platform_free_pointer(r->platform);
        report_storage(r);
    }
}

ludo_diagnostic describe_unsupported(version *v, const char *what, ludo_node_id place,
                                     char *message, size_t size) {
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

int report_unsupported(version *v, const char *what, ludo_node_id place) {
    char message[160];
    const ludo_diagnostic found = describe_unsupported(v, what, place, message, sizeof message);
    return print_one(v, &found);
}

int report_stop(runner *r, ludo_interp_status status) {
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
