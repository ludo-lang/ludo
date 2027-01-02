/* The interpreter's umbrella header.
 *
 * interp/ declares the host interface and platform/ implements it (#96). This
 * file is that declaration (#133), and it is the whole of it: #130 fixes one
 * umbrella header per library, so the host surface does not get a second one.
 *
 * The shape, in five sentences:
 *
 *   1. driver/ owns the frame loop. Nothing here starts, presents or pumps;
 *      the evaluator is called once per frame and returns. A library that owns
 *      the loop owns the process, and ADR-0020 forbids that.
 *   2. Ambient per-frame reads are DATA, not entry points. ch6 6.8.1 mandates
 *      that input is latched once before the frame entry runs, so
 *      $.input.direction() answers out of ludo_frame_input rather than calling
 *      the host; the same holds for $.time.now and $.video.render_scale.
 *      Constants (canvas size, default font, debug image, sample rate, the
 *      resolved asset and storage ids) are negotiated once, at host creation.
 *   3. The vtable is flat. The five facades are a spec grouping (ch6 1.6), not
 *      an implementation one.
 *   4. Only POD mirrors cross. platform/ compiles without knowing that an
 *      interpreter value exists; the evaluator marshals at the boundary.
 *   5. Handles are uint32_t, minted by the host, and 0 is never valid.
 *
 * What is deliberately absent, named so that an omission is never mistaken for
 * an oversight: ch6 5.2.1's
 * get and underruns, and ch6 5.4.4's Clip with its loop region and
 * direction; push and free_space (ch6 5.5); text (ch6 6.5.6); and
 * fullscreen (ch6 7). Each is an additive change to this header; none of them is
 * on the way to running reference.ludo, which is what this map is for.
 */
#ifndef LUDO_INTERP_H
#define LUDO_INTERP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* #130: interp/ includes the AST and the type table directly. */
#include "ludo_arena.h"
#include "ludo_frontend.h"

const char *ludo_interp_version(void);

/* ---------------------------------------------------------------------- */
/* Handles                                                                 */
/* ---------------------------------------------------------------------- */

/* Host-minted, opaque to the evaluator, and comparable. ch5 8.3 has the runner
   resolve and decode every declared asset before top level runs, so by the time
   the evaluator exists these ids already do. */
typedef uint32_t ludo_image_id;
typedef uint32_t ludo_font_id;
typedef uint32_t ludo_storage_id;
typedef uint32_t ludo_voice_id;
typedef uint32_t ludo_target_id;
typedef uint32_t ludo_folder_id;

/* Reserved on every handle type. A stub host has a spelling before anything
   argues about what it should return (#134). */
#define LUDO_HANDLE_NONE 0u

/* ---------------------------------------------------------------------- */
/* Value mirrors (ch6 3, ch6 4.3, ch6 4.5)                                 */
/* ---------------------------------------------------------------------- */

typedef struct {
    float x;
    float y;
} ludo_vec2;

typedef struct {
    ludo_vec2 position;
    ludo_vec2 size;
} ludo_rect;

/* ch6 4.3.1: Paint is a sum of exactly two variants, and a pattern is not a
   third one -- it is Mapping.tile. */
typedef enum { LUDO_MAPPING_STRETCH, LUDO_MAPPING_TILE } ludo_mapping;

typedef enum { LUDO_PAINT_COLOR, LUDO_PAINT_TEXTURE } ludo_paint_kind;

typedef struct {
    ludo_image_id image;
    ludo_mapping mapping;
    ludo_vec2 offset;
} ludo_texture;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} ludo_color;

typedef struct {
    ludo_paint_kind kind;
    ludo_color color;     /* kind == LUDO_PAINT_COLOR */
    ludo_texture texture; /* kind == LUDO_PAINT_TEXTURE */
} ludo_paint;

/* ch6 4.4.8: closed at three, with no none and no opaque member. */
typedef enum { LUDO_BLEND_ALPHA, LUDO_BLEND_ADDITIVE, LUDO_BLEND_MULTIPLY } ludo_blend;

/* ch6 4.5.1: one descriptor type per call, never a shared one whose live
   fields depend on the receiving call. ch6 4.5.5: strokes repeat their fill
   descriptor's fields flat rather than nesting. */
typedef struct {
    ludo_vec2 position;
    ludo_vec2 size;
    ludo_paint paint;
    ludo_blend blend;
} ludo_rect_desc;

typedef struct {
    ludo_vec2 position;
    ludo_vec2 size;
    float thickness;
    ludo_paint paint;
    ludo_blend blend;
} ludo_rect_stroke_desc;

/* ch6 4.5.3: a line's ends are named as a triangle's corners are (ADR-0063). */
typedef struct {
    ludo_vec2 point_a;
    ludo_vec2 point_b;
    float thickness;
    ludo_paint paint;
    ludo_blend blend;
} ludo_line_desc;

typedef struct {
    ludo_vec2 position;
    ludo_vec2 size;
    ludo_paint paint;
    ludo_blend blend;
} ludo_ellipse_desc;

typedef struct {
    ludo_vec2 position;
    ludo_vec2 size;
    float thickness;
    ludo_paint paint;
    ludo_blend blend;
} ludo_ellipse_stroke_desc;

/* Its points may go round either way. */
typedef struct {
    ludo_vec2 point_a;
    ludo_vec2 point_b;
    ludo_vec2 point_c;
    ludo_paint paint;
    ludo_blend blend;
} ludo_triangle_desc;

typedef struct {
    ludo_vec2 point_a;
    ludo_vec2 point_b;
    ludo_vec2 point_c;
    float thickness;
    ludo_paint paint;
    ludo_blend blend;
} ludo_triangle_stroke_desc;

typedef struct {
    ludo_image_id image;
    ludo_vec2 position;
    ludo_vec2 size;
    ludo_vec2 anchor;
    ludo_vec2 rotation_anchor;
    float angle; /* Radians */
    bool flip_horizontal;
    bool flip_vertical;
    ludo_paint paint;
    ludo_blend blend;
} ludo_sprite_desc;

/* Flat in the language (ch6 4.5.5), and one inside the other here, so that a host asks both calls'
   sprites the same questions with the same code. */
typedef struct {
    ludo_sprite_desc sprite;
    float thickness;
} ludo_sprite_stroke_desc;

/* ch6 4.2.9: what a target shows. */
typedef struct {
    ludo_vec2 position; /* the world point at the centre of the canvas, or of the picture */
    float zoom;
    float angle; /* Radians; of the camera, so the world appears to turn the other way */
} ludo_camera;

/* ch6 4.8.7: text is []u8, not a string -- what a program draws is not
   necessarily a literal. The bytes are the evaluator's and are valid only for
   the duration of the call. */
typedef struct {
    const uint8_t *text;
    size_t text_len;
    ludo_font_id font;
    float font_size;
    ludo_vec2 position;
    ludo_vec2 anchor;
    ludo_paint paint;
    ludo_blend blend;
} ludo_text_desc;

/* ch6 4.8.3: exactly two quantities, in logical units, kerned (4.8.4). */
typedef struct {
    float advance;
    ludo_rect bounds;
} ludo_text_metrics;

/* ch6 4.2.2: a closed pair carried as ONE token, not two independent fields.
   crisp is no anti-aliasing and nearest sampling at every scale (4.2.3); smooth
   is anti-aliasing and linear sampling. crisp is the default, and is first here
   so that the default is the zero value. */
typedef enum { LUDO_STYLE_CRISP, LUDO_STYLE_SMOOTH } ludo_style;

/* ch6 5.4.3: closed. */
typedef enum {
    LUDO_WAVEFORM_SINE,
    LUDO_WAVEFORM_SQUARE,
    LUDO_WAVEFORM_TRIANGLE,
    LUDO_WAVEFORM_SAW,
    LUDO_WAVEFORM_NOISE
} ludo_waveform;

/* ch6 5.10.1. */
typedef enum { LUDO_FILTER_LOWPASS, LUDO_FILTER_HIGHPASS, LUDO_FILTER_BANDPASS } ludo_filter_type;

/* ch6 5.4.1: the amplitude envelope is ADSR -- attack time, decay time, sustain
   level, release time. ch6 5.3.7 makes the release the note-off, which is why a
   voice with one runs it rather than stop's ramp. */
typedef struct {
    float attack;  /* seconds */
    float decay;   /* seconds */
    float sustain; /* level, 0..1 */
    float release; /* seconds */
} ludo_adsr;

/* ch6 5.4.2: a two-number decay-to-target, explicitly NOT a second ADSR. The
   clause used to say three and list "start offset, time, linear curve", which
   is two numbers and a mandated shape; transcribing it here is what found that,
   and the clause was repaired rather than this struct grown (4b7f216). The
   curve is linear by mandate, so it is not a field. */
typedef struct {
    float start_offset; /* Hz, added to frequency at note-on */
    float time;         /* seconds to reach the target */
} ludo_pitch_envelope;

/* ch6 5.4.3: a voice carries frequency, amplitude, an amplitude envelope, a
   pitch envelope, and one-shot or loop. */
typedef struct {
    ludo_waveform waveform;
    float frequency;
    float amplitude;
    float pan;
    ludo_adsr amplitude_envelope;
    ludo_pitch_envelope pitch_envelope;
    bool looping;
    bool has_filter;
    ludo_filter_type filter;
    float cutoff;    /* Hz */
    float resonance; /* Q */
    float delay;     /* seconds of silence before note-on (ch6 5.4.9) */
    bool has_hold;
    float hold; /* seconds from the end of the attack to the note-off (ch6 5.4.10) */
} ludo_voice_desc;

/* ch6 5.2.5: one call with a patch whose absent fields mean unchanged, which is
   what the has_ flags carry across a language with no optionals. */
typedef struct {
    bool has_frequency;
    float frequency;
    bool has_amplitude;
    float amplitude;
    bool has_pan;
    float pan;
    bool has_filter;
    ludo_filter_type filter;
    bool has_cutoff;
    float cutoff;
    bool has_resonance;
    float resonance;
} ludo_voice_patch;

/* ---------------------------------------------------------------------- */
/* Failure                                                                 */
/* ---------------------------------------------------------------------- */

/* Host failures only. Program errors are diagnostics, on frontend/'s channel
   (#130), and this header has no errno (#131). Every entry point that cannot
   fail returns void or its value directly, so a call site never checks
   something the spec says cannot happen.

   There is deliberately no device-unavailable status. ch6 8.11: IO failure --
   disk full, quota denied, storage evicted -- happens after the call returns
   and the program never learns of it, so there is no status channel for it to
   arrive on. An enumerator no entry point can return would pre-authorise a
   second failure mode the spec refuses. */
typedef enum {
    LUDO_HOST_OK,
    LUDO_HOST_ERR_OVERSIZE,  /* ch6 8.10: the one storage failure a program sees */
    LUDO_HOST_ERR_INCOMPLETE /* a vtable member or a constant is missing */
} ludo_host_status;

/* What decode_image answers. After LUDO_DECODE_OK they are $.graphics.DecodeError's variants, in
   its order (ch6 4.9.16.2), and then what is a bug. */
typedef enum {
    LUDO_DECODE_OK,
    LUDO_DECODE_MALFORMED,
    LUDO_DECODE_OVERSIZE,
    LUDO_DECODE_NO_MEMORY,
    LUDO_DECODE_NO_PIXEL_IMAGE /* any other image, and a slice */
} ludo_decode_status;

/* The variant of DecodeError that a failure is. */
static inline uint32_t ludo_decode_error_of(ludo_decode_status failed) {
    return (uint32_t)failed - 1u;
}

/* What a call about a tool's folder answers. After LUDO_FILE_OK they are $.storage.FileError's
   variants, in its order (ch6 8.23). */
typedef enum {
    LUDO_FILE_OK,
    LUDO_FILE_MISSING,
    LUDO_FILE_OUTSIDE,
    LUDO_FILE_FAILED,
    LUDO_FILE_NO_MEMORY
} ludo_file_status;

/* The variant of FileError that a failure is. */
static inline uint32_t ludo_file_error_of(ludo_file_status failed) { return (uint32_t)failed - 1u; }

/* ---------------------------------------------------------------------- */
/* Negotiated once, at host creation                                       */
/* ---------------------------------------------------------------------- */

/* Reads with no per-frame variation. ch5 9.2 folds canvas_size at compile time
   and it is repeated here because platform/ has to letterbox against it; ch6
   4.8.6 identifies the default font by name, version and hash, which is the
   host's business and reaches the evaluator as an id.

   The declared assets and storage slots resolve here too: ch5 8.4 makes a
   missing asset a fault at top level, so driver/ resolves them before the host
   is built and startup failure never enters this header. */
typedef struct {
    const char *name; /* as written in the program's extern declaration */
    ludo_image_id id;
    /* Which declaration, as a program node id: two modules may each declare a
       `rock` (ch5 8.2). 0 is the entry file's item of that name. */
    ludo_node_id decl;
    /* The file the host looked for, and why it is not there or not an image, for the
       report of an id that is LUDO_HANDLE_NONE (ch5 6.5.1). Either may be NULL. */
    const char *path;
    const char *problem;
} ludo_image_binding;

typedef struct {
    const char *name;
    ludo_storage_id id;
    ludo_node_id decl; /* likewise */
} ludo_storage_binding;

typedef struct {
    ludo_vec2 canvas_size;

    /* $.graphics.set_canvas(<style>). ch5 9.3 makes it a top-level statement
       and 9.4 makes it immutable for the process's life -- a second call is
       rejected -- so it is negotiated once and never an entry point. The caller
       reads it from the program (ludo_program_style). ch6 7.15
       makes it the host's business: crisp stays nearest and smooth stays linear
       for how draws sample their textures, at whatever rate. */
    ludo_style style;

    ludo_font_id default_font;
    ludo_image_id debug_image;
    ludo_target_id screen;
    int32_t sample_rate;   /* ch6 5.2.1: a device fact, fixed for the run */
    int32_t largest_image; /* ch6 4.9.3.1, 4.12.2: what a program makes: either side's most, in
                              pixels */

    const ludo_image_binding *images;
    size_t image_count;
    const ludo_storage_binding *storage_slots;
    size_t storage_slot_count;

    /* The folder that a tool was started on, which is what its one folder item names (ch6 8.19).
       LUDO_HANDLE_NONE for a program that was started on none. */
    ludo_folder_id folder;

    /* Which of the program's allocating calls finds no memory, counted from 1 in
       the order they run; 0, a real host's answer, is none of them. Every such
       call may fail, whatever was reserved (ch3 11.6), and a test has no other
       way to see one that does. Only that call fails. */
    size_t failing_allocation;
} ludo_host_constants;

/* ---------------------------------------------------------------------- */
/* Latched once per frame, before the frame entry runs                     */
/* ---------------------------------------------------------------------- */

/* ch6 6.2.1: twelve ordinals, fixed by prominence (6.2.3), never hardware
   nouns. Held as bit positions in the masks below -- which is not the integer
   index 6.2.5 bans from the facade, because nothing here is the facade. */
typedef enum {
    LUDO_BUTTON_ONE,
    LUDO_BUTTON_TWO,
    LUDO_BUTTON_THREE,
    LUDO_BUTTON_FOUR,
    LUDO_BUTTON_FIVE,
    LUDO_BUTTON_SIX,
    LUDO_BUTTON_SEVEN,
    LUDO_BUTTON_EIGHT,
    LUDO_BUTTON_NINE,
    LUDO_BUTTON_TEN,
    LUDO_BUTTON_ELEVEN,
    LUDO_BUTTON_TWELVE,
    LUDO_BUTTON_COUNT
} ludo_button;

/* ch6 6.5.2.1: closed. A key that is not here never reaches the latch. */
typedef enum {
    LUDO_KEY_A,
    LUDO_KEY_B,
    LUDO_KEY_C,
    LUDO_KEY_D,
    LUDO_KEY_E,
    LUDO_KEY_F,
    LUDO_KEY_G,
    LUDO_KEY_H,
    LUDO_KEY_I,
    LUDO_KEY_J,
    LUDO_KEY_K,
    LUDO_KEY_L,
    LUDO_KEY_M,
    LUDO_KEY_N,
    LUDO_KEY_O,
    LUDO_KEY_P,
    LUDO_KEY_Q,
    LUDO_KEY_R,
    LUDO_KEY_S,
    LUDO_KEY_T,
    LUDO_KEY_U,
    LUDO_KEY_V,
    LUDO_KEY_W,
    LUDO_KEY_X,
    LUDO_KEY_Y,
    LUDO_KEY_Z,
    LUDO_KEY_DIGIT_0,
    LUDO_KEY_DIGIT_1,
    LUDO_KEY_DIGIT_2,
    LUDO_KEY_DIGIT_3,
    LUDO_KEY_DIGIT_4,
    LUDO_KEY_DIGIT_5,
    LUDO_KEY_DIGIT_6,
    LUDO_KEY_DIGIT_7,
    LUDO_KEY_DIGIT_8,
    LUDO_KEY_DIGIT_9,
    LUDO_KEY_SPACE,
    LUDO_KEY_MINUS,
    LUDO_KEY_EQUALS,
    LUDO_KEY_PLUS,
    LUDO_KEY_LEFT_BRACKET,
    LUDO_KEY_RIGHT_BRACKET,
    LUDO_KEY_BACKSLASH,
    LUDO_KEY_SEMICOLON,
    LUDO_KEY_APOSTROPHE,
    LUDO_KEY_BACKTICK,
    LUDO_KEY_COMMA,
    LUDO_KEY_PERIOD,
    LUDO_KEY_SLASH,
    LUDO_KEY_ESCAPE,
    LUDO_KEY_ENTER,
    LUDO_KEY_TAB,
    LUDO_KEY_BACKSPACE,
    LUDO_KEY_INSERT,
    LUDO_KEY_DELETE,
    LUDO_KEY_HOME,
    LUDO_KEY_END_KEY,
    LUDO_KEY_PAGE_UP,
    LUDO_KEY_PAGE_DOWN,
    LUDO_KEY_UP,
    LUDO_KEY_DOWN,
    LUDO_KEY_LEFT,
    LUDO_KEY_RIGHT,
    LUDO_KEY_LEFT_SHIFT,
    LUDO_KEY_RIGHT_SHIFT,
    LUDO_KEY_LEFT_CONTROL,
    LUDO_KEY_RIGHT_CONTROL,
    LUDO_KEY_LEFT_ALT,
    LUDO_KEY_RIGHT_ALT,
    LUDO_KEY_LEFT_SUPER,
    LUDO_KEY_RIGHT_SUPER,
    LUDO_KEY_F1,
    LUDO_KEY_F2,
    LUDO_KEY_F3,
    LUDO_KEY_F4,
    LUDO_KEY_F5,
    LUDO_KEY_F6,
    LUDO_KEY_F7,
    LUDO_KEY_F8,
    LUDO_KEY_F9,
    LUDO_KEY_F10,
    LUDO_KEY_F11,
    LUDO_KEY_F12,
    LUDO_KEY_CAPS_LOCK,
    LUDO_KEY_NUM_LOCK,
    LUDO_KEY_SCROLL_LOCK,
    LUDO_KEY_PRINT_SCREEN,
    LUDO_KEY_PAUSE,
    LUDO_KEY_MENU,
    LUDO_KEY_KEYPAD_0,
    LUDO_KEY_KEYPAD_1,
    LUDO_KEY_KEYPAD_2,
    LUDO_KEY_KEYPAD_3,
    LUDO_KEY_KEYPAD_4,
    LUDO_KEY_KEYPAD_5,
    LUDO_KEY_KEYPAD_6,
    LUDO_KEY_KEYPAD_7,
    LUDO_KEY_KEYPAD_8,
    LUDO_KEY_KEYPAD_9,
    LUDO_KEY_KEYPAD_ADD,
    LUDO_KEY_KEYPAD_SUBTRACT,
    LUDO_KEY_KEYPAD_MULTIPLY,
    LUDO_KEY_KEYPAD_DIVIDE,
    LUDO_KEY_KEYPAD_DECIMAL,
    LUDO_KEY_KEYPAD_ENTER,
    LUDO_KEY_INTL_BACKSLASH,
    LUDO_KEY_INTL_RO,
    LUDO_KEY_INTL_YEN,
    LUDO_KEY_COUNT
} ludo_key;

typedef struct {
    bool down[LUDO_KEY_COUNT];     /* level */
    bool pressed[LUDO_KEY_COUNT];  /* edge, exactly this frame */
    bool released[LUDO_KEY_COUNT]; /* edge, exactly this frame */
} ludo_key_input;

/* ch6 6.6.1's PointerButton, numbered as its declaration lists them. */
typedef enum {
    LUDO_POINTER_LEFT,
    LUDO_POINTER_MIDDLE,
    LUDO_POINTER_RIGHT,
    LUDO_POINTER_BUTTON_COUNT
} ludo_pointer_button;

/* The buttons are masks, 1u << LUDO_POINTER_LEFT and so on. */
typedef struct {
    ludo_vec2 position; /* ch6 6.4.9, 6.4.10: in canvas points, and outside the canvas in a bar */
    ludo_vec2 scroll;   /* ch6 6.4.12: since the frame before, y down */
    ludo_vec2 motion;   /* ch6 6.4.11.1: in canvas points, since the frame before */
    bool over;          /* the canvas */
    bool locked;        /* ch6 6.4.11.2: what is true, and not what was asked for */
    bool cursor_hidden; /* ch6 6.4.11.3: as the program last set it */
    uint8_t down;       /* level */
    uint8_t pressed;    /* edge, exactly this frame */
    uint8_t released;   /* edge, exactly this frame */
} ludo_pointer_input;

/* ch6 6.6.1's Source, likewise. Zero is what a program reads before any input. */
typedef enum { LUDO_SOURCE_KEYBOARD, LUDO_SOURCE_MOUSE, LUDO_SOURCE_GAMEPAD } ludo_source;

/* ch6 6.4.4: slots, not devices, fixed at four. */
#define LUDO_PLAYER_COUNT 4

/* ch6 6.4.7.2: the keyboard is no player's. */
#define LUDO_NO_PLAYER (-1)

/* ch6 7.11's grid: sixteenths, floor 0.25, ceiling 1.0 -- thirteen values. */
#define LUDO_RENDER_SCALE_STEPS 16
#define LUDO_RENDER_SCALE_MIN 0.25f
#define LUDO_RENDER_SCALE_MAX 1.0f

/* The four ways of a d-pad, which is a direction and no Button, in the bits that a mask of
   buttons leaves free. */
enum {
    LUDO_PAD_LEFT = 1u << LUDO_BUTTON_COUNT,
    LUDO_PAD_RIGHT = LUDO_PAD_LEFT << 1,
    LUDO_PAD_UP = LUDO_PAD_LEFT << 2,
    LUDO_PAD_DOWN = LUDO_PAD_LEFT << 3
};

/* ch6 6.4.5, 6.4.6: an absent device is present and idle, so every slot is
   always readable and unplugging does not renumber. */
typedef struct {
    ludo_vec2 direction_left;
    ludo_vec2 direction_right;
    uint16_t down;     /* level */
    uint16_t pressed;  /* edge, exactly this frame */
    uint16_t released; /* edge, exactly this frame */
    uint16_t moved;    /* 6.4.7.3: buttons that keys held at the latch before, or did not, only
                          because the keyboard was another player's then */
    /* The same of its gamepad alone, with the d-pad: a key of the keyboard's hides none of
       these (ch6 6.6.5). */
    uint16_t pad_down;
    uint16_t pad_pressed;
    bool connected; /* 6.4.8: has produced input */
    bool gamepad;   /* 6.4.6.1: there is one in this slot */
} ludo_player_input;

/* ch6 6.8.1: latched once by driver/ before the frame entry, so two reads in
   one frame cannot disagree. A function pointer for direction() would be a spec
   violation waiting to be written, which is why this is a struct.

   6.4.2 puts the edge state on the runner: driver/ computes pressed and
   released against the previous frame, and platform/ reports levels, and in moved
   what of the previous ones the keyboard took along to another player. */
typedef struct {
    ludo_player_input players[LUDO_PLAYER_COUNT];
    ludo_key_input keys;
    ludo_pointer_input pointer;
    ludo_source source; /* ch6 6.6.3 */

    /* ch6 6.5.6: UTF-8, the host's, and good until the next latch. NULL is none. */
    const uint8_t *text;
    size_t text_length;

    /* ch6 7.11: the quantised grid value the host actually applied, never the
       argument a previous frame passed to set_render_scale. Thirteen legal
       values; ludo_quantise_render_scale is what produces them. */
    float render_scale;

    /* $.time.now, as Seconds. Carried at double width because the host measures a
       monotonic clock and Seconds is an f64 (ch6 3.7.1); a float seconds counter
       loses its frame resolution after a few hours of uptime. */
    double now_seconds;
} ludo_frame_input;

/* ---------------------------------------------------------------------- */
/* The host vtable                                                         */
/* ---------------------------------------------------------------------- */

/* Flat, and every member is required: ludo_host_check rejects a partial vtable
   at wiring time rather than mid-frame, so "the empty host" is something a
   caller states rather than something it gets by omitting a member (#134). */
typedef enum ludo_resized {
    LUDO_RESIZED,
    LUDO_RESIZED_NO_MEMORY,
    LUDO_RESIZED_NO_PIXEL_IMAGE /* any other image, and a slice */
} ludo_resized;

typedef struct ludo_host {
    void *context; /* platform/'s own state; the evaluator never reads it */

    /* ch6 4.2.9: for every drawing call that follows it in the frame. The evaluator has checked
       it (4.2.9.4). A host begins each target with ludo_camera_identity (ch5 3.8). Nothing else
       sees it: what measure_text answers and where the pointer is do not change. */
    void (*set_camera)(void *context, ludo_target_id target, const ludo_camera *camera);

    /* $.graphics -- the ten drawing calls (ch6 4.4.1). ch6 4.2.6:
       the target is a parameter and there is no $.graphics.screen() to fetch it. */
    void (*fill_rect)(void *context, ludo_target_id target, const ludo_rect_desc *desc);
    void (*fill_ellipse)(void *context, ludo_target_id target, const ludo_ellipse_desc *desc);
    void (*stroke_rect)(void *context, ludo_target_id target, const ludo_rect_stroke_desc *desc);
    void (*stroke_line)(void *context, ludo_target_id target, const ludo_line_desc *desc);
    void (*stroke_ellipse)(void *context, ludo_target_id target,
                           const ludo_ellipse_stroke_desc *desc);
    void (*fill_triangle)(void *context, ludo_target_id target, const ludo_triangle_desc *desc);
    void (*stroke_triangle)(void *context, ludo_target_id target,
                            const ludo_triangle_stroke_desc *desc);
    void (*fill_text)(void *context, ludo_target_id target, const ludo_text_desc *desc);
    void (*fill_sprite)(void *context, ludo_target_id target, const ludo_sprite_desc *desc);
    void (*stroke_sprite)(void *context, ludo_target_id target,
                          const ludo_sprite_stroke_desc *desc);

    /* ch6 4.8.1: pure, takes no target, and takes the same descriptor fill_text
       does. It needs real font metrics, so it is a query answered synchronously
       with a value the program branches on -- one of the three the latch could
       not remove. */
    ludo_text_metrics (*measure_text)(void *context, const ludo_text_desc *desc);

    /* ch6 4.9.8, 4.9.12. image_size: in pixels, of a slice too. slice_image: the image that is this
       part of the other, by another id; the evaluator has checked that it is inside, and of whole
       pixels (4.9.8.1). LUDO_HANDLE_NONE when there is no memory. The same part has the same id
       each time, so a program may ask for it in every frame (ludo_slices). An id stays good for as
       long as the host does, whatever is read again behind the image (ch5 8.6). */
    ludo_vec2 (*image_size)(void *context, ludo_image_id image);
    ludo_image_id (*slice_image)(void *context, ludo_image_id image, const ludo_rect *region);

    /* ch6 4.9.13, 4.9.14. read_pixels: writes them to out, which has room for as many as
       image_size says, row after row from the top, 0xAARRGGBB with straight alpha. A slice's pixel
       that its image no longer has is 0. False for a target image or a slice of one, which only
       the device has. It uploads nothing. image_version: 1 at first, and one more each time that
       another picture shows behind a declared image or its slices (ch5 8.6). */
    bool (*read_pixels)(void *context, ludo_image_id image, uint32_t *out);
    uint32_t (*image_version)(void *context, ludo_image_id image);

    /* ch6 4.9.3 to 4.9.7, 4.9.15, 4.9.16. create_pixel_image: an image whose pixels the program
       writes, all see-through at first, which stays as create_target_image's does; LUDO_HANDLE_NONE
       when there is no memory. get_pixels: those pixels, as read_pixels gives them but without gaps
       and the host's own; NULL for any other image, and for a slice. They stay there while the
       image has this size, and what was lent is there to the frame's end also after another one, or
       for the run if top level asked for it. Asking says that they may change. What an image shows
       in a frame is settled at its first drawing call there, or at the end: the host takes the
       pixels then, if they changed, and so once a frame at most. What changes later shows in the
       next. resize_image: another size, and see-through. decode_image: the picture in a PNG's
       bytes, and its size, as get_pixels would then have it written. Neither changes anything if it
       does not succeed. image_behind: the one that a slice is of, and any other image itself. */
    ludo_image_id (*create_pixel_image)(void *context, int32_t width, int32_t height);
    uint32_t *(*get_pixels)(void *context, ludo_image_id image);
    ludo_resized (*resize_image)(void *context, ludo_image_id image, int32_t width, int32_t height);
    ludo_decode_status (*decode_image)(void *context, ludo_image_id image, const uint8_t *bytes,
                                       size_t len);
    ludo_image_id (*image_behind)(void *context, ludo_image_id image);

    /* ch6 4.12. create_target_image: an image to draw into, which stays until the program ends,
       and through a reload of it; LUDO_HANDLE_NONE when there is no memory. The evaluator has
       checked the size, and that no frame runs. draw_into: the target that draws into it, for this
       frame, or LUDO_HANDLE_NONE for an image that is none of those. The first in a frame empties
       the picture, and gives the target the identity as its camera. draws_itself: whether the image
       is what this target draws into, or a part of it. */
    ludo_image_id (*create_target_image)(void *context, int32_t width, int32_t height);
    ludo_target_id (*draw_into)(void *context, ludo_image_id image);
    bool (*draws_itself)(void *context, ludo_target_id target, ludo_image_id image);

    /* $.audio. ch6 5.1.3: play returns a handle and never absence -- there is no
       voice cap, no stealing policy and no exhaustion to report. */
    ludo_voice_id (*play)(void *context, const ludo_voice_desc *desc);
    void (*stop)(void *context, ludo_voice_id voice);
    void (*stop_all)(void *context); /* ch6 5.3.5.1: a voice in its release too */
    /* ch6 5.2.4: whether the handle still names a voice. */
    bool (*voice_is_live)(void *context, ludo_voice_id voice);
    void (*set_voice)(void *context, ludo_voice_id voice, const ludo_voice_patch *patch);

    /* ch6 5.2.6: SampleFrames, and converting it takes the device rate as an
       argument so a stale-rate division is unspellable. The second query the
       latch could not remove: it advances within a frame. */
    uint64_t (*audio_cursor)(void *context);

    /* $.video. The getter is in ludo_frame_input; only the write is here. */
    void (*set_render_scale)(void *context, float scale);

    /* $.input. Like it, each is seen in the next latch. ch6 6.4.11: a request may come to nothing,
       at once or after some frames, and nobody is told but by the latch. */
    void (*set_cursor_visible)(void *context, bool visible);
    void (*request_pointer_lock)(void *context);
    void (*release_pointer_lock)(void *context);
    /* ch6 6.4.7.2: 0 to 3, or LUDO_NO_PLAYER. */
    void (*set_keyboard_player)(void *context, int player);

    /* $.storage. ch6 8.8: never blocks and reports no completion. ch6 8.10:
       oversize is the one failure the program can see, which is what the
       status is for. */
    ludo_host_status (*storage_write)(void *context, ludo_storage_id slot, const uint8_t *bytes,
                                      size_t len);
    /* False for a slot never written (ch6 8.6), else what it holds, the last write
       of this run included (8.13). The bytes are the host's, and only good until
       its next entry point is called. */
    bool (*storage_read)(void *context, ludo_storage_id slot, const uint8_t **bytes, size_t *len);

    /* A tool's folder (ch6 8.21 to 8.24). The three finish before they return. list_files takes a
       listing: the path of every file that is no dot file and in no dot folder, from the folder,
       with a `/` between names, in the order of their bytes, and through no link. It stays as it
       is until the next one that succeeds. listed_file: how many it has, 0 before the first; an
       index below that sets *path. read_file: ludo_file_path_status has the last word on what it
       refuses, and a link that leads out is LUDO_FILE_OUTSIDE. The bytes of both are the host's,
       and only good until its next entry point is called. */
    ludo_file_status (*list_files)(void *context, ludo_folder_id folder, size_t *count);
    size_t (*listed_file)(void *context, ludo_folder_id folder, size_t index, const uint8_t **path,
                          size_t *len);
    ludo_file_status (*read_file)(void *context, ludo_folder_id folder, const uint8_t *path,
                                  size_t path_len, const uint8_t **bytes, size_t *len);

    /* And writing in it (ch6 8.26, 8.27). write_file makes the file, and the folders of its path,
       where there are none; unless it is LUDO_FILE_OK, the file holds what it held. A path that is
       LUDO_FILE_OUTSIDE for reading is so for writing; one that a folder has is LUDO_FILE_FAILED.
       file_version: never 0, and greater than every one before it for this path once the file
       there was changed, by write_file or by anyone else. */
    ludo_file_status (*write_file)(void *context, ludo_folder_id folder, const uint8_t *path,
                                   size_t path_len, const uint8_t *bytes, size_t len);
    ludo_file_status (*file_version)(void *context, ludo_folder_id folder, const uint8_t *path,
                                     size_t path_len, uint64_t *version);
    /* ch6 8.28, 8.29. Of a file that read_file would find. Unless it is LUDO_FILE_OK, every file is
       as it was. rename_file makes the folders of `to` where there are none, and a `to` that a file
       or a folder has is LUDO_FILE_FAILED, `path` itself too. */
    ludo_file_status (*delete_file)(void *context, ludo_folder_id folder, const uint8_t *path,
                                    size_t path_len);
    ludo_file_status (*rename_file)(void *context, ludo_folder_id folder, const uint8_t *path,
                                    size_t path_len, const uint8_t *to, size_t to_len);

    /* $.print (ch6 12.6): one line of the program's output, without its line
       end, which is the host's to add. The bytes are valid only for the call,
       and need not be UTF-8. It cannot fail that the program would learn of. */
    void (*print)(void *context, const uint8_t *bytes, size_t len);
} ludo_host;

/* LUDO_HOST_ERR_INCOMPLETE if any member is NULL, LUDO_HOST_OK otherwise. The
   caller runs this once, at wiring. */
ludo_host_status ludo_host_check(const ludo_host *host);

/* ludo_host_check re-lists every member by hand, and so does any test that
   wires a complete host, so adding an entry point means edits the compiler
   cannot demand. This assertion is that demand: the struct is one context
   pointer plus this many function pointers, so a new member breaks the build
   here and the author is sent to the places that mirror the list. */
#define LUDO_HOST_ENTRY_POINT_COUNT 45
_Static_assert(sizeof(ludo_host) ==
                   sizeof(void *) + LUDO_HOST_ENTRY_POINT_COUNT * sizeof(void (*)(void)),
               "a ludo_host member was added or removed: update "
               "LUDO_HOST_ENTRY_POINT_COUNT, ludo_host_check, and any test host");

/* ---------------------------------------------------------------------- */
/* The camera's mapping, for a host and for the engines (ch6 4.2.9.1)      */
/* ---------------------------------------------------------------------- */

/* canvas: constants' canvas_size, or the size of the picture that a target draws into. */
ludo_camera ludo_camera_identity(ludo_vec2 canvas);
/* From the world to the canvas, and back. The identity changes no bit of a point. */
ludo_vec2 ludo_camera_to_logical(const ludo_camera *camera, ludo_vec2 canvas, ludo_vec2 point);
ludo_vec2 ludo_camera_to_world(const ludo_camera *camera, ludo_vec2 canvas, ludo_vec2 point);

/* ---------------------------------------------------------------------- */
/* Parts of images, for a host to keep                                     */
/* ---------------------------------------------------------------------- */

/* A part of an image that is itself no part: a slice of a slice is one of what that is of. In
   whole pixels. */
typedef struct {
    ludo_image_id image;
    int32_t x;
    int32_t y;
    int32_t width; /* 0 is legal, as an empty view is, and draws nothing */
    int32_t height;
} ludo_slice;

/* Every slice that was asked for, each once. {0} is none. Their ids have the top bit, so they are
   no other image's if the host counts its own from 1. */
typedef struct {
    ludo_slice *items;
    size_t count;
    size_t capacity;
    uint32_t *places; /* hashed: an index into items and 1, or 0 */
    size_t place_count;
} ludo_slices;

/* NULL for an image that is no slice. Good until the next slice is made. */
const ludo_slice *ludo_slice_of(const ludo_slices *slices, ludo_image_id image);
/* What slice_image answers. All of it is the arena's. */
ludo_image_id ludo_slices_add(ludo_slices *slices, ludo_arena *arena, ludo_image_id image,
                              const ludo_rect *region);

/* ---------------------------------------------------------------------- */
/* The stub host (#134)                                                    */
/* ---------------------------------------------------------------------- */

/* #96 bought one evaluator, two consumers: #49's hole-finder passes a host with
   no window, the runner passes platform/'s SDL3 one. #134 decides what that
   first host answers, because reference.ludo branches on what it says.

   It is called a STUB host and not a null one. Null names the behaviour #134
   rejected -- returning nothing, or refusing -- and it turned out that the
   reference program has exactly three host-answer branch points:
   $.input.button_pressed(.one) gating spawn, $.video.render_scale() > 0.5
   gating set_render_scale, and save1.write's oversize rescue tail. A scripted
   input trace is authoring machinery for three of them; refusing forfeits #49's
   "executed at least once" for most of ch6. So the answers are a plain table of
   constants, and the headless run varies the table.

   The tables are committed, hand-written and few, for the reason #131's fuzz
   corpus is committed: a table generated at run time is a thing nobody can read
   in a diff. Their union is the coverage -- no single run reaches every
   construct, and the oversize run deliberately reaches less than the others,
   because its rescue tail returns before the frame ends. */
typedef struct {
    const char *name; /* what a coverage report calls this run */

    /* What driver/ latches before the frame entry. set_render_scale quantises
       to ch6 7.11's grid and writes back into this copy, so a second frame
       reads what the first one applied -- which is what makes "the getter
       returns the quantised value, never the argument" observable rather than
       asserted. Every render_scale a table carries is a legal grid value; 0.0
       is not one, and a host that reported it would be answering with a number
       ch6 7.11 does not permit. */
    ludo_frame_input frame;

    /* The cursor advances within a frame in a real host; here it advances by a
       fixed step per frame, which is enough for ch6 5.2.7's conversion to be
       exercised without modelling an audio engine -- the tier #32 ruled out,
       and it does not get back in through the test double.

       A start offset was tried and removed: it was zero in every table and had
       no branch to flip, which is the argument that keeps the canvas size out
       of this struct, and it does not stop applying to a field just because the
       field is small. */
    uint64_t audio_cursor_step;

    /* ch6 5.2.4: what `get` says of every voice. No table keeps count of them. */
    bool voices_last;

    /* ch6 8.10's oversize is the only failure the program can see, so it is a
       branch point like the other two rather than a special case. */
    ludo_host_status storage_write_status;

    /* ch6 6.4.11: what comes of a request for the lock. */
    bool grants_lock;

    /* Of every whole image that is declared, in pixels; 0 by 0 is 64 by 64. */
    ludo_vec2 image_size;

    /* What every slot held before the run; NULL, a slot never written (ch6 8.6). */
    const uint8_t *storage_bytes;
    size_t storage_length;
} ludo_stub_answers;

/* No button held, render_scale at ch6 7.11's 0.25 floor, degenerate metrics,
   writes succeed. Deterministic, and both conditional branches are dead --
   which is exactly the reading #134 refused to adopt on its own. Zero would
   read as "everything zero" and be a cleaner story, but it is below the grid's
   floor and no conforming host can report it. */
extern const ludo_stub_answers ludo_stub_answers_quiet;

/* The same program with every branch live: button one pressed, render_scale
   above the threshold, real metrics, a cursor that moves. */
extern const ludo_stub_answers ludo_stub_answers_active;

/* Active, except that storage_write reports oversize, so the rescue tail runs
   and everything after it does not. It shares active's input state literally,
   through LUDO_STUB_ACTIVE_INPUT in stub_host.c, because the point is the
   rescue tail and not a fourth input state. */
extern const ludo_stub_answers ludo_stub_answers_oversize;

#define LUDO_STUB_TABLE_COUNT 3
extern const ludo_stub_answers *const ludo_stub_tables[LUDO_STUB_TABLE_COUNT];

typedef struct ludo_stub_slot ludo_stub_slot;

/* A folder in memory, for a test of a tool. It is apart from the stub's state, so it outlasts a
   wiring, and what a test does to it between two frames is what another program did to the files.
   Start it as {0}. */
typedef struct ludo_stub_file ludo_stub_file;
typedef struct {
    ludo_arena memory;
    ludo_stub_file *files; /* in the order of their paths' bytes */
    const char **listed;
    size_t listed_count;
    size_t listed_capacity;
    uint64_t changes;                 /* to all files so far; the last one is a file's version */
    ludo_file_status failing;         /* what every call but listed_file answers, if it is not OK */
    ludo_file_status failing_writes;  /* what write_file answers, likewise */
    ludo_file_status failing_deletes; /* what delete_file answers for a file that is there */
    ludo_file_status failing_renames; /* and rename_file */
} ludo_stub_folder;

/* Makes the file, or replaces what it holds. False when there is no memory. */
bool ludo_stub_folder_put(ludo_stub_folder *folder, const char *path, const char *bytes,
                          size_t len);
void ludo_stub_folder_remove(ludo_stub_folder *folder, const char *path);
void ludo_stub_folder_destroy(ludo_stub_folder *folder);

/* The size of each target image that was made. */
typedef struct {
    ludo_vec2 *sizes;
    size_t count;
    size_t capacity;
} ludo_stub_target_images;

/* Each pixel image that was made, with its pixels. */
typedef struct {
    int32_t width;
    int32_t height;
    uint32_t *pixels;
} ludo_stub_pixel_image;

/* The id of the first; the next one's is one more. */
#define LUDO_STUB_PIXEL_IMAGE 0x20000000u

typedef struct {
    ludo_stub_pixel_image *items;
    size_t count;
    size_t capacity;
} ludo_stub_pixel_images;

/* The stub's own state. Stateless answers, with what a spec clause forces. Two
   counters: ch6 5.1's play returns a Voice and ch6 5.1.3 leaves no cap to exhaust,
   so something must mint; and the cursor advances (ch6 5.2.6, 5.2.7), so
   something must count frames. Not a registry of live voices -- stop and
   set_voice are discarded. And what was written to each slot, which a read in the
   same run gives back (ch6 8.13).

   A count of vtable calls was tried and removed. It was a third piece of state
   no clause forces, which is the rule two lines up, and it was reaching for
   what #139's execution bits actually measure. */
typedef struct {
    ludo_stub_answers answers;
    uint64_t frame; /* frames advanced since wiring */
    uint32_t next_handle;
    /* Where a write is kept. The caller's to set once the host is wired; without
       one a write is dropped, every read is the table's answer, and no image has parts or is made.
     */
    ludo_arena *memory;
    ludo_stub_slot *slots;
    ludo_slices slices;
    ludo_stub_target_images target_images;
    ludo_stub_pixel_images pixel_images;
    ludo_stub_folder *folder; /* the caller's to set, like memory; without one it is empty */
} ludo_stub_state;

/* Wires state and host together from a table. The host's context is the state,
   so the two have the same lifetime and the caller keeps both.

   A no-op on a NULL state or host: nothing here can fail in a way the caller
   could act on, and this header has no errno (#131). */
void ludo_stub_host(ludo_stub_state *state, ludo_host *host, const ludo_stub_answers *answers);

/* The stub's creation-time configuration, which is NOT part of the varying
   table: a canvas size and a font id have no branch to flip, so putting them in
   the coverage matrix would enumerate combinations that do nothing.

   Bindings are left empty because they come from the program, not from the
   stub: ch5 8.3 has driver/ resolve every declared asset before top level, and
   only driver/ knows what was declared. The caller fills them in and runs
   ludo_constants_check. */
void ludo_stub_constants(ludo_host_constants *constants);

/* The latch driver/ hands the evaluator for the current frame. */
const ludo_frame_input *ludo_stub_frame(const ludo_stub_state *state);

/* Ends the frame. #49's headless run is a for loop around the evaluator (#133),
   and it needs more than one turn: one frame cannot tell a persist that
   survives from one that is re-initialised, and reference.ludo declares
   persist tick. */
void ludo_stub_next_frame(ludo_stub_state *state);

/* ---------------------------------------------------------------------- */
/* Reading the negotiated constants and the latch                          */
/* ---------------------------------------------------------------------- */

/* LUDO_HOST_ERR_INCOMPLETE if the screen or the default font is LUDO_HANDLE_NONE,
   if sample_rate or largest_image is not positive, or if a binding count has no array. Run
   once, at wiring, beside ludo_host_check. */
ludo_host_status ludo_constants_check(const ludo_host_constants *constants);

/* What every host answers to measure_text, for a text in the default font (ch6 4.8.3, 4.8.6.1):
   each scalar value advances by half of font_size, and a line is font_size high. Pure. */
ludo_text_metrics ludo_measure_text(const ludo_text_desc *desc);

/* LUDO_HANDLE_NONE when no binding carries that name, which is how a lookup
   reports absence without a status: ch5 8.4 already faulted at top level for a
   missing asset, so by here the name either resolves or the program never ran. */
ludo_image_id ludo_image_by_name(const ludo_host_constants *constants, const char *name);
ludo_storage_id ludo_storage_by_name(const ludo_host_constants *constants, const char *name);

/* What the bindings give one extern item of the program, or LUDO_HANDLE_NONE.
   This is the evaluator's lookup; the two above read a bare name. */
ludo_image_id ludo_image_of(const ludo_host_constants *constants,
                            const ludo_checked_program *program, ludo_node_id item);
ludo_storage_id ludo_storage_of(const ludo_host_constants *constants,
                                const ludo_checked_program *program, ludo_node_id item);

/* The style the program's set_canvas writes, or crisp where there is none
   (ch6 4.2.2). Read before the program runs, because the window opens with it
   and it never changes (ch5 9.3.1, 9.4). */
ludo_style ludo_program_style(const ludo_checked_program *program);

/* Whether the program calls $.input.text() anywhere, for its host to take text only then
   (ch6 6.5.6.3). */
bool ludo_program_reads_text(const ludo_checked_program *program);

/* Whether the program declares a folder, and so is a tool (ch6 8.19). */
bool ludo_program_is_tool(const ludo_checked_program *program);

/* Whether a run gets past its top level and into its frame, as far as this build goes:
   false when it is sure to be UNCHECKED, for a font or a shader, or for something of top
   level or the frame that a later band owns. A function of that kind stops a run only if
   it is called, which nobody knows before. */
bool ludo_program_can_start(const ludo_checked_program *program);

/* The report of the fault that the program would stop with if this image, whose id is
   LUDO_HANDLE_NONE, were bound (ch5 8.4), without running it. False when there is no
   memory. What *out points at is the arena's, and image's. */
bool ludo_missing_image_report(const ludo_checked_program *program, const ludo_image_binding *image,
                               ludo_arena *arena, ludo_diagnostic *out);

/* ch6 7.11: quantise to the nearest sixteenth in [0.25, 1.0] -- thirteen legal
   values -- and ch6 7.12: clamp out-of-range input silently, never fault.
   ch8 P15 fixes the vector: 1.0, 0.3, 0.25, 0.0, -1.0 and 4.0 return 1.0,
   0.3125, 0.25, 0.25, 0.25 and 1.0.

   It lives here rather than in a host because every host owes the same grid,
   and a clause each implementation re-derives is a clause each implementation
   gets subtly wrong. platform/'s SDL3 host and the stub call this one. */
float ludo_quantise_render_scale(float scale);

/* What a path is refused for before any disk is asked, or LUDO_FILE_OK (ch6 8.21). It is
   LUDO_FILE_OUTSIDE when it starts at a root or has a part `..`, and LUDO_FILE_MISSING when no
   listing could hold it: an empty path or part, a part `.`, a zero byte. Every host asks this one,
   so that they refuse alike. */
ludo_file_status ludo_file_path_status(const uint8_t *path, size_t len);

/* The latch, read. These are what $.input.direction, the two questions about a slot, and the
   three queries each of buttons, keys and pointer buttons evaluate to; they take the snapshot
   rather than the host because ch6 6.8.1 latched it before the frame entry ran.

   ch6 6.4.4 fixes four slots and 6.4.5 makes an absent device present and idle,
   so an out-of-range player reads as idle rather than faulting -- a slot that
   does not exist and a pad nobody plugged in are the same observation. */
ludo_vec2 ludo_input_direction_left(const ludo_frame_input *input, int player);
ludo_vec2 ludo_input_direction_right(const ludo_frame_input *input, int player);
bool ludo_input_button_down(const ludo_frame_input *input, ludo_button button, int player);
bool ludo_input_button_pressed(const ludo_frame_input *input, ludo_button button, int player);
bool ludo_input_button_released(const ludo_frame_input *input, ludo_button button, int player);
bool ludo_input_connected(const ludo_frame_input *input, int player);
bool ludo_input_gamepad_present(const ludo_frame_input *input, int player);
bool ludo_input_key_down(const ludo_frame_input *input, ludo_key key);
bool ludo_input_key_pressed(const ludo_frame_input *input, ludo_key key);
bool ludo_input_key_released(const ludo_frame_input *input, ludo_key key);
bool ludo_input_pointer_down(const ludo_frame_input *input, ludo_pointer_button button);
bool ludo_input_pointer_pressed(const ludo_frame_input *input, ludo_pointer_button button);
bool ludo_input_pointer_released(const ludo_frame_input *input, ludo_pointer_button button);
/* ch6 6.6.5: on any device. */
bool ludo_input_any_pressed(const ludo_frame_input *input);
/* ch6 6.5.6: never NULL. */
const uint8_t *ludo_input_text(const ludo_frame_input *input, size_t *length);

/* What is wrong with giving the keyboard to this player, or NULL (ch6 6.4.7.2). */
const char *ludo_keyboard_player_problem(int player);

/* ---------------------------------------------------------------------- */
/* The evaluator (#143)                                                    */
/* ---------------------------------------------------------------------- */

/* A tree walker over a checked program. It runs only what the checker marked
   CHECKED: a declaration a later band still owns is refused at the call, not
   guessed at, so a band never runs down a path nothing checked (#129's
   slicing, and #134's bitmap counting executed rather than correct).

   It records an execution bit per node, unconditionally (#134): one evaluator,
   two consumers, and a compile-time switch would make two that drift. #139
   turns the bits into the report. */

typedef enum ludo_value_kind {
    LUDO_VALUE_UNIT,
    LUDO_VALUE_BOOL,
    LUDO_VALUE_INT,   /* bits: two's complement, sign-extended from type's width */
    LUDO_VALUE_FLOAT, /* number: an f32's value is exactly representable as one */
    /* A struct's fields, a variant's payload (tag is the variant), an array's
       items, a vector's two components, a range's two bounds, a returned
       group's values. Owned: copying the value copies the items. */
    LUDO_VALUE_AGGREGATE,
    /* A List's live items; owned, as an AGGREGATE's are. bits is how many the
       allocation behind items has room for, 0 where nothing said. */
    LUDO_VALUE_LIST,
    LUDO_VALUE_VIEW,   /* items borrowed from whatever the view reads */
    LUDO_VALUE_STRING, /* node: the literal, whose token holds the text */
    LUDO_VALUE_FN,     /* fn: the declaration, a non-capturing pointer (ch2 7.1) */
    LUDO_VALUE_HANDLE, /* an extern item the host resolved */
    LUDO_VALUE_REF     /* a ! parameter's place in its caller (ch1 7.10) */
} ludo_value_kind;

typedef struct ludo_value {
    ludo_value_kind kind;
    ludo_type_id type;
    uint32_t tag;
    size_t count;
    struct ludo_value *items;
    union {
        bool boolean;
        uint64_t bits;
        double number;
        ludo_node_id fn;
        ludo_node_id node;
        uint32_t handle;
        struct ludo_value *ref;
    } as;
} ludo_value;

typedef enum ludo_interp_status {
    LUDO_INTERP_OK,
    LUDO_INTERP_OUT_OF_MEMORY,
    LUDO_INTERP_FAULT,     /* the program stopped: ludo_interp_fault says why */
    LUDO_INTERP_UNCHECKED, /* no such declaration, or a later band owns it */
    LUDO_INTERP_BAD_ARGUMENT
} ludo_interp_status;

/* ch5's fault enumeration, as far as the landed bands reach it. */
typedef enum ludo_fault {
    LUDO_FAULT_NONE,
    LUDO_FAULT_OVERFLOW, /* ch2 8.3: integer overflow is always checked */
    LUDO_FAULT_DIVISION_BY_ZERO,
    LUDO_FAULT_MISSING_ASSET, /* ch5 8.4: at top level, before any frame */
    LUDO_FAULT_OUT_OF_BOUNDS, /* ch3 6.11: an index, a slice or a removal */
    LUDO_FAULT_ASSERT,        /* ch6 12.2: $.assert on a false condition */
    LUDO_FAULT_PANIC,         /* ch6 12.2.6 */
    LUDO_FAULT_ALLOCATION,    /* ch5 4.6.1: in a persist initialiser, and only there */
    LUDO_FAULT_CALL_DEPTH     /* ch5 6.1.9: no memory is left for another call */
} ludo_fault;

typedef struct ludo_interp ludo_interp;

/* Starts the program, in ch5 2.4's order: folds every module's constants,
   resolves every module's extern items against the host's constants, and runs
   the entry file's top level, its persist initialisers included. The checked
   program, the host and the constants must outlive the interpreter. After a
   FAULT the simulation never starts (ch5 6.2.6), and *out is still set, so the
   fault can be read. UNCHECKED: top level reached a later band's construct. */
ludo_interp_status ludo_interp_create(const ludo_checked_program *program, const ludo_host *host,
                                      const ludo_host_constants *constants, ludo_interp **out);
void ludo_interp_destroy(ludo_interp *interp);

/* Calls the function a name reaches from the entry file, as ludo_checked_lookup
   reads it: `advance`, or `hud.squared`. Every name below is read that way. A ! parameter takes a
   REF to the caller's value, which the call may write; a ![]T parameter takes a REF to a view, an
   array or a List (ch3 6.1). */
ludo_interp_status ludo_interp_call(ludo_interp *interp, const char *name, const ludo_value *args,
                                    size_t count, ludo_value *result);

/* Calls a generic with its type arguments, one per generic parameter: the
   instance a call site would have recorded (ch2 5.1). The arguments must
   satisfy every constraint (ch2 5.4), or the call is BAD_ARGUMENT. A
   constraint member reached without them is UNCHECKED. */
ludo_interp_status ludo_interp_call_instance(ludo_interp *interp, const char *name,
                                             const ludo_type_id *type_args, size_t type_arg_count,
                                             const ludo_value *args, size_t count,
                                             ludo_value *result);

/* Runs one turn of the frame entry against the latch driver/ took for it
   (ch6 6.8.1). The body reads the top level's bindings and writes its persists
   (ch5 2.6, 4.1); nothing else it binds outlives the turn. UNCHECKED when the
   program declares no frame, or one that holds a construct no band covers. A
   program that faulted runs no more frames: the caller stops (ch5 6.2). */
ludo_interp_status ludo_interp_frame(ludo_interp *interp, const ludo_frame_input *input);

/* The bytes the interpreter holds between two frames: what the program started
   with, what a caller built, and what its persists reach now. A turn's own
   memory is given back as the turn ends (ch5 3.10), so this stops growing when
   the persists do. */
size_t ludo_interp_memory(const ludo_interp *interp);

/* A constant's or an extern item's loaded value; for a persist, a REF to its
   place, which a call may be passed and which outlives every frame. What the
   place holds moves: after a frame, read its items, and take any view a call
   returned of them, again. */
ludo_interp_status ludo_interp_global(ludo_interp *interp, const char *name, ludo_value *out);

/* Values a caller builds, for a test or a host. A struct takes its fields by
   name, and a field left out takes its declared default, which the evaluator
   runs (ch1 5.3); a field with no default is BAD_ARGUMENT, never zero (ch2
   9.3). A view copies its items into the interpreter. */
ludo_interp_status ludo_interp_make_struct(ludo_interp *interp, const char *type_name,
                                           const char *const *fields, const ludo_value *values,
                                           size_t count, ludo_value *out);
ludo_interp_status ludo_interp_make_variant(ludo_interp *interp, const char *type_name,
                                            const char *variant, const ludo_value *payload,
                                            size_t count, ludo_value *out);
ludo_interp_status ludo_interp_make_view(ludo_interp *interp, const ludo_value *items, size_t count,
                                         ludo_value *out);
ludo_interp_status ludo_interp_function(ludo_interp *interp, const char *name, ludo_value *out);

/* A List the caller owns, whose items are copied in. */
ludo_interp_status ludo_interp_make_list(ludo_interp *interp, const ludo_value *items, size_t count,
                                         ludo_value *out);

ludo_value ludo_value_f32(float value);
ludo_value ludo_value_vec2(ludo_interp *interp, float x, float y);
ludo_value ludo_value_ref(ludo_value *place);

/* One bit per node of the checked program, indexed by its node id: a module's
   bits are the run that starts at its base. */
const bool *ludo_interp_executed(const ludo_interp *interp);

/* The call under `$.` that the host has been given and has not returned from, or 0. */
ludo_node_id ludo_interp_host_call(const ludo_interp *interp);

ludo_fault ludo_interp_fault(const ludo_interp *interp);

/* Where the last call or load faulted: the innermost expression or statement
   that did. For an assert it is the condition, whose source text the report
   carries; for a missing asset, the extern item; for a failed allocation, the
   persist (ch5 6.5.1). 0 when it did not fault. */
ludo_node_id ludo_interp_fault_node(const ludo_interp *interp);

/* The literal an assert's or a panic's message came from, or 0 where it was worked out. */
ludo_node_id ludo_interp_fault_message(const ludo_interp *interp);

/* The whole report of that fault, as the ch7 message ludo_diagnostic_json writes:
   ch5 6.5.1's kind, values, call chain, frame number and persists. False when there
   was no fault, or no memory for its report. The interpreter owns what it points at. */
bool ludo_interp_fault_report(ludo_interp *interp, ludo_diagnostic *out);

/* ---------------------------------------------------------------------- */
/* The coverage report (#139)                                              */
/* ---------------------------------------------------------------------- */

/* #134: executed-at-least-once is measured, and it is a report, not a gate --
   no threshold, no percentage. The gap between an AST node and a spec
   construct is written down rather than hidden in a ratio: a committed exempt
   list, one kind per line with a reason, which driver/ and the tests read.

   An entry exempts a node of that kind, or the node and everything under it.
   A type expression is the second kind: the names inside it resolve when the
   program is checked, and nothing in it runs. A struct is the first: its
   fields' defaults are expressions the evaluator runs (ch1 5.3). */
typedef enum ludo_exemption {
    LUDO_EXEMPT_NONE,
    LUDO_EXEMPT_NODE,
    LUDO_EXEMPT_SUBTREE
} ludo_exemption;

typedef struct ludo_coverage_exempt {
    ludo_exemption kinds[LUDO_AST_KIND_COUNT];
} ludo_coverage_exempt;

/* Parses the list from a caller's buffer. A line is blank, a # comment, or
   `node|subtree <kind> <reason>`, where kind is ludo_ast_kind_name's spelling.
   false on the first line that is none of those, names an unknown kind,
   repeats one, or gives no reason; *bad_line is its 1-based number. */
bool ludo_coverage_exempt_parse(const char *text, size_t length, ludo_coverage_exempt *out,
                                size_t *bad_line);

/* Walks the tree under root and reports each maximal unreached region: a
   node that is not exempt and whose bit is clear, and whose ancestors were not
   reported already. region is called once per region, in source order, with
   the count of unreached non-exempt nodes in it; the return is their total.
   A whole uncalled function is therefore one line, not one per node in it.

   stack is the caller's scratch for ast->count ids: the walk is iterative, as
   driver/'s AST dump is, because a long left-associated expression nests as
   deeply as it is long. */
size_t ludo_coverage_unreached(const ludo_ast *ast, const bool *executed,
                               const ludo_coverage_exempt *exempt, ludo_node_id root,
                               ludo_node_id *stack,
                               void (*region)(void *context, ludo_node_id id, size_t unreached),
                               void *context);

#endif /* LUDO_INTERP_H */
