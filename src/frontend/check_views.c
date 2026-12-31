/* What a checked expression moves, what it lends, and what its view derives
   from (ch3 3.1, 7.3, 7.4). It turns an expression into the events that
   check_moves.c keeps, and judges a call's arguments against each other. */
#include "checker.h"

/* ch3 12.2: a loop is iterating this container. */
void ludo_check_lent(checker *c, ludo_node_id at_node, const local *entry) {
    if (entry != NULL && ludo_check_contains(c->lent, c->lent_count, entry->def)) {
        ludo_check_report(c, at_node, "bootstrap:check-structural-iteration",
                          "a loop is iterating this container, so its structure cannot change here",
                          entry->def);
    }
}

/* What a rescue yields when the operand fails; not a value when it leaves. */
static bool yields(const checker *c, ludo_node_id tail) {
    ludo_ast_kind kind = kind_of(c, tail);
    return kind != LUDO_AST_RETURN && kind != LUDO_AST_BREAK && kind != LUDO_AST_CONTINUE &&
           kind != LUDO_AST_HANDLER;
}

/* `some(x)`: x, wrapped (ch2 9.2, 9.11). */
static bool is_some(const checker *c, ludo_node_id id) {
    ludo_node_id callee = first(c, id);
    return kind_of(c, id) == LUDO_AST_CALL && c->facts[callee].ref == LUDO_REF_VARIANT &&
           kind_of(c, callee) == LUDO_AST_IDENT;
}

/* The local at the root of a value read out of a place, moved. */
static void move_out(checker *c, ludo_node_id at_node, ludo_node_id root, bool through_view,
                     bool leaves) {
    local *entry = ludo_check_lookup_local(c, root);
    if (entry == NULL) {
        return;
    }
    if (entry->persistent && !through_view) {
        ludo_check_report(c, at_node, "bootstrap:check-move-out",
                          "a container cannot move out of a `persist`, which every frame reads",
                          entry->def);
        return;
    }
    /* ch3 3.1.1: a call that returns a view reads its first argument where it is. */
    bool lender = entry->def == c->receiver && ludo_check_carries_view(c, c->result);
    if (through_view || entry->constant || lender || (entry->parameter && entry->mutable_place)) {
        ludo_check_report(c, at_node, "bootstrap:check-move-out",
                          "a container cannot move out of a place this function only borrows",
                          entry->def);
        return;
    }
    if (!leaves) {
        ludo_check_lent(c, at_node, entry);
    }
    ludo_check_record(c, EVENT_MOVE, entry->def, root);
    if (entry->dead == ALIVE) {
        entry->dead = DEAD_MOVED;
        entry->killer = root;
        entry->dead_at = c->event_count;
        ludo_check_kill(c, entry->def, root, DEAD_MOVED);
    }
}

/* Every place a value may be read out of: through the suffixes, and through
   each form that hands its operand on (`some`, `or`, `rescue`). */
static void move_places(checker *c, ludo_node_id at_node, ludo_node_id id, bool through_view,
                        bool leaves) {
    for (;;) {
        ludo_ast_kind kind = kind_of(c, id);
        through_view = through_view || ludo_check_carries_view(c, c->facts[id].type);
        if (kind == LUDO_AST_IDENT) {
            move_out(c, at_node, id, through_view, leaves);
            return;
        }
        ludo_node_id operand = first(c, id);
        if (kind == LUDO_AST_RESCUE ||
            (kind == LUDO_AST_BINARY && token_kind(c, id) == LUDO_TOK_KW_OR)) {
            ludo_node_id other = next(c, operand);
            if (kind == LUDO_AST_BINARY || yields(c, other)) {
                move_places(c, at_node == id ? other : at_node, other, through_view, leaves);
            }
            at_node = at_node == id ? operand : at_node;
            id = operand;
        } else if (is_some(c, id)) {
            at_node = at_node == id ? next(c, operand) : at_node;
            id = next(c, operand);
        } else if (kind == LUDO_AST_MARK || kind == LUDO_AST_MEMBER || kind == LUDO_AST_BRACKET ||
                   kind == LUDO_AST_OPTIONAL_MEMBER || kind == LUDO_AST_GROUP) {
            id = operand;
        } else {
            return;
        }
    }
}

/* ch3 3.1.1: a container-holding value read out of a place moves, and the
   place's root goes with it. leaves: the value leaves the function here, so a
   loop that iterates the container does not go on. */
void ludo_check_consume(checker *c, ludo_node_id id, ludo_type_id want, bool leaves) {
    if (ludo_check_move_only(c, c->facts[id].type) &&
        !(want != 0 && ludo_check_carries_view(c, want))) {
        move_places(c, id, id, false, leaves);
    }
}

/* The arguments of a checked call. */
static arguments call_arguments(const checker *c, ludo_node_id call) {
    ludo_node_id callee = first(c, call);
    bool ufcs = c->facts[call].ref == LUDO_REF_UFCS;
    return (arguments){.receiver = ufcs ? first(c, callee) : 0, .rest = next(c, callee)};
}

/* ch6 4.9.13.2, 8.6.1, 8.24: the view it returns is no binding's, and only to look at. */
static bool is_lent_by_host(const checker *c, ludo_node_id call) {
    const ludo_node_id callee = first(c, call);
    const facade_call_row *row =
        c->facts[callee].ref == LUDO_REF_FACADE ? ludo_facade_row(c->facts[callee].index) : NULL;
    return row != NULL && !row->marked;
}

/* ch3 7.4.1-7.4.3: what a checked expression's view derives from. */
origins ludo_check_derive(checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    ludo_node_id child = first(c, id);
    if (tkind(c, c->facts[id].type) == LUDO_TYPE_STRING) {
        return (origins){0}; /* the blob, whatever holds it (ch2 17.1, ch3 6.7) */
    }
    if (kind == LUDO_AST_IDENT) {
        const local *entry = ludo_check_lookup_local(c, id);
        if (entry == NULL) {
            return (origins){0}; /* a constant: the blob (ch3 6.7) */
        }
        if (ludo_check_carries_view(c, entry->type) && !entry->parameter) {
            return (origins){entry->origins, entry->origin_count, false};
        }
        /* A view parameter stands for the container its caller named. */
        return ludo_check_unite(c, (origins){entry->origins, entry->origin_count, false},
                                (origins){&entry->def, 1, false});
    }
    if (kind == LUDO_AST_GROUP || kind == LUDO_AST_MARK || kind == LUDO_AST_BRACKET ||
        kind == LUDO_AST_OPTIONAL_MEMBER ||
        (kind == LUDO_AST_MEMBER && c->facts[id].ref != LUDO_REF_VARIANT)) {
        return ludo_check_derive(c, child);
    }
    if (kind == LUDO_AST_BINARY || kind == LUDO_AST_RESCUE) {
        origins left = ludo_check_derive(c, child);
        return ludo_check_unite(c, left, ludo_check_derive(c, next(c, child)));
    }
    if (kind == LUDO_AST_AGGREGATE && ludo_check_carries_view(c, c->facts[id].type)) {
        /* ch3 6.3.2: a text descriptor is as its text is. */
        for (ludo_node_id it = child; it != 0; it = next(c, it)) {
            if (kind_of(c, it) == LUDO_AST_NAMED_ITEM &&
                ludo_check_carries_view(c, c->facts[it].type)) {
                return ludo_check_derive(c, first(c, it));
            }
        }
        return (origins){0};
    }
    if (kind == LUDO_AST_AGGREGATE) {
        return (origins){.temporary = true};
    }
    if (kind != LUDO_AST_CALL) {
        return (origins){0};
    }
    if (is_some(c, id)) {
        return ludo_check_derive(c, next(c, child));
    }
    arguments args = call_arguments(c, id);
    ludo_node_id receiver = first_argument(args);
    if (c->facts[child].ref == LUDO_REF_LIST_FROM ||
        (ludo_check_move_only(c, c->facts[id].type) &&
         is_facade(c, c->facts[receiver].type, LUDO_FACADE_SCRATCH))) {
        return ludo_check_derive(c, receiver); /* ch3 7.5, 9.7.1 */
    }
    if (!ludo_check_carries_view(c, c->facts[id].type)) {
        return (origins){.temporary = !soft(c, c->facts[id].type)};
    }
    if (is_lent_by_host(c, id)) {
        return (origins){0};
    }
    /* ch3 6.5: a returned view derives from the receiver, the first argument.
       A generic may return a view it knows only as a T, so any argument may
       be where it came from. */
    origins from = {0};
    for (ludo_node_id it = receiver; it != 0; it = next_argument(c, args, it)) {
        from = ludo_check_unite(c, from, ludo_check_derive(c, it));
        if (c->facts[id].instance == 0) {
            break;
        }
    }
    return from;
}

/* ch3 7.5, 9.7.1: the arenas a container allocates from, of what it derives
   from. Only an arena is an origin a container keeps. */
origins ludo_check_arenas(checker *c, origins from) {
    origins kept = {0};
    for (size_t i = 0; i < from.count; i++) {
        for (size_t k = 0; k < c->local_count; k++) {
            if (c->locals[k].def == from.ids[i] &&
                is_facade(c, c->locals[k].type, LUDO_FACADE_SCRATCH)) {
                kept = ludo_check_unite(c, kept, (origins){from.ids + i, 1, false});
            }
        }
    }
    return kept;
}

/* ch3 9.7.1: the value moves to where the frame's end cannot follow it. */
void ludo_check_scratch_escape(checker *c, ludo_node_id value, ludo_type_id want) {
    if (ludo_check_move_only(c, c->facts[value].type) && !ludo_check_carries_view(c, want) &&
        ludo_check_arenas(c, ludo_check_derive(c, value)).count != 0) {
        while (is_some(c, value)) {
            value = next(c, first(c, value));
        }
        ludo_check_report(
            c, value, "bootstrap:check-scratch-escape",
            "a container allocated from `Scratch` ends with the call, so nothing else keeps it",
            value);
    }
}

/* What an item or a view was read out of, one step nearer the root, or 0. */
static ludo_node_id read_from(const checker *c, ludo_node_id id) {
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_CALL) {
        return is_lent_by_host(c, id) ? 0 : first_argument(call_arguments(c, id));
    }
    return kind == LUDO_AST_MEMBER || kind == LUDO_AST_BRACKET || kind == LUDO_AST_GROUP
               ? first(c, id)
               : 0;
}

/* ch2 17.2.2: these are a string's bytes, which nothing writes. */
bool ludo_check_reads_string(const checker *c, ludo_node_id id) {
    while (id != 0 && tkind(c, c->facts[id].type) != LUDO_TYPE_STRING) {
        id = read_from(c, id);
    }
    return id != 0;
}

/* ch3 6.8: a view is writable when the operand it derives from is marked. */
bool ludo_check_writable(const checker *c, ludo_node_id id) {
    if (ludo_check_reads_string(c, id)) {
        return false;
    }
    while (id != 0 && kind_of(c, id) != LUDO_AST_MARK) {
        id = read_from(c, id);
    }
    return id != 0;
}

/* The value is a string's bytes, written to or lent to be written: reported, and no mark helps. */
bool ludo_check_report_string_written(checker *c, ludo_node_id value) {
    if (!ludo_check_reads_string(c, value)) {
        return false;
    }
    bool marked = false;
    ludo_node_id root = ludo_check_place_root(c, value, &marked);
    ludo_check_report(
        c, value, "bootstrap:check-immutable",
        "the bytes of a `string` are only read: copy them into a buffer to change them",
        root != 0 ? root : value);
    return true;
}

/* One argument against its parameter. view_source: the call returns a view
   derived from this argument, which is therefore read and not moved. */
void ludo_check_pass_argument(checker *c, ludo_node_id arg, ludo_type_id want, bool marked_param,
                              bool view_source) {
    if (marked_param) {
        /* ch1 7.10: a ! parameter is passed a marked place. */
        bool marked = false;
        ludo_node_id root = ludo_check_place_root(c, arg, &marked);
        /* A whole string is a place for another literal. */
        bool bytes = tkind(c, want) != LUDO_TYPE_STRING && ludo_check_reads_string(c, arg);
        bool given =
            tkind(c, want) == LUDO_TYPE_VIEW ? ludo_check_writable(c, arg) : root != 0 && marked;
        if (ludo_check_report_channel_written(c, arg)) {
            return;
        }
        if (bytes) {
            (void)ludo_check_report_string_written(c, arg);
        } else if (!given) {
            ludo_check_report(c, arg, "bootstrap:check-unmarked-mutation",
                              "a ! parameter takes a marked place: write the mark after the root",
                              arg);
        }
        if (ludo_check_move_only(c, want)) {
            const local *entry = root != 0 ? ludo_check_lookup_local(c, root) : NULL;
            ludo_check_lent(c, arg, entry);
            if (entry != NULL) {
                ludo_check_record(c, EVENT_LEND, entry->def, root); /* ch3 7.3.1 */
            }
        }
    } else if (!view_source) {
        ludo_check_scratch_escape(c, arg, want);
        ludo_check_consume(c, arg, want, false);
    }
}

bool ludo_check_marked_parameter(const checker *c, ludo_node_id param) {
    return kind_of(c, first(c, param)) == LUDO_AST_MUTABLE_TYPE;
}

/* ch3 7.3.1: value reads or writes a place under one of from, and events
   [begin, end) hand a container there on whole. True once reported. lends,
   moves: which ways of handing it on count. */
bool ludo_check_handed(checker *c, ludo_node_id value, origins from, size_t begin, size_t end,
                       bool lends, bool moves) {
    for (size_t e = begin; e < end; e++) {
        const event it = c->events[e];
        if (((it.kind == EVENT_MOVE && moves) || (it.kind == EVENT_LEND && lends)) &&
            ludo_check_contains(from.ids, from.count, it.def)) {
            ludo_check_report(
                c, value, "bootstrap:check-dead-view",
                "the same expression hands this container on whole, so nothing else in it reads "
                "or writes the container",
                it.node);
            ludo_check_also(c, it.node, "it is handed on here");
            return true;
        }
    }
    return false;
}

/* The view a checked expression made, read after what the expression around it
   evaluated since the event count `since`. */
void ludo_check_view_kept(checker *c, ludo_node_id value, size_t since) {
    if (ludo_check_carries_view(c, c->facts[value].type)) {
        (void)ludo_check_handed(c, value, ludo_check_derive(c, value), since, c->event_count, true,
                                true);
    }
}

/* What the argument at it was passed as. */
handover ludo_check_pass_to(checker *c, ludo_node_id it, ludo_type_id want, bool marked,
                            bool view_source, size_t start) {
    handover made = {.start = start,
                     .handed = c->event_count,
                     .view = ludo_check_carries_view(c, want) ||
                             ludo_check_carries_view(c, c->facts[it].type) ||
                             (view_source && ludo_check_move_only(c, want)),
                     .marked = marked,
                     .whole = marked && ludo_check_move_only(c, want)};
    ludo_check_pass_argument(c, it, want, marked, view_source);
    return made;
}

/* The callee runs after every argument, whichever is written first. So a bound
   view beside a mark on its origin is dead (ch3 7.3), and so is an unbound one,
   or a place lent, beside its container handed on whole (ch3 7.3.1). list ends
   with one more entry, for the end of the last argument. */
void ludo_check_views_at_call(checker *c, arguments args, const handover *list) {
    size_t count = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it)) {
        count++;
    }
    size_t i = 0;
    for (ludo_node_id it = first_argument(args); it != 0; it = next_argument(c, args, it), i++) {
        if (!list[i].view && !list[i].marked) {
            continue;
        }
        size_t before = c->diagnostic_count;
        if (list[i].view) {
            ludo_check_replay(c, list[i].start, list[i + 1].start, c->local_count);
        }
        bool marked = false;
        ludo_node_id root = list[i].view ? 0 : ludo_check_place_root(c, it, &marked);
        const local *entry = root != 0 ? ludo_check_lookup_local(c, root) : NULL;
        origins from = list[i].view    ? ludo_check_derive(c, it)
                       : entry != NULL ? (origins){&entry->def, 1, false}
                                       : (origins){0};
        for (size_t j = 0; j < count && c->diagnostic_count == before; j++) {
            /* An argument after a move reads what moved, which is reported. */
            if (j != i &&
                !ludo_check_handed(c, it, from, list[j].handed, list[j + 1].start, true, j > i) &&
                j > i) {
                (void)ludo_check_handed(c, it, from, list[j].start, list[j].handed, !list[i].whole,
                                        true);
            }
        }
        if (c->diagnostic_count != before) {
            return;
        }
    }
}
