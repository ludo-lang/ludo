/* `match`: each pattern against the type it is matched with, and whether the
   arms cover it. */
#include "checker.h"

typedef struct coverage {
    bool all;
    bool refutable_nested; /* a payload pattern that could fail: not decided here */
    uint64_t tags;         /* variants an earlier arm matches whole */
    uint64_t partial;      /* variants only a refutable payload pattern has met */
    bool unknown;          /* a bare name was refused: what it meant to cover is not known */
} coverage;

static void variant_payload(checker *c, ludo_type_id scrutinee, ludo_node_id variant,
                            ludo_type_id *payload, size_t *count) {
    *count = 0;
    if (tkind(c, scrutinee) == LUDO_TYPE_OPTIONAL) {
        payload[(*count)++] = type_at(c, scrutinee)->inner;
        return;
    }
    for (ludo_node_id it = first(c, variant); it != 0 && *count < 16; it = next(c, it)) {
        payload[(*count)++] = c->facts[it].type;
    }
}

static size_t variant_count(const checker *c, ludo_type_id scrutinee) {
    if (tkind(c, scrutinee) == LUDO_TYPE_OPTIONAL) {
        return 2;
    }
    return child_count(c, child_of_kind(c, type_at(c, scrutinee)->decl, LUDO_AST_ENUM));
}

/* The variant a pattern names in the scrutinee's type: none and some for ?T
   (ch2 9.2), otherwise the enum's own. */
static ludo_node_id pattern_variant(const checker *c, ludo_type_id scrutinee, ludo_node_id name,
                                    uint32_t *index, bool *found) {
    *found = false;
    if (tkind(c, scrutinee) == LUDO_TYPE_OPTIONAL) {
        if (named(c, name, "none") || named(c, name, "some")) {
            *found = true;
            *index = named(c, name, "none") ? 0u : 1u;
        }
        return 0;
    }
    ludo_node_id variant = ludo_check_find_variant(c, type_at(c, scrutinee)->decl, name, index);
    *found = variant != 0;
    return variant;
}

static bool sum_type(const checker *c, ludo_type_id type) {
    return tkind(c, type) == LUDO_TYPE_ENUM || tkind(c, type) == LUDO_TYPE_OPTIONAL;
}

/* Where a pattern stands, which decides what a bare name in it is (ch2 4.6). */
typedef enum pattern_place { WHOLE_ARM, INSIDE_PATTERN } pattern_place;

static void names_variant(checker *c, ludo_node_id id, ludo_node_id variant, uint32_t index) {
    c->facts[id].ref = LUDO_REF_VARIANT;
    c->facts[id].target = variant;
    c->facts[id].index = index;
}

/* A bare name is a variant as a whole arm and a binding inside a pattern
   (ch2 4.6, 4.6.2). One that is refused still binds, so its uses are not
   reported again. */
static bool check_bare_pattern(checker *c, ludo_node_id id, ludo_type_id type,
                               pattern_place place) {
    uint32_t index = 0;
    bool found = false;
    ludo_node_id variant = sum_type(c, type) ? pattern_variant(c, type, id, &index, &found) : 0;
    if (!found && place == INSIDE_PATTERN) {
        ludo_check_bind(c, id, type, false, false);
        return false;
    }
    bool optional = tkind(c, type) == LUDO_TYPE_OPTIONAL;
    if (found && (optional ? index == 1 : first(c, variant) != 0)) {
        ludo_check_report(c, id, "bootstrap:check-arity", "this variant carries a payload", id);
    } else if (found && place == WHOLE_ARM) {
        names_variant(c, id, variant, index);
        return true;
    } else if (found && optional) {
        ludo_check_report(
            c, id, "bootstrap:check-pattern-spelling",
            "`none` is not matched inside a pattern: bind the value, and match it on its own", id);
    } else if (found) {
        ludo_check_report(c, id, "bootstrap:check-pattern-spelling",
                          "inside a pattern a bare name binds: qualify the variant with its type",
                          id);
    } else if (sum_type(c, type)) {
        ludo_check_report(c, id, "bootstrap:check-unknown-variant",
                          "the type declares no such variant, and a catch-all arm is `_`", id);
    } else if (!soft(c, type)) {
        ludo_check_report(
            c, id, "bootstrap:check-pattern-spelling",
            "a bare name as an arm is a variant, and this type has none: a catch-all arm is `_`",
            id);
    }
    ludo_check_bind(c, id, simple(LUDO_TYPE_INVALID), false, false);
    return true;
}

/* `Shape.point`: a variant without a payload, inside a pattern (ch2 4.6.3). */
static bool check_qualified_pattern(checker *c, ludo_node_id id, ludo_type_id type,
                                    pattern_place place) {
    ludo_node_id written = first(c, id);
    ludo_type_id owner = ludo_check_resolve_type(c, written);
    if (soft(c, owner) || soft(c, type)) {
        return true;
    }
    if (owner != type || tkind(c, type) != LUDO_TYPE_ENUM) {
        ludo_check_report(c, id, "bootstrap:check-mismatch", "this names a variant of another type",
                          id);
        return true;
    }
    uint32_t index = 0;
    ludo_node_id variant = ludo_check_find_variant(c, type_at(c, type)->decl, id, &index);
    if (variant == 0) {
        ludo_check_report(c, id, "bootstrap:check-unknown-variant",
                          "the type declares no such variant", id);
        return true;
    }
    names_variant(c, id, variant, index);
    if (next(c, written) != 0) {
        ludo_check_report(c, id, "bootstrap:check-pattern-spelling",
                          "a variant with a payload is written without its type", id);
    } else if (first(c, variant) != 0) {
        ludo_check_report(c, id, "bootstrap:check-arity", "this variant carries a payload", id);
    } else if (place == WHOLE_ARM) {
        ludo_check_report(c, id, "bootstrap:check-pattern-spelling",
                          "a whole arm names its variant without the type", id);
    }
    return true;
}

/* Binds what a pattern binds and returns whether it can fail. */
static bool check_pattern(checker *c, ludo_node_id id, ludo_type_id type, pattern_place place) {
    c->facts[id].type = type;
    ludo_ast_kind kind = kind_of(c, id);
    if (kind == LUDO_AST_PATTERN_DISCARD) {
        return false;
    }
    if (kind == LUDO_AST_PATTERN_IDENT) {
        return check_bare_pattern(c, id, type, place);
    }
    if (kind == LUDO_AST_PATTERN_QUALIFIED) {
        return check_qualified_pattern(c, id, type, place);
    }
    if (kind != LUDO_AST_PATTERN_VARIANT) {
        if (kind != LUDO_AST_ERROR) {
            (void)ludo_check_pending(
                c, id,
                kind == LUDO_AST_PATTERN_STRUCT
                    ? "a pattern in braces"
                    : "a literal in a pattern"); /* literal and struct patterns: not in the program
                                                  */
        }
        return true;
    }
    uint32_t index = 0;
    bool found = false;
    if (!sum_type(c, type)) {
        if (!soft(c, type)) {
            ludo_check_report(c, id, "bootstrap:check-mismatch",
                              "a variant pattern on a non-sum type", id);
        }
        return true;
    }
    ludo_node_id variant = pattern_variant(c, type, id, &index, &found);
    if (!found) {
        ludo_check_report(c, id, "bootstrap:check-unknown-variant",
                          "the type declares no such variant", id);
        return true;
    }
    names_variant(c, id, variant, index);
    ludo_type_id payload[16];
    size_t count = 0;
    variant_payload(c, type, variant, payload, &count);
    if (tkind(c, type) == LUDO_TYPE_OPTIONAL && index == 0) {
        count = 0;
    }
    if (child_count(c, id) != count) {
        ludo_check_report(c, id, "bootstrap:check-arity", "the pattern does not match the payload",
                          id);
        return true;
    }
    size_t i = 0;
    bool refutable = false;
    for (ludo_node_id it = first(c, id); it != 0; it = next(c, it), i++) {
        refutable = check_pattern(c, it, payload[i], INSIDE_PATTERN) || refutable;
    }
    c->nested[id] = refutable;
    return true;
}

static void name_uncovered(checker *c, ludo_node_id match, ludo_type_id type, uint64_t tags) {
    if (tkind(c, type) == LUDO_TYPE_OPTIONAL) {
        static const char *const variants[] = {"none", "some"};
        for (size_t i = 0; i < 2; i++) {
            if ((tags & ((uint64_t)1 << i)) == 0) {
                ludo_check_report_text(c, match, "bootstrap:check-non-exhaustive",
                                       "the match does not cover a variant",
                                       (words){variants[i], 4}, (words){variants[i], 4});
            }
        }
        return;
    }
    uint32_t index = 0;
    ludo_node_id body = child_of_kind(c, type_at(c, type)->decl, LUDO_AST_ENUM);
    for (ludo_node_id it = first(c, body); it != 0; it = next(c, it), index++) {
        if (index < 64 && (tags & ((uint64_t)1 << index)) == 0) {
            /* ch2 4.3: the error names the uncovered variants, one each. */
            ludo_check_report(c, match, "bootstrap:check-non-exhaustive",
                              "the match does not cover this variant", it);
        }
    }
}

/* ch2 4.5.1: an arm the earlier arms already cover is a compile error. Decided
   at the depth exhaustiveness is: a variant met only by a refutable payload
   pattern leaves the question to the band that decides nested patterns. */
static void check_reachable(checker *c, const coverage *covered, ludo_node_id pattern,
                            bool refutable, uint64_t full) {
    if (covered->all) {
        ludo_check_report(c, pattern, "bootstrap:check-unreachable-arm",
                          "an earlier `_` arm matches every value", pattern);
        return;
    }
    if (!refutable) {
        if ((covered->tags & full) == full) {
            ludo_check_report(c, pattern, "bootstrap:check-unreachable-arm",
                              "the earlier arms cover every variant, so this arm never runs",
                              pattern);
        } else if (((covered->tags | covered->partial) & full) == full) {
            (void)ludo_check_pending(
                c, pattern,
                "a last arm after patterns inside patterns"); /* whether the partial arms cover the
                                                                 rest is nested */
        }
        return;
    }
    if (c->facts[pattern].ref != LUDO_REF_VARIANT || c->facts[pattern].index >= 64) {
        return;
    }
    uint64_t tag = (uint64_t)1 << c->facts[pattern].index;
    if ((covered->tags & tag) != 0) {
        ludo_check_report(c, pattern, "bootstrap:check-unreachable-arm",
                          "an earlier arm already matches every value of this variant", pattern);
    } else if ((covered->partial & tag) != 0) {
        (void)ludo_check_pending(
            c, pattern,
            "two arms for one variant"); /* two payload patterns on one variant: nested */
    }
}

void ludo_check_match(checker *c, ludo_node_id id) {
    ludo_node_id scrutinee = first(c, id);
    ludo_type_id type = ludo_check_expr(c, scrutinee, 0);
    bool decided = sum_type(c, type);
    ludo_type_id unread = tkind(c, type) == LUDO_TYPE_PENDING ? type : simple(LUDO_TYPE_PENDING);
    if (!decided && !soft(c, type)) {
        unread =
            ludo_check_pending_type(c, id, "a `match` on a value of type ",
                                    type); /* matching on integers or structs: not in the program */
    }
    origins matched = ludo_check_carries_view(c, type) ? ludo_check_derive(c, scrutinee)
                      : ludo_check_move_only(c, type)
                          ? ludo_check_arenas(c, ludo_check_derive(c, scrutinee))
                          : (origins){0};
    size_t count = decided ? variant_count(c, type) : 0;
    uint64_t full = count >= 64 ? UINT64_MAX : (((uint64_t)1 << count) - 1);
    coverage covered = {0};
    for (ludo_node_id arm = next(c, scrutinee); arm != 0; arm = next(c, arm)) {
        ludo_node_id pattern = first(c, arm);
        scope outer = ludo_check_enter_scope(c);
        /* A facade's enum has variants, which this band does not read. */
        bool bare = kind_of(c, pattern) == LUDO_AST_PATTERN_IDENT;
        bool known = decided || (bare && tkind(c, type) != LUDO_TYPE_FACADE);
        bool refutable = check_pattern(c, pattern, known ? type : unread, WHOLE_ARM);
        for (size_t i = outer.locals; i < c->local_count; i++) {
            bool moves = ludo_check_move_only(c, c->locals[i].type);
            if (moves || ludo_check_carries_view(c, c->locals[i].type)) {
                c->locals[i].origins = matched.ids;
                c->locals[i].origin_count = matched.count;
            }
            if (moves) {
                ludo_check_consume(c, scrutinee, 0, false); /* ch3 3.1.1: the payload moves out */
            }
        }
        if (decided && kind_of(c, pattern) != LUDO_AST_ERROR) {
            check_reachable(c, &covered, pattern, refutable, full);
        }
        if (!refutable) {
            covered.all = true;
        } else if (c->facts[pattern].ref == LUDO_REF_BINDS) {
            covered.unknown = true;
        } else if (c->facts[pattern].ref == LUDO_REF_VARIANT) {
            if (kind_of(c, pattern) == LUDO_AST_PATTERN_VARIANT && c->nested[pattern]) {
                covered.refutable_nested = true;
                if (c->facts[pattern].index < 64) {
                    covered.partial |= (uint64_t)1 << c->facts[pattern].index;
                }
            } else if (c->facts[pattern].index < 64) {
                covered.tags |= (uint64_t)1 << c->facts[pattern].index;
            }
        }
        ludo_check_block(c, next(c, pattern));
        ludo_check_leave_scope(c, outer);
    }
    if (!decided || covered.all || covered.unknown) {
        return;
    }
    if ((covered.tags & full) != full) {
        if (covered.refutable_nested) {
            (void)ludo_check_pending(
                c, id,
                "a `match` without `_` after patterns inside patterns"); /* nested exhaustiveness is
                                                                            not decided in this band
                                                                          */
            return;
        }
        name_uncovered(c, id, type, covered.tags);
    }
}
