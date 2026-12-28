/* What a `persist` keeps of a value whose type changed (ch5 5.7). */
#include "run.h"

#include <stdio.h>
#include <string.h>

/* Two shapes that met, one of each build, and what was found out of them. A List has many items,
   and each is of the same two. */
typedef struct meeting {
    const ir_shape *was;
    const ir_shape *now;
    bool same;
    bool alike;            /* not the same, but made in one way: their parts may be */
    const ir_part **parts; /* of two structs: the old field for each new one, or NULL */
    struct meeting *next;
} meeting;

typedef struct carrying {
    ludo_compiled *run;
    const ludo_checked_program *old;
    const ludo_checked_program *now;
    ludo_arena arena;
    meeting *met;
    const ir_part *missing; /* the first field that nothing gave a value */
    bool list_is_empty;     /* so a List lost its items */
    bool no_memory;
} carrying;

/* ---- What two types have in common -------------------------------------------------------- */

/* A `distinct` type is another type than its base. */
static bool made_alike(const carrying *c, const ir_shape *was, const ir_shape *now) {
    const ludo_type *a = &c->old->types[was->type];
    const ludo_type *b = &c->now->types[now->type];
    while (a->kind == LUDO_TYPE_DISTINCT && b->kind == LUDO_TYPE_DISTINCT) {
        a = &c->old->types[a->inner];
        b = &c->now->types[b->inner];
    }
    return a->kind != LUDO_TYPE_DISTINCT && b->kind != LUDO_TYPE_DISTINCT &&
           was->kind == now->kind && was->kind != IR_SHAPE_WHOLE;
}

static const ir_part *named(const carrying *c, const ir_part *among, const ir_part *like) {
    while (among != NULL && !ludo_same_name(c->old, among->node, c->now, like->node)) {
        among = among->next;
    }
    return among;
}

static size_t count_of(const ir_part *parts) {
    size_t count = 0;
    for (; parts != NULL; parts = parts->next) {
        count++;
    }
    return count;
}

static const meeting *meet(carrying *c, const ir_shape *was, const ir_shape *now) {
    for (const meeting *it = c->met; it != NULL; it = it->next) {
        if (it->was == was && it->now == now) {
            return it;
        }
    }
    const size_t count = now->kind == IR_SHAPE_STRUCT ? count_of(now->parts) : 0;
    meeting *made = ludo_arena_alloc(&c->arena, sizeof *made);
    const ir_part **parts = ludo_arena_alloc(&c->arena, (count + 1) * sizeof *parts);
    if (made == NULL || parts == NULL) {
        c->no_memory = true;
        return NULL;
    }
    *made = (meeting){.was = was, .now = now, .parts = parts, .next = c->met};
    made->same =
        was->size == now->size && ludo_same_structure(c->old, was->type, c->now, now->type);
    made->alike = !made->same && made_alike(c, was, now);
    const ir_part *it = now->parts;
    for (size_t i = 0; i < count; i++, it = it->next) {
        parts[i] = made->alike ? named(c, was->parts, it) : NULL;
    }
    c->met = made;
    return made;
}

/* ---- Values ------------------------------------------------------------------------------- */

/* Whether `to` has a whole value of the new type now. is_fresh: it had one, which stays where the
   old value gives none. */
static bool carry(carrying *c, const ir_shape *was, const uint8_t *from, const ir_shape *now,
                  uint8_t *to, bool is_fresh);

static const uint8_t *defaults_of(const carrying *c, const ir_shape *shape) {
    const persist_defaults *it = c->run->build->defaults;
    while (it != NULL && it->type != shape->type) {
        it = it->next;
    }
    return it != NULL ? it->bytes : NULL;
}

static bool carry_fields(carrying *c, const meeting *of, const uint8_t *from, uint8_t *to,
                         bool is_fresh) {
    const uint8_t *defaults = is_fresh ? NULL : defaults_of(c, of->now);
    size_t i = 0;
    bool whole = true;
    for (const ir_part *it = of->now->parts; it != NULL && whole; it = it->next, i++) {
        const ir_part *was = of->parts[i];
        const bool filled = defaults != NULL && it->has_default;
        if (filled) {
            memcpy(to + it->offset, defaults + it->offset, it->shape->size);
        }
        whole = (was != NULL && carry(c, was->shape, from + was->offset, it->shape,
                                      to + it->offset, is_fresh || filled)) ||
                is_fresh || filled;
        if (!whole && c->missing == NULL) {
            c->missing = it;
        }
    }
    return whole;
}

static uint32_t tag_at(const uint8_t *at, uint32_t size) {
    uint32_t tag = 0; /* the first bytes of it are its lowest: this is x86-64 only */
    memcpy(&tag, at, size);
    return tag;
}

/* The variant it holds, if there is one of that name with the same in it. */
static bool carry_variant(carrying *c, const ir_shape *was, const uint8_t *from,
                          const ir_shape *now, uint8_t *to) {
    const uint32_t held = tag_at(from, was->tag_size);
    const ir_part *old = was->parts;
    for (uint32_t i = 0; i < held && old != NULL; i++) {
        old = old->next;
    }
    const ir_part *it = now->parts;
    uint32_t tag = 0;
    while (it != NULL && old != NULL && !ludo_same_name(c->old, old->node, c->now, it->node)) {
        it = it->next;
        tag++;
    }
    if (it == NULL || old == NULL || count_of(old->parts) != count_of(it->parts)) {
        return false;
    }
    const ir_part *a = old->parts;
    for (const ir_part *b = it->parts; b != NULL; a = a->next, b = b->next) {
        const meeting *of = meet(c, a->shape, b->shape);
        if (of == NULL || !of->same) {
            return false;
        }
    }
    memset(to, 0, now->size);
    memcpy(to, &tag, now->tag_size);
    a = old->parts;
    for (const ir_part *b = it->parts; b != NULL; a = a->next, b = b->next) {
        memcpy(to + b->offset, from + a->offset, b->shape->size);
    }
    return true;
}

static bool carry_optional(carrying *c, const ir_shape *was, const uint8_t *from,
                           const ir_shape *now, uint8_t *to, bool is_fresh) {
    if (tag_at(from, was->tag_size) == 0) {
        memset(to, 0, now->size);
        return true;
    }
    /* Made beside it: a fresh value that is there may have to stay. */
    const bool has_fresh = is_fresh && tag_at(to, now->tag_size) != 0;
    uint8_t *made = ludo_arena_alloc(&c->arena, (size_t)now->inner->size + 1);
    if (made == NULL) {
        c->no_memory = true;
        return false;
    }
    if (has_fresh) {
        memcpy(made, to + now->inner_at, now->inner->size);
    } else {
        memset(made, 0, now->inner->size);
    }
    if (!carry(c, was->inner, from + was->inner_at, now->inner, made, has_fresh)) {
        return false;
    }
    memset(to, 0, now->size);
    to[0] = 1;
    memcpy(to + now->inner_at, made, now->inner->size);
    return true;
}

/* Each item in new memory. When one of them cannot be made whole, the List has none. */
static bool carry_list(carrying *c, const ir_shape *was, const uint8_t *from, const ir_shape *now,
                       uint8_t *to) {
    support_list old;
    support_list made = {0};
    memcpy(&old, from, sizeof old);
    const meeting *of = meet(c, was->inner, now->inner);
    if (of == NULL || !of->alike) {
        return false;
    }
    if (!ludo_heap_make(&c->run->heap, &made, old.count, now->inner->size, now->inner->align)) {
        c->no_memory = true;
        return false;
    }
    const uint8_t *items = old.items;
    uint8_t *into = made.items;
    for (uint64_t i = 0; i < old.count && !c->no_memory; i++) {
        if (!carry(c, was->inner, items + i * was->inner->size, now->inner,
                   into + i * now->inner->size, false)) {
            made.count = 0;
            c->list_is_empty = true;
            break;
        }
    }
    memcpy(to, &made, sizeof made);
    return true;
}

static bool carry(carrying *c, const ir_shape *was, const uint8_t *from, const ir_shape *now,
                  uint8_t *to, bool is_fresh) {
    const meeting *of = meet(c, was, now);
    if (of != NULL && of->same) {
        if (now->size != 0) {
            memcpy(to, from, now->size); /* a List's items are shared, and the old one goes */
        }
        return true;
    }
    if (of == NULL || !of->alike) {
        return false;
    }
    switch (now->kind) {
    case IR_SHAPE_STRUCT:
        return carry_fields(c, of, from, to, is_fresh);
    case IR_SHAPE_ENUM:
        return carry_variant(c, was, from, now, to);
    case IR_SHAPE_OPTIONAL:
        return carry_optional(c, was, from, now, to, is_fresh);
    case IR_SHAPE_LIST:
        return carry_list(c, was, from, now, to);
    case IR_SHAPE_WHOLE:
        break;
    }
    return false;
}

/* ---- What is told of it ------------------------------------------------------------------- */

static const char *name_of(build *it, ludo_node_id node) {
    size_t length = 0;
    const char *text = ludo_program_text(it->list.checked, node, &length);
    return ludo_arena_text(&it->arena, text, length);
}

/* A value that the program had is gone, which the developer did not ask for. With no memory for
   the message it is not told. */
static void add_notice(const carrying *c, const ir_global *of) {
    build *it = c->run->build;
    const char *name = name_of(it, of->node);
    const char *field = c->missing != NULL ? name_of(it, c->missing->node) : NULL;
    const bool is_the_list = of->shape->kind == IR_SHAPE_LIST;
    char text[320];
    if (name == NULL || (c->missing != NULL && field == NULL)) {
        return;
    }
    (void)snprintf(text, sizeof text, "%s`%.80s` starts %s: %s%.80s%s",
                   c->list_is_empty && !is_the_list ? "a List in " : "", name,
                   c->list_is_empty ? "empty" : "fresh",
                   field != NULL ? "the field `" : "an item holds a variant that is gone or changed",
                   field != NULL ? field : "",
                   field != NULL ? "` has no value from before and no default" : "");
    persist_notice *made = ludo_arena_alloc(&it->arena, sizeof *made);
    const char *message = ludo_arena_text(&it->arena, text, strlen(text));
    if (made == NULL || message == NULL) {
        return;
    }
    const ludo_node_id at = c->missing != NULL ? c->missing->node : of->node;
    *made = (persist_notice){.told = {.code = "bootstrap:run-not-kept",
                                      .severity = LUDO_SEVERITY_WARNING,
                                      .message = message,
                                      .primary = it->list.checked->ast.nodes[at].span,
                                      .entity = name,
                                      .producer = LUDO_PRODUCER_RUN}};
    persist_notice **last = &it->notices;
    while (*last != NULL) {
        last = &(*last)->next;
    }
    *last = made;
}

/* ---- The support code --------------------------------------------------------------------- */

bool ludo_support_persist_changed(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->build->changed[cells[0]].was != NULL;
    return true;
}

/* The bytes stay where they are for as long as top level runs. */
bool ludo_support_persist_defaults(ludo_compiled *run, uint64_t *cells) {
    build *it = run->build;
    persist_defaults *made = ludo_arena_alloc(&it->arena, sizeof *made);
    if (made == NULL) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
        return false;
    }
    *made = (persist_defaults){.type = (ludo_type_id)cells[0],
                               .bytes = ludo_cell_address(cells[1]),
                               .next = it->defaults};
    it->defaults = made;
    return true;
}

bool ludo_support_persist_made(ludo_compiled *run, uint64_t *cells) {
    build *it = run->build;
    const changed_persist *of = &it->changed[cells[0]];
    if (of->was == NULL) {
        return true;
    }
    carrying c = {
        .run = run, .old = it->before->list.checked, .now = it->list.checked};
    (void)carry(&c, of->was->shape, it->before->places[of->was->at.which], of->now->shape,
                it->places[cells[0]], true);
    if (c.missing != NULL || c.list_is_empty) {
        add_notice(&c, of->now);
    }
    ludo_arena_destroy(&c.arena);
    if (c.no_memory) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
    }
    return !c.no_memory;
}
