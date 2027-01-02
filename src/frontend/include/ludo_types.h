/* The type table and the checker's side tables (#130, #143).

   Types are interned in one table per checked program, so two type ids are
   equal exactly when the types are. The primitives sit at fixed ids, which is what
   lets interp/ and a test mint a primitive value without holding the table.

   Every side table is indexed by the program's node id (#130: types are a side
   table keyed by node index, so the tree stays the one thing a formatter, an
   oracle and the interpreter all read). A program node id is its module's base
   plus the node's id in its own file (ludo_module, #146). */
#ifndef LUDO_TYPES_H
#define LUDO_TYPES_H

#include <stddef.h>
#include <stdint.h>

#include "ludo_ast.h"

typedef uint32_t ludo_type_id;

typedef enum ludo_type_kind {
    LUDO_TYPE_NONE, /* slot 0, and the type of a node that has none */
    /* A construct a later band checks. It satisfies every check silently, so
       the parts of the program a band has not reached never report an error,
       and the declaration holding it is marked PENDING rather than CHECKED. */
    LUDO_TYPE_PENDING,
    /* Already reported. Satisfies every check silently, so one mistake is
       reported once. */
    LUDO_TYPE_INVALID,
    LUDO_TYPE_UNIT, /* the result of a function with no return type */
    LUDO_TYPE_BOOL,
    LUDO_TYPE_I8,
    LUDO_TYPE_I16,
    LUDO_TYPE_I32,
    LUDO_TYPE_I64,
    LUDO_TYPE_U8,
    LUDO_TYPE_U16,
    LUDO_TYPE_U32,
    LUDO_TYPE_U64,
    LUDO_TYPE_USIZE,
    LUDO_TYPE_F32,
    LUDO_TYPE_F64,
    LUDO_TYPE_CHAR,
    LUDO_TYPE_STRING,
    LUDO_TYPE_VEC2,   /* ch6 3.2: blessed, two f32 components x and y */
    LUDO_TYPE_IVEC2,  /* ch6 12.3: blessed, two i32 components x and y */
    LUDO_TYPE_TARGET, /* ch6 4.2.1: opaque, and only the runner makes one */

    LUDO_TYPE_STRUCT,    /* decl is the type-decl */
    LUDO_TYPE_ENUM,      /* decl is the type-decl */
    LUDO_TYPE_DISTINCT,  /* decl is the type-decl, 0 for a facade's; inner is the base */
    LUDO_TYPE_PARAM,     /* decl is the generic-param, opaque in the body (ch2 5.2) */
    LUDO_TYPE_VIEW,      /* []inner */
    LUDO_TYPE_ARRAY,     /* [length]inner */
    LUDO_TYPE_LIST,      /* List[inner] */
    LUDO_TYPE_HANDLE,    /* Handle[inner]: opaque, copyable (ch3 10.3) */
    LUDO_TYPE_RANGE,     /* what a..<b yields; inner is its bounds' integer type */
    LUDO_TYPE_REV_RANGE, /* what a>..b yields; inner likewise */
    /* params: what `-> A, B` returns. Not a type of the language (ch3 14.2):
       no annotation names it and no binding holds it, and the checker lets one
       reach only a destructuring binding or a return. */
    LUDO_TYPE_GROUP,
    LUDO_TYPE_OPTIONAL,  /* ?inner: variant 0 is none, variant 1 is some(inner) */
    LUDO_TYPE_FN,        /* params; inner is the result, UNIT when none is written */
    LUDO_TYPE_FALLIBLE,  /* inner rescue error: variant 0 is success(inner), 1 is failure(error) */
    LUDO_TYPE_INTERFACE, /* decl is the type-decl; a constraint only, never a value's type */
    LUDO_TYPE_FACADE,    /* a type the root or the prelude declares; facade says which */
    LUDO_TYPE_TEXTBUF,   /* TextBuf[length] (ch2 17.6); inner is its bytes, [length]u8 */
    LUDO_TYPE_CHARS,     /* what text.chars() yields (ch2 17.7): a view, read as scalars */
    LUDO_TYPE_EXTERN,    /* ch1 5.14: an extern item; extern_class says which */
    LUDO_TYPE_MODULE     /* the name a `use` binds: never a value's type */
} ludo_type_kind;

/* Fixed ids: id N is the primitive of kind N, for every kind up to TARGET. */
#define LUDO_TYPE_ID_OF(kind) ((ludo_type_id)(kind))
#define LUDO_TYPE_FIXED_COUNT ((size_t)LUDO_TYPE_TARGET + 1u)

typedef enum ludo_extern_class {
    LUDO_EXTERN_IMAGE,
    LUDO_EXTERN_FONT,
    LUDO_EXTERN_SHADER,
    LUDO_EXTERN_STORAGE,
    LUDO_EXTERN_FOLDER /* what makes a program a tool (ch5 1.8) */
} ludo_extern_class;

/* The types under `$.` (ch6) and in the prelude (ch3 9) that are no primitive
   and no type constructor, one row each in the checker's table. */
typedef enum ludo_facade_type {
    /* Closed enums: a value is its tag. */
    LUDO_FACADE_STYLE,
    LUDO_FACADE_BLEND,
    LUDO_FACADE_SIDE,
    LUDO_FACADE_BUTTON,
    LUDO_FACADE_KEY,
    LUDO_FACADE_POINTER_BUTTON,
    LUDO_FACADE_SOURCE,
    LUDO_FACADE_WAVEFORM,
    LUDO_FACADE_FILTER_TYPE,
    LUDO_FACADE_DECODE_ERROR,  /* ch6 4.9.16.2 */
    LUDO_FACADE_WRITE_ERROR,   /* ch6 8.4.1 */
    LUDO_FACADE_FILE_ERROR,    /* ch6 8.23 */
    LUDO_FACADE_OUT_OF_MEMORY, /* ch3 9.6 */
    /* Structs: a value has one slot per ludo_facade_field, whichever it is. */
    LUDO_FACADE_RECT,
    LUDO_FACADE_RECT_DESC,
    LUDO_FACADE_RECT_STROKE_DESC,
    LUDO_FACADE_LINE_DESC,
    LUDO_FACADE_ELLIPSE_DESC,
    LUDO_FACADE_ELLIPSE_STROKE_DESC,
    LUDO_FACADE_TRIANGLE_DESC,
    LUDO_FACADE_TRIANGLE_STROKE_DESC,
    LUDO_FACADE_SPRITE_DESC,
    LUDO_FACADE_SPRITE_STROKE_DESC,
    LUDO_FACADE_TEXT_DESC,
    LUDO_FACADE_TEXT_METRICS,
    LUDO_FACADE_CAMERA_DESC,
    LUDO_FACADE_VOICE_DESC,
    LUDO_FACADE_VOICE_PATCH,
    /* A Color is a Paint without a wrapper (ch6 4.3.8.1). */
    LUDO_FACADE_PAINT,
    LUDO_FACADE_COLOR, /* its channels are read, as LUDO_REF_CHANNEL */
    /* Opaque. */
    LUDO_FACADE_VOICE,
    LUDO_FACADE_SCRATCH,
    /* Quantities (ch6 3.7): these are DISTINCT types with no decl. */
    LUDO_FACADE_RADIANS,
    LUDO_FACADE_SECONDS,
    LUDO_FACADE_SAMPLE_FRAMES,
    LUDO_FACADE_TYPE_COUNT
} ludo_facade_type;

/* Every field a facade struct has. A name means one thing in all of them, so
   one numbering serves, and a value's slot for a field its literal left out
   holds the field's default. */
typedef enum ludo_facade_field {
    LUDO_FIELD_POSITION,
    LUDO_FIELD_SIZE,
    LUDO_FIELD_POINT_A,
    LUDO_FIELD_POINT_B,
    LUDO_FIELD_POINT_C,
    LUDO_FIELD_THICKNESS,
    LUDO_FIELD_PAINT,
    LUDO_FIELD_BLEND,
    LUDO_FIELD_IMAGE,
    LUDO_FIELD_ANCHOR,
    LUDO_FIELD_ROTATION_ANCHOR,
    LUDO_FIELD_ZOOM,
    LUDO_FIELD_ANGLE,
    LUDO_FIELD_FLIP_HORIZONTAL,
    LUDO_FIELD_FLIP_VERTICAL,
    LUDO_FIELD_TEXT,
    LUDO_FIELD_FONT,
    LUDO_FIELD_FONT_SIZE,
    LUDO_FIELD_ADVANCE,
    LUDO_FIELD_BOUNDS,
    LUDO_FIELD_WAVEFORM,
    LUDO_FIELD_FREQUENCY,
    LUDO_FIELD_AMPLITUDE,
    LUDO_FIELD_PAN,
    LUDO_FIELD_ATTACK,
    LUDO_FIELD_DECAY,
    LUDO_FIELD_SUSTAIN,
    LUDO_FIELD_RELEASE,
    LUDO_FIELD_PITCH_OFFSET,
    LUDO_FIELD_PITCH_TIME,
    LUDO_FIELD_LOOPING,
    LUDO_FIELD_FILTER,
    LUDO_FIELD_CUTOFF,
    LUDO_FIELD_RESONANCE,
    LUDO_FIELD_DELAY,
    LUDO_FIELD_HOLD,
    LUDO_FIELD_COUNT
} ludo_facade_field;

/* What `$.graphics.Style`'s variants are numbered (ch6 4.2.2). */
typedef enum ludo_style_variant { LUDO_VARIANT_CRISP, LUDO_VARIANT_SMOOTH } ludo_style_variant;

typedef struct ludo_type {
    ludo_type_kind kind;
    ludo_node_id decl;
    ludo_type_id inner;
    ludo_type_id error;         /* FALLIBLE only: the error set, an ENUM or a FACADE's */
    const ludo_type_id *params; /* FN and GROUP */
    size_t param_count;
    uint32_t marks;                 /* FN: bit i is set where parameter i is a `!` one */
    uint64_t length;                /* ARRAY and TEXTBUF */
    ludo_facade_type facade;        /* FACADE, and a DISTINCT with no decl */
    ludo_extern_class extern_class; /* EXTERN only */
} ludo_type;

/* One entry in the instantiation cache (ch2 5.1, 5.3). The cache is keyed by
   (generic declaration, type arguments), and a call to a generic records the
   entry it instantiates. Checking a call needs only the signature (ch2 5.3);
   the entry is what codegen monomorphises and what the evaluator reports. */
typedef struct ludo_instance {
    ludo_node_id decl;
    const ludo_type_id *args; /* one per generic-param, in order */
    size_t arg_count;
    ludo_type_id signature; /* the FN type with the arguments substituted */
} ludo_instance;

/* One `impl` line's discharge of one interface (ch2 6.7.3): the interface
   applied to its written arguments, and per member, in the interface body's
   order, the module-level fn matched to it by name and signature. A generic
   body calls a constraint member; the evaluator finds the instance's impl here
   and calls the discharging function. */
typedef struct ludo_impl {
    ludo_node_id node;      /* the impl declaration */
    ludo_node_id interface; /* the interface's type-decl */
    const ludo_type_id *args;
    size_t arg_count;
    const ludo_node_id *discharge; /* one fn declaration per member */
    size_t member_count;
} ludo_impl;

/* Per top-level declaration. Checking is band-local but declaration collection
   is whole-program (#143, #146): every top-level name is known before any body is
   checked, and a body that reaches a construct no band has checked yet is
   PENDING, never an error. */
typedef enum ludo_check_state {
    LUDO_CHECK_NOT_A_DECLARATION, /* and what a file says of itself: a `use`, a `library` line */
    LUDO_CHECK_CHECKED,
    LUDO_CHECK_PENDING
} ludo_check_state;

/* What a node names, as the name table answers it. */
typedef enum ludo_ref_kind {
    LUDO_REF_NONE,
    LUDO_REF_DECL, /* target: a top-level declaration, of any module */
    /* On a `use`, and on the name it binds where that is written. target: the
       module node it names. The access through it is a DECL. */
    LUDO_REF_MODULE,
    LUDO_REF_LOCAL,     /* target: the param or binding node that defines it */
    LUDO_REF_BINDS,     /* this node defines a local (a binding ident, a binding pattern) */
    LUDO_REF_FIELD,     /* target: the field node, 0 for a facade struct's; index: its position */
    LUDO_REF_COMPONENT, /* a vec2 or ivec2 component; index: 0 for x, 1 for y */
    LUDO_REF_CHANNEL,   /* a Color's channel, only read (ch6 4.3.7.3); index: from 0, r g b a */
    LUDO_REF_VARIANT,   /* target: the variant node, 0 for none/some; index: its tag */
    LUDO_REF_GENERIC,   /* target: the generic-param */
    LUDO_REF_VEC2_NEW,  /* $.vec2, the positional constructor (ch6 3.5) */
    LUDO_REF_IVEC2_NEW, /* $.ivec2, likewise (ch6 12.3) */
    LUDO_REF_PANIC,     /* $.panic (ch6 12.2.6) */
    LUDO_REF_ASSERT,    /* $.assert (ch6 12.2) */
    /* A constraint member called in a generic body (ch2 5.5.1). target: the
       constraint's named-type, whose facts name the interface; index: the
       member's position in the interface body. */
    LUDO_REF_MEMBER,
    LUDO_REF_LEN,            /* .len of a view, an array or a List (ch3 6.10) */
    LUDO_REF_LIST_METHOD,    /* index: a ludo_list_method (ch3 11.13) */
    LUDO_REF_FACADE,         /* the callee of a `$.` call; index: a ludo_facade_call */
    LUDO_REF_FACADE_VARIANT, /* a variant of a FACADE enum, or a pattern that names one; index: its
                                tag */
    LUDO_REF_FACADE_VALUE,   /* a constant under `$.`; index: a ludo_facade_value */
    /* List.from (ch3 11.6). Its call's type is the List in a persist
       initialiser (ch3 11.10), and fallible anywhere else. */
    LUDO_REF_LIST_FROM,
    LUDO_REF_HEAP,        /* the prelude's allocator (ch3 9.12) */
    LUDO_REF_FORMAT,      /* format (ch2 17.5) */
    LUDO_REF_CHARS,       /* text.chars() (ch2 17.7) */
    LUDO_REF_TEXT_METHOD, /* index: a ludo_text_method (ch2 17.6) */
    /* xs.pairs() (ch3 12.4), which is only ever a loop's subject. The loop goes over xs, and
       the call's type is the type of xs. */
    LUDO_REF_PAIRS,
    /* On a call `a.f(b)` that means f(a, b) (ch2 13.1): its first argument is
       its callee's receiver. */
    LUDO_REF_UFCS
} ludo_ref_kind;

/* The calls under `$.` that reach a host or the runner. Each is one row in the
   checker's table and one case in the evaluator's; the node that names it is
   a LUDO_REF_FACADE. */
typedef enum ludo_facade_call {
    LUDO_FACADE_PRINT,
    LUDO_FACADE_SET_CANVAS,
    LUDO_FACADE_RGB8,
    LUDO_FACADE_RGBA8,
    LUDO_FACADE_FILL_RECT,
    LUDO_FACADE_FILL_ELLIPSE,
    LUDO_FACADE_STROKE_RECT,
    LUDO_FACADE_STROKE_LINE,
    LUDO_FACADE_STROKE_ELLIPSE,
    LUDO_FACADE_FILL_TRIANGLE,
    LUDO_FACADE_STROKE_TRIANGLE,
    LUDO_FACADE_FILL_TEXT,
    LUDO_FACADE_FILL_SPRITE,
    LUDO_FACADE_STROKE_SPRITE,
    LUDO_FACADE_MEASURE_TEXT,
    LUDO_FACADE_IMAGE_SIZE,
    LUDO_FACADE_READ_PIXELS,
    LUDO_FACADE_IMAGE_VERSION,
    LUDO_FACADE_SLICE_IMAGE,
    LUDO_FACADE_CREATE_PIXEL_IMAGE,
    LUDO_FACADE_GET_PIXELS,
    LUDO_FACADE_RESIZE_IMAGE,
    LUDO_FACADE_DECODE_IMAGE,
    LUDO_FACADE_CREATE_TARGET_IMAGE,
    LUDO_FACADE_DRAW_INTO,
    LUDO_FACADE_SET_CAMERA,
    LUDO_FACADE_TO_WORLD,
    LUDO_FACADE_TO_LOGICAL,
    LUDO_FACADE_PLAY,
    LUDO_FACADE_STOP,
    LUDO_FACADE_STOP_ALL,
    LUDO_FACADE_GET_VOICE,
    LUDO_FACADE_SET_VOICE,
    LUDO_FACADE_CURSOR,
    LUDO_FACADE_SAMPLE_RATE,
    LUDO_FACADE_TO_SECONDS,
    LUDO_FACADE_DIRECTION,
    LUDO_FACADE_BUTTON_DOWN,
    LUDO_FACADE_BUTTON_PRESSED,
    LUDO_FACADE_BUTTON_RELEASED,
    LUDO_FACADE_CONNECTED,
    LUDO_FACADE_GAMEPAD_PRESENT,
    LUDO_FACADE_KEY_DOWN,
    LUDO_FACADE_KEY_PRESSED,
    LUDO_FACADE_KEY_RELEASED,
    LUDO_FACADE_TEXT,
    LUDO_FACADE_LAST_SOURCE,
    LUDO_FACADE_ANY_PRESSED,
    LUDO_FACADE_POINTER_POSITION,
    LUDO_FACADE_POINTER_OVER,
    LUDO_FACADE_POINTER_DOWN,
    LUDO_FACADE_POINTER_PRESSED,
    LUDO_FACADE_POINTER_RELEASED,
    LUDO_FACADE_SCROLL,
    LUDO_FACADE_POINTER_MOTION,
    LUDO_FACADE_SET_CURSOR_VISIBLE,
    LUDO_FACADE_CURSOR_VISIBLE,
    LUDO_FACADE_REQUEST_POINTER_LOCK,
    LUDO_FACADE_RELEASE_POINTER_LOCK,
    LUDO_FACADE_POINTER_LOCKED,
    LUDO_FACADE_SET_KEYBOARD_PLAYER,
    LUDO_FACADE_RENDER_SCALE,
    LUDO_FACADE_SET_RENDER_SCALE,
    LUDO_FACADE_STORAGE_WRITE,
    LUDO_FACADE_STORAGE_READ,
    LUDO_FACADE_LIST_FILES,
    LUDO_FACADE_LISTED_FILE,
    LUDO_FACADE_READ_FILE,
    LUDO_FACADE_WRITE_FILE,
    LUDO_FACADE_FILE_VERSION,
    LUDO_FACADE_DELETE_FILE,
    LUDO_FACADE_RENAME_FILE
} ludo_facade_call;

/* ch5 9.1: the one canvas. The checker folds it, and a host is built around it. */
#define LUDO_CANVAS_WIDTH 1280.0f
#define LUDO_CANVAS_HEIGHT 720.0f

/* The constants under `$.`, negotiated before the program runs. */
typedef enum ludo_facade_value {
    LUDO_VALUE_CANVAS_SIZE,
    LUDO_VALUE_DEFAULT_FONT,
    LUDO_VALUE_DEBUG_IMAGE
} ludo_facade_value;

/* The List and TextBuf methods the checker types and the evaluator runs. */
typedef enum ludo_list_method {
    LUDO_LIST_SWAP_REMOVE,
    LUDO_LIST_TRUNCATE,
    LUDO_LIST_PUSH,
    LUDO_LIST_RESERVE
} ludo_list_method;

typedef enum ludo_text_method {
    LUDO_TEXT_APPEND,
    LUDO_TEXT_CLEAR,
    LUDO_TEXT_VIEW
} ludo_text_method;

/* One record per node. Absent fields are 0. A `for` whose binding is the
   element itself, because its subject is marked (ch3 12.2), has index 1. A type declaration's
   index is the n of its `#align(n)`, or UINT32_MAX for one that is larger. */
typedef struct ludo_node_fact {
    ludo_type_id type; /* of an expression, a type expression or a declaration */
    ludo_ref_kind ref;
    ludo_node_id target;
    uint32_t index;
    uint32_t instance;      /* call to a generic: 1 + its instance's index */
    ludo_check_state state; /* top-level declarations only */
} ludo_node_fact;

/* Defined in ludo_frontend.h, beside the call that produces it. */
typedef struct ludo_checked_program ludo_checked_program;

#endif /* LUDO_TYPES_H */
