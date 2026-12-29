/* `{...}`: a struct, an array, a view's elements or a facade's descriptor. */
#include "checker.h"

/* `[_] = v` (ch3 5.10.1). */
bool ludo_check_is_fill_arm(const checker *c, ludo_node_id item) {
    return kind_of(c, item) == LUDO_AST_KEYED_ITEM &&
           kind_of(c, first(c, item)) == LUDO_AST_DISCARD;
}

/* One item's value against the place it fills. */
void ludo_check_item(checker *c, ludo_node_id value, ludo_type_id want) {
    ludo_type_id read = c->inferred ? c->facts[value].type : 0;
    ludo_type_id got = read != 0 ? read : ludo_check_expr(c, value, want);
    if (!ludo_check_widens(c, got, want) && !ludo_check_assignable(c, got, want)) {
        ludo_check_report(c, value, "bootstrap:check-mismatch",
                          "this item does not have the type it fills", value);
    }
    ludo_check_scratch_escape(c, value, want);
    ludo_check_consume(c, value, want, false);
}

static void report_fill_arm(checker *c, ludo_node_id item, ludo_type_id type) {
    ludo_check_report_type(c, item, "bootstrap:check-fill-arm",
                           "the fill arm `[_] = v` is for a fixed array only", type);
}

/* An item of a struct literal written `name = value`, or false once reported. */
static bool check_named_item(checker *c, ludo_node_id item, ludo_type_id type) {
    ludo_ast_kind kind = kind_of(c, item);
    if (kind == LUDO_AST_ERROR) {
        return false;
    }
    if (ludo_check_is_fill_arm(c, item)) {
        report_fill_arm(c, item, type);
        return false;
    }
    if (kind != LUDO_AST_NAMED_ITEM) {
        ludo_check_report_type(c, item, "bootstrap:check-literal-item",
                               "a struct literal names each field: `field = value`", type);
        return false;
    }
    return true;
}

static void check_repeated_item(checker *c, ludo_node_id begin, ludo_node_id item) {
    for (ludo_node_id it = begin; it != item; it = next(c, it)) {
        if (kind_of(c, it) == LUDO_AST_NAMED_ITEM && same_name(c, it, item)) {
            ludo_check_report(c, item, "bootstrap:check-duplicate", "this field is already written",
                              item);
            return;
        }
    }
}

/* The literal of a facade's struct (ch6 4.5.3, 5.2.8), by the same rules. */
static void check_facade_literal(checker *c, ludo_node_id id, ludo_node_id item,
                                 ludo_type_id type) {
    ludo_facade_type owner = type_at(c, type)->facade;
    ludo_node_id begin = item;
    uint64_t written = 0;
    ludo_node_id text = 0; /* the one field that holds a view (ch3 6.3.2) */
    size_t taken = 0;      /* and the event count when it was read */
    for (; item != 0; item = next(c, item)) {
        uint32_t index = 0;
        ludo_type_id field = 0;
        if (!check_named_item(c, item, type)) {
            return;
        }
        if (!ludo_check_find_facade_field(c, owner, item, &index, &field)) {
            if (ludo_facade_types[owner].open) {
                (void)ludo_check_pending_named(c, item, "the field ",
                                               words_of(c, item)); /* a clip, a seed */
            } else {
                ludo_check_report(c, item, "bootstrap:check-unknown-field",
                                  "the type declares no such field", item);
            }
            (void)ludo_check_expr(c, first(c, item), simple(LUDO_TYPE_INVALID));
            continue;
        }
        check_repeated_item(c, begin, item);
        written |= ludo_facade_field_bit(index);
        c->facts[item].ref = LUDO_REF_FIELD;
        c->facts[item].index = index;
        c->facts[item].type = field;
        ludo_check_item(c, first(c, item), field);
        if (ludo_check_carries_view(c, field)) {
            text = first(c, item);
            taken = c->event_count;
        }
    }
    if (text != 0) {
        ludo_check_view_kept(c, text, taken);
    }
    for (uint32_t i = 0; i < LUDO_FIELD_COUNT; i++) {
        if ((ludo_facade_types[owner].required & ~written & ludo_facade_field_bit(i)) != 0) {
            words field = {ludo_facade_fields[i].name, strlen(ludo_facade_fields[i].name)};
            ludo_check_report_text(c, id, "bootstrap:check-missing-field",
                                   "this field has no default, so the literal writes it", field,
                                   field);
        }
    }
}

/* ch3 5.6, 5.7: named fields only, and only a defaulted one is left out. */
static void check_struct_literal(checker *c, ludo_node_id id, ludo_node_id item,
                                 ludo_type_id type) {
    ludo_node_id decl = type_at(c, type)->decl;
    ludo_node_id begin = item;
    for (; item != 0; item = next(c, item)) {
        if (!check_named_item(c, item, type)) {
            return;
        }
        uint32_t index = 0;
        ludo_node_id field = ludo_check_find_field(c, decl, item, &index);
        if (field == 0) {
            ludo_check_report(c, item, "bootstrap:check-unknown-field",
                              "the type declares no such field", item);
            (void)ludo_check_expr(c, first(c, item), simple(LUDO_TYPE_INVALID));
            continue;
        }
        check_repeated_item(c, begin, item);
        c->facts[item].ref = LUDO_REF_FIELD;
        c->facts[item].target = field;
        c->facts[item].index = index;
        c->facts[item].type = c->facts[field].type;
        ludo_check_item(c, first(c, item), c->facts[field].type);
    }
    for (ludo_node_id field = first(c, child_of_kind(c, decl, LUDO_AST_STRUCT)); field != 0;
         field = next(c, field)) {
        bool written = next(c, first(c, field)) != 0; /* its default is */
        for (ludo_node_id it = begin; it != 0 && !written; it = next(c, it)) {
            written = kind_of(c, it) == LUDO_AST_NAMED_ITEM && same_name(c, it, field);
        }
        if (!written) {
            ludo_check_report(c, id, "bootstrap:check-missing-field",
                              "this field has no default, so the literal writes it", field);
        }
    }
}

/* ch3 5.10-5.10.5: exactly N items, or fewer and a fill arm written last. */
static void check_array_literal(checker *c, ludo_node_id id, ludo_node_id item, ludo_type_id type) {
    ludo_type_id element = type_at(c, type)->inner;
    uint64_t length = type_at(c, type)->length;
    uint64_t count = 0;
    bool filled = false;
    for (; item != 0; item = next(c, item)) {
        ludo_ast_kind kind = kind_of(c, item);
        if (kind == LUDO_AST_ERROR) {
            return;
        }
        if (filled) {
            ludo_check_report_type(c, item, "bootstrap:check-fill-arm",
                                   "the fill arm `[_] = v` is written once, and last", type);
            return;
        }
        if (ludo_check_is_fill_arm(c, item)) {
            filled = true;
            ludo_check_item(c, next(c, first(c, item)), element);
            if (ludo_check_move_only(c, element)) {
                ludo_check_report_type(c, item, "bootstrap:check-fill-arm",
                                       "a container is not copied, so it cannot fill an array",
                                       element);
            }
            continue;
        }
        if (kind == LUDO_AST_KEYED_ITEM || kind == LUDO_AST_NAMED_ITEM) {
            ludo_check_report_type(c, item, "bootstrap:check-literal-item",
                                   "an array literal takes bare items and one fill arm `[_] = v`",
                                   type);
            return;
        }
        count++;
        ludo_check_item(c, item, element);
    }
    if (count > length || (count < length && !filled)) {
        ludo_check_report_type(
            c, id, "bootstrap:check-literal-arity",
            "the literal does not supply this many items; `[_] = v` fills the rest", type);
    }
}

/* ch3 6.3.4: a literal where a view is expected is an array of as many elements
   as it has items, which the view then lends. Its elements are stored places, so
   none is a view (ch3 6.3). */
static ludo_type_id check_viewed_literal(checker *c, ludo_node_id id, ludo_node_id item,
                                         ludo_type_id view) {
    uint64_t length = 0;
    ludo_type_id element = ludo_check_stored(c, id, 0, type_at(c, view)->inner);
    if (soft(c, element)) {
        return element;
    }
    for (ludo_node_id it = item; it != 0; it = next(c, it)) {
        if (ludo_check_is_fill_arm(c, it)) {
            report_fill_arm(c, it, view);
            return simple(LUDO_TYPE_INVALID);
        }
        length++;
    }
    ludo_type_id array = ludo_check_intern(
        c, (ludo_type){.kind = LUDO_TYPE_ARRAY, .inner = element, .length = length});
    check_array_literal(c, id, item, array);
    return array;
}

/* Whether what is written before a `{` names a value: a local or a constant, a
   part of one, or a variant. A name nothing declares is neither value nor type. */
static bool names_value(checker *c, ludo_node_id id) {
    size_t members = 0;
    ludo_node_id name = 0; /* the member next to the root */
    while (kind_of(c, id) == LUDO_AST_MEMBER || kind_of(c, id) == LUDO_AST_BRACKET) {
        if (kind_of(c, id) == LUDO_AST_MEMBER) {
            name = id;
            members++;
        }
        id = first(c, id);
    }
    if (kind_of(c, id) != LUDO_AST_IDENT) {
        return false;
    }
    if (ludo_check_lookup_local(c, id) != NULL) {
        return true;
    }
    ludo_node_id decl = ludo_check_lookup_decl(c, id);
    if (decl == 0) {
        decl = ludo_check_find_qualified(c, id, name);
        members -= decl != 0 ? 1u : 0u;
    }
    return decl != 0 && (members != 0 || kind_of(c, decl) != LUDO_AST_TYPE_DECL);
}

ludo_type_id ludo_check_aggregate(checker *c, ludo_node_id id, ludo_type_id expected) {
    ludo_node_id item = first(c, id);
    ludo_type_id type = expected;
    if ((at(c, id)->flags & LUDO_AST_PREFIXED) != 0) {
        if (names_value(c, item) && ludo_check_report_joined(c, id)) {
            return simple(LUDO_TYPE_INVALID);
        }
        ludo_ast_kind prefix = kind_of(c, item);
        type = prefix == LUDO_AST_IDENT ||
                       (prefix == LUDO_AST_MEMBER && kind_of(c, first(c, item)) == LUDO_AST_IDENT)
                   ? ludo_check_resolve_type(c, item)
                   : ludo_check_pending_path(c, id, "a literal of the type ", item);
        c->facts[item].type = type;
        item = next(c, item);
    }
    while (type != 0 && tkind(c, type) == LUDO_TYPE_OPTIONAL) {
        type = type_at(c, type)->inner; /* ch2 9.11: injected after typing */
    }
    if (type == 0) {
        /* ch3 5.3 */
        ludo_check_report(c, id, "bootstrap:check-untyped-literal",
                          "nothing here fixes what this literal builds; annotate the binding", 0);
        return simple(LUDO_TYPE_INVALID);
    }
    ludo_type_id unready = c->constant ? ludo_check_demand_values(c, type) : 0;
    if (unready != 0) {
        return unready;
    }
    ludo_type_kind kind = tkind(c, type);
    if (kind == LUDO_TYPE_STRUCT) {
        if (scope_of(c, id)->explicit_module && (at(c, id)->flags & LUDO_AST_PREFIXED) == 0) {
            /* ch1 11.3 entry 2. An array type has no name to ask for. */
            ludo_check_report_type(c, id, "bootstrap:check-explicit-literal",
                                   "an #explicit module writes a struct literal's type name", type);
        }
        check_struct_literal(c, id, item, type);
    } else if (kind == LUDO_TYPE_ARRAY) {
        check_array_literal(c, id, item, type);
    } else if (kind == LUDO_TYPE_VIEW) {
        return check_viewed_literal(c, id, item, type);
    } else if (kind == LUDO_TYPE_LIST) {
        /* ch3 5.5 */
        ludo_check_report_type(c, id, "bootstrap:check-list-literal",
                               "a List needs an allocator: write `List.from(allocator, {...})`",
                               type);
        return simple(LUDO_TYPE_INVALID);
    } else if (kind == LUDO_TYPE_FACADE &&
               (ludo_facade_types[type_at(c, type)->facade].required |
                ludo_facade_types[type_at(c, type)->facade].defaulted) != 0) {
        if (scope_of(c, id)->explicit_module) {
            return ludo_check_pending_type(
                c, id, "a literal in an `#explicit` file, of the type ",
                type); /* ch1 11.3 asks for a name the grammar cannot put here */
        }
        check_facade_literal(c, id, item, type);
    } else if (is_facade(c, type, LUDO_FACADE_PAINT)) {
        return ludo_check_pending(c, id, "a literal of a `Texture`"); /* a Texture's literal */
    } else if (kind == LUDO_TYPE_TEXTBUF && item == 0) {
        return type; /* ch2 17.6: both fields have a default */
    } else if (kind == LUDO_TYPE_TEXTBUF || kind == LUDO_TYPE_VEC2 || kind == LUDO_TYPE_IVEC2) {
        return ludo_check_pending_type(c, id, "a literal of the type ",
                                       type); /* a buffer's fields: not in the program */
    } else if (!soft(c, type)) {
        ludo_check_report_type(c, id, "bootstrap:check-mismatch",
                               "a `{...}` literal cannot build this type", type);
        return simple(LUDO_TYPE_INVALID);
    }
    return type;
}
