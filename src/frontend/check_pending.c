/* What a declaration waits for: a construct that no band reads yet, by a name that the program's
   author would use, and where it is. The first one that a declaration meets is the one it is said
   to wait for, and one that waits only because it uses another waits for what the other does. */
#include "checker.h"

/* The type says which construct it stands for, so that whatever uses a value of it, in another
   declaration too, can name the construct. */
static ludo_type_id wait_for(checker *c, ludo_waiting waiting) {
    ludo_waiting *grown =
        grow(c, c->waiting, c->waiting_count, &c->waiting_capacity, sizeof *c->waiting);
    c->pending = true;
    if (grown == NULL) {
        return simple(LUDO_TYPE_PENDING);
    }
    c->waiting = grown;
    c->waiting[c->waiting_count++] = waiting;
    return ludo_check_intern(
        c, (ludo_type){.kind = LUDO_TYPE_PENDING, .length = (uint64_t)c->waiting_count});
}

ludo_type_id ludo_check_pending(checker *c, ludo_node_id id, const char *what) {
    return wait_for(c, (ludo_waiting){.decl = c->decl, .node = id, .what = what});
}

ludo_type_id ludo_check_pending_named(checker *c, ludo_node_id id, const char *before, words name) {
    const size_t start = strlen(before);
    char *what = ludo_arena_alloc(c->arena, start + name.length + 3);
    if (what == NULL) {
        c->exhausted = true;
        return ludo_check_pending(c, id, before);
    }
    memcpy(what, before, start);
    what[start] = '`';
    memcpy(what + start + 1, name.text, name.length);
    what[start + 1 + name.length] = '`';
    what[start + 2 + name.length] = '\0';
    return ludo_check_pending(c, id, what);
}

ludo_type_id ludo_check_pending_type(checker *c, ludo_node_id id, const char *before,
                                     ludo_type_id type) {
    spelling name = {0};
    ludo_check_type_name(c, type, &name);
    return ludo_check_pending_named(c, id, before, spelled(&name));
}

/* `$.time.now`, from an expression or from a type that is written so. */
static void spell_path(const checker *c, ludo_node_id id, spelling *out) {
    if (kind_of(c, id) == LUDO_AST_NAMED_TYPE) {
        for (ludo_node_id it = first(c, id); it != 0; it = next(c, it)) {
            if (kind_of(c, it) == LUDO_AST_GENERIC_ARGS) {
                break;
            }
            ludo_check_append(out, ".", it != first(c, id) ? 1 : 0);
            spell_path(c, it, out);
        }
        return;
    }
    if (kind_of(c, id) == LUDO_AST_MEMBER) {
        spell_path(c, first(c, id), out);
        ludo_check_append(out, ".", 1);
    }
    const words name = words_of(c, id);
    ludo_check_append(out, name.text, name.length);
}

ludo_type_id ludo_check_pending_path(checker *c, ludo_node_id id, const char *before,
                                     ludo_node_id path) {
    spelling name = {0};
    spell_path(c, path, &name);
    return ludo_check_pending_named(c, id, before, spelled(&name));
}

ludo_type_id ludo_check_pending_with(checker *c, ludo_node_id id, ludo_node_id decl) {
    for (size_t i = 0; i < c->waiting_count; i++) {
        if (c->waiting[i].decl == decl) {
            ludo_waiting same = c->waiting[i];
            same.decl = c->decl;
            return wait_for(c, same);
        }
    }
    return ludo_check_pending_named(c, id, "", words_of(c, decl));
}

void ludo_check_pending_use(checker *c, ludo_node_id id, ludo_type_id type) {
    const uint64_t which = type_at(c, type)->length;
    if (c->pending) {
        return; /* for what it met first */
    }
    if (which == 0) {
        (void)ludo_check_pending_named(c, id, "", words_of(c, id));
        return;
    }
    ludo_waiting same = c->waiting[which - 1];
    same.decl = c->decl;
    (void)wait_for(c, same);
}
