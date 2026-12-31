/* The type table: making a type, spelling it, and what one type is or fits. */
#include "checker.h"

bool ludo_same_type(const ludo_type *a, const ludo_type *b) {
    if (a->kind != b->kind || a->decl != b->decl || a->inner != b->inner || a->error != b->error ||
        a->param_count != b->param_count || a->length != b->length || a->facade != b->facade ||
        a->extern_class != b->extern_class || a->marks != b->marks) {
        return false;
    }
    for (size_t i = 0; i < a->param_count; i++) {
        if (a->params[i] != b->params[i]) {
            return false;
        }
    }
    return true;
}

/* Equal for two types that ludo_same_type holds for. */
static uint64_t hash_type(const ludo_type *type) {
    uint64_t hash = hash_with(HASH_START, (uint64_t)type->kind);
    hash = hash_with(hash, type->decl);
    /* settle_distinct writes a distinct's inner once it is in the table. */
    hash = hash_with(hash, type->kind == LUDO_TYPE_DISTINCT ? 0 : type->inner);
    hash = hash_with(hash, type->error);
    hash = hash_with(hash, type->length);
    hash = hash_with(hash, (uint64_t)type->facade);
    for (size_t i = 0; i < type->param_count; i++) {
        hash = hash_with(hash, type->params[i]);
    }
    return hash;
}

ludo_type_id ludo_check_intern(checker *c, ludo_type type) {
    const uint64_t hash = hash_type(&type);
    size_t probe = 0;
    for (size_t i = ludo_check_table_next(&c->type_index, hash, &probe); i != SIZE_MAX;
         i = ludo_check_table_next(&c->type_index, hash, &probe)) {
        if (ludo_same_type(&c->types[i], &type)) {
            return (ludo_type_id)i;
        }
    }
    if (type.param_count != 0) {
        ludo_type_id *params = ludo_arena_alloc(c->arena, type.param_count * sizeof *params);
        if (params == NULL) {
            c->exhausted = true;
            return LUDO_TYPE_ID_OF(LUDO_TYPE_INVALID);
        }
        memcpy(params, type.params, type.param_count * sizeof *params);
        type.params = params;
    }
    ludo_type *grown = grow(c, c->types, c->type_count, &c->type_capacity, sizeof *c->types);
    if (grown == NULL || c->type_count >= UINT32_MAX) {
        c->exhausted = true;
        return LUDO_TYPE_ID_OF(LUDO_TYPE_INVALID);
    }
    c->types = grown;
    ludo_check_table_add(c, &c->type_index, hash, c->type_count);
    c->types[c->type_count] = type;
    return (ludo_type_id)c->type_count++;
}

ludo_type_id ludo_check_wrap(checker *c, ludo_type_kind kind, ludo_type_id inner) {
    return ludo_check_intern(c, (ludo_type){.kind = kind, .inner = inner});
}

void ludo_check_append(spelling *out, const char *text, size_t count) {
    for (size_t i = 0; i < count && out->length < sizeof out->text; i++) {
        out->text[out->length++] = text[i];
    }
}

static void append_number(spelling *out, uint64_t value) {
    char digits[20]; /* a uint64_t's */
    size_t start = sizeof digits;
    do {
        digits[--start] = (char)('0' + (int)(value % 10));
        value /= 10;
    } while (value != 0);
    ludo_check_append(out, digits + start, sizeof digits - start);
}

/* A type as a program spells it, cut at the buffer: `?Rock`, `[4]f32`. */
static void name_type(const ludo_checked_program *program, const ludo_type *types, ludo_type_id id,
                      spelling *out) {
    static const char *const fixed[] = {
        "",    "",    "",      "()",  "bool", "i8",   "i16",    "i32",    "i64",     "u8",    "u16",
        "u32", "u64", "usize", "f32", "f64",  "char", "string", "$.vec2", "$.ivec2", "Target"};
    ludo_type_id error = 0;
    const ludo_type *t = &types[id];
    while (t->kind == LUDO_TYPE_VIEW || t->kind == LUDO_TYPE_OPTIONAL ||
           t->kind == LUDO_TYPE_FALLIBLE || t->kind == LUDO_TYPE_ARRAY) {
        if (t->kind == LUDO_TYPE_FALLIBLE) {
            error = t->error;
        } else if (t->kind == LUDO_TYPE_ARRAY) {
            ludo_check_append(out, "[", 1);
            append_number(out, t->length);
            ludo_check_append(out, "]", 1);
        } else {
            bool view = t->kind == LUDO_TYPE_VIEW;
            ludo_check_append(out, view ? "[]" : "?", view ? 2 : 1);
        }
        id = t->inner;
        t = &types[id];
    }
    if (id < LUDO_TYPE_FIXED_COUNT || t->kind == LUDO_TYPE_PENDING) {
        ludo_check_append(out, fixed[t->kind], strlen(fixed[t->kind]));
    } else if (t->decl != 0) {
        size_t count = 0;
        const char *text = ludo_program_text(program, t->decl, &count);
        ludo_check_append(out, text, count);
    } else if (t->kind == LUDO_TYPE_FACADE || t->kind == LUDO_TYPE_DISTINCT) {
        ludo_check_append_facade_type(out, t->facade);
    } else if (t->kind == LUDO_TYPE_TEXTBUF) {
        ludo_check_append(out, "TextBuf[", 8);
        append_number(out, t->length);
        ludo_check_append(out, "]", 1);
    } else if (t->kind == LUDO_TYPE_LIST || t->kind == LUDO_TYPE_HANDLE) {
        bool list = t->kind == LUDO_TYPE_LIST;
        ludo_check_append(out, list ? "List[" : "Handle[", list ? 5 : 7);
        name_type(program, types, t->inner, out);
        ludo_check_append(out, "]", 1);
    } else if (t->kind == LUDO_TYPE_EXTERN) {
        static const char *const classes[] = {[LUDO_EXTERN_IMAGE] = "$.graphics.Image",
                                              [LUDO_EXTERN_FONT] = "$.graphics.Font",
                                              [LUDO_EXTERN_SHADER] = "extern shader",
                                              [LUDO_EXTERN_STORAGE] = "$.storage.Slot",
                                              [LUDO_EXTERN_FOLDER] = "$.storage.Folder"};
        ludo_check_append(out, classes[t->extern_class], strlen(classes[t->extern_class]));
    } else {
        const char *text = t->kind == LUDO_TYPE_RANGE       ? "Range"
                           : t->kind == LUDO_TYPE_REV_RANGE ? "RevRange"
                           : t->kind == LUDO_TYPE_FN        ? "fn"
                                                            : "Iter[char]";
        ludo_check_append(out, text, strlen(text));
    }
    if (error != 0) {
        ludo_check_append(out, " rescue ", 8);
        name_type(program, types, error, out);
    }
}

void ludo_check_type_name(const checker *c, ludo_type_id id, spelling *out) {
    name_type(c->program, c->types, id, out);
}

size_t ludo_type_name(const ludo_checked_program *program, ludo_type_id type, char *out,
                      size_t capacity) {
    spelling name = {0};
    name_type(program, program->types, type, &name);
    if (capacity != 0) {
        size_t fits = name.length < capacity ? name.length : capacity - 1;
        memcpy(out, name.text, fits);
        out[fits] = '\0';
    }
    return name.length;
}

/* For the clauses that say the error names the type. */
void ludo_check_report_type(checker *c, ludo_node_id at_node, const char *code, const char *message,
                            ludo_type_id type) {
    spelling buffer = {0};
    ludo_check_type_name(c, type, &buffer);
    ludo_check_report_text(c, at_node, code, message, spelled(&buffer), spelled(&buffer));
}

/* A value of this type is a view, or may hold one in its only payload. A view
   is stored nowhere else but in a text descriptor (ch3 6.3, 6.3.2), so this is
   every type that can dangle. */
bool ludo_check_carries_view(const checker *c, ludo_type_id id) {
    const ludo_type *t = type_at(c, id);
    if (t->kind == LUDO_TYPE_GROUP) {
        for (size_t i = 0; i < t->param_count; i++) {
            if (ludo_check_carries_view(c, t->params[i])) {
                return true;
            }
        }
        return false;
    }
    while (t->kind == LUDO_TYPE_OPTIONAL || t->kind == LUDO_TYPE_FALLIBLE) {
        t = type_at(c, t->inner);
    }
    return t->kind == LUDO_TYPE_VIEW || t->kind == LUDO_TYPE_CHARS ||
           (t->kind == LUDO_TYPE_FACADE && t->facade == LUDO_FACADE_TEXT_DESC);
}

/* A view itself, which is what can be a writable one. */
bool ludo_check_is_view(const checker *c, ludo_type_id id) {
    while (tkind(c, id) == LUDO_TYPE_OPTIONAL || tkind(c, id) == LUDO_TYPE_FALLIBLE) {
        id = type_at(c, id)->inner;
    }
    return tkind(c, id) == LUDO_TYPE_VIEW;
}

/* ch2 17.2, 17.2.1: a string is usable as a []u8, or as a ?[]u8 (9.11), where
   a value is passed, returned or given to a descriptor, and nowhere else. */
bool ludo_check_widens(const checker *c, ludo_type_id from, ludo_type_id to) {
    while (tkind(c, to) == LUDO_TYPE_OPTIONAL) {
        to = type_at(c, to)->inner;
    }
    return tkind(c, from) == LUDO_TYPE_STRING && tkind(c, to) == LUDO_TYPE_VIEW &&
           tkind(c, type_at(c, to)->inner) == LUDO_TYPE_U8;
}

/* ch2 9.11: T is usable where ?T is expected, by static type and without
   flattening, which the exact-match test above it preserves. ch3 6.1: an array
   or a List is usable where a view of its elements is. */
bool ludo_check_assignable(checker *c, ludo_type_id from, ludo_type_id to) {
    if (from == to || soft(c, from) || soft(c, to)) {
        return true;
    }
    if (tkind(c, to) == LUDO_TYPE_VIEW) {
        return has_elements(c, from) && type_at(c, from)->inner == type_at(c, to)->inner;
    }
    if (tkind(c, to) == LUDO_TYPE_OPTIONAL) {
        return ludo_check_assignable(c, from, type_at(c, to)->inner);
    }
    /* ch6 4.3.8.1: a Color is one of Paint's two variants. */
    return is_facade(c, to, LUDO_FACADE_PAINT) && is_facade(c, from, LUDO_FACADE_COLOR);
}
