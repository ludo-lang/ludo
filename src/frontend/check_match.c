/* `match`: each pattern against the type it is matched with, and whether the
   arms cover it. */
#include "checker.h"

/* What the arms so far match of one variant. */
typedef enum variant_cover {
    COVER_NONE,
    COVER_PARTIAL, /* only a refutable payload pattern has met it */
    COVER_WHOLE
} variant_cover;

typedef struct coverage {
    bool all;
    bool refutable_nested; /* a payload pattern that could fail: not decided here */
    bool unknown;          /* a bare name was refused: what it meant to cover is not known */
    variant_cover *variants;
    size_t count;
} coverage;

/* The variants of an enum under `$.` (ch6), or NULL for any other type. The prelude's
   OutOfMemory is not one: its value has no name (ch3 9.6.3). */
static const char *const *facade_variants(const checker *c, ludo_type_id type) {
    if (tkind(c, type) != LUDO_TYPE_FACADE) {
        return NULL;
    }
    const ludo_facade_type_row *row = &ludo_facade_types[type_at(c, type)->facade];
    return row->module != NULL ? row->variants : NULL;
}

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
    const char *const *variants = facade_variants(c, scrutinee);
    if (variants != NULL) {
        size_t count = 0;
        while (variants[count] != NULL) {
            count++;
        }
        return count;
    }
    return child_count(c, child_of_kind(c, type_at(c, scrutinee)->decl, LUDO_AST_ENUM));
}

/* The variant a pattern names in the scrutinee's type: none and some for ?T
   (ch2 9.2), otherwise the enum's own. Only one that a program declares has a node. */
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
    const char *const *variants = facade_variants(c, scrutinee);
    if (variants != NULL) {
        for (uint32_t i = 0; variants[i] != NULL && !*found; i++) {
            *found = named(c, name, variants[i]);
            *index = i;
        }
        return 0;
    }
    ludo_node_id variant = ludo_check_find_variant(c, type_at(c, scrutinee)->decl, name, index);
    *found = variant != 0;
    return variant;
}

/* A type whose variants have names of their own, which `Shape.point` qualifies. */
static bool enum_type(const checker *c, ludo_type_id type) {
    return tkind(c, type) == LUDO_TYPE_ENUM || facade_variants(c, type) != NULL;
}

static bool sum_type(const checker *c, ludo_type_id type) {
    return enum_type(c, type) || tkind(c, type) == LUDO_TYPE_OPTIONAL;
}

/* Where a pattern stands, which decides what a bare name in it is (ch2 4.6). */
typedef enum pattern_place { WHOLE_ARM, INSIDE_PATTERN } pattern_place;

static void names_variant(checker *c, ludo_node_id id, ludo_node_id variant, uint32_t index) {
    bool facade = facade_variants(c, c->facts[id].type) != NULL;
    c->facts[id].ref = facade ? LUDO_REF_FACADE_VARIANT : LUDO_REF_VARIANT;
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
    if (owner != type || !enum_type(c, type)) {
        ludo_check_report(c, id, "bootstrap:check-mismatch", "this names a variant of another type",
                          id);
        return true;
    }
    uint32_t index = 0;
    bool found = false;
    ludo_node_id variant = pattern_variant(c, type, id, &index, &found);
    if (!found) {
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

/* ch2 4.3: the error names the uncovered variants, one each. */
static void name_uncovered(checker *c, ludo_node_id match, ludo_type_id type,
                           const coverage *covered) {
    static const char *const optional[] = {"none", "some", NULL};
    const char *const *names =
        tkind(c, type) == LUDO_TYPE_OPTIONAL ? optional : facade_variants(c, type);
    ludo_node_id it =
        names == NULL ? first(c, child_of_kind(c, type_at(c, type)->decl, LUDO_AST_ENUM)) : 0;
    for (size_t i = 0; i < covered->count; i++, it = next(c, it)) {
        if (covered->variants[i] == COVER_WHOLE) {
            continue;
        }
        if (names == NULL) {
            ludo_check_report(c, match, "bootstrap:check-non-exhaustive",
                              "the match does not cover this variant", it);
        } else {
            const words name = {names[i], strlen(names[i])};
            ludo_check_report_text(c, match, "bootstrap:check-non-exhaustive",
                                   "the match does not cover this variant", name, name);
        }
    }
}

/* Whether the arms have met every variant, each at least this much. */
static bool every_variant(const coverage *covered, variant_cover least) {
    size_t i = 0;
    while (i < covered->count && covered->variants[i] >= least) {
        i++;
    }
    return i == covered->count;
}

/* What the arms before have met of the variant a pattern names, or NULL where it names none. */
static variant_cover *cover_of(const checker *c, const coverage *covered, ludo_node_id pattern) {
    const ludo_node_fact *fact = &c->facts[pattern];
    bool names = fact->ref == LUDO_REF_VARIANT || fact->ref == LUDO_REF_FACADE_VARIANT;
    return names && fact->index < covered->count ? &covered->variants[fact->index] : NULL;
}

/* ch2 4.5.1: an arm the earlier arms already cover is a compile error. Decided
   at the depth exhaustiveness is: a variant met only by a refutable payload
   pattern leaves the question to the band that decides nested patterns. */
static void check_reachable(checker *c, const coverage *covered, ludo_node_id pattern,
                            bool refutable) {
    if (covered->all) {
        ludo_check_report(c, pattern, "bootstrap:check-unreachable-arm",
                          "an earlier `_` arm matches every value", pattern);
        return;
    }
    if (!refutable) {
        if (every_variant(covered, COVER_WHOLE)) {
            ludo_check_report(c, pattern, "bootstrap:check-unreachable-arm",
                              "the earlier arms cover every variant, so this arm never runs",
                              pattern);
        } else if (every_variant(covered, COVER_PARTIAL)) {
            (void)ludo_check_pending(
                c, pattern,
                "a last arm after patterns inside patterns"); /* whether the partial arms cover the
                                                                 rest is nested */
        }
        return;
    }
    const variant_cover *met = cover_of(c, covered, pattern);
    if (met == NULL) {
        return;
    }
    if (*met == COVER_WHOLE) {
        ludo_check_report(c, pattern, "bootstrap:check-unreachable-arm",
                          "an earlier arm already matches every value of this variant", pattern);
    } else if (*met == COVER_PARTIAL) {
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
    coverage covered = {.count = decided ? variant_count(c, type) : 0};
    covered.variants = ludo_arena_alloc(c->arena, (covered.count + 1) * sizeof *covered.variants);
    if (covered.variants == NULL) {
        c->exhausted = true;
        return;
    }
    for (size_t i = 0; i < covered.count; i++) {
        covered.variants[i] = COVER_NONE;
    }
    for (ludo_node_id arm = next(c, scrutinee); arm != 0; arm = next(c, arm)) {
        ludo_node_id pattern = first(c, arm);
        scope outer = ludo_check_enter_scope(c);
        /* OutOfMemory has a variant, which has no name to match. */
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
            check_reachable(c, &covered, pattern, refutable);
        }
        variant_cover *met = cover_of(c, &covered, pattern);
        if (!refutable) {
            covered.all = true;
        } else if (c->facts[pattern].ref == LUDO_REF_BINDS) {
            covered.unknown = true;
        } else if (met != NULL) {
            if (kind_of(c, pattern) == LUDO_AST_PATTERN_VARIANT && c->nested[pattern]) {
                covered.refutable_nested = true;
                *met = *met == COVER_WHOLE ? COVER_WHOLE : COVER_PARTIAL;
            } else {
                *met = COVER_WHOLE;
            }
        }
        ludo_check_block(c, next(c, pattern));
        ludo_check_leave_scope(c, outer);
    }
    if (!decided || covered.all || covered.unknown) {
        return;
    }
    if (!every_variant(&covered, COVER_WHOLE)) {
        if (covered.refutable_nested) {
            (void)ludo_check_pending(
                c, id,
                "a `match` without `_` after patterns inside patterns"); /* nested exhaustiveness is
                                                                            not decided in this band
                                                                          */
            return;
        }
        name_uncovered(c, id, type, &covered);
    }
}
