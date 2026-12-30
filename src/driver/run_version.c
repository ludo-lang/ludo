/* A version of the program: read from the disk, bound to what the host has for it, started. */
#include "bindings.h"
#include "report.h"
#include "runner.h"

#include <string.h>

static ludo_node_id find_frame(const ludo_checked_program *checked) {
    const ludo_module *entry = &checked->modules[checked->module_count - 1];
    const ludo_ast_node *nodes = checked->ast.nodes;
    ludo_node_id it = nodes[entry->base + entry->file->ast.root].first_child;
    while (it != 0 && nodes[it].kind != LUDO_AST_FRAME) {
        it = nodes[it].next_sibling;
    }
    return it;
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
int read_version(runner *r, version **out) {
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

void drop_version(version *v) {
    if (v == NULL) {
        return;
    }
    unload_program(&v->program);
    ludo_arena arena = v->arena; /* it is in there itself */
    ludo_arena_destroy(&arena);
}

/* ---- What it declares (ch5 8.3) ---------------------------------------------------------- */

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
    const char *kept = ludo_arena_text(&r->arena, name, strlen(name));
    if (items == NULL || kept == NULL) {
        return false;
    }
    list->items = items;
    items[list->count++] = (opened){.name = kept, .id = id};
    return true;
}

/* A version that is being bound, for bindings.h. */
typedef struct binding_of {
    runner *r;
    version *v;
} binding_of;

/* An image that does not load is still bound, to no id: the evaluator is what faults
   on it, in ch5 2.4's order, and the binding says what to report. One that the version that plays
   has too is not read here, so it stays when its file has gone (ch5 8.7, 8.8). One that only an
   earlier version had is, if its file was saved since. */
static bool bind_image(void *context, ludo_image_binding *out) {
    runner *r = ((const binding_of *)context)->r;
    version *v = ((const binding_of *)context)->v;
    out->path = asset_path(&v->arena, v->checked, out->decl);
    image_file *file = out->path != NULL ? image_at(&r->images, out->path) : NULL;
    if (file == NULL) {
        return false;
    }
    out->id = file->id;
    if (file->id == LUDO_HANDLE_NONE || (file->behind && !file->in_use)) {
        file->wanted = !image_read(&r->images, file, r->platform);
        out->id = file->wanted ? LUDO_HANDLE_NONE : file->id;
    }
    out->problem = file->problem;
    return true;
}

static bool bind_slot(void *context, ludo_storage_binding *out) {
    runner *r = ((const binding_of *)context)->r;
    out->id = opened_before(&r->slots, out->name);
    if (out->id != LUDO_HANDLE_NONE) {
        return true;
    }
    out->id = ludo_platform_open_slot(r->platform, out->name);
    return out->id != LUDO_HANDLE_NONE && remember(r, &r->slots, out->name, out->id);
}

bool bind_declared(runner *r, version *v) {
    binding_of of = {r, v};
    const binder with = {.image = bind_image, .slot = bind_slot, .context = &of};
    v->constants = r->constants;
    return bind_externs(v->checked, &v->arena, &with, &v->constants);
}

const ludo_image_binding *bound_to(const version *v, const char *path) {
    for (size_t i = 0; i < v->constants.image_count; i++) {
        if (strcmp(v->constants.images[i].path, path) == 0) {
            return &v->constants.images[i];
        }
    }
    return NULL;
}

void use_images(runner *r) {
    for (size_t i = 0; i < r->images.count; i++) {
        image_file *file = &r->images.items[i];
        file->in_use = bound_to(r->now, file->path) != NULL;
    }
}

void use_text(runner *r) {
    ludo_platform_take_text(r->platform, ludo_program_reads_text(r->now->checked));
}

/* ---- Its start --------------------------------------------------------------------------- */

int start_program(runner *r) {
    ludo_platform_wire(r->platform, &r->host, &r->constants);
    if (!bind_declared(r, r->now)) {
        return exhausted();
    }
    use_images(r);
    use_text(r);
    /* `smooth` is refused as the window opens, before there is a frame to stop after. */
    const char *unsupported = ludo_platform_unsupported(r->platform);
    if (unsupported != NULL && r->now->frame != 0) {
        return report_unsupported(r->now, unsupported, 0);
    }
    const ludo_interp_status status = r->engine->start(r->running, &r->host, &r->now->constants);
    r->begun = status == LUDO_INTERP_OK;
    return settle(r, status);
}
