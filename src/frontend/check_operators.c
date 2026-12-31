/* Literals, operators and casts: what a number's type is, and what `+`, `==`,
   `-` and `i32(x)` take and give. */
#include "checker.h"

bool ludo_check_is_numeric_literal(const checker *c, ludo_node_id id) {
    if (kind_of(c, id) == LUDO_AST_GROUP) {
        return ludo_check_is_numeric_literal(c, first(c, id));
    }
    if (kind_of(c, id) == LUDO_AST_UNARY && token_kind(c, id) == LUDO_TOK_MINUS) {
        return ludo_check_is_numeric_literal(c, first(c, id));
    }
    ludo_token_kind token = kind_of(c, id) == LUDO_AST_LITERAL ? token_kind(c, id) : LUDO_TOK_EOF;
    return token == LUDO_TOK_INT || token == LUDO_TOK_FLOAT;
}

bool ludo_check_literal_value(const checker *c, ludo_node_id id, uint64_t *value) {
    size_t length = 0;
    const char *text = text_of(c, id, &length);
    return ludo_literal_integer(text, length, value);
}

uint64_t ludo_check_integer_max(ludo_type_kind kind) {
    static const uint64_t max[] = {INT8_MAX,   INT16_MAX,  INT32_MAX,  INT64_MAX, UINT8_MAX,
                                   UINT16_MAX, UINT32_MAX, UINT64_MAX, UINT64_MAX};
    if (kind < LUDO_TYPE_I8 || kind > LUDO_TYPE_USIZE) {
        return 0;
    }
    return max[(size_t)kind - (size_t)LUDO_TYPE_I8];
}

/* ch1 3.2: a numeric literal's type comes from its context, and no context is
   a compile error naming the ambiguity, never a silent pick. */
ludo_type_id ludo_check_literal(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_token_kind token = token_kind(c, id);
    if (token == LUDO_TOK_KW_TRUE || token == LUDO_TOK_KW_FALSE) {
        return simple(LUDO_TYPE_BOOL);
    }
    if (token == LUDO_TOK_STRING) {
        return simple(LUDO_TYPE_STRING);
    }
    if (expected != 0 && tkind(c, expected) == LUDO_TYPE_OPTIONAL) {
        expected = type_at(c, expected)->inner; /* ch2 9.11: injected after typing */
    }
    if (expected != 0 && soft(c, expected)) {
        return expected;
    }
    if (expected == 0 || !(is_numeric(c, expected))) {
        if (expected == 0) {
            ludo_check_report(c, id, "bootstrap:check-ambiguous-literal",
                              "nothing here fixes this literal's type; annotate it", id);
        } else {
            ludo_check_report(c, id, "bootstrap:check-mismatch",
                              "a numeric literal cannot have this type", id);
        }
        return simple(LUDO_TYPE_INVALID);
    }
    if (token == LUDO_TOK_FLOAT && !is_float(c, expected)) {
        ludo_check_report(c, id, "bootstrap:check-mismatch",
                          "a float literal where an integer is expected", id);
        return simple(LUDO_TYPE_INVALID);
    }
    uint64_t value = 0;
    if (token == LUDO_TOK_INT && is_integer(c, expected) &&
        (!ludo_check_literal_value(c, id, &value) ||
         value > ludo_check_integer_max(tkind(c, expected)))) {
        ludo_check_report(c, id, "bootstrap:check-literal-range",
                          "this literal does not fit its type", id);
        return simple(LUDO_TYPE_INVALID);
    }
    return expected;
}

/* ch2 16.1-16.2: arithmetic on the primitives, on distinct numeric as ch2 3.2
   permits, and on the blessed math types; no user type gets an operator. */
ludo_type_id ludo_check_arithmetic(checker *c, ludo_node_id at_node, ludo_token_kind op,
                                   ludo_type_id left, ludo_type_id right) {
    if (soft(c, left) || soft(c, right)) {
        return soft(c, left) ? left : right;
    }
    if (left == right && is_numeric(c, left)) {
        return left;
    }
    if (tkind(c, left) == LUDO_TYPE_IVEC2 && right == left &&
        (op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS)) {
        return ludo_check_pending(c, at_node, "arithmetic on `$.ivec2`"); /* ch2 16.1 */
    }
    if (tkind(c, left) == LUDO_TYPE_VEC2) {
        if ((op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS) && right == left) {
            return left;
        }
        if (op == LUDO_TOK_STAR && tkind(c, right) == LUDO_TYPE_F32) {
            return left;
        }
    }
    if (is_numeric_distinct(c, left)) {
        if ((op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS) && right == left) {
            return left;
        }
        if (op == LUDO_TOK_STAR && right == type_at(c, left)->inner) {
            return left;
        }
    }
    ludo_check_report_type(c, at_node, "bootstrap:check-operator",
                           "this operator is not defined on these types", left);
    ludo_span second = {0};
    if (ludo_check_is_sign(c, at_node) &&
        ludo_check_line_ends_after(c, first(c, at_node), &second)) {
        ludo_check_also_at(c, second, JOINED_NOTE);
    }
    return simple(LUDO_TYPE_INVALID);
}

static bool comparable(const checker *c, ludo_type_id type, bool ordering) {
    if (is_numeric(c, type) || tkind(c, type) == LUDO_TYPE_CHAR ||
        tkind(c, type) == LUDO_TYPE_DISTINCT || tkind(c, type) == LUDO_TYPE_HANDLE) {
        return true; /* ch2 3.1, ch3 10.3: opaque types keep equality and ordering */
    }
    return !ordering && tkind(c, type) == LUDO_TYPE_BOOL;
}

static ludo_node_id payload_variant(const checker *c, ludo_node_id decl) {
    ludo_node_id it = first(c, child_of_kind(c, decl, LUDO_AST_ENUM));
    while (it != 0 && first(c, it) == 0) {
        it = next(c, it);
    }
    return it;
}

/* ch2 16.2.1: an enum without a payload has == and !=, one with a payload has
   neither, and no enum has an order. A distinct type over an enum compares as
   the enum does. False where type is no enum, and nothing was decided. */
static bool check_enum_comparison(checker *c, ludo_node_id id, ludo_type_id type, bool ordering) {
    ludo_type_id base = type;
    while (tkind(c, base) == LUDO_TYPE_DISTINCT) {
        base = type_at(c, base)->inner;
    }
    bool facade = tkind(c, base) == LUDO_TYPE_FACADE &&
                  ludo_facade_types[type_at(c, base)->facade].variants[0] != NULL;
    if (tkind(c, base) != LUDO_TYPE_ENUM && !facade) {
        return false;
    }
    if (ordering) {
        ludo_check_report_type(c, id, "bootstrap:check-operator",
                               "an enum has no order: only `==` and `!=` compare one", type);
        return true;
    }
    ludo_node_id carrier = facade ? 0 : payload_variant(c, type_at(c, base)->decl);
    if (carrier != 0) {
        ludo_check_report_type(
            c, id, "bootstrap:check-operator",
            "`==` and `!=` take an enum without a payload: read this one with `match`", type);
        ludo_check_also(c, carrier, "this variant carries a payload"); /* ch7 6.3 */
    }
    return true;
}

/* ch6 8.2.5, 8.20.2: a slot and a folder have no operator, and neither has a distinct type over
 * one.
 */
static bool is_of_class(const checker *c, ludo_type_id type, ludo_extern_class class_id) {
    while (tkind(c, type) == LUDO_TYPE_DISTINCT) {
        type = type_at(c, type)->inner;
    }
    return tkind(c, type) == LUDO_TYPE_EXTERN && type_at(c, type)->extern_class == class_id;
}

/* What a value of this type is multiplied by, which a literal there is then typed as. */
ludo_type_id ludo_check_scalar_of(const checker *c, ludo_type_id type) {
    if (tkind(c, type) == LUDO_TYPE_VEC2) {
        return simple(LUDO_TYPE_F32);
    }
    return is_numeric_distinct(c, type) ? type_at(c, type)->inner : type;
}

/* Checks a binary operation's operands so that a literal on either side is
   typed by the other (ch1 3.2). The scalar side of vec2 * k is f32. */
static void operands(checker *c, ludo_node_id left, ludo_node_id right, ludo_type_id expected,
                     ludo_token_kind op, ludo_type_id *lt, ludo_type_id *rt) {
    if (ludo_check_is_numeric_literal(c, left) && !ludo_check_is_numeric_literal(c, right)) {
        *rt = ludo_check_expr(c, right, 0);
        *lt = ludo_check_expr(c, left, *rt);
        return;
    }
    *lt = ludo_check_expr(c, left, expected);
    *rt = ludo_check_expr(c, right, op == LUDO_TOK_STAR ? ludo_check_scalar_of(c, *lt) : *lt);
}

static ludo_node_id ungrouped(const checker *c, ludo_node_id id) {
    while (kind_of(c, id) == LUDO_AST_GROUP) {
        id = first(c, id);
    }
    return id;
}

/* ch2 9.9.1: every form that reads an absence binds, so nothing compares one with `none`. False
   where neither side is `none`, and nothing was decided. */
static bool check_none_comparison(checker *c, ludo_node_id id, ludo_node_id left,
                                  ludo_node_id right) {
    bool on_left = ludo_check_names_none(c, ungrouped(c, left));
    if (!on_left && !ludo_check_names_none(c, ungrouped(c, right))) {
        return false;
    }
    ludo_node_id other = on_left ? right : left;
    if (!ludo_check_names_none(c, ungrouped(c, other)) &&
        tkind(c, ludo_check_expr(c, other, 0)) == LUDO_TYPE_INVALID) {
        return true; /* reported */
    }
    ludo_check_report(c, id, "bootstrap:check-none-compared",
                      "nothing is compared with `none`: read a ?T with `match`, or bind it, as in "
                      "`return true unless v := x`",
                      id);
    return true;
}

/* ch2 9.8: a or b with a: ?T yields T where b is a T, and ?T where b is a ?T. The first wins where
   b is both, which only an a: ??T allows. */
static ludo_type_id check_fallback(checker *c, ludo_node_id right, ludo_type_id optional) {
    ludo_type_id inner = type_at(c, optional)->inner;
    ludo_node_id plain = ungrouped(c, right);
    bool constructs = ludo_check_names_none(c, plain) || ludo_check_calls_some(c, plain);
    bool wants_whole = constructs && tkind(c, inner) != LUDO_TYPE_OPTIONAL;
    ludo_type_id type = ludo_check_expr(c, right, wants_whole ? optional : inner);
    if (ludo_check_assignable(c, type, inner)) {
        return inner;
    }
    if (type == optional) {
        return optional;
    }
    ludo_check_report(
        c, right, "bootstrap:check-mismatch",
        "the right side of `or` must have the left side's type, or the type inside it", right);
    return inner;
}

ludo_type_id ludo_check_binary(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id left = first(c, id);
    ludo_node_id right = next(c, left);
    ludo_token_kind op = token_kind(c, id);
    ludo_type_id lt;
    ludo_type_id rt;
    if (op == LUDO_TOK_PLUS || op == LUDO_TOK_MINUS || op == LUDO_TOK_STAR ||
        op == LUDO_TOK_SLASH || op == LUDO_TOK_PERCENT) {
        operands(c, left, right, expected, op, &lt, &rt);
        if ((op == LUDO_TOK_SLASH || op == LUDO_TOK_PERCENT) && !soft(c, lt) &&
            !is_numeric(c, lt)) {
            ludo_check_report_type(c, id, "bootstrap:check-operator",
                                   "this operator is not defined on these types", lt);
            return simple(LUDO_TYPE_INVALID);
        }
        return ludo_check_arithmetic(c, id, op, lt, rt);
    }
    if (op == LUDO_TOK_EQ_EQ || op == LUDO_TOK_BANG_EQ || op == LUDO_TOK_LT ||
        op == LUDO_TOK_LT_EQ || op == LUDO_TOK_GT || op == LUDO_TOK_GT_EQ) {
        if (check_none_comparison(c, id, left, right)) {
            return simple(LUDO_TYPE_BOOL);
        }
        operands(c, left, right, 0, op, &lt, &rt);
        if (soft(c, lt) || soft(c, rt)) {
            return simple(LUDO_TYPE_BOOL);
        }
        if (lt != rt) {
            ludo_check_report(c, id, "bootstrap:check-mismatch",
                              "the two sides have different types", id);
            return simple(LUDO_TYPE_BOOL);
        }
        bool ordering = op != LUDO_TOK_EQ_EQ && op != LUDO_TOK_BANG_EQ;
        if (tkind(c, lt) == LUDO_TYPE_PARAM) {
            /* ch2 5.5: an interface provides functions, never an operator. */
            ludo_check_report_type(c, id, "bootstrap:check-operator",
                                   "this operator is not defined on these types", lt);
        } else if (is_of_class(c, lt, LUDO_EXTERN_STORAGE)) {
            ludo_check_report_type(c, id, "bootstrap:check-operator",
                                   "a storage slot is only read and written, never compared", lt);
        } else if (is_of_class(c, lt, LUDO_EXTERN_FOLDER)) {
            ludo_check_report_type(c, id, "bootstrap:check-operator",
                                   "a folder is only handed to `$.storage`, never compared", lt);
        } else if (!check_enum_comparison(c, id, lt, ordering) && !comparable(c, lt, ordering)) {
            (void)ludo_check_pending_type(c, id, "a comparison of two values of type ",
                                          lt); /* equality on aggregates is not this band's */
        }
        return simple(LUDO_TYPE_BOOL);
    }
    if (op == LUDO_TOK_KW_AND) {
        lt = ludo_check_expr(c, left, simple(LUDO_TYPE_BOOL));
        rt = ludo_check_expr(c, right, simple(LUDO_TYPE_BOOL));
        if (!ludo_check_assignable(c, lt, simple(LUDO_TYPE_BOOL)) ||
            !ludo_check_assignable(c, rt, simple(LUDO_TYPE_BOOL))) {
            ludo_check_report_type(c, id, "bootstrap:check-condition", "`and` takes bool operands",
                                   ludo_check_assignable(c, lt, simple(LUDO_TYPE_BOOL)) ? rt : lt);
        }
        return simple(LUDO_TYPE_BOOL);
    }
    if (op == LUDO_TOK_KW_OR) {
        lt = ludo_check_expr(c, left, 0);
        if (soft(c, lt)) {
            return lt;
        }
        if (tkind(c, lt) == LUDO_TYPE_FALLIBLE) {
            /* ch2 10.13: each word handles one thing. */
            ludo_check_report_type(
                c, left, "bootstrap:check-or-on-fallible",
                "`or` handles absence; a fallible value is handled with `rescue`", lt);
            return simple(LUDO_TYPE_INVALID);
        }
        if (tkind(c, lt) == LUDO_TYPE_OPTIONAL) {
            return check_fallback(c, right, lt);
        }
        rt = ludo_check_expr(c, right, simple(LUDO_TYPE_BOOL));
        if (tkind(c, lt) != LUDO_TYPE_BOOL ||
            !ludo_check_assignable(c, rt, simple(LUDO_TYPE_BOOL))) {
            ludo_check_report_type(c, id, "bootstrap:check-condition",
                                   "`or` takes bool or ?T operands",
                                   tkind(c, lt) == LUDO_TYPE_BOOL ? rt : lt);
        }
        return simple(LUDO_TYPE_BOOL);
    }
    if (op == LUDO_TOK_AMP || op == LUDO_TOK_PIPE || op == LUDO_TOK_TILDE || op == LUDO_TOK_SHL ||
        op == LUDO_TOK_SHR) {
        operands(c, left, right, expected, op, &lt, &rt);
        if (soft(c, lt) || soft(c, rt)) {
            return soft(c, lt) ? lt : rt;
        }
        if (lt != rt || !is_integer(c, lt)) {
            ludo_check_report_type(c, id, "bootstrap:check-operator",
                                   "bitwise operators take matching integers",
                                   is_integer(c, lt) ? rt : lt);
            return simple(LUDO_TYPE_INVALID);
        }
        return lt;
    }
    /* ch1 7.7.2: the range is an ordinary value, and what it yields is its
       bounds' integer type (ch3 12.3). */
    bool wanted = expected != 0 && (tkind(c, expected) == LUDO_TYPE_RANGE ||
                                    tkind(c, expected) == LUDO_TYPE_REV_RANGE);
    operands(c, left, right, wanted ? type_at(c, expected)->inner : 0, op, &lt, &rt);
    if (soft(c, lt) || soft(c, rt)) {
        return soft(c, lt) ? lt : rt;
    }
    if (lt != rt || !is_integer(c, lt)) {
        ludo_check_report_type(c, id, "bootstrap:check-operator",
                               "a range takes two integers of one type",
                               is_integer(c, lt) ? rt : lt);
        return simple(LUDO_TYPE_INVALID);
    }
    return ludo_check_wrap(c, op == LUDO_TOK_RANGE ? LUDO_TYPE_RANGE : LUDO_TYPE_REV_RANGE, lt);
}

/* ch1 3.2.1: the literal under a `-` whose value is a signed type's least, one
   past its greatest. Its type, or 0 where it is any other operand. */
static ludo_type_id least_integer(checker *c, ludo_node_id operand, ludo_type_id expected) {
    while (expected != 0 && tkind(c, expected) == LUDO_TYPE_OPTIONAL) {
        expected = type_at(c, expected)->inner;
    }
    uint64_t value = 0;
    if (expected == 0 || tkind(c, expected) < LUDO_TYPE_I8 || tkind(c, expected) > LUDO_TYPE_I64 ||
        kind_of(c, operand) != LUDO_AST_LITERAL || token_kind(c, operand) != LUDO_TOK_INT ||
        !ludo_check_literal_value(c, operand, &value) ||
        value != ludo_check_integer_max(tkind(c, expected)) + 1) {
        return 0;
    }
    c->facts[operand].type = expected;
    return expected;
}

ludo_type_id ludo_check_unary(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id operand = first(c, id);
    ludo_token_kind op = token_kind(c, id);
    if (op == LUDO_TOK_KW_NOT) {
        ludo_type_id type = ludo_check_expr(c, operand, simple(LUDO_TYPE_BOOL));
        if (!ludo_check_assignable(c, type, simple(LUDO_TYPE_BOOL))) {
            ludo_check_report_type(c, id, "bootstrap:check-condition", "`not` takes a bool", type);
        }
        return simple(LUDO_TYPE_BOOL);
    }
    if (op == LUDO_TOK_MINUS || op == LUDO_TOK_TILDE) {
        ludo_type_id type = op == LUDO_TOK_MINUS ? least_integer(c, operand, expected) : 0;
        type = type != 0 ? type : ludo_check_expr(c, operand, expected);
        if (soft(c, type)) {
            return type;
        }
        ludo_type_id base = is_numeric_distinct(c, type) ? type_at(c, type)->inner : type;
        ludo_type_kind k = tkind(c, base);
        bool signed_int = k >= LUDO_TYPE_I8 && k <= LUDO_TYPE_I64;
        bool ok = op == LUDO_TOK_MINUS ? signed_int || is_float(c, base) || k == LUDO_TYPE_VEC2
                                       : is_integer(c, type);
        if (!ok) {
            ludo_check_report_type(c, id, "bootstrap:check-operator",
                                   "this operator is not defined on this type", type);
            return simple(LUDO_TYPE_INVALID);
        }
        return type;
    }
    return ludo_check_pending(c, id, "an address taken with `&`"); /* &x is unsafe surface */
}

static bool names_char(const checker *c, ludo_node_id target) {
    return kind_of(c, target) == LUDO_AST_NAMED_TYPE && named(c, first(c, target), "char");
}

/* ch1 3.2.2: a literal under `as` has the target's type, or its base's where the
   target is a distinct number. */
static ludo_type_id check_literal_cast(checker *c, ludo_node_id id, ludo_node_id operand,
                                       ludo_type_id to) {
    if (soft(c, to)) {
        return to;
    }
    ludo_type_id base = tkind(c, to) == LUDO_TYPE_DISTINCT ? type_at(c, to)->inner : to;
    if (!is_numeric(c, base)) {
        ludo_check_report_type(c, id, "bootstrap:check-cast",
                               "a numeric literal has no cast to this type", to);
        return simple(LUDO_TYPE_INVALID);
    }
    return soft(c, ludo_check_expr(c, operand, base)) ? simple(LUDO_TYPE_INVALID) : to;
}

/* ch2 2.9: the legal pairs. Each is total, so none is a fault site. */
ludo_type_id ludo_check_cast(checker *c, ludo_node_id id) {
    ludo_node_id operand = first(c, id);
    ludo_node_id target = next(c, operand);
    if (ludo_check_is_numeric_literal(c, operand)) {
        ludo_type_id type =
            names_char(c, target) ? simple(LUDO_TYPE_CHAR) : ludo_check_resolve_type(c, target);
        return check_literal_cast(c, id, operand, type);
    }
    ludo_type_id from = ludo_check_expr(c, operand, 0);
    if (names_char(c, target) && is_integer(c, from)) {
        ludo_check_report_type(
            c, id, "bootstrap:check-cast",
            "an integer is not always a char: use `char.from_u32`, which yields ?char", from);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id to = ludo_check_resolve_type(c, target);
    if (soft(c, from) || soft(c, to)) {
        return soft(c, from) ? from : to;
    }
    bool legal = (is_numeric(c, from) && is_numeric(c, to)) ||
                 (tkind(c, from) == LUDO_TYPE_CHAR && tkind(c, to) == LUDO_TYPE_U32) ||
                 (tkind(c, from) == LUDO_TYPE_DISTINCT && type_at(c, from)->inner == to) ||
                 (tkind(c, to) == LUDO_TYPE_DISTINCT && type_at(c, to)->inner == from) ||
                 (from == to && tkind(c, from) != LUDO_TYPE_BOOL);
    if (!legal) {
        ludo_check_report_type(c, id, "bootstrap:check-cast",
                               "no cast exists from this type to that one", from);
        return simple(LUDO_TYPE_INVALID);
    }
    return to;
}
