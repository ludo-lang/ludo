/* ---- Moves and origins (ch3 3, 7) -------------------------------------------
   The whole of the analysis: per local, the locals it derives from; per mark,
   move or rebinding, the deaths it causes. It reads the body once, in textual
   order, and no control flow decides an answer. There is no alias, range,
   column or lifetime reasoning here, and ch3 7.8 closes the list. */
#include "checker.h"

void ludo_check_record(checker *c, event_kind kind, ludo_node_id def, ludo_node_id node) {
    event *grown = grow(c, c->events, c->event_count, &c->event_capacity, sizeof *c->events);
    if (grown != NULL) {
        c->events = grown;
        c->events[c->event_count++] = (event){.kind = kind, .def = def, .node = node};
    }
}

bool ludo_check_remember(checker *c, take **list, size_t *count, size_t *capacity, size_t index,
                         const local *before) {
    take *grown = grow(c, *list, *count, capacity, sizeof **list);
    if (grown == NULL) {
        return false;
    }
    *list = grown;
    grown[(*count)++] = (take){index, *before};
    return true;
}

bool ludo_check_contains(const ludo_node_id *ids, size_t count, ludo_node_id id) {
    for (size_t i = 0; i < count; i++) {
        if (ids[i] == id) {
            return true;
        }
    }
    return false;
}

origins ludo_check_unite(checker *c, origins a, origins b) {
    bool temporary = a.temporary || b.temporary;
    size_t fresh = 0;
    for (size_t i = 0; i < b.count; i++) {
        fresh += ludo_check_contains(a.ids, a.count, b.ids[i]) ? 0u : 1u;
    }
    if (fresh == 0) {
        return (origins){a.ids, a.count, temporary};
    }
    ludo_node_id *ids = ludo_arena_alloc(c->arena, (a.count + fresh) * sizeof *ids);
    if (ids == NULL) {
        c->exhausted = true;
        return a;
    }
    size_t count = a.count;
    if (count != 0) {
        memcpy(ids, a.ids, count * sizeof *ids);
    }
    for (size_t i = 0; i < b.count; i++) {
        if (!ludo_check_contains(a.ids, a.count, b.ids[i])) {
            ids[count++] = b.ids[i];
        }
    }
    return (origins){ids, count, temporary};
}

/* ch3 3.3: transitive, inferred from the declarations, never written. */
bool ludo_check_move_only(checker *c, ludo_type_id id) {
    const ludo_type *t = type_at(c, id);
    while (t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_ARRAY) {
        t = type_at(c, t->inner);
    }
    if (t->kind == LUDO_TYPE_FALLIBLE) {
        return ludo_check_move_only(c, t->inner) || ludo_check_move_only(c, t->error);
    }
    if (t->kind == LUDO_TYPE_GROUP) {
        for (size_t i = 0; i < t->param_count; i++) {
            if (ludo_check_move_only(c, type_at(c, id)->params[i])) {
                return true;
            }
        }
        return false;
    }
    if (t->kind != LUDO_TYPE_STRUCT && t->kind != LUDO_TYPE_ENUM) {
        return t->kind == LUDO_TYPE_LIST;
    }
    struct settled *known = &c->settled[t->decl];
    if (known->move_state != UNKNOWN) {
        return known->move_only; /* WORKING is a cycle, reported by ch2 14.1 */
    }
    known->move_state = WORKING;
    ludo_node_id body = at(c, t->decl)->last_child;
    bool found = false;
    for (ludo_node_id part = first(c, body); part != 0; part = next(c, part)) {
        if (kind_of(c, body) == LUDO_AST_STRUCT) {
            found = ludo_check_move_only(c, c->facts[part].type) || found;
            continue;
        }
        for (ludo_node_id it = first(c, part); it != 0; it = next(c, it)) {
            found = ludo_check_move_only(c, c->facts[it].type) || found;
        }
    }
    known->move_only = found;
    known->move_state = KNOWN;
    return found;
}

/* ch3 3.3: the error names the field that makes a struct move, and its path. */
void ludo_check_move_path(checker *c, ludo_type_id type, spelling *out) {
    size_t depth = 0;
    while (tkind(c, type) == LUDO_TYPE_STRUCT && depth++ < 16) {
        ludo_node_id field = first(c, at(c, type_at(c, type)->decl)->last_child);
        while (field != 0 && !ludo_check_move_only(c, c->facts[field].type)) {
            field = next(c, field);
        }
        if (field == 0) {
            return;
        }
        size_t count = 0;
        const char *text = text_of(c, field, &count);
        ludo_check_append(out, ".", 1);
        ludo_check_append(out, text, count);
        type = c->facts[field].type;
    }
}

/* ch3 7.1 and 3.2: one report per death, at the use. */
static void explain_death(checker *c, local *entry, ludo_node_id node);

void ludo_check_report_dead(checker *c, local *entry, ludo_node_id node) {
    explain_death(c, entry, node);
    ludo_check_also(c, entry->killer, "it died here"); /* ch7 6.3 */
}

static void explain_death(checker *c, local *entry, ludo_node_id node) {
    spelling buffer = {0};
    words killer = words_of(c, entry->killer);
    ludo_check_append(&buffer, killer.text, killer.length);
    words name = {entry->name, entry->length};
    if (name.length == 0) { /* the unnamed subject of a loop */
        name = words_of(c, c->decl);
    }
    entry->reported = true;
    if (entry->dead == DEAD_MOVED && !ludo_check_carries_view(c, entry->type)) {
        ludo_check_move_path(c, entry->type, &buffer);
        ludo_check_report_text(c, node, "bootstrap:check-moved",
                               "a container moves rather than copies, and this one was moved from",
                               spelled(&buffer), name);
    } else if (entry->dead == DEAD_MOVED) {
        ludo_check_report_text(c, node, "bootstrap:check-dead-view",
                               "this view died when its origin moved", spelled(&buffer), name);
    } else if (entry->dead == DEAD_REBOUND) {
        ludo_check_report_text(c, node, "bootstrap:check-dead-view",
                               "this view died when its origin was replaced", spelled(&buffer),
                               name);
    } else if (entry->dead == DEAD_OUT_OF_SCOPE) {
        ludo_check_report_text(c, node, "bootstrap:check-dead-view",
                               "this view outlives the block that declares its origin",
                               spelled(&buffer), name);
    } else {
        ludo_check_append(&buffer, "!", 1);
        ludo_check_report_text(
            c, node, "bootstrap:check-dead-view",
            "this view died at a mark on its origin; take it again after the mark",
            spelled(&buffer), name);
    }
}

void ludo_check_use_local(checker *c, local *entry, ludo_node_id node) {
    if (!entry->tracked) {
        return;
    }
    ludo_check_record(c, EVENT_USE, entry->def, node);
    if (entry->dead != ALIVE && !entry->reported) {
        ludo_check_report_dead(c, entry, node);
    }
}

/* Every view derived from def dies. No view is an origin (ludo_check_derive looks through
   it), so writing through a view kills nothing (ch3 7.4.2). */
void ludo_check_kill(checker *c, ludo_node_id def, ludo_node_id node, death why) {
    ludo_check_record(c, EVENT_KILL, def, node);
    if (c->event_count != 0) {
        c->events[c->event_count - 1].why = why;
    }
    for (size_t i = 0; i < c->local_count; i++) {
        local *entry = &c->locals[i];
        if (entry->dead == ALIVE && ludo_check_contains(entry->origins, entry->origin_count, def)) {
            entry->dead = why;
            entry->killer = node;
            entry->dead_at = c->event_count;
        }
    }
}

/* ch3 7.2.1: reports the first use in events [from, to) of each local that is
   dead now, died after from, and was not taken again before that use. A take
   inside a block counts only until that block ends. */
void ludo_check_replay(checker *c, size_t from, size_t to, size_t limit) {
    for (size_t i = 0; i < limit; i++) {
        local *entry = &c->locals[i];
        if (entry->dead == ALIVE || entry->reported || entry->dead_at < from) {
            continue;
        }
        size_t depth = 1;
        size_t taken = 0; /* the depth of the take in force, or 0 */
        for (size_t e = from; e < to; e++) {
            const event *it = &c->events[e];
            if (it->kind == EVENT_OPEN) {
                depth++;
            } else if (it->kind == EVENT_CLOSE) {
                depth -= depth > 1 ? 1u : 0u;
                taken = depth < taken ? 0 : taken;
            } else if (it->def == entry->def && it->kind == EVENT_TAKE) {
                taken = taken == 0 ? depth : taken;
            } else if (it->def == entry->def && it->kind == EVENT_USE && taken == 0) {
                ludo_check_report_dead(c, entry, it->node);
                break;
            }
        }
    }
}

/* ch3 7.2.1: what a mark or a move at the top of a loop's body does to a view
   the body took further down, which only the next turn shows. Walks the events
   [from, to) again for a local that is alive now, with the origins it has now:
   true when that turn leaves it dead, which is left in *entry. */
static bool dies_next_turn(checker *c, local *entry, size_t from, size_t to) {
    const size_t body = 2; /* the loop's own scope, and its block's */
    size_t depth = 1;
    size_t taken = 0;
    bool dead = false;
    for (size_t e = from; e < to; e++) {
        const event it = c->events[e];
        if (it.kind == EVENT_OPEN) {
            depth++;
        } else if (it.kind == EVENT_CLOSE) {
            depth -= depth > 1 ? 1u : 0u;
            taken = depth < taken ? 0 : taken;
        } else if (it.kind == EVENT_TAKE && it.def == entry->def) {
            if (depth <= body) {
                return false; /* every turn takes it again */
            }
            taken = taken == 0 ? depth : taken;
        } else if (it.kind == EVENT_KILL && taken == 0 && !dead &&
                   ludo_check_contains(entry->origins, entry->origin_count, it.def)) {
            dead = true;
            entry->dead = it.why;
            entry->killer = it.node;
            entry->dead_at = to;
        } else if (it.kind == EVENT_USE && it.def == entry->def && dead && taken == 0) {
            if (!entry->reported) {
                ludo_check_report_dead(c, entry, it.node);
            }
            return true;
        }
    }
    return dead && taken == 0;
}

/* The end of a turn: at a loop's end, or at a `continue`, which is on one path
   only, so what dies there is dead after the loop and not after the branch. */
static void end_turn(checker *c, bool jumps) {
    size_t end = c->event_count;
    ludo_check_replay(c, c->turn.start, end, c->turn.locals);
    for (size_t i = 0; i < c->turn.locals; i++) {
        local after = c->locals[i];
        if (after.dead != ALIVE || after.origin_count == 0) {
            continue;
        }
        bool dies = dies_next_turn(c, &after, c->turn.start, end);
        c->locals[i].reported = after.reported;
        if (dies && jumps) {
            (void)ludo_check_remember(c, &c->exits, &c->exit_count, &c->exit_capacity, i, &after);
        } else if (dies) {
            c->locals[i] = after;
        }
    }
}

scope ludo_check_enter_scope(checker *c) {
    scope entered = {c->local_count, c->take_count, c->event_count};
    ludo_check_record(c, EVENT_OPEN, 0, 0);
    return entered;
}

void ludo_check_leave_scope(checker *c, scope entered) {
    /* What the block took may not have been taken: a local dead before the
       block is dead after it, and one alive derives from either side. */
    while (c->take_count > entered.takes) {
        const take *undo = &c->takes[--c->take_count];
        if (undo->index >= entered.locals) {
            continue;
        }
        local *now = &c->locals[undo->index];
        origins both =
            ludo_check_unite(c, (origins){undo->before.origins, undo->before.origin_count, false},
                             (origins){now->origins, now->origin_count, false});
        now->origins = both.ids;
        now->origin_count = both.count;
        if (undo->before.dead != ALIVE && undo->before.dead_at <= entered.start) {
            now->dead = undo->before.dead;
            now->killer = undo->before.killer;
            now->dead_at = undo->before.dead_at;
            now->reported = undo->before.reported || now->reported;
        }
    }
    size_t end = c->local_count;
    c->local_count = entered.locals < end ? entered.locals : end;
    for (size_t i = entered.locals; i < end; i++) {
        ludo_check_kill(c, c->locals[i].def, c->locals[i].def, DEAD_OUT_OF_SCOPE); /* ch3 7.1.2 */
    }
    ludo_check_record(c, EVENT_CLOSE, 0, 0);
}

loop ludo_check_enter_loop(checker *c) {
    loop enclosing = c->turn;
    c->turn = (loop){c->event_count, c->local_count, c->exit_count};
    c->loop_depth++;
    return enclosing;
}

void ludo_check_leave_loop(checker *c, loop enclosing) {
    end_turn(c, false);
    while (c->exit_count > c->turn.exits) {
        const take *left = &c->exits[--c->exit_count];
        local *entry = &c->locals[left->index];
        if (entry->dead == ALIVE) { /* taken again, but after the `break` */
            entry->dead = left->before.dead;
            entry->killer = left->before.killer;
            entry->dead_at = c->event_count;
        }
    }
    c->turn = enclosing;
    c->loop_depth--;
}

/* A `break` or `continue`, as a statement or a rescue tail. */
void ludo_check_jump(checker *c, ludo_node_id id) {
    if (c->loop_depth == 0) {
        ludo_check_report(c, id, "bootstrap:check-no-loop", "this is not inside a loop", 0);
        return;
    }
    if (kind_of(c, id) == LUDO_AST_CONTINUE) {
        end_turn(c, true);
        return;
    }
    for (size_t i = 0; i < c->turn.locals; i++) {
        const local *entry = &c->locals[i];
        if (entry->dead != ALIVE && entry->dead_at >= c->turn.start) {
            (void)ludo_check_remember(c, &c->exits, &c->exit_count, &c->exit_capacity, i, entry);
        }
    }
}

void ludo_check_bind(checker *c, ludo_node_id def, ludo_type_id type, bool mutable_place,
                     bool parameter) {
    local *grown = grow(c, c->locals, c->local_count, &c->local_capacity, sizeof *c->locals);
    if (grown == NULL) {
        return;
    }
    c->locals = grown;
    size_t length = 0;
    const char *text = text_of(c, def, &length);
    c->locals[c->local_count++] =
        (local){.name = text,
                .length = length,
                .def = def,
                .type = type,
                .mutable_place = mutable_place,
                .parameter = parameter,
                .tracked = ludo_check_carries_view(c, type) || ludo_check_move_only(c, type)};
    c->facts[def].ref = LUDO_REF_BINDS;
    c->facts[def].type = type;
}

/* The local just bound derives from these. */
void ludo_check_derives(checker *c, origins from) {
    if (c->local_count != 0) {
        c->locals[c->local_count - 1].origins = from.ids;
        c->locals[c->local_count - 1].origin_count = from.count;
    }
}
