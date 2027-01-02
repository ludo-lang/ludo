/* What is under `$.` (ch6): its calls, its constants and its struct literals. The host is
   reached through the support code. */
#include "interp/voice.h"
#include "lower.h"

/* An argument as the support code takes it: text as a view's address, any other value that is no
   scalar as its own. */
static ir_temp host_argument(lowering *l, ludo_node_id it) {
    const ludo_type_id type = ludo_lower_type_of(l, it);
    const layout of = ludo_lower_layout(l, type, it);
    const ludo_type_kind kind = ludo_lower_base(l, type)->kind;
    if (of.scalar != IR_NONE) {
        return ludo_lower_scalar(l, it);
    }
    const bool lends = kind == LUDO_TYPE_ARRAY || kind == LUDO_TYPE_LIST;
    const ir_address at = ludo_lower_slot(l, lends ? ludo_lower_view_layout() : of);
    ludo_lower_view(l, it, at);
    return ludo_lower_address_of(l, at);
}

/* A call that is one support function: its arguments, those that were left out as the 0 that all of
   them default to (ch6 6.3, 6.4.4); then where a result that is no scalar goes; then the node. */
typedef struct host_call {
    support_which does; /* FAULT for a call that is not one of these */
    size_t takes;       /* arguments, with those that may be left out */
    bool takes_node; /* what may come of it is said of the call: it ends the run, or cannot be drawn
                      */
} host_call;

static const host_call host_calls[] = {
    [LUDO_FACADE_PRINT] = {SUPPORT_PRINT, 1, false},
    [LUDO_FACADE_FILL_RECT] = {SUPPORT_FILL_RECT, 2, true},
    [LUDO_FACADE_FILL_ELLIPSE] = {SUPPORT_FILL_ELLIPSE, 2, true},
    [LUDO_FACADE_STROKE_RECT] = {SUPPORT_STROKE_RECT, 2, true},
    [LUDO_FACADE_STROKE_LINE] = {SUPPORT_STROKE_LINE, 2, true},
    [LUDO_FACADE_STROKE_ELLIPSE] = {SUPPORT_STROKE_ELLIPSE, 2, true},
    [LUDO_FACADE_FILL_TRIANGLE] = {SUPPORT_FILL_TRIANGLE, 2, true},
    [LUDO_FACADE_STROKE_TRIANGLE] = {SUPPORT_STROKE_TRIANGLE, 2, true},
    [LUDO_FACADE_STROKE_SPRITE] = {SUPPORT_STROKE_SPRITE, 2, true},
    [LUDO_FACADE_FILL_SPRITE] = {SUPPORT_FILL_SPRITE, 2, true},
    [LUDO_FACADE_FILL_TEXT] = {SUPPORT_FILL_TEXT, 2, true},
    [LUDO_FACADE_MEASURE_TEXT] = {SUPPORT_MEASURE_TEXT, 1, false},
    [LUDO_FACADE_IMAGE_SIZE] = {SUPPORT_IMAGE_SIZE, 1, false},
    [LUDO_FACADE_READ_PIXELS] = {SUPPORT_READ_PIXELS, 1, true},
    [LUDO_FACADE_IMAGE_VERSION] = {SUPPORT_IMAGE_VERSION, 1, false},
    [LUDO_FACADE_SLICE_IMAGE] = {SUPPORT_SLICE_IMAGE, 2, true},
    [LUDO_FACADE_CREATE_PIXEL_IMAGE] = {SUPPORT_CREATE_PIXEL_IMAGE, 1, true},
    [LUDO_FACADE_GET_PIXELS] = {SUPPORT_GET_PIXELS, 1, true},
    [LUDO_FACADE_RESIZE_IMAGE] = {SUPPORT_RESIZE_IMAGE, 2, true},
    [LUDO_FACADE_DECODE_IMAGE] = {SUPPORT_DECODE_IMAGE, 2, true},
    [LUDO_FACADE_CREATE_TARGET_IMAGE] = {SUPPORT_CREATE_TARGET_IMAGE, 1, true},
    [LUDO_FACADE_DRAW_INTO] = {SUPPORT_DRAW_INTO, 1, true},
    [LUDO_FACADE_SET_CAMERA] = {SUPPORT_SET_CAMERA, 2, true},
    [LUDO_FACADE_TO_WORLD] = {SUPPORT_TO_WORLD, 2, false},
    [LUDO_FACADE_TO_LOGICAL] = {SUPPORT_TO_LOGICAL, 2, false},
    [LUDO_FACADE_PLAY] = {SUPPORT_PLAY, 1, true},
    [LUDO_FACADE_STOP] = {SUPPORT_STOP, 1, false},
    [LUDO_FACADE_STOP_ALL] = {SUPPORT_STOP_ALL, 0, false},
    [LUDO_FACADE_GET_VOICE] = {SUPPORT_GET_VOICE, 1, false},
    [LUDO_FACADE_SET_VOICE] = {SUPPORT_SET_VOICE, 2, true},
    [LUDO_FACADE_CURSOR] = {SUPPORT_CURSOR, 0, false},
    [LUDO_FACADE_SAMPLE_RATE] = {SUPPORT_SAMPLE_RATE, 0, false},
    [LUDO_FACADE_TO_SECONDS] = {SUPPORT_SECONDS, 2, false},
    [LUDO_FACADE_DIRECTION] = {SUPPORT_DIRECTION, 2, true},
    [LUDO_FACADE_BUTTON_DOWN] = {SUPPORT_BUTTON_DOWN, 2, true},
    [LUDO_FACADE_BUTTON_PRESSED] = {SUPPORT_BUTTON_PRESSED, 2, true},
    [LUDO_FACADE_BUTTON_RELEASED] = {SUPPORT_BUTTON_RELEASED, 2, true},
    [LUDO_FACADE_CONNECTED] = {SUPPORT_CONNECTED, 1, true},
    [LUDO_FACADE_GAMEPAD_PRESENT] = {SUPPORT_GAMEPAD_PRESENT, 1, true},
    [LUDO_FACADE_KEY_DOWN] = {SUPPORT_KEY_DOWN, 1, true},
    [LUDO_FACADE_KEY_PRESSED] = {SUPPORT_KEY_PRESSED, 1, true},
    [LUDO_FACADE_KEY_RELEASED] = {SUPPORT_KEY_RELEASED, 1, true},
    [LUDO_FACADE_TEXT] = {SUPPORT_TEXT, 0, true},
    [LUDO_FACADE_LAST_SOURCE] = {SUPPORT_LAST_SOURCE, 0, true},
    [LUDO_FACADE_ANY_PRESSED] = {SUPPORT_ANY_PRESSED, 0, true},
    [LUDO_FACADE_POINTER_POSITION] = {SUPPORT_POINTER_POSITION, 0, true},
    [LUDO_FACADE_POINTER_OVER] = {SUPPORT_POINTER_OVER, 0, true},
    [LUDO_FACADE_POINTER_DOWN] = {SUPPORT_POINTER_DOWN, 1, true},
    [LUDO_FACADE_POINTER_PRESSED] = {SUPPORT_POINTER_PRESSED, 1, true},
    [LUDO_FACADE_POINTER_RELEASED] = {SUPPORT_POINTER_RELEASED, 1, true},
    [LUDO_FACADE_SCROLL] = {SUPPORT_SCROLL, 0, true},
    [LUDO_FACADE_POINTER_MOTION] = {SUPPORT_POINTER_MOTION, 0, true},
    [LUDO_FACADE_SET_CURSOR_VISIBLE] = {SUPPORT_SET_CURSOR_VISIBLE, 1, false},
    [LUDO_FACADE_CURSOR_VISIBLE] = {SUPPORT_CURSOR_VISIBLE, 0, true},
    [LUDO_FACADE_REQUEST_POINTER_LOCK] = {SUPPORT_REQUEST_POINTER_LOCK, 0, false},
    [LUDO_FACADE_RELEASE_POINTER_LOCK] = {SUPPORT_RELEASE_POINTER_LOCK, 0, false},
    [LUDO_FACADE_POINTER_LOCKED] = {SUPPORT_POINTER_LOCKED, 0, true},
    [LUDO_FACADE_RENDER_SCALE] = {SUPPORT_RENDER_SCALE, 0, true},
    [LUDO_FACADE_SET_RENDER_SCALE] = {SUPPORT_SET_RENDER_SCALE, 1, false},
    [LUDO_FACADE_STORAGE_WRITE] = {SUPPORT_STORAGE_WRITE, 2, false},
    [LUDO_FACADE_STORAGE_READ] = {SUPPORT_STORAGE_READ, 1, false},
    [LUDO_FACADE_LIST_FILES] = {SUPPORT_LIST_FILES, 1, false},
    [LUDO_FACADE_LISTED_FILE] = {SUPPORT_LISTED_FILE, 2, true},
    [LUDO_FACADE_READ_FILE] = {SUPPORT_READ_FILE, 2, false},
    [LUDO_FACADE_WRITE_FILE] = {SUPPORT_WRITE_FILE, 3, false},
    [LUDO_FACADE_FILE_VERSION] = {SUPPORT_FILE_VERSION, 2, false},
    [LUDO_FACADE_DELETE_FILE] = {SUPPORT_DELETE_FILE, 2, false},
    [LUDO_FACADE_RENAME_FILE] = {SUPPORT_RENAME_FILE, 3, false},
};

enum { HOST_CALLS = sizeof host_calls / sizeof host_calls[0], HOST_ARGUMENTS = 4 };

static ir_temp call_host(lowering *l, ludo_node_id id, const host_call *call, ir_address to) {
    const layout result = ludo_lower_layout(l, ludo_lower_type_of(l, id), id);
    ir_temp args[HOST_ARGUMENTS];
    size_t count = 0;
    for (ludo_node_id it = ludo_lower_first_argument(l, id); it != 0;
         it = ludo_lower_next_argument(l, id, it)) {
        args[count++] = host_argument(l, it);
    }
    while (count < call->takes) {
        args[count++] = ludo_lower_const(l, IR_I32, 0);
    }
    if (result.scalar == IR_NONE && result.size != 0) {
        args[count++] = ludo_lower_address_of(l, to);
    }
    if (call->takes_node) {
        args[count++] = ludo_lower_const(l, IR_U32, id);
    }
    return ludo_lower_support(l, call->does, result.scalar, args, count);
}

/* ch6 6.4.7.2. The argument is a `?i32`, or an i32 that goes where one is wanted. */
static ir_temp set_keyboard_player(lowering *l, ludo_node_id id, ludo_node_id player) {
    const ludo_type_id type = ludo_lower_type_of(l, player);
    ir_temp args[3];
    if (ludo_lower_base(l, type)->kind == LUDO_TYPE_OPTIONAL) {
        const ir_address at = ludo_lower_slot(l, ludo_lower_layout(l, type, player));
        ludo_lower_into(l, player, type, at);
        args[0] = ludo_lower_load(l, IR_BOOL, at);
        args[1] =
            ludo_lower_load(l, IR_I32, ludo_ir_offset(at, ludo_lower_held_offset(l, type, player)));
    } else {
        args[0] = ludo_lower_const(l, IR_BOOL, 1);
        args[1] = ludo_lower_scalar(l, player);
    }
    args[2] = ludo_lower_const(l, IR_U32, id);
    return ludo_lower_support(l, SUPPORT_SET_KEYBOARD_PLAYER, IR_NONE, args, 3);
}

/* A Color is its four channels, r lowest: written as bytes, and read as one u32. */
static ir_temp color_of(lowering *l, const ir_temp *channels) {
    const ir_address at = ludo_lower_slot(l, (layout){.size = 4, .align = 4});
    for (uint32_t i = 0; i < 4; i++) {
        ludo_lower_store(l, IR_U8, ludo_ir_offset(at, i), channels[i]);
    }
    return ludo_lower_load(l, IR_U32, at);
}

ir_temp ludo_lower_facade_call(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_node_id callee = ludo_lower_first(l, id);
    const uint32_t which = l->facts[callee].index;
    const ludo_node_id first = ludo_lower_first_argument(l, id);
    if (which == LUDO_FACADE_SET_CANVAS) {
        ludo_lower_effect(l, first); /* the window opened with it (ch5 9.4) */
        return 0;
    }
    if (which == LUDO_FACADE_RGB8 || which == LUDO_FACADE_RGBA8) {
        const size_t written = which == LUDO_FACADE_RGB8 ? 3 : 4;
        ir_temp channels[4];
        ludo_node_id it = first;
        for (size_t i = 0; i < written; i++, it = ludo_lower_next_argument(l, id, it)) {
            channels[i] = ludo_lower_scalar(l, it);
        }
        if (written == 3) {
            channels[3] = ludo_lower_const(l, IR_U8, 255);
        }
        return color_of(l, channels);
    }
    if (which == LUDO_FACADE_SET_KEYBOARD_PLAYER) {
        return set_keyboard_player(l, id, first);
    }
    if (which < HOST_CALLS && host_calls[which].does != SUPPORT_FAULT) {
        return call_host(l, id, &host_calls[which], to);
    }
    return ludo_lower_refuse_node(l, id);
}

/* ch5 9.2, ch6 4.8.6, 4.9.10. */
ir_temp ludo_lower_facade_value(lowering *l, ludo_node_id id, ir_address to) {
    const uint32_t which = l->facts[id].index;
    if (which == LUDO_VALUE_CANVAS_SIZE) {
        const ir_temp where = ludo_lower_address_of(l, to);
        return ludo_lower_support(l, SUPPORT_CANVAS_SIZE, IR_NONE, &where, 1);
    }
    return ludo_lower_support(
        l, which == LUDO_VALUE_DEFAULT_FONT ? SUPPORT_DEFAULT_FONT : SUPPORT_DEBUG_IMAGE, IR_U32,
        NULL, 0);
}

void ludo_lower_store_paint(lowering *l, ir_address to, ludo_paint_kind kind, ir_temp value) {
    const ir_temp tag = ludo_lower_const(l, IR_U32, kind);
    ludo_lower_store(l, IR_U32, ludo_ir_offset(to, (uint32_t)offsetof(support_paint, kind)), tag);
    ludo_lower_store(l, IR_U32, ludo_ir_offset(to, (uint32_t)offsetof(support_paint, value)),
                     value);
}

/* What a field is worth that a literal left out (ch6 4.2.9, 4.5.8, 4.7.1, 4.7.3, 5.2.5, 5.2.8). to
   is where the struct is. */
static void store_default(lowering *l, ludo_facade_type type, ludo_facade_field field,
                          ir_address to) {
    const ir_address at = ludo_ir_offset(to, ludo_lower_facade_offset(type, field));
    ir_type of = IR_F32;
    uint64_t bits = 0;
    if (field == LUDO_FIELD_PAINT) { /* a sprite's own image, which was written */
        const uint32_t image = ludo_lower_facade_offset(type, LUDO_FIELD_IMAGE);
        ludo_lower_store_paint(l, at, LUDO_PAINT_TEXTURE,
                               ludo_lower_load(l, IR_U32, ludo_ir_offset(to, image)));
        return;
    }
    if (field == LUDO_FIELD_POSITION) { /* a camera's: the only one with a default */
        const ir_temp where = ludo_lower_address_of(l, at);
        (void)ludo_lower_support(l, SUPPORT_CANVAS_CENTRE, IR_NONE, &where, 1);
        return;
    }
    if (field == LUDO_FIELD_BLEND) {
        of = IR_U8;
        bits = LUDO_BLEND_ALPHA;
    } else if (ludo_facade_field_is_optional(type, field) || field == LUDO_FIELD_LOOPING ||
               field == LUDO_FIELD_FLIP_HORIZONTAL || field == LUDO_FIELD_FLIP_VERTICAL) {
        of = IR_BOOL; /* false; and `none`, which is its tag */
    } else if (field == LUDO_FIELD_SUSTAIN || field == LUDO_FIELD_ZOOM) {
        bits = ludo_f32_cell(1.0f);
    } else if (field == LUDO_FIELD_CUTOFF) {
        bits = ludo_f32_cell(LUDO_DEFAULT_CUTOFF);
    } else if (field == LUDO_FIELD_RESONANCE) {
        bits = ludo_f32_cell(LUDO_DEFAULT_RESONANCE);
    } else if (field == LUDO_FIELD_ANCHOR || field == LUDO_FIELD_ROTATION_ANCHOR) {
        bits = ludo_f32_cell(0.5f);
    }
    const ir_temp value = ludo_lower_const(l, of, bits);
    ludo_lower_store(l, of, at, value);
    if (field == LUDO_FIELD_ANCHOR || field == LUDO_FIELD_ROTATION_ANCHOR) { /* its y too */
        ludo_lower_store(l, of, ludo_ir_offset(at, 4), value);
    }
}

/* Its items are evaluated as they are written, and then the defaults. */
ir_temp ludo_lower_facade_struct(lowering *l, ludo_node_id id, ir_address to) {
    const ludo_facade_type type = ludo_lower_base(l, ludo_lower_type_of(l, id))->facade;
    ludo_node_id item = ludo_lower_first(l, id);
    uint64_t written = 0;
    if ((l->nodes[id].flags & LUDO_AST_PREFIXED) != 0) {
        item = ludo_lower_next(l, item);
    }
    for (; item != 0; item = ludo_lower_next(l, item)) {
        const ludo_facade_field field = (ludo_facade_field)l->facts[item].index;
        const uint32_t at = ludo_lower_facade_offset(type, field);
        ludo_lower_into(l, ludo_lower_first(l, item), ludo_lower_type_of(l, item),
                        ludo_ir_offset(to, at));
        written |= ludo_facade_field_bit(field);
    }
    const uint64_t missing = ludo_facade_types[type].defaulted & ~written;
    for (uint32_t i = 0; i < LUDO_FIELD_COUNT; i++) {
        if ((missing & ludo_facade_field_bit(i)) != 0) {
            store_default(l, type, (ludo_facade_field)i, to);
        }
    }
    return 0;
}
