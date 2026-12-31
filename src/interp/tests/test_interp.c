#include "interp/slice.h"
#include "interp/text.h"
#include "ludo_interp.h"
#include "test.h"
#include "test_program.h"

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ch2 17.5.1: what `format` writes for a float is a literal of the same value (#307). */
static void check_float_text(void) {
    static const double values[] = {DBL_TRUE_MIN, DBL_MIN, DBL_MAX,      0.1,
                                    1e130,        1e-131,  FLT_TRUE_MIN, (double)FLT_MAX};
    for (size_t i = 0; i < sizeof values / sizeof values[0]; i++) {
        uint8_t text[LUDO_TEXT_NUMBER_MAX];
        size_t length = ludo_text_float(values[i], false, text);
        LUDO_CHECK(ludo_literal_float((const char *)text, length, false) == values[i]);
        const double narrow = (double)(float)(values[i] > (double)FLT_MAX ? 1.0 : values[i]);
        length = ludo_text_float(narrow, true, text);
        LUDO_CHECK(ludo_literal_float((const char *)text, length, true) == narrow);
    }
}

static void check_constants(void) {
    static const ludo_image_binding images[] = {{.name = "rock", .id = 7u}};
    static const ludo_storage_binding slots[] = {{.name = "save1", .id = 3u}};
    ludo_host_constants constants = {0};
    ludo_host_constants empty = {0};

    /* The stub's configuration is complete except for the bindings, which are
       the program's and which the caller supplies (#134). */
    ludo_stub_constants(&constants);
    LUDO_CHECK(ludo_constants_check(&constants) == LUDO_HOST_OK);
    /* It leaves nothing of what was there: a caller need not clear it first. */
    constants.failing_allocation = 1u;
    ludo_stub_constants(&constants);
    LUDO_CHECK(constants.failing_allocation == 0u);
    constants.images = images;
    constants.image_count = 1u;
    constants.storage_slots = slots;
    constants.storage_slot_count = 1u;

    LUDO_CHECK(ludo_constants_check(&constants) == LUDO_HOST_OK);
    LUDO_CHECK(ludo_constants_check(&empty) == LUDO_HOST_ERR_INCOMPLETE);
    LUDO_CHECK(ludo_constants_check(NULL) == LUDO_HOST_ERR_INCOMPLETE);

    /* A count with no array is the mistake worth catching: it reads as bindings
       that are simply absent right up to the first dereference. */
    constants.images = NULL;
    LUDO_CHECK(ludo_constants_check(&constants) == LUDO_HOST_ERR_INCOMPLETE);
    constants.images = images;

    constants.sample_rate = 0;
    LUDO_CHECK(ludo_constants_check(&constants) == LUDO_HOST_ERR_INCOMPLETE);
    constants.sample_rate = 48000;

    LUDO_CHECK(ludo_image_by_name(&constants, "rock") == 7u);
    LUDO_CHECK(ludo_image_by_name(&constants, "missing") == LUDO_HANDLE_NONE);
    LUDO_CHECK(ludo_storage_by_name(&constants, "save1") == 3u);
    LUDO_CHECK(ludo_storage_by_name(&constants, "save2") == LUDO_HANDLE_NONE);
}

static void check_latch(void) {
    ludo_frame_input input = {0};

    input.players[0].direction_left.x = 1.0f;
    input.players[0].down = (uint16_t)(1u << LUDO_BUTTON_ONE);
    input.players[0].pressed = (uint16_t)(1u << LUDO_BUTTON_ONE);
    input.players[0].connected = true;

    LUDO_CHECK(ludo_input_direction_left(&input, 0).x == 1.0f);
    LUDO_CHECK(ludo_input_button_down(&input, LUDO_BUTTON_ONE, 0));
    LUDO_CHECK(ludo_input_button_pressed(&input, LUDO_BUTTON_ONE, 0));
    LUDO_CHECK(!ludo_input_button_released(&input, LUDO_BUTTON_ONE, 0));
    LUDO_CHECK(!ludo_input_button_down(&input, LUDO_BUTTON_TWELVE, 0));

    /* ch6 6.4.5: an unplugged pad's slot is present and idle, and 6.4.6 says it
       does not renumber the ones above it. An index past the four slots reads
       the same way rather than faulting. */
    LUDO_CHECK(!ludo_input_button_down(&input, LUDO_BUTTON_ONE, 3));
    LUDO_CHECK(ludo_input_direction_left(&input, 3).x == 0.0f);
    LUDO_CHECK(!ludo_input_button_down(&input, LUDO_BUTTON_ONE, 99));
    LUDO_CHECK(!ludo_input_button_down(NULL, LUDO_BUTTON_ONE, 0));

    /* ch6 6.4.6.1: one question each, and neither is the other's answer. */
    input.players[2].gamepad = true;
    LUDO_CHECK(ludo_input_connected(&input, 0) && !ludo_input_gamepad_present(&input, 0));
    LUDO_CHECK(!ludo_input_connected(&input, 2) && ludo_input_gamepad_present(&input, 2));
    LUDO_CHECK(!ludo_input_connected(&input, 4) && !ludo_input_gamepad_present(&input, -1));
}

/* ch8 P15's vector, verbatim: set_render_scale(x) then render_scale() returns,
   for x in 1.0, 0.3, 0.25, 0.0, -1.0 and 4.0, respectively 1.0, 0.3125, 0.25,
   0.25, 0.25 and 1.0 -- no fault for any input, every result a multiple of 1/16
   in [0.25, 1.0]. The property is a runner's, so it is checked on the shared
   quantiser rather than on any one host. */
static void check_render_scale_grid(void) {
    static const float argument[] = {1.0f, 0.3f, 0.25f, 0.0f, -1.0f, 4.0f};
    static const float expected[] = {1.0f, 0.3125f, 0.25f, 0.25f, 0.25f, 1.0f};
    size_t i;

    for (i = 0; i < sizeof(argument) / sizeof(argument[0]); i++) {
        float got = ludo_quantise_render_scale(argument[i]);
        LUDO_CHECK(got == expected[i]);
        LUDO_CHECK(got >= LUDO_RENDER_SCALE_MIN && got <= LUDO_RENDER_SCALE_MAX);
        LUDO_CHECK(got * (float)LUDO_RENDER_SCALE_STEPS ==
                   (float)(int)(got * (float)LUDO_RENDER_SCALE_STEPS));
    }

    /* Thirteen legal values, and every one of them survives a round trip: a
       quantiser that collapsed the grid would still pass the vector above. */
    for (i = 0; i < 13u; i++) {
        float legal = LUDO_RENDER_SCALE_MIN + (float)i / (float)LUDO_RENDER_SCALE_STEPS;
        LUDO_CHECK(ludo_quantise_render_scale(legal) == legal);
    }
    LUDO_CHECK(LUDO_RENDER_SCALE_MIN + 12.0f / (float)LUDO_RENDER_SCALE_STEPS ==
               LUDO_RENDER_SCALE_MAX);
}

/* #134: what the stub answers, and the union of the tables being the coverage
   rather than any single run. */
static void check_stub_tables(void) {
    ludo_stub_state state;
    ludo_host host;
    ludo_arena memory = {0};
    const uint8_t *bytes = NULL;
    size_t length = 0;
    size_t i;

    /* quiet: deterministic, and both conditional branches dead. That is the
       reading #134 refused to adopt on its own, so it is asserted rather than
       assumed. */
    ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
    LUDO_CHECK(ludo_host_check(&host) == LUDO_HOST_OK);
    LUDO_CHECK(!ludo_input_button_pressed(ludo_stub_frame(&state), LUDO_BUTTON_ONE, 0));
    /* ch6 7.11's floor. Not 0.0: below the grid is a value no conforming host
       can report, and the dead branch does not need an illegal answer. */
    LUDO_CHECK(ludo_stub_frame(&state)->render_scale == LUDO_RENDER_SCALE_MIN);
    LUDO_CHECK(!(ludo_stub_frame(&state)->render_scale > 0.5f));
    LUDO_CHECK(host.storage_write(host.context, 1u, NULL, 0u) == LUDO_HOST_OK);
    LUDO_CHECK(!host.storage_read(host.context, 1u, &bytes, &length));

    /* active: every branch reference.ludo takes on a host answer is live. */
    ludo_stub_host(&state, &host, &ludo_stub_answers_active);
    LUDO_CHECK(ludo_input_button_pressed(ludo_stub_frame(&state), LUDO_BUTTON_ONE, 0));
    LUDO_CHECK(ludo_input_direction_left(ludo_stub_frame(&state), 0).x == 1.0f);
    LUDO_CHECK(ludo_stub_frame(&state)->render_scale > 0.5f);
    LUDO_CHECK(host.measure_text(host.context, NULL).advance > 0.0f);
    LUDO_CHECK(host.storage_write(host.context, 1u, NULL, 0u) == LUDO_HOST_OK);
    LUDO_CHECK(host.storage_read(host.context, 1u, &bytes, &length) && length == 4u);

    /* ch6 8.13: with somewhere to keep it, a write is what the next read gives,
       of that slot alone. */
    state.memory = &memory;
    LUDO_CHECK(host.storage_write(host.context, 1u, (const uint8_t *)"longer", 6u) == LUDO_HOST_OK);
    LUDO_CHECK(host.storage_read(host.context, 1u, &bytes, &length) && length == 6u &&
               memcmp(bytes, "longer", 6u) == 0);
    LUDO_CHECK(host.storage_write(host.context, 1u, NULL, 0u) == LUDO_HOST_OK);
    LUDO_CHECK(host.storage_read(host.context, 1u, &bytes, &length) && length == 0u);
    LUDO_CHECK(host.storage_read(host.context, 2u, &bytes, &length) && length == 4u);
    ludo_arena_destroy(&memory);

    /* ch6 7.11: the getter reports the QUANTISED value, never the argument. A
       one-frame run cannot see the difference, and an argument already on the
       grid cannot either -- so this passes one that is not. */
    host.set_render_scale(host.context, 0.3f);
    LUDO_CHECK(ludo_stub_frame(&state)->render_scale == 0.3125f);
    LUDO_CHECK(!(ludo_stub_frame(&state)->render_scale > 0.5f));

    /* oversize: the one failure ch6 8.10 lets a program see, which is a branch
       point and not a special case. */
    ludo_stub_host(&state, &host, &ludo_stub_answers_oversize);
    LUDO_CHECK(host.storage_write(host.context, 1u, NULL, 0u) == LUDO_HOST_ERR_OVERSIZE);

    /* Every table wires a complete host and names itself, because a coverage
       report that says "run 2" is a report nobody reads. */
    for (i = 0; i < (size_t)LUDO_STUB_TABLE_COUNT; i++) {
        ludo_stub_host(&state, &host, ludo_stub_tables[i]);
        LUDO_CHECK(ludo_host_check(&host) == LUDO_HOST_OK);
        LUDO_CHECK(ludo_stub_tables[i]->name != NULL);
    }
}

/* ch6 8.21: what every host refuses before it asks a disk. */
static void check_file_paths(void) {
    static const struct {
        const char *path;
        size_t length;
        ludo_file_status status;
    } cases[] = {
        {"a", 1, LUDO_FILE_OK},
        {"art/rock.png", 12, LUDO_FILE_OK},
        {".hidden", 7, LUDO_FILE_OK}, /* no listing has it, and a program may know of it */
        {"a..b/...", 8, LUDO_FILE_OK},
        {"C:\\a", 4, LUDO_FILE_OK}, /* a name like any other, but to a Windows host */
        {"/", 1, LUDO_FILE_OUTSIDE},
        {"/etc/passwd", 11, LUDO_FILE_OUTSIDE},
        {"..", 2, LUDO_FILE_OUTSIDE},
        {"../a", 4, LUDO_FILE_OUTSIDE},
        {"art/../a", 8, LUDO_FILE_OUTSIDE}, /* it stays inside, and it goes up */
        {"art//..", 7, LUDO_FILE_OUTSIDE},
        {"", 0, LUDO_FILE_MISSING},
        {"art/", 4, LUDO_FILE_MISSING},
        {"art//a", 6, LUDO_FILE_MISSING},
        {".", 1, LUDO_FILE_MISSING},
        {"./a", 3, LUDO_FILE_MISSING},
        {"a\0b", 3, LUDO_FILE_MISSING},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        LUDO_CHECK(ludo_file_path_status((const uint8_t *)cases[i].path, cases[i].length) ==
                   cases[i].status);
    }
}

static bool lists(const ludo_host *host, size_t index, size_t count, const char *path) {
    const uint8_t *listed = NULL;
    size_t length = 0;
    return host->listed_file(host->context, 1u, index, &listed, &length) == count &&
           (path == NULL
                ? listed == NULL
                : listed != NULL && length == strlen(path) && memcmp(listed, path, length) == 0);
}

static ludo_file_status reads(const ludo_host *host, const char *path, const char *expected) {
    const uint8_t *bytes = NULL;
    size_t length = 0;
    const ludo_file_status status =
        host->read_file(host->context, 1u, (const uint8_t *)path, strlen(path), &bytes, &length);
    LUDO_CHECK(status != LUDO_FILE_OK ||
               (length == strlen(expected) && memcmp(bytes, expected, length) == 0));
    return status;
}

static ludo_file_status writes(const ludo_host *host, const char *path, const char *text) {
    return host->write_file(host->context, 1u, (const uint8_t *)path, strlen(path),
                            (const uint8_t *)text, strlen(text));
}

/* 0 when there is no such file. */
static uint64_t version_of(const ludo_host *host, const char *path) {
    uint64_t version = 0;
    const ludo_file_status status =
        host->file_version(host->context, 1u, (const uint8_t *)path, strlen(path), &version);
    LUDO_CHECK((status == LUDO_FILE_OK) == (version != 0));
    return version;
}

/* The folder in memory answers as a real one does. */
static void check_stub_folder(void) {
    ludo_stub_state state;
    ludo_host host;
    ludo_stub_folder folder = {0};
    size_t count = 9;
    ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);

    /* Without one, it is empty. */
    LUDO_CHECK(host.list_files(host.context, 1u, &count) == LUDO_FILE_OK && count == 0);
    LUDO_CHECK(lists(&host, 0, 0, NULL));
    LUDO_CHECK(reads(&host, "a.txt", "") == LUDO_FILE_MISSING);

    state.folder = &folder;
    LUDO_CHECK(ludo_stub_folder_put(&folder, "b.txt", "bee", 3));
    LUDO_CHECK(ludo_stub_folder_put(&folder, "a/deep/z", "", 0));
    LUDO_CHECK(ludo_stub_folder_put(&folder, "a-b", "dash", 4));
    LUDO_CHECK(ludo_stub_folder_put(&folder, ".git/config", "dot", 3));
    LUDO_CHECK(ludo_stub_folder_put(&folder, "a/.hidden", "dot", 3));
    LUDO_CHECK(lists(&host, 0, 0, NULL)); /* nothing is listed yet */
    LUDO_CHECK(host.list_files(host.context, 1u, &count) == LUDO_FILE_OK && count == 3);
    LUDO_CHECK(lists(&host, 0, 3, "a-b") && lists(&host, 1, 3, "a/deep/z"));
    LUDO_CHECK(lists(&host, 2, 3, "b.txt") && lists(&host, 3, 3, NULL));
    LUDO_CHECK(reads(&host, "b.txt", "bee") == LUDO_FILE_OK);
    LUDO_CHECK(reads(&host, "a/deep/z", "") == LUDO_FILE_OK);
    LUDO_CHECK(reads(&host, "a/.hidden", "dot") == LUDO_FILE_OK);
    LUDO_CHECK(reads(&host, "a", "") == LUDO_FILE_MISSING);
    LUDO_CHECK(reads(&host, "../b.txt", "") == LUDO_FILE_OUTSIDE);

    /* Another program changes the files, and the listing is what it was. */
    LUDO_CHECK(ludo_stub_folder_put(&folder, "b.txt", "buzz", 4));
    LUDO_CHECK(ludo_stub_folder_put(&folder, "c", "sea", 3));
    ludo_stub_folder_remove(&folder, "a-b");
    ludo_stub_folder_remove(&folder, "not there");
    LUDO_CHECK(lists(&host, 0, 3, "a-b") && reads(&host, "a-b", "") == LUDO_FILE_MISSING);
    LUDO_CHECK(reads(&host, "b.txt", "buzz") == LUDO_FILE_OK);
    folder.failing = LUDO_FILE_FAILED;
    LUDO_CHECK(host.list_files(host.context, 1u, &count) == LUDO_FILE_FAILED);
    LUDO_CHECK(reads(&host, "b.txt", "") == LUDO_FILE_FAILED && lists(&host, 0, 3, "a-b"));
    folder.failing = LUDO_FILE_OK;
    LUDO_CHECK(host.list_files(host.context, 1u, &count) == LUDO_FILE_OK && count == 3);
    LUDO_CHECK(lists(&host, 0, 3, "a/deep/z") && lists(&host, 2, 3, "c"));

    /* The program writes, and each change is another version. */
    const uint64_t before = version_of(&host, "b.txt");
    LUDO_CHECK(before != 0 && version_of(&host, "b.txt") == before);
    LUDO_CHECK(writes(&host, "c", "see") == LUDO_FILE_OK && version_of(&host, "b.txt") == before);
    LUDO_CHECK(writes(&host, "b.txt", "") == LUDO_FILE_OK);
    LUDO_CHECK(reads(&host, "b.txt", "") == LUDO_FILE_OK && version_of(&host, "b.txt") > before);
    LUDO_CHECK(writes(&host, "new/x", "x") == LUDO_FILE_OK && reads(&host, "new/x", "x") == 0);
    LUDO_CHECK(writes(&host, "a", "") == LUDO_FILE_FAILED &&
               writes(&host, "c/x", "") == LUDO_FILE_FAILED &&
               writes(&host, "../c", "") == LUDO_FILE_OUTSIDE &&
               writes(&host, "", "") == LUDO_FILE_MISSING);
    const uint64_t written = version_of(&host, "c");
    LUDO_CHECK(ludo_stub_folder_put(&folder, "c", "see", 3));
    LUDO_CHECK(version_of(&host, "c") > written && version_of(&host, "none") == 0);
    folder.failing_writes = LUDO_FILE_FAILED;
    LUDO_CHECK(writes(&host, "c", "lost") == LUDO_FILE_FAILED);
    LUDO_CHECK(reads(&host, "c", "see") == LUDO_FILE_OK);
    ludo_stub_folder_destroy(&folder);
}

/* The two counters a spec clause forces, and nothing more: minted handles, and
   a cursor that advances per frame. */
static void check_stub_state(void) {
    ludo_stub_state state;
    ludo_host host;
    ludo_voice_id first;
    ludo_voice_id second;
    uint64_t at_zero;

    ludo_stub_host(&state, &host, &ludo_stub_answers_active);

    first = host.play(host.context, NULL);
    second = host.play(host.context, NULL);
    LUDO_CHECK(first != LUDO_HANDLE_NONE);
    LUDO_CHECK(second != LUDO_HANDLE_NONE);
    LUDO_CHECK(first != second);

    at_zero = host.audio_cursor(host.context);
    ludo_stub_next_frame(&state);
    LUDO_CHECK(host.audio_cursor(host.context) > at_zero);

    /* A NULL state reads idle rather than faulting, the same way an unplugged
       slot does. Zero here is the absence of an answer, not a render scale a
       host reported, which is why it is not on ch6 7.11's grid. */
    LUDO_CHECK(ludo_stub_frame(NULL)->render_scale == 0.0f);
    ludo_stub_next_frame(NULL);
    ludo_stub_host(NULL, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(NULL);
}

/* ---- Band 1 (#143): reference.ludo's chapter-1 surface checks and runs ---- */

/* Chapter 1's surface, by declaration. The checker must call each of them
   CHECKED -- never PENDING -- and the evaluator must reach every executable node
   in them. The program itself calls only overlaps and advance, so this harness
   is what runs the rest; #139's report will say so. */
static const char *const band1_declarations[] = {
    "MAX_ROCKS", "save1",  "rock",  "Rock",      "Shape",       "RockId", "FieldError",  "overlaps",
    "advance",   "extent", "first", "radius_of", "lead_radius", "is_big", "count_where",
};

static char *read_text(const char *path, size_t *length) {
    FILE *file = fopen(path, "rb");
    char *text = NULL;
    if (file == NULL) {
        return NULL;
    }
    if (fseek(file, 0, SEEK_END) == 0) {
        long size = ftell(file);
        if (size > 0 && fseek(file, 0, SEEK_SET) == 0) {
            text = malloc((size_t)size); /* ludo-allow-malloc */
            if (text != NULL && fread(text, 1, (size_t)size, file) != (size_t)size) {
                free(text); /* ludo-allow-malloc */
                text = NULL;
            }
            *length = (size_t)size;
        }
    }
    (void)fclose(file);
    return text;
}

static ludo_value rock_at(ludo_interp *in, float x, float y, float radius, bool defaulted) {
    static const char *const names[] = {"pos", "vel", "radius"};
    ludo_value fields[3];
    ludo_value out = {0};
    fields[0] = ludo_value_vec2(in, x, y);
    fields[1] = ludo_value_vec2(in, 0.5f, -1.0f);
    fields[2] = ludo_value_f32(radius);
    LUDO_CHECK(ludo_interp_make_struct(in, "Rock", names, fields, defaulted ? 2u : 3u, &out) ==
               LUDO_INTERP_OK);
    return out;
}

static float as_f32(const ludo_value *value) {
    return value->kind == LUDO_VALUE_FLOAT ? (float)value->as.number : -1.0f;
}

static void run_band1(ludo_interp *in) {
    ludo_value result = {0};
    ludo_value args[2];

    /* Field defaults run in the evaluator (ch1 5.3): radius is 4.0. */
    ludo_value a = rock_at(in, 0.0f, 0.0f, 0.0f, true);
    ludo_value near = rock_at(in, 3.0f, 4.0f, 0.0f, true);
    ludo_value far = rock_at(in, 30.0f, 0.0f, 0.0f, true);
    LUDO_CHECK(as_f32(&a.items[2]) == 4.0f);

    args[0] = a;
    args[1] = near;
    LUDO_CHECK(ludo_interp_call(in, "overlaps", args, 2, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_BOOL && result.as.boolean);
    args[1] = far;
    LUDO_CHECK(ludo_interp_call(in, "overlaps", args, 2, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_BOOL && !result.as.boolean);

    /* A ! parameter writes the caller's place, through the mark. */
    ludo_value moving = rock_at(in, 1.0f, 2.0f, 0.0f, true);
    args[0] = ludo_value_ref(&moving);
    LUDO_CHECK(ludo_interp_call(in, "advance", args, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&moving.items[0].items[0]) == 1.5f);
    LUDO_CHECK(as_f32(&moving.items[0].items[1]) == 1.0f);
    /* Passing it by value is refused rather than silently copied. */
    args[0] = moving;
    LUDO_CHECK(ludo_interp_call(in, "advance", args, 1, &result) == LUDO_INTERP_BAD_ARGUMENT);

    ludo_value shape;
    LUDO_CHECK(ludo_interp_make_variant(in, "Shape", "point", NULL, 0, &shape) == LUDO_INTERP_OK);
    LUDO_CHECK(ludo_interp_call(in, "extent", &shape, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 0.0f);
    args[0] = ludo_value_f32(3.0f);
    LUDO_CHECK(ludo_interp_make_variant(in, "Shape", "circle", args, 1, &shape) == LUDO_INTERP_OK);
    LUDO_CHECK(ludo_interp_call(in, "extent", &shape, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 3.0f);
    args[0] = ludo_value_vec2(in, 1.0f, 1.0f);
    args[1] = ludo_value_vec2(in, 4.0f, 2.0f);
    LUDO_CHECK(ludo_interp_make_variant(in, "Shape", "box", args, 2, &shape) == LUDO_INTERP_OK);
    LUDO_CHECK(ludo_interp_call(in, "extent", &shape, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 3.0f);

    /* first[T] through both of its callers: absent, then present. */
    ludo_value rocks[3];
    ludo_value view;
    LUDO_CHECK(ludo_interp_make_view(in, NULL, 0, &view) == LUDO_INTERP_OK);
    LUDO_CHECK(ludo_interp_call(in, "radius_of", &view, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 0.0f);
    LUDO_CHECK(ludo_interp_call(in, "lead_radius", &view, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 0.0f);
    rocks[0] = rock_at(in, 0.0f, 0.0f, 9.0f, false);
    rocks[1] = rock_at(in, 0.0f, 0.0f, 4.0f, false);
    rocks[2] = rock_at(in, 0.0f, 0.0f, 10.0f, false);
    LUDO_CHECK(ludo_interp_make_view(in, rocks, 3, &view) == LUDO_INTERP_OK);
    LUDO_CHECK(ludo_interp_call(in, "radius_of", &view, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 9.0f);
    LUDO_CHECK(ludo_interp_call(in, "lead_radius", &view, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 9.0f);

    /* A function value passed by name (ch2 7.1, 7.3), and n += 1 if keep(x)
       both taken and not. */
    args[0] = view;
    LUDO_CHECK(ludo_interp_function(in, "is_big", &args[1]) == LUDO_INTERP_OK);
    LUDO_CHECK(ludo_interp_call(in, "count_where", args, 2, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_INT && result.as.bits == 2u);

    LUDO_CHECK(ludo_interp_global(in, "MAX_ROCKS", &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_INT && result.as.bits == 64u &&
               result.type == LUDO_TYPE_ID_OF(LUDO_TYPE_USIZE));
    LUDO_CHECK(ludo_interp_global(in, "rock", &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_HANDLE && result.as.handle == 7u);
    LUDO_CHECK(ludo_interp_global(in, "save1", &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_HANDLE && result.as.handle == 3u);

    /* A later band's declaration is refused, not guessed at. */
    LUDO_CHECK(ludo_interp_call(in, "tick", &view, 1, &result) == LUDO_INTERP_UNCHECKED);
}

/* ---- Band 2 (#144): interfaces, bounded generics and the failure line ---- */

/* Lines 208-279. As in band 1, nothing in the program calls them, so this
   harness does; the impl is checked here and is exempt from coverage. */
static const char *const band2_declarations[] = {
    "Ranked", "rank", "best", "checked_count", "report", "total",
};

static ludo_value rocks_view(ludo_interp *in, size_t count) {
    static ludo_value rocks[65];
    static const float radii[] = {9.0f, 4.0f, 10.0f};
    ludo_value view = {0};
    for (size_t i = 0; i < count && i < sizeof rocks / sizeof rocks[0]; i++) {
        rocks[i] = rock_at(in, 0.0f, 0.0f, radii[i % 3], false);
    }
    LUDO_CHECK(ludo_interp_make_view(in, rocks, count, &view) == LUDO_INTERP_OK);
    return view;
}

/* A fallible value: tag 0 is success, tag 1 is failure (ludo_types.h). */
static bool failed_with(const ludo_value *value, uint32_t variant) {
    return value->kind == LUDO_VALUE_AGGREGATE && value->tag == 1 && value->count == 1 &&
           value->items[0].tag == variant;
}

static bool succeeded_with(const ludo_value *value, uint64_t n) {
    return value->kind == LUDO_VALUE_AGGREGATE && value->tag == 0 && value->count == 1 &&
           value->items[0].kind == LUDO_VALUE_INT && value->items[0].as.bits == n;
}

static void run_band2(ludo_interp *in, ludo_type_id rock) {
    ludo_value result = {0};
    ludo_value empty = rocks_view(in, 0);
    ludo_value three = rocks_view(in, 3);
    ludo_value many = rocks_view(in, 65); /* MAX_ROCKS + 1 */

    /* The discharging function is an ordinary fn. */
    ludo_value lone = rock_at(in, 0.0f, 0.0f, 9.0f, false);
    LUDO_CHECK(ludo_interp_call(in, "rank", &lone, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 9.0f);

    /* best[Rock]: rank dispatches to it statically; radii 9, 4, 10 take the
       none arm, then some without and with a new best. */
    LUDO_CHECK(ludo_interp_call_instance(in, "best", &rock, 1, &empty, 1, &result) ==
               LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_AGGREGATE && result.tag == 0);
    LUDO_CHECK(ludo_interp_call_instance(in, "best", &rock, 1, &three, 1, &result) ==
               LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_AGGREGATE && result.tag == 1 &&
               as_f32(&result.items[0].items[2]) == 10.0f);
    /* ch2 5.4: f32 has no impl of Ranked; and without its instance the
       member has nothing to dispatch on. */
    ludo_type_id f32 = LUDO_TYPE_ID_OF(LUDO_TYPE_F32);
    LUDO_CHECK(ludo_interp_call_instance(in, "best", &f32, 1, &three, 1, &result) ==
               LUDO_INTERP_BAD_ARGUMENT);
    LUDO_CHECK(ludo_interp_call(in, "best", &three, 1, &result) == LUDO_INTERP_UNCHECKED);

    /* Both failures, and the success. FieldError's variants: empty is 0,
       too_many is 1. */
    LUDO_CHECK(ludo_interp_call(in, "checked_count", &empty, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(failed_with(&result, 0));
    LUDO_CHECK(ludo_interp_call(in, "checked_count", &many, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(failed_with(&result, 1) && result.items[0].items[0].as.bits == 65u);
    LUDO_CHECK(ludo_interp_call(in, "checked_count", &three, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(succeeded_with(&result, 3u));

    /* The default and the handler's two arms: empty takes `rescue 0` and the
       handler's `return 0`; too many returns n from the handler. */
    LUDO_CHECK(ludo_interp_call(in, "report", &empty, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_INT && result.as.bits == 0u);
    LUDO_CHECK(ludo_interp_call(in, "report", &many, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_INT && result.as.bits == 65u);
    LUDO_CHECK(ludo_interp_call(in, "report", &three, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_INT && result.as.bits == 6u);

    /* `rescue return` propagates the same error value. */
    LUDO_CHECK(ludo_interp_call(in, "total", &empty, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(failed_with(&result, 0));
    LUDO_CHECK(ludo_interp_call(in, "total", &three, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(succeeded_with(&result, 3u));
}

/* ---- Band 3 (#145): memory, views and container operations ---------------- */

/* Chapter 3's. */
static const char *const band3_declarations[] = {
    "Bounds",    "Field", "Tracker", "unit_bounds", "cell_of", "integrate", "integrate_live",
    "positions", "spawn", "despawn", "cull",        "compact", "extremes",
};

static float component(const ludo_value *vector, size_t index) {
    return vector->kind == LUDO_VALUE_AGGREGATE && index < vector->count
               ? as_f32(&vector->items[index])
               : -1.0f;
}

static ludo_value usize_value(uint64_t n) {
    return (ludo_value){
        .kind = LUDO_VALUE_INT, .type = LUDO_TYPE_ID_OF(LUDO_TYPE_USIZE), .as.bits = n};
}

/* The source text of the node a fault names. */
static bool blames(const ludo_interp *in, const ludo_parsed_file *file, const char *source,
                   const char *text) {
    ludo_node_id node = ludo_interp_fault_node(in);
    ludo_span span = file->ast.nodes[node].span;
    return node != 0 && span.length == strlen(text) &&
           memcmp(source + span.offset, text, span.length) == 0;
}

static ludo_value radii_list(ludo_interp *in, const float *radii, size_t count) {
    ludo_value rocks[8];
    ludo_value list = {0};
    for (size_t i = 0; i < count; i++) {
        rocks[i] = rock_at(in, (float)i, 0.0f, radii[i], false);
    }
    LUDO_CHECK(ludo_interp_make_list(in, rocks, count, &list) == LUDO_INTERP_OK);
    return list;
}

static void run_band3(ludo_interp *in, const ludo_parsed_file *file, const char *source) {
    ludo_value result = {0};
    ludo_value args[4];

    LUDO_CHECK(ludo_interp_call(in, "unit_bounds", NULL, 0, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.count == 2 && component(&result.items[0], 0) == 0.0f &&
               component(&result.items[1], 1) == 1.0f);

    /* ch2 2.9.2: toward zero, on both sides of it. */
    args[0] = ludo_value_vec2(in, 17.0f, -17.0f);
    args[1] = ludo_value_f32(8.0f);
    LUDO_CHECK(ludo_interp_call(in, "cell_of", args, 2, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.count == 2 && result.type == LUDO_TYPE_ID_OF(LUDO_TYPE_IVEC2) &&
               result.items[0].as.bits == 2u && (int64_t)result.items[1].as.bits == -2);

    /* ch3 5.10: the two fill arms, MAX_ROCKS items each. */
    ludo_value field = {0};
    LUDO_CHECK(ludo_interp_make_struct(in, "Field", NULL, NULL, 0, &field) == LUDO_INTERP_OK);
    LUDO_CHECK(field.count == 3 && field.items[0].count == 64 && field.items[1].count == 64 &&
               component(&field.items[0].items[63], 0) == 0.0f && field.items[2].as.bits == 0u);

    /* spawn: the append, and the view it takes again counts it. */
    args[0] = ludo_value_ref(&field);
    for (size_t i = 0; i < 3; i++) {
        args[1] = ludo_value_vec2(in, (float)i, 5.0f);
        LUDO_CHECK(ludo_interp_call(in, "spawn", args, 2, &result) == LUDO_INTERP_OK);
        LUDO_CHECK(result.kind == LUDO_VALUE_INT && result.as.bits == i + 1);
    }
    LUDO_CHECK(component(&field.items[0].items[2], 0) == 2.0f);

    /* ch3 6.5: the returned view is the caller's own storage, not a copy. */
    LUDO_CHECK(ludo_interp_call(in, "positions", &field, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.kind == LUDO_VALUE_VIEW && result.count == 3 &&
               result.items == field.items[0].items);

    /* ch3 6.1, 6.12: the writable sub-view moves the live rocks and no other. */
    for (size_t i = 0; i < 4; i++) {
        field.items[1].items[i] = ludo_value_vec2(in, 2.0f, 4.0f);
    }
    args[0] = ludo_value_ref(&field.items[0]);
    args[1] = field.items[1];
    args[2] = usize_value(3);
    args[3] = ludo_value_f32(0.5f);
    LUDO_CHECK(ludo_interp_call(in, "integrate_live", args, 4, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(component(&field.items[0].items[0], 0) == 1.0f &&
               component(&field.items[0].items[2], 1) == 7.0f &&
               component(&field.items[0].items[3], 0) == 0.0f);
    /* ch3 6.11: one past the length faults, and names the slice. */
    args[2] = usize_value(65);
    LUDO_CHECK(ludo_interp_call(in, "integrate_live", args, 4, &result) == LUDO_INTERP_FAULT);
    LUDO_CHECK(ludo_interp_fault(in) == LUDO_FAULT_OUT_OF_BOUNDS);
    LUDO_CHECK(blames(in, file, source, "pos![0..<live]"));

    /* despawn: the last live rock fills the hole, and the assert is the
       caller's bug, with its condition and message (ch5 6.5.1). */
    args[0] = ludo_value_ref(&field);
    args[1] = usize_value(0);
    LUDO_CHECK(ludo_interp_call(in, "despawn", args, 2, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(field.items[2].as.bits == 2u && component(&field.items[0].items[0], 0) == 3.0f);
    args[1] = usize_value(2);
    LUDO_CHECK(ludo_interp_call(in, "despawn", args, 2, &result) == LUDO_INTERP_FAULT);
    LUDO_CHECK(ludo_interp_fault(in) == LUDO_FAULT_ASSERT);
    LUDO_CHECK(blames(in, file, source, "i < f.live"));
    ludo_node_id message = ludo_interp_fault_message(in);
    LUDO_CHECK(message != 0 && file->ast.nodes[message].kind == LUDO_AST_LITERAL);
    LUDO_CHECK(field.items[2].as.bits == 2u);

    /* extremes: a group, taken apart by nothing here, from either return. */
    LUDO_CHECK(ludo_interp_call(in, "extremes", &field, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.count == 2 && component(&result.items[1], 0) == 1.0f);
    field.items[2] = usize_value(0);
    LUDO_CHECK(ludo_interp_call(in, "extremes", &field, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.count == 2 && component(&result.items[0], 0) == 0.0f);

    /* A full field is a panic, and writes nothing. */
    field.items[2] = usize_value(64);
    args[1] = ludo_value_vec2(in, 9.0f, 9.0f);
    LUDO_CHECK(ludo_interp_call(in, "spawn", args, 2, &result) == LUDO_INTERP_FAULT);
    LUDO_CHECK(ludo_interp_fault(in) == LUDO_FAULT_PANIC && ludo_interp_fault_message(in) != 0);
    LUDO_CHECK(field.items[2].as.bits == 64u);

    /* The descending cull. The last rock is dead and lands in slot 1, which an
       ascending cursor would have passed (ch3 12.2.1). */
    static const float dying[] = {3.0f, 0.0f, 5.0f, -1.0f, 0.0f};
    ludo_value list = radii_list(in, dying, 5);
    args[0] = ludo_value_ref(&list);
    LUDO_CHECK(ludo_interp_call(in, "cull", args, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(list.count == 2 && as_f32(&list.items[0].items[2]) == 3.0f &&
               as_f32(&list.items[1].items[2]) == 5.0f);

    /* The order-preserving one, and truncate at the length cuts nothing. */
    static const float mixed[] = {0.0f, 1.0f, 0.0f, 2.0f, 3.0f};
    list = radii_list(in, mixed, 5);
    LUDO_CHECK(ludo_interp_call(in, "compact", args, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(list.count == 3 && as_f32(&list.items[0].items[2]) == 1.0f &&
               as_f32(&list.items[2].items[2]) == 3.0f);
    LUDO_CHECK(ludo_interp_call(in, "compact", args, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(list.count == 3);
}

/* The rules reference.ludo cannot witness, because it never breaks one or
   never reads the answer: each program's t() says whether the rule held, or
   faults. */
typedef struct behaviour {
    ludo_fault fault; /* Whether text is exactly these bytes. */
#define SAME                                                                                       \
    "fn same(a: []u8, b: []u8) -> bool\n"                                                          \
    "  return false unless a.len == b.len\n"                                                       \
    "  for i in 0..<a.len do\n"                                                                    \
    "    return false unless a[i] == b[i]\n"                                                       \
    "  end\n"                                                                                      \
    "  true\n"                                                                                     \
    "end\n"
/* n, when it is under top. */
#define UNDER "fn under(n: i32, top: i32) -> ?i32\n  return none if n >= top\n  n\nend\n"

    /* NONE: t() returns true */
    const char *source;
} behaviour;

static const behaviour behaviours[] = {
    /* ch1 3.2.1: each signed type's least value, folded and evaluated. */
    {LUDO_FAULT_NONE, "const LOW: i8 = -128\n"
                      "const LEAST: i64 = -9223372036854775808\n"
                      "fn t() -> bool\n"
                      "  low: i8 = -128\n"
                      "  least: i64 = -9223372036854775808\n"
                      "  low == LOW and low + 1 == -127 and least == LEAST and least + 1 < 0\n"
                      "end\n"},
    {LUDO_FAULT_OVERFLOW, "fn t() -> bool\n"
                          "  low: i64 = -9223372036854775808\n"
                          "  0 == -low\n"
                          "end\n"},
    /* ch2 8.3: the remainder of a type's least value by -1 is 0, which every width holds. The
       quotient is what overflows. */
    {LUDO_FAULT_NONE, "const LAST: i64 = -9223372036854775808 % -1\n"
                      "fn t() -> bool\n"
                      "  a: i8 = -128\n"
                      "  b: i32 = -2147483648\n"
                      "  c: i64 = -9223372036854775808\n"
                      "  a % -1 == 0 and b % -1 == 0 and c % -1 == 0 and LAST == 0\n"
                      "end\n"},
    {LUDO_FAULT_OVERFLOW, "fn t() -> bool\n"
                          "  low: i64 = -9223372036854775808\n"
                          "  low / -1 == 0\n"
                          "end\n"},
    /* ch2 17.2.1: a string as bytes where a value is handed over. */
    {LUDO_FAULT_NONE, "fn name(p: []u8) -> []u8, ?[]u8\n"
                      "  return \"ab\", \"cd\"\n"
                      "end\n"
                      "fn plain(p: []u8) -> []u8\n"
                      "  \"ef\"\n"
                      "end\n"
                      "fn given(v: ?[]u8) -> []u8\n"
                      "  match v do\n"
                      "    some(b) then\n"
                      "      return b\n"
                      "    end\n"
                      "    none then\n"
                      "      return \"none\"\n"
                      "    end\n"
                      "  end\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  a, b := name(\"x\")\n"
                      "  same(a, \"ab\") and same(given(b), \"cd\") and\n"
                      "    same(plain(\"x\"), \"ef\") and same(given(\"gh\"), \"gh\")\n"
                      "end\n" SAME},
    /* Band 6 (#148): text, UFCS and loops over places. */
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  low: i8 = -5\n"
                      "  high: u64 = 18446744073709551615\n"
                      "  buf: ![64]u8 = { [_] = 0 }\n"
                      "  same(format(buf!, \"a {} {} {} {x} }{\", low, high, high > 1), \"a -5 "
                      "18446744073709551615 true {x} }{\")\n"
                      "end\n" SAME},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  low: i64 = -9223372036854775807\n"
                      "  zero: u8 = 0\n"
                      "  buf: ![64]u8 = { [_] = 0 }\n"
                      "  same(format(buf!, \"{} {}\", low - 1, zero), \"-9223372036854775808 0\")\n"
                      "end\n" SAME},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  a: f32 = 0.1\n"
                      "  b: f64 = 0.1\n"
                      "  zero: f32 = 0.0\n"
                      "  big: f32 = 16777216.0\n"
                      "  buf: ![64]u8 = { [_] = 0 }\n"
                      "  same(format(buf!, \"{} {} {} {} {}\", a, b, 1.0 + a - a, -zero, big), "
                      "\"0.1 0.1 1.0 -0.0 16777216.0\")\n"
                      "end\n" SAME},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  a: f64 = 0.1\n"
                      "  b: f64 = 0.2\n"
                      "  c: f64 = 123456789.125\n"
                      "  d: f64 = 0.000001\n"
                      "  buf: ![64]u8 = { [_] = 0 }\n"
                      "  same(format(buf!, \"{} {} {}\", a + b, c, d), \"0.30000000000000004 "
                      "123456789.125 0.000001\")\n"
                      "end\n" SAME},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  big: f32 = 1.0\n"
                      "  buf: ![64]u8 = { [_] = 0 }\n"
                      "  same(format(buf!, \"{} {} {}\", big / 0.0, 0.0 - big / 0.0, (big - big) / "
                      "0.0), \"inf -inf nan\")\n"
                      "end\n" SAME},
    {LUDO_FAULT_NONE,
     "fn t() -> bool\n"
     "  a: f64 = 100000000000000000000000.0\n"
     "  b: f64 = 5960464477539063.0\n"
     "  buf: ![64]u8 = { [_] = 0 }\n"
     "  same(format(buf!, \"{} {}\", a, b), \"100000000000000000000000.0 5960464477539063.0\")\n"
     "end\n" SAME},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  buf: ![4]u8 = { [_] = 9 }\n"
                      "  n := format(buf!, \"ab{}c\", \"\u{20AC}\").len\n"
                      "  n == 2 and buf[2] == 9 and buf[3] == 9\n"
                      "end\n"},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  buf: ![5]u8 = { [_] = 9 }\n"
                      "  same(format(buf!, \"ab{}c\", \"\u{20AC}\"), \"ab\u{20AC}\")\n"
                      "end\n" SAME},
    {LUDO_FAULT_NONE,
     "fn t() -> bool\n"
     "  bad: [5]u8 = { 0xE2, 0x82, 0x41, 0xF0, 0x80 }\n"
     "  n: usize = 0\n"
     "  for c in bad.chars() do\n"
     "    n += 1 if c as u32 == 0xFFFD\n"
     "    n += 10 if c as u32 == 0x41\n"
     "  end\n"
     "  buf: ![16]u8 = { [_] = 0 }\n"
     "  n == 13 and same(format(buf!, \"{}\", bad), \"\u{FFFD}A\u{FFFD}\u{FFFD}\")\n"
     "end\n" SAME},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  n: u32 = 0\n"
                      "  k: usize = 0\n"
                      "  for c in \"a\u{E9}\u{1F600}\".chars() do\n"
                      "    n = c as u32\n"
                      "    k += 1\n"
                      "  end\n"
                      "  n == 0x1F600 and k == 3\n"
                      "end\n"},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  b: !TextBuf[4] = {}\n"
                      "  b!.append(\"ab\")\n"
                      "  b!.append(\"\u{20AC}\")\n"
                      "  two := b.len\n"
                      "  b!.append(\"cd\")\n"
                      "  four := b.len\n"
                      "  b!.clear()\n"
                      "  two == 2 and four == 4 and b.len == 0\n"
                      "end\n"},
    {LUDO_FAULT_NONE, "type P = struct\n"
                      "  x: i32\n"
                      "end\n"
                      "fn grow(p: !P, by: i32) -> i32\n"
                      "  p!.x += by\n"
                      "  p.x\n"
                      "end\n"
                      "fn twice(p: P) -> i32\n"
                      "  p.x * 2\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  p: !P = { x = 1 }\n"
                      "  a := p!.grow(4)\n"
                      "  a == 5 and p.twice() == 10 and p.x == 5\n"
                      "end\n"},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  a: ![3]i32 = { 1, 2, 3 }\n"
                      "  for x in a! do\n"
                      "    continue if x == 2\n"
                      "    x! += 10\n"
                      "  end\n"
                      "  a[0] == 11 and a[1] == 2 and a[2] == 13\n"
                      "end\n"},

    /* ch2 2.9.1-2.9.4 */
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  a: i32 = 300\n"
                      "  b: i32 = -1\n"
                      "  c: i32 = 200\n"
                      "  d: u32 = 4294967295\n"
                      "  _ = $.vec2(0.0, 0.0)\n"
                      "  return false unless a as u8 == 44\n"
                      "  return false unless b as u8 == 255\n"
                      "  return false unless c as i8 == -56\n"
                      "  return false unless d as i32 == -1\n"
                      "  return false unless b as i64 == -1\n"
                      "  b as u64 == 18446744073709551615\n"
                      "end\n"},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  big: f64 = 1e300\n"
                      "  low: f32 = -2.75\n"
                      "  zero: f64 = 0.0\n"
                      "  nan := zero / zero\n"
                      "  odd: i32 = 16777217\n"
                      "  return false unless big as i32 == 2147483647\n"
                      "  return false unless (-big) as i32 + 1 == -2147483647\n"
                      "  return false unless big as u64 == 18446744073709551615\n"
                      "  return false unless low as i32 == -2\n"
                      "  return false unless low as u8 == 0\n"
                      "  return false unless nan as i32 == 0\n"
                      "  return false unless odd as f32 == 16777216.0\n"
                      "  big as f32 > 1e38\n"
                      "end\n"},
    /* ch3 5.10.5: the fill is evaluated once, after the items, even for none. */
    {LUDO_FAULT_NONE, "fn next(n: ![1]i32) -> i32\n"
                      "  n![0] += 1\n"
                      "  n[0]\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  n: ![1]i32 = { 0 }\n"
                      "  a: [4]i32 = { next(n!), [_] = next(n!) }\n"
                      "  b: [1]i32 = { 0, [_] = next(n!) }\n"
                      "  return false unless a[0] == 1 and a[1] == 2 and a[3] == 2\n"
                      "  n[0] == 3 and b[0] == 0\n"
                      "end\n"},
    /* An array is a value; a view is a window on one. */
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  a: ![3]i32 = { 1, 2, 3 }\n"
                      "  b := a\n"
                      "  v := a[1..<3]\n"
                      "  a![1] = 9\n"
                      "  w := a[1..<3]\n"
                      "  _ = b\n"
                      "  b[1] == 2 and w[0] == 9\n"
                      "end\n"},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  a: ![4]i32 = { 1, 2, 3, 4 }\n"
                      "  v := a![1..<4]\n"
                      "  w := v[1..<3]\n"
                      "  v![1] = 7\n"
                      "  w.len == 2 and w[0] == 7 and w[1] == 4\n"
                      "end\n"},
    /* ch3 12.3: both directions, and an inverted range has no turns. */
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  s: i32 = 0\n"
                      "  lo: i32 = -2\n"
                      "  hi: i32 = 3\n"
                      "  for i in hi>..lo do\n"
                      "    s = s * 10 + i\n"
                      "  end\n"
                      "  for i in hi..<lo do\n"
                      "    s = 0\n"
                      "    _ = i\n"
                      "  end\n"
                      "  s == 20988\n"
                      "end\n"},
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  s: i32 = 0\n"
                      "  a: [3]i32 = { 1, 2, 3 }\n"
                      "  for x in a do\n"
                      "    s = s * 10 + x\n"
                      "  end\n"
                      "  s == 123\n"
                      "end\n"},
    /* ch2 9.11: a fallback is injected where the inner type is itself optional. */
    {LUDO_FAULT_NONE, "type Bad = enum\n"
                      "  no\n"
                      "end\n"
                      "fn bad() -> ?i32 rescue Bad\n"
                      "  return Bad.no\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  outer: ??i32 = none\n"
                      "  return ((outer or 3) or 4) == 3 and ((bad() rescue 5) or 4) == 5\n"
                      "end\n"},
    /* ch2 9.8 (#343): a ?T on the right gives a ?T, and runs only where the left is none. */
    {LUDO_FAULT_NONE, "fn found(n: i32) -> ?i32\n"
                      "  $.assert(n != 9, \"the right side ran\")\n"
                      "  return none if n < 0\n"
                      "  n\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  a := found(1) or found(9)\n"
                      "  b := found(-1) or found(2)\n"
                      "  c := found(-1) or found(-2)\n"
                      "  d := found(-1) or found(-2) or 3\n"
                      "  e := found(-1) or found(4) or found(9)\n"
                      "  return (a or 0) == 1 and (b or 0) == 2 and (c or 7) == 7 and d == 3 and\n"
                      "         (e or 0) == 4\n"
                      "end\n"},
    /* ch2 5.5.1: the constraint's argument is a type that the parameter makes. */
    {LUDO_FAULT_NONE, "type Rock = struct\n"
                      "  size: i32\n"
                      "end\n"
                      "type Shown[T] = interface\n"
                      "  fn show(v: T) -> i32\n"
                      "end\n"
                      "impl Rock: Shown[?Rock]\n"
                      "fn show(v: ?Rock) -> i32\n"
                      "  v?.size or -1\n"
                      "end\n"
                      "fn both[T: Shown[?T]](x: T) -> i32\n"
                      "  gone: ?T = none\n"
                      "  show(x) + show(gone)\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  rock: Rock = { size = 5 }\n"
                      "  both(rock) == 4\n"
                      "end\n"},
    /* ch3 14: destructured, and handed on whole. */
    {LUDO_FAULT_NONE, "fn two(n: i32) -> i32, ?i32\n"
                      "  return n, n + 1\n"
                      "end\n"
                      "fn again() -> i32, ?i32\n"
                      "  return two(4)\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  a, b := again()\n"
                      "  _, c := two(1)\n"
                      "  a == 4 and (b or 0) == 5 and (c or 0) == 2\n"
                      "end\n"},
    /* ch1 5.3: a default is evaluated where the literal omits it. */
    {LUDO_FAULT_NONE, "const N: usize = 2\n"
                      "type T = struct\n"
                      "  a: ?i32 = 7\n"
                      "  b: [N + 1]u8 = { [_] = 1 }\n"
                      "end\n"
                      "fn mk() -> ?T\n"
                      "  { a = none }\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  x := mk()\n"
                      "  y: T = {}\n"
                      "  n := x?.b.len or 0\n"
                      "  n == 3 and (y.a or 0) == 7 and y.b[2] == 1\n"
                      "end\n"},
    /* ch3 6.11, 6.11.1 */
    {LUDO_FAULT_NONE, "fn t() -> bool\n"
                      "  a: [2]i32 = { 1, 2 }\n"
                      "  v := a[2..<2]\n"
                      "  v.len == 0\n"
                      "end\n"},
    {LUDO_FAULT_OUT_OF_BOUNDS, "fn t() -> bool\n"
                               "  a: [2]i32 = { 1, 2 }\n"
                               "  i := a.len\n"
                               "  a[i] == 0\n"
                               "end\n"},
    {LUDO_FAULT_OUT_OF_BOUNDS, "fn t() -> bool\n"
                               "  a: [2]i32 = { 1, 2 }\n"
                               "  v := a[2..<1]\n"
                               "  v.len == 0\n"
                               "end\n"},
    {LUDO_FAULT_OUT_OF_BOUNDS, "fn t() -> bool\n"
                               "  a: ![2]i32 = { 1, 2 }\n"
                               "  v := a![0..<1]\n"
                               "  v![1] = 3\n"
                               "  true\n"
                               "end\n"},
    {LUDO_FAULT_PANIC, "fn t() -> bool\n"
                       "  $.panic(\"no\")\n"
                       "end\n"},
    /* ch2 9.8 (#199): a binding condition, on the taken path and the other. */
    {LUDO_FAULT_NONE, UNDER "fn pick(n: i32) -> i32\n"
                            "  if e := under(n, 2) then\n"
                            "    return e\n"
                            "  elseif g := under(n, 4) then\n"
                            "    return g * 10\n"
                            "  else\n"
                            "    return -1\n"
                            "  end\n"
                            "end\n"
                            "fn t() -> bool\n"
                            "  pick(1) == 1 and pick(3) == 30 and pick(5) == -1\n"
                            "end\n"},
    {LUDO_FAULT_NONE, UNDER "fn t() -> bool\n"
                            "  n: i32 = 0\n"
                            "  s: i32 = 0\n"
                            "  while e := under(n, 5) do\n"
                            "    n += 1\n"
                            "    continue if e == 1\n"
                            "    s = s * 10 + e\n"
                            "  end\n"
                            "  while e := under(n, 5) do\n"
                            "    s = e\n"
                            "  end\n"
                            "  n == 5 and s == 234\n"
                            "end\n"},
    {LUDO_FAULT_NONE, UNDER "fn after(n: i32) -> i32\n"
                            "  return -1 unless e := under(n, 2)\n"
                            "  e + 10\n"
                            "end\n"
                            "fn inside(n: i32) -> i32\n"
                            "  return e + 20 if e := under(n, 2)\n"
                            "  return -2\n"
                            "end\n"
                            "fn t() -> bool\n"
                            "  after(1) == 11 and after(3) == -1 and inside(1) == 21 and\n"
                            "    inside(3) == -2\n"
                            "end\n"},
    {LUDO_FAULT_NONE, UNDER "fn t() -> bool\n"
                            "  s: i32 = 0\n"
                            "  lo: i32 = 0\n"
                            "  hi: i32 = 9\n"
                            "  for i in hi>..lo do\n"
                            "    continue unless e := under(i, 6)\n"
                            "    s = s * 10 + e\n"
                            "    break if g := under(e, 4)\n"
                            "  end\n"
                            "  s == 543\n"
                            "end\n"},
    /* The bound value is a copy, and a present `false` is present. */
    {LUDO_FAULT_NONE, "type P = struct\n"
                      "  x: i32\n"
                      "end\n"
                      "fn t() -> bool\n"
                      "  p: ?P = { x = 1 }\n"
                      "  no: ?bool = false\n"
                      "  return false unless q := p\n"
                      "  p = { x = 2 }\n"
                      "  return false unless b := no\n"
                      "  q.x == 1 and not b\n"
                      "end\n"},
    /* No typed form exists for a condition to be rewritten as (ch1 11.3.1). */
    {LUDO_FAULT_NONE, "#explicit\n"
                      "fn t() -> bool\n"
                      "  n: ?i32 = 3\n"
                      "  return false unless e := n\n"
                      "  e == 3\n"
                      "end\n"},
    {LUDO_FAULT_PANIC, UNDER "fn t() -> bool\n"
                             "  $.panic(\"none\") unless e := under(3, 2)\n"
                             "  e == 3\n"
                             "end\n"},
};

/* The programs above, and the two List methods' edges through a caller's list. */
static void check_behaviours(void) {
    static const char list_source[] = "fn cut(xs: !List[i32], n: usize)\n"
                                      "  xs!.truncate(n)\n"
                                      "end\n"
                                      "fn drop(xs: !List[i32], i: usize) -> i32\n"
                                      "  xs!.swap_remove(i)\n"
                                      "end\n"
                                      "fn sum(xs: []i32) -> i32\n"
                                      "  s: i32 = 0\n"
                                      "  for x in xs do\n"
                                      "    s += x\n"
                                      "  end\n"
                                      "  s\n"
                                      "end\n"
                                      "fn add(xs: !List[i32], n: i32) -> i32\n"
                                      "  xs!.push(n) rescue e then\n"
                                      "    return 0\n"
                                      "  end\n"
                                      "  xs[xs.len - 1]\n"
                                      "end\n"
                                      "fn room(xs: !List[i32], n: usize) -> bool\n"
                                      "  xs!.reserve(n) rescue e then\n"
                                      "    return false\n"
                                      "  end\n"
                                      "  true\n"
                                      "end\n"
                                      "fn later(xs: List[i32])\n"
                                      "  ps := xs.pairs()\n"
                                      "end\n"
                                      "fn t(xs: List[i32]) -> bool\n"
                                      "  ys := xs\n"
                                      "  sum(ys) == 6\n"
                                      "end\n";
    size_t count = sizeof behaviours / sizeof behaviours[0];
    for (size_t i = 0; i <= count; i++) {
        const char *source = i < count ? behaviours[i].source : list_source;
        ludo_session *session = NULL;
        const ludo_parsed_file *file = NULL;
        const ludo_checked_program *checked = NULL;
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_interp *in = NULL;
        ludo_value result = {0};
        LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
        LUDO_CHECK(ludo_parse_file(session, "t.ludo", source, strlen(source), &file) ==
                   LUDO_FRONTEND_OK);
        LUDO_CHECK(ludo_check_program(session, file, &checked) == LUDO_FRONTEND_OK);
        LUDO_CHECK(file->diagnostic_count == 0 && checked->diagnostic_count == 0);
        ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
        ludo_stub_constants(&constants);
        LUDO_CHECK(ludo_interp_create(checked, &host, &constants, &in) == LUDO_INTERP_OK);
        if (in != NULL && i < count) {
            ludo_interp_status status = ludo_interp_call(in, "t", NULL, 0, &result);
            bool held =
                behaviours[i].fault == LUDO_FAULT_NONE
                    ? status == LUDO_INTERP_OK && result.as.boolean
                    : status == LUDO_INTERP_FAULT && ludo_interp_fault(in) == behaviours[i].fault;
            LUDO_CHECK(held);
            if (!held) {
                (void)fprintf(stderr, "status %d, fault %d for:\n%s\n", (int)status,
                              (int)ludo_interp_fault(in), source);
            }
        } else if (in != NULL) {
            ludo_value ints[3];
            ludo_value list = {0};
            ludo_value args[2];
            for (size_t k = 0; k < 3; k++) {
                ints[k] = (ludo_value){.kind = LUDO_VALUE_INT,
                                       .type = LUDO_TYPE_ID_OF(LUDO_TYPE_I32),
                                       .as.bits = k + 1};
            }
            LUDO_CHECK(ludo_interp_make_list(in, ints, 3, &list) == LUDO_INTERP_OK);
            LUDO_CHECK(ludo_interp_call(in, "t", &list, 1, &result) == LUDO_INTERP_OK &&
                       result.as.boolean);
            args[0] = ludo_value_ref(&list);
            /* ch3 11.13.5: a bound past the end cuts nothing. */
            args[1] = usize_value(9);
            LUDO_CHECK(ludo_interp_call(in, "cut", args, 2, &result) == LUDO_INTERP_OK);
            LUDO_CHECK(list.count == 3);
            /* ch3 11.13.3: an index past the end is a fault. */
            args[1] = usize_value(3);
            LUDO_CHECK(ludo_interp_call(in, "drop", args, 2, &result) == LUDO_INTERP_FAULT);
            LUDO_CHECK(ludo_interp_fault(in) == LUDO_FAULT_OUT_OF_BOUNDS && list.count == 3);
            args[1] = usize_value(0);
            LUDO_CHECK(ludo_interp_call(in, "drop", args, 2, &result) == LUDO_INTERP_OK);
            LUDO_CHECK(result.as.bits == 1u && list.count == 2 && list.items[0].as.bits == 3u);
            /* ch3 11.6, 11.7: a push lands at the end, reserving changes no
               length, and room that cannot be had is an error, not a fault. */
            args[1] = usize_value(5);
            LUDO_CHECK(ludo_interp_call(in, "room", args, 2, &result) == LUDO_INTERP_OK);
            LUDO_CHECK(result.as.boolean && list.count == 2);
            const ludo_value *kept = list.items;
            args[1] = ints[1];
            for (size_t k = 0; k < 5; k++) {
                LUDO_CHECK(ludo_interp_call(in, "add", args, 2, &result) == LUDO_INTERP_OK);
                LUDO_CHECK(result.as.bits == 2u && list.count == 3 + k && list.items == kept);
            }
            args[1] = usize_value(SIZE_MAX);
            LUDO_CHECK(ludo_interp_call(in, "room", args, 2, &result) == LUDO_INTERP_OK);
            LUDO_CHECK(!result.as.boolean && list.count == 7 && list.items[0].as.bits == 3u);
            LUDO_CHECK(ludo_interp_call(in, "cut", args, 2, &result) == LUDO_INTERP_OK);
            args[1] = usize_value(2);
            LUDO_CHECK(ludo_interp_call(in, "cut", args, 2, &result) == LUDO_INTERP_OK);
            args[1] = usize_value(1);
            LUDO_CHECK(ludo_interp_call(in, "drop", args, 2, &result) == LUDO_INTERP_OK);
            LUDO_CHECK(result.as.bits == 2u && list.count == 1);
            /* A PENDING function is refused, not guessed at. */
            LUDO_CHECK(ludo_interp_call(in, "later", args, 1, &result) == LUDO_INTERP_UNCHECKED);
        }
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
    }
}

/* The exempt list the report reads (#139), so the band tests and the report
   cannot disagree about which nodes count. */
static bool load_exempt(ludo_coverage_exempt *exempt) {
    size_t length = 0;
    size_t bad_line = 0;
    char *text = read_text("src/interp/coverage.exempt", &length);
    bool ok = text != NULL && ludo_coverage_exempt_parse(text, length, exempt, &bad_line);
    free(text); /* ludo-allow-malloc */
    return ok;
}

static void print_region(void *context, ludo_node_id id, size_t unreached) {
    const ludo_ast *ast = context;
    (void)fprintf(stderr, "unreached %s at byte %zu (%zu nodes)\n",
                  ludo_ast_kind_name(ast->nodes[id].kind), ast->nodes[id].span.offset, unreached);
}

static void check_exempt_parse(void) {
    ludo_coverage_exempt exempt;
    size_t bad = 0;
    static const char good[] = "# comment\n\nsubtree named-type  a type\n  node struct shape\r\n";
    LUDO_CHECK(ludo_coverage_exempt_parse(good, sizeof good - 1, &exempt, &bad));
    LUDO_CHECK(exempt.kinds[LUDO_AST_NAMED_TYPE] == LUDO_EXEMPT_SUBTREE);
    LUDO_CHECK(exempt.kinds[LUDO_AST_STRUCT] == LUDO_EXEMPT_NODE);
    LUDO_CHECK(exempt.kinds[LUDO_AST_FN] == LUDO_EXEMPT_NONE);

    /* Each of these is refused, and names its line. */
    static const char *const bad_lists[] = {
        "node struct\n",           /* no reason */
        "node structure a typo\n", /* no such kind */
        "skip struct a mode that is not one\n",
        "node struct one\nnode struct two\n", /* two reasons, one stale */
    };
    static const size_t bad_lines[] = {1, 1, 1, 2};
    for (size_t i = 0; i < sizeof bad_lists / sizeof bad_lists[0]; i++) {
        LUDO_CHECK(!ludo_coverage_exempt_parse(bad_lists[i], strlen(bad_lists[i]), &exempt, &bad));
        LUDO_CHECK(bad == bad_lines[i]);
    }

    /* The committed list parses. */
    LUDO_CHECK(load_exempt(&exempt));
}

typedef struct regions {
    ludo_node_id ids[4];
    size_t counts[4];
    size_t count;
} regions;

static void collect_region(void *context, ludo_node_id id, size_t unreached) {
    regions *r = context;
    if (r->count < 4) {
        r->ids[r->count] = id;
        r->counts[r->count] = unreached;
    }
    r->count++;
}

static void check_regions(void) {
    /* module { fn a: named-type { ident }   fn b { block { ident } } } */
    static const ludo_ast_node nodes[] = {
        {0},
        {.kind = LUDO_AST_MODULE, .first_child = 2},
        {.kind = LUDO_AST_FN, .first_child = 3, .next_sibling = 5},
        {.kind = LUDO_AST_NAMED_TYPE, .first_child = 4},
        {.kind = LUDO_AST_IDENT},
        {.kind = LUDO_AST_FN, .first_child = 6},
        {.kind = LUDO_AST_BLOCK, .first_child = 7},
        {.kind = LUDO_AST_IDENT},
    };
    const ludo_ast ast = {nodes, sizeof nodes / sizeof nodes[0], 1};
    ludo_coverage_exempt exempt = {0};
    ludo_node_id stack[sizeof nodes / sizeof nodes[0]];
    exempt.kinds[LUDO_AST_MODULE] = LUDO_EXEMPT_NODE;
    exempt.kinds[LUDO_AST_NAMED_TYPE] = LUDO_EXEMPT_SUBTREE;

    /* fn a ran; its type never runs and is exempt. fn b never ran, and is one
       region of three nodes, not three lines. */
    bool executed[8] = {false, false, true, false, false, false, false, false};
    regions r = {0};
    LUDO_CHECK(ludo_coverage_unreached(&ast, executed, &exempt, 1, stack, collect_region, &r) ==
               3u);
    LUDO_CHECK(r.count == 1 && r.ids[0] == 5 && r.counts[0] == 3);

    /* A reached node inside an unreached region is not counted, and does not
       split the region. */
    executed[6] = true;
    r = (regions){0};
    LUDO_CHECK(ludo_coverage_unreached(&ast, executed, &exempt, 1, stack, collect_region, &r) ==
               2u);
    LUDO_CHECK(r.count == 1 && r.ids[0] == 5 && r.counts[0] == 2);

    /* Everything ran: no region. A walk rooted at a node does not wander into
       its siblings. */
    memset(executed, 1, sizeof executed);
    r = (regions){0};
    LUDO_CHECK(ludo_coverage_unreached(&ast, executed, &exempt, 1, stack, collect_region, &r) ==
               0u);
    LUDO_CHECK(r.count == 0);
    executed[5] = false;
    LUDO_CHECK(ludo_coverage_unreached(&ast, executed, &exempt, 2, stack, NULL, NULL) == 0u);
}

/* ---- Band 4 (#146): the reference program's three modules ---------------- */

static const char *const band4_declarations[] = {
    "hud.banner_radius",
    "hud.squared",
    "vec_utils.length_sq",
    "vec_utils.shrink",
};

static void run_band4(ludo_interp *in) {
    static const char *const names[] = {"r", "theta"};
    ludo_value result = {0};
    ludo_value args[2] = {ludo_value_f32(8.0f), ludo_value_f32(0.0f)};

    /* hud builds a Polar and shrinks it through vec_utils, whose root file
       halves it through its own second file. */
    LUDO_CHECK(ludo_interp_call(in, "hud.banner_radius", args, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 4.0f);
    args[0] = ludo_value_f32(3.0f);
    args[1] = ludo_value_f32(4.0f);
    LUDO_CHECK(ludo_interp_call(in, "hud.squared", args, 2, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 25.0f);
    LUDO_CHECK(ludo_interp_call(in, "vec_utils.length_sq", args, 2, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(as_f32(&result) == 25.0f);

    /* Both sides of near_zero, against the library's own constant, and Polar's
       defaults. */
    ludo_value polar = {0};
    LUDO_CHECK(ludo_interp_make_struct(in, "vec_utils.Polar", names, args, 0, &polar) ==
               LUDO_INTERP_OK);
    LUDO_CHECK(ludo_interp_call(in, "vec_utils.shrink", &polar, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.count == 2 && as_f32(&result.items[0]) == 0.0f);
    args[0] = ludo_value_f32(0.0004f);
    LUDO_CHECK(ludo_interp_make_struct(in, "vec_utils.Polar", names, args, 2, &polar) ==
               LUDO_INTERP_OK);
    LUDO_CHECK(ludo_interp_call(in, "vec_utils.shrink", &polar, 1, &result) == LUDO_INTERP_OK);
    LUDO_CHECK(result.count == 2 && as_f32(&result.items[0]) == 0.0002f &&
               as_f32(&result.items[1]) == 4.0f);

    /* scale is vec_utils' own, and the entry file binds no such name. */
    LUDO_CHECK(ludo_interp_call(in, "scale.halve", args, 1, &result) == LUDO_INTERP_UNCHECKED);
}

/* Every module but the entry file ran whole: no region of its own is left. */
static void check_modules_reached(const ludo_checked_program *checked, const bool *executed,
                                  const ludo_coverage_exempt *exempt, ludo_node_id *stack) {
    LUDO_CHECK(checked->module_count == 4);
    for (size_t m = 0; m + 1 < checked->module_count; m++) {
        const ludo_module *module = &checked->modules[m];
        for (ludo_node_id it = 1; it < module->file->ast.count; it++) {
            LUDO_CHECK(checked->facts[module->base + it].state != LUDO_CHECK_PENDING);
        }
        LUDO_CHECK(ludo_coverage_unreached(&module->file->ast, executed + module->base, exempt,
                                           module->file->ast.root, stack, print_region,
                                           (void *)&module->file->ast) == 0);
    }
}

/* Each position a qualified name can take, checked and run. */
static void check_qualified_names(void) {
    static const test_file program[] = {
        {"main.ludo",
         "use \"./world.ludo\"\n"
         "type Pebble = struct\n  at: world.Rock = { radius = 2.0 }\nend\n"
         "fn rank(v: Pebble) -> f32\n  v.at.radius\nend\n"
         "impl Pebble: world.Ranked[Pebble]\n"
         "const ROWS: usize = world.COUNT + 1\n"
         "fn sum(xs: [ROWS]i32) -> i32\n  xs[0] + xs[2]\nend\n"
         "fn rows() -> i32\n  sum({ 1, 2, 3 })\nend\n"
         "fn size(s: world.Shape) -> f32\n  match s do\n    point then\n      return 0.0\n    end\n"
         "    circle(r) then\n      return r\n    end\n  end\nend\n"
         "fn sizes() -> f32\n  size(world.Shape.circle(3.0)) + size(world.Shape.point)\nend\n"
         "fn best() -> f32\n  xs: [2]Pebble = { {}, { at = { radius = 5.0 } } }\n"
         "  world.top(xs[0..<2])\nend\n"
         "fn load(n: i32) -> i32 rescue world.Err\n  world.get(n) rescue return\nend\n"
         "fn loaded(n: i32) -> i32\n  load(n) rescue e then\n    return 0 - 1\n  end\nend\n"
         "fn apply(f: fn(i32) -> i32) -> i32\n  f(20)\nend\n"
         "fn passed() -> i32\n  apply(world.double)\nend\n"
         "fn each(xs: ![]world.Rock, act: fn(!world.Rock))\n"
         "  for i in 0..<xs.len do\n    act(xs![i])\n  end\nend\n"
         "fn changed() -> f32\n  xs: ![2]world.Rock = { { radius = 1.0 }, { radius = 4.0 } }\n"
         "  each(xs!, world.widen)\n  xs[1].radius\nend\n"
         "fn grown() -> f32\n  rock: !world.Rock = world.Rock{ radius = 7.0 }\n  "
         "world.widen(rock!)\n"
         "  rock.radius\nend\n",
         0},
        {"world.ludo",
         "pub const COUNT: usize = 2\n"
         "pub type Rock = struct\n  radius: f32\nend\n"
         "pub type Shape = enum\n  point\n  circle(f32)\nend\n"
         "pub type Err = enum\n  bad\nend\n"
         "pub type Ranked[T] = interface\n  fn rank(v: T) -> f32\nend\n"
         "pub fn top[T: Ranked[T]](xs: []T) -> f32\n  best: !f32 = 0.0\n  for x in xs do\n"
         "    r := rank(x)\n    best = r if r > best\n  end\n  best\nend\n"
         "pub fn get(n: i32) -> i32 rescue Err\n  return Err.bad if n < 0\n  n\nend\n"
         "pub fn double(n: i32) -> i32\n  n + n\nend\n"
         "pub fn widen(r: !Rock)\n  r!.radius += 1.0\nend\n",
         0},
    };
    static const struct {
        const char *name;
        double value;
    } calls[] = {{"rows", 4.0},    {"sizes", 3.0},   {"best", 5.0},
                 {"passed", 40.0}, {"changed", 5.0}, {"grown", 8.0}};
    ludo_session *session = NULL;
    test_program files;
    LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
    const ludo_checked_program *checked = test_program_check(session, program, 2, &files);
    ludo_interp *in = NULL;
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    LUDO_CHECK(checked != NULL && checked->diagnostic_count == 0);
    if (checked != NULL && checked->diagnostic_count == 0) {
        LUDO_CHECK(ludo_interp_create(checked, &host, &constants, &in) == LUDO_INTERP_OK);
        ludo_value result = {0};
        for (size_t i = 0; i < sizeof calls / sizeof calls[0]; i++) {
            LUDO_CHECK(ludo_interp_call(in, calls[i].name, NULL, 0, &result) == LUDO_INTERP_OK);
            double got = result.kind == LUDO_VALUE_FLOAT ? result.as.number
                                                         : (double)(int64_t)result.as.bits;
            if (got != calls[i].value) {
                (void)fprintf(stderr, "%s gave %f\n", calls[i].name, got);
            }
            LUDO_CHECK(got == calls[i].value);
        }
    }
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* ---- Band 5 (#147): top level, persist, and what survives a frame -------- */

/* What the program asked of its host, one line per call. A printed line is its
   own bytes, as a host shows it; any other call is its name and its values.
   Every call goes on to the stub, which answers from its table. */
typedef struct recorder {
    char text[16384]; /* a full field and a canvas of rocks, one line each */
    size_t length;
    size_t calls;
    ludo_host stub;
} recorder;

static void record(recorder *out, const void *bytes, size_t len) {
    bool fits = out->length + len + 1 < sizeof out->text;
    LUDO_CHECK(fits);
    if (fits) {
        if (len != 0) {
            memcpy(out->text + out->length, bytes, len);
        }
        out->length += len;
        out->text[out->length++] = '\n';
        out->text[out->length] = '\0';
        out->calls++;
    }
}

static void record_line(recorder *out, const char *line) { record(out, line, strlen(line)); }

/* " (x,y)" and the like, at the end of a line being put together. */
static void add_vec2(char *line, size_t size, ludo_vec2 v) {
    size_t used = strlen(line);
    (void)snprintf(line + used, size - used, " (%g,%g)", (double)v.x, (double)v.y);
}

static void add_paint(char *line, size_t size, const ludo_paint *paint, ludo_blend blend) {
    static const char *const blends[] = {"alpha", "additive", "multiply"};
    size_t used = strlen(line);
    if (paint->kind == LUDO_PAINT_TEXTURE) {
        (void)snprintf(line + used, size - used, " image %u %s", paint->texture.image,
                       blends[blend]);
    } else {
        (void)snprintf(line + used, size - used, " #%02x%02x%02x%02x %s", paint->color.r,
                       paint->color.g, paint->color.b, paint->color.a, blends[blend]);
    }
}

static void record_print(void *context, const uint8_t *bytes, size_t len) {
    record(context, bytes, len);
}

static void record_fill_rect(void *context, ludo_target_id target, const ludo_rect_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "fill_rect %u", target);
    add_vec2(line, sizeof line, desc->position);
    add_vec2(line, sizeof line, desc->size);
    add_paint(line, sizeof line, &desc->paint, desc->blend);
    record_line(context, line);
}

static void record_fill_ellipse(void *context, ludo_target_id target,
                                const ludo_ellipse_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "fill_ellipse %u", target);
    add_vec2(line, sizeof line, desc->position);
    add_vec2(line, sizeof line, desc->size);
    add_paint(line, sizeof line, &desc->paint, desc->blend);
    record_line(context, line);
}

static void record_stroke_rect(void *context, ludo_target_id target,
                               const ludo_rect_stroke_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "stroke_rect %u %g", target, (double)desc->thickness);
    add_vec2(line, sizeof line, desc->position);
    add_vec2(line, sizeof line, desc->size);
    add_paint(line, sizeof line, &desc->paint, desc->blend);
    record_line(context, line);
}

static void record_stroke_line(void *context, ludo_target_id target, const ludo_line_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "stroke_line %u %g", target, (double)desc->thickness);
    add_vec2(line, sizeof line, desc->point_a);
    add_vec2(line, sizeof line, desc->point_b);
    add_paint(line, sizeof line, &desc->paint, desc->blend);
    record_line(context, line);
}

static void record_stroke_ellipse(void *context, ludo_target_id target,
                                  const ludo_ellipse_stroke_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "stroke_ellipse %u %g", target, (double)desc->thickness);
    add_vec2(line, sizeof line, desc->position);
    add_vec2(line, sizeof line, desc->size);
    add_paint(line, sizeof line, &desc->paint, desc->blend);
    record_line(context, line);
}

static void record_fill_triangle(void *context, ludo_target_id target,
                                 const ludo_triangle_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "fill_triangle %u", target);
    add_vec2(line, sizeof line, desc->point_a);
    add_vec2(line, sizeof line, desc->point_b);
    add_vec2(line, sizeof line, desc->point_c);
    add_paint(line, sizeof line, &desc->paint, desc->blend);
    record_line(context, line);
}

static void record_stroke_triangle(void *context, ludo_target_id target,
                                   const ludo_triangle_stroke_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "stroke_triangle %u %g", target, (double)desc->thickness);
    add_vec2(line, sizeof line, desc->point_a);
    add_vec2(line, sizeof line, desc->point_b);
    add_vec2(line, sizeof line, desc->point_c);
    add_paint(line, sizeof line, &desc->paint, desc->blend);
    record_line(context, line);
}

static void add_text(char *line, size_t size, const ludo_text_desc *desc) {
    size_t used = strlen(line);
    (void)snprintf(line + used, size - used, " '%.*s' font %u %g", (int)desc->text_len,
                   (const char *)desc->text, desc->font, (double)desc->font_size);
    add_vec2(line, size, desc->position);
    add_vec2(line, size, desc->anchor);
    add_paint(line, size, &desc->paint, desc->blend);
}

static void record_set_camera(void *context, ludo_target_id target, const ludo_camera *camera) {
    char line[256];
    (void)snprintf(line, sizeof line, "set_camera %u", target);
    add_vec2(line, sizeof line, camera->position);
    const size_t used = strlen(line);
    (void)snprintf(line + used, sizeof line - used, " x%g turned %g", (double)camera->zoom,
                   (double)camera->angle);
    record_line(context, line);
}

static void record_fill_text(void *context, ludo_target_id target, const ludo_text_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "fill_text %u", target);
    add_text(line, sizeof line, desc);
    record_line(context, line);
}

static ludo_text_metrics record_measure_text(void *context, const ludo_text_desc *desc) {
    recorder *out = context;
    char line[256] = "measure_text";
    add_text(line, sizeof line, desc);
    record_line(out, line);
    return out->stub.measure_text(out->stub.context, desc);
}

static ludo_vec2 record_image_size(void *context, ludo_image_id image) {
    recorder *out = context;
    return out->stub.image_size(out->stub.context, image);
}

static ludo_image_id record_slice_image(void *context, ludo_image_id image,
                                        const ludo_rect *region) {
    recorder *out = context;
    const ludo_image_id made = out->stub.slice_image(out->stub.context, image, region);
    char line[256];
    (void)snprintf(line, sizeof line, "slice_image %u", image);
    add_vec2(line, sizeof line, region->position);
    add_vec2(line, sizeof line, region->size);
    const size_t used = strlen(line);
    (void)snprintf(line + used, sizeof line - used, " is %u", made);
    record_line(out, line);
    return made;
}

static bool record_read_pixels(void *context, ludo_image_id image, uint32_t *pixels) {
    recorder *out = context;
    return out->stub.read_pixels(out->stub.context, image, pixels);
}

static uint32_t record_image_version(void *context, ludo_image_id image) {
    recorder *out = context;
    return out->stub.image_version(out->stub.context, image);
}

static ludo_image_id record_create_pixel_image(void *context, int32_t width, int32_t height) {
    recorder *out = context;
    return out->stub.create_pixel_image(out->stub.context, width, height);
}

static uint32_t *record_get_pixels(void *context, ludo_image_id image) {
    recorder *out = context;
    return out->stub.get_pixels(out->stub.context, image);
}

static ludo_resized record_resize_image(void *context, ludo_image_id image, int32_t width,
                                        int32_t height) {
    recorder *out = context;
    return out->stub.resize_image(out->stub.context, image, width, height);
}

static ludo_decode_status record_decode_image(void *context, ludo_image_id image,
                                              const uint8_t *bytes, size_t len) {
    recorder *out = context;
    return out->stub.decode_image(out->stub.context, image, bytes, len);
}

static ludo_image_id record_image_behind(void *context, ludo_image_id image) {
    recorder *out = context;
    return out->stub.image_behind(out->stub.context, image);
}

static ludo_image_id record_create_target_image(void *context, int32_t width, int32_t height) {
    recorder *out = context;
    const ludo_image_id made = out->stub.create_target_image(out->stub.context, width, height);
    char line[128];
    (void)snprintf(line, sizeof line, "create_target_image %d by %d is %u", (int)width, (int)height,
                   made);
    record_line(out, line);
    return made;
}

static ludo_target_id record_draw_into(void *context, ludo_image_id image) {
    recorder *out = context;
    const ludo_target_id target = out->stub.draw_into(out->stub.context, image);
    char line[64];
    (void)snprintf(line, sizeof line, "draw_into %u is %u", image, target);
    record_line(out, line);
    return target;
}

static bool record_draws_itself(void *context, ludo_target_id target, ludo_image_id image) {
    const recorder *out = context;
    return out->stub.draws_itself(out->stub.context, target, image);
}

static void add_sprite(char *line, size_t size, const ludo_sprite_desc *desc) {
    add_vec2(line, size, desc->position);
    add_vec2(line, size, desc->size);
    add_vec2(line, size, desc->anchor);
    add_vec2(line, size, desc->rotation_anchor);
    size_t used = strlen(line);
    (void)snprintf(line + used, size - used, " %g%s%s", (double)desc->angle,
                   desc->flip_horizontal ? " fliph" : "", desc->flip_vertical ? " flipv" : "");
    add_paint(line, size, &desc->paint, desc->blend);
}

static void record_fill_sprite(void *context, ludo_target_id target, const ludo_sprite_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "fill_sprite %u image %u", target, desc->image);
    add_sprite(line, sizeof line, desc);
    record_line(context, line);
}

static void record_stroke_sprite(void *context, ludo_target_id target,
                                 const ludo_sprite_stroke_desc *desc) {
    char line[256];
    (void)snprintf(line, sizeof line, "stroke_sprite %u %g image %u", target,
                   (double)desc->thickness, desc->sprite.image);
    add_sprite(line, sizeof line, &desc->sprite);
    record_line(context, line);
}

static ludo_voice_id record_play(void *context, const ludo_voice_desc *desc) {
    recorder *out = context;
    char line[256];
    size_t used = (size_t)snprintf(
        line, sizeof line, "play wave %d %g Hz %g pan %g adsr %g %g %g %g pitch %g %g%s",
        (int)desc->waveform, (double)desc->frequency, (double)desc->amplitude, (double)desc->pan,
        (double)desc->amplitude_envelope.attack, (double)desc->amplitude_envelope.decay,
        (double)desc->amplitude_envelope.sustain, (double)desc->amplitude_envelope.release,
        (double)desc->pitch_envelope.start_offset, (double)desc->pitch_envelope.time,
        desc->looping ? " loop" : "");
    if (desc->has_filter) {
        used += (size_t)snprintf(line + used, sizeof line - used, " filter %d %g Hz Q %.4f",
                                 (int)desc->filter, (double)desc->cutoff, (double)desc->resonance);
    }
    if (desc->delay != 0.0f) {
        used += (size_t)snprintf(line + used, sizeof line - used, " delay %g", (double)desc->delay);
    }
    if (desc->has_hold) {
        (void)snprintf(line + used, sizeof line - used, " hold %g", (double)desc->hold);
    }
    record_line(out, line);
    return out->stub.play(out->stub.context, desc);
}

static void record_stop(void *context, ludo_voice_id voice) {
    char line[64];
    (void)snprintf(line, sizeof line, "stop %u", voice);
    record_line(context, line);
}

static void record_stop_all(void *context) { record_line(context, "stop_all"); }

static bool record_voice_is_live(void *context, ludo_voice_id voice) {
    recorder *out = context;
    char line[64];
    (void)snprintf(line, sizeof line, "voice_is_live %u", voice);
    record_line(out, line);
    return out->stub.voice_is_live(out->stub.context, voice);
}

static void record_set_voice(void *context, ludo_voice_id voice, const ludo_voice_patch *patch) {
    char line[256];
    (void)snprintf(line, sizeof line, "set_voice %u", voice);
    const struct {
        const char *name;
        bool has;
        float value;
    } fields[] = {{"frequency", patch->has_frequency, patch->frequency},
                  {"amplitude", patch->has_amplitude, patch->amplitude},
                  {"pan", patch->has_pan, patch->pan},
                  {"filter", patch->has_filter, (float)patch->filter},
                  {"cutoff", patch->has_cutoff, patch->cutoff},
                  {"resonance", patch->has_resonance, patch->resonance}};
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++) {
        size_t used = strlen(line);
        if (fields[i].has) {
            (void)snprintf(line + used, sizeof line - used, " %s %g", fields[i].name,
                           (double)fields[i].value);
        }
    }
    record_line(context, line);
}

static uint64_t record_audio_cursor(void *context) {
    recorder *out = context;
    record_line(out, "cursor");
    return out->stub.audio_cursor(out->stub.context);
}

static void record_set_render_scale(void *context, float scale) {
    recorder *out = context;
    char line[64];
    (void)snprintf(line, sizeof line, "set_render_scale %g", (double)scale);
    record_line(out, line);
    out->stub.set_render_scale(out->stub.context, scale);
}

static void record_set_cursor_visible(void *context, bool visible) {
    recorder *out = context;
    record_line(out, visible ? "show the cursor" : "hide the cursor");
    out->stub.set_cursor_visible(out->stub.context, visible);
}

static void record_request_pointer_lock(void *context) {
    recorder *out = context;
    record_line(out, "request the lock");
    out->stub.request_pointer_lock(out->stub.context);
}

static void record_release_pointer_lock(void *context) {
    recorder *out = context;
    record_line(out, "release the lock");
    out->stub.release_pointer_lock(out->stub.context);
}

static void record_set_keyboard_player(void *context, int player) {
    recorder *out = context;
    char line[64];
    (void)snprintf(line, sizeof line, "the keyboard to %d", player);
    record_line(out, line);
    out->stub.set_keyboard_player(out->stub.context, player);
}

static ludo_host_status record_storage_write(void *context, ludo_storage_id slot,
                                             const uint8_t *bytes, size_t len) {
    recorder *out = context;
    char line[256];
    size_t text = 0;
    while (text < len && bytes[text] != 0) {
        text++;
    }
    (void)snprintf(line, sizeof line, "write %u '%.*s' of %zu", slot, (int)text,
                   (const char *)bytes, len);
    record_line(out, line);
    return out->stub.storage_write(out->stub.context, slot, bytes, len);
}

static bool record_storage_read(void *context, ludo_storage_id slot, const uint8_t **bytes,
                                size_t *len) {
    recorder *out = context;
    char line[64];
    (void)snprintf(line, sizeof line, "read %u", slot);
    record_line(out, line);
    return out->stub.storage_read(out->stub.context, slot, bytes, len);
}

static ludo_file_status record_list_files(void *context, ludo_folder_id folder, size_t *count) {
    recorder *out = context;
    record_line(out, "list files");
    return out->stub.list_files(out->stub.context, folder, count);
}

static size_t record_listed_file(void *context, ludo_folder_id folder, size_t index,
                                 const uint8_t **path, size_t *len) {
    recorder *out = context;
    char line[64];
    (void)snprintf(line, sizeof line, "listed file %zu", index);
    record_line(out, line);
    return out->stub.listed_file(out->stub.context, folder, index, path, len);
}

static ludo_file_status record_read_file(void *context, ludo_folder_id folder, const uint8_t *path,
                                         size_t path_len, const uint8_t **bytes, size_t *len) {
    recorder *out = context;
    char line[256];
    (void)snprintf(line, sizeof line, "read file '%.*s'", (int)path_len, (const char *)path);
    record_line(out, line);
    return out->stub.read_file(out->stub.context, folder, path, path_len, bytes, len);
}

static ludo_file_status record_write_file(void *context, ludo_folder_id folder, const uint8_t *path,
                                          size_t path_len, const uint8_t *bytes, size_t len) {
    recorder *out = context;
    char line[256];
    (void)snprintf(line, sizeof line, "write file '%.*s' '%.*s'", (int)path_len, (const char *)path,
                   (int)len, (const char *)bytes);
    record_line(out, line);
    return out->stub.write_file(out->stub.context, folder, path, path_len, bytes, len);
}

static ludo_file_status record_file_version(void *context, ludo_folder_id folder,
                                            const uint8_t *path, size_t path_len,
                                            uint64_t *version) {
    recorder *out = context;
    char line[256];
    (void)snprintf(line, sizeof line, "file version '%.*s'", (int)path_len, (const char *)path);
    record_line(out, line);
    return out->stub.file_version(out->stub.context, folder, path, path_len, version);
}

static void recording_host(recorder *out, ludo_stub_state *state, ludo_host *host,
                           const ludo_stub_answers *answers) {
    *out = (recorder){0};
    ludo_stub_host(state, &out->stub, answers);
    *host = (ludo_host){.context = out,
                        .print = record_print,
                        .fill_rect = record_fill_rect,
                        .fill_ellipse = record_fill_ellipse,
                        .stroke_rect = record_stroke_rect,
                        .stroke_line = record_stroke_line,
                        .stroke_ellipse = record_stroke_ellipse,
                        .fill_triangle = record_fill_triangle,
                        .stroke_triangle = record_stroke_triangle,
                        .stroke_sprite = record_stroke_sprite,
                        .fill_text = record_fill_text,
                        .fill_sprite = record_fill_sprite,
                        .measure_text = record_measure_text,
                        .image_size = record_image_size,
                        .slice_image = record_slice_image,
                        .read_pixels = record_read_pixels,
                        .image_version = record_image_version,
                        .create_pixel_image = record_create_pixel_image,
                        .get_pixels = record_get_pixels,
                        .resize_image = record_resize_image,
                        .decode_image = record_decode_image,
                        .image_behind = record_image_behind,
                        .create_target_image = record_create_target_image,
                        .draw_into = record_draw_into,
                        .draws_itself = record_draws_itself,
                        .set_camera = record_set_camera,
                        .play = record_play,
                        .stop = record_stop,
                        .stop_all = record_stop_all,
                        .voice_is_live = record_voice_is_live,
                        .set_voice = record_set_voice,
                        .audio_cursor = record_audio_cursor,
                        .set_render_scale = record_set_render_scale,
                        .set_cursor_visible = record_set_cursor_visible,
                        .request_pointer_lock = record_request_pointer_lock,
                        .release_pointer_lock = record_release_pointer_lock,
                        .set_keyboard_player = record_set_keyboard_player,
                        .storage_write = record_storage_write,
                        .storage_read = record_storage_read,
                        .list_files = record_list_files,
                        .listed_file = record_listed_file,
                        .read_file = record_read_file,
                        .write_file = record_write_file,
                        .file_version = record_file_version};
}

/* The lines since the last call of this, checked and dropped. */
static void expect_calls(recorder *out, const char *expected) {
    if (strcmp(out->text, expected) != 0) {
        (void)fprintf(stderr, "expected:\n%sgot:\n%s", expected, out->text);
    }
    LUDO_CHECK(strcmp(out->text, expected) == 0);
    out->length = 0;
    out->text[0] = '\0';
}

static const ludo_value *persist_place(ludo_interp *in, const char *name) {
    ludo_value ref = {0};
    LUDO_CHECK(ludo_interp_global(in, name, &ref) == LUDO_INTERP_OK);
    LUDO_CHECK(ref.kind == LUDO_VALUE_REF);
    return ref.kind == LUDO_VALUE_REF ? ref.as.ref : NULL;
}

/* The reference program's persists, as top level leaves them, and one turn of
   of what survives: a place a caller was handed is the same one after a frame. */
static void run_band5(ludo_interp *in, ludo_stub_state *state) {
    static const struct {
        const char *name;
        size_t count;
    } lists[] = {{"trail", 1}, {"rocks", 1}, {"marks", 0}};
    const ludo_value *tick = persist_place(in, "tick");
    LUDO_CHECK(tick != NULL && tick->kind == LUDO_VALUE_INT && tick->as.bits == 0);
    const ludo_value *name = persist_place(in, "name");
    LUDO_CHECK(name != NULL && name->count == 2 && name->items[0].count == 32 &&
               name->items[0].items[31].as.bits == 0 && name->items[1].as.bits == 0);
    for (size_t i = 0; i < sizeof lists / sizeof lists[0]; i++) {
        const ludo_value *list = persist_place(in, lists[i].name);
        LUDO_CHECK(list != NULL && list->kind == LUDO_VALUE_LIST && list->count >= lists[i].count);
    }
    LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(state)) == LUDO_INTERP_OK);
    ludo_stub_next_frame(state);
    LUDO_CHECK(persist_place(in, "tick") == tick && persist_place(in, "name") == name);
    LUDO_CHECK(tick != NULL && tick->as.bits == 1);
}

/* Checks a program and starts it. The caller destroys both. */
static ludo_interp_status start(ludo_session **session, const test_file *program, size_t count,
                                const ludo_host *host, const ludo_host_constants *constants,
                                const ludo_checked_program **checked, ludo_interp **in) {
    test_program files;
    LUDO_CHECK(ludo_session_create(session) == LUDO_FRONTEND_OK);
    *checked = test_program_check(*session, program, count, &files);
    LUDO_CHECK(*checked != NULL && (*checked)->diagnostic_count == 0);
    *in = NULL;
    return *checked != NULL && (*checked)->diagnostic_count == 0
               ? ludo_interp_create(*checked, host, constants, in)
               : LUDO_INTERP_UNCHECKED;
}

/* Runs a program's top level, which prints expected and fails no assert. */
static void expect_printed(const test_file *program, size_t count, const char *expected) {
    recorder out;
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    LUDO_CHECK(start(&session, program, count, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
    LUDO_CHECK(out.length == strlen(expected) && memcmp(out.text, expected, out.length) == 0);
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* ch4 12.2.1 (#197): what an array or struct constant holds, read each way there
   is, from its own module and from another, and unchanged by writes to copies. */
static void check_built_constants(void) {
    static const test_file program[] = {
        {"main.ludo",
         "use \"./table.ludo\"\n"
         "const ALL: [3]table.Level = { table.EASY, { lives = N, row = { 7, 8 } }, { speed = 1.5 } "
         "}\n"
         "const N: i32 = 5\n"
         "const GRID: [2][3]i32 = { { 1, 2, 3 }, { 4, [_] = N } }\n"
         "const NAMES: [2]string = { \"one\", \"two\" }\n"
         "const MAYBE: [2]?i32 = { 1, N }\n"
         "fn sum(xs: []i32) -> i32\n  s: i32 = 0\n  for x in xs do\n    s += x\n  end\n  s\nend\n"
         "fn local() -> i32\n  mine: ![3]i32 = GRID[1]\n  mine![0] = 100\n  mine[0] + GRID[1][0]\n"
         "end\n"
         "persist kept: ![3]i32 = GRID[0]\n"
         "kept![2] = 50\n"
         "$.assert(sum(kept) == 53 and sum(GRID[0]) == 6, \"persist\")\n"
         "$.assert(local() == 104 and local() == 104, \"local\")\n"
         "$.assert(sum(GRID[1][1..<3]) == 10 and GRID.len == 2, \"slice\")\n"
         "$.assert(ALL[0].lives == 3 and ALL[0].speed == 4.0 and ALL[0].row[1] == 2, \"easy\")\n"
         "$.assert(ALL[1].lives == 5 and ALL[1].row[0] == 7, \"written\")\n"
         "$.assert(ALL[2].speed == 1.5 and ALL[2].row[0] == 1, \"defaults\")\n"
         "$.assert(table.ROW[1] == 2 and table.second() == 2 and table.EASY.lives == 3, "
         "\"qualified\")\n"
         "$.assert((MAYBE[1] or 0) == 5, \"optional\")\n"
         "const LAST: i32 = GRID[1][GRID.len] + ALL[1].row[0] + table.EASY.row[1]\n"
         "room: [table.EASY.row.len]i32 = { LAST, 0 }\n"
         "$.assert(room[0] == 5 + 7 + 2 and room.len == 2, \"folded reads\")\n"
         "$.print(NAMES[1])\n",
         0},
        {"table.ludo",
         "pub type Level = struct\n  lives: i32 = 3\n  speed: f32 = BASE * 2.0\n"
         "  row: [2]i32 = ROW\nend\n"
         "pub const EASY: Level = {}\n"
         "pub const ROW: [2]i32 = { 1, 2 }\n"
         "const BASE: f32 = 2.0\n"
         "pub fn second() -> i32\n  ROW[1]\nend\n",
         0},
    };
    expect_printed(program, 2, "two\n");
}

/* ch1 3.2.2: a literal under a cast is of the target's type, and of its base's
   under a distinct one. ch3 6.3.4: a literal lent as a view is read in place. */
static void check_typed_literals(void) {
    static const test_file program = {
        "main.ludo",
        "const HALF: $.Radians = 0.5 as $.Radians\n"
        "type Id = distinct u32\n"
        "fn sum(xs: []f32) -> f32\n  s: f32 = 0.0\n  for x in xs do\n    s += x\n  end\n  s\nend\n"
        "fn tail(xs: []f32) -> []f32\n  xs[1..<xs.len]\nend\n"
        "fn count(xs: ?[]f32) -> usize\n  if x := xs then\n    return x.len\n  end\n  99\nend\n"
        "fn or_one(xs: ?[]f32) -> f32\n  sum(xs or { 1.0 })\nend\n"
        "fn corner(xs: [][2]i32) -> i32\n  xs[1][0]\nend\n"
        "$.assert(HALF as f32 == 0.5 and (-0.5 as $.Radians) as f32 == -0.5, \"radians\")\n"
        "$.assert((7 as Id) as u32 == 7 and (65 as u8) as i32 == 65, \"integers\")\n"
        "$.assert(-128 as i8 == -128 and (3 as f64) / 2.0 == 1.5, \"signed and float\")\n"
        "$.assert(sum({ 6.0, 3.0 }) == 9.0 and sum({}) == 0.0, \"lent\")\n"
        "$.assert(sum(tail({ 6.0, 3.0, 1.0 })) == 4.0 and tail({ 6.0, 3.0 })[0] == 3.0, \"tail\")\n"
        "$.assert(count({ 6.0, 3.0 }) == 2 and count(none) == 99, \"optional\")\n"
        "$.assert(or_one(none) == 1.0 and or_one({ 2.0, 3.0 }) == 5.0, \"or\")\n"
        "$.assert(corner({ { 1, 2 }, { 3, 4 } }) == 3, \"nested\")\n"
        "fn pick[T](xs: []T, i: usize, or_else: T) -> T\n  return xs[i] if i < xs.len\n"
        "  or_else\nend\n"
        "fn first[T](xs: [2]T) -> T\n  xs[0]\nend\n"
        "fn typed(x: f32, n: u8)\n"
        "  $.assert(pick({ 1.0, 2.0 }, 1, x) == 2.0 and pick({ x, 2.0 }, 9, 3.0) == 3.0, \"f32\")\n"
        "  $.assert(first({ 200, n }) == 200 and pick({ 1 as i64, 2 }, 1, 0) == 2, \"integers\")\n"
        "end\n"
        "typed(0.5, 7)\n"
        "$.print(\"done\")\n",
        0};
    expect_printed(&program, 1, "done\n");
}

/* ch5 2.2, 2.4, 4.4: top level runs once and in source order, each persist's
   initialiser at its own place in it, and what a persist holds is still there
   on the next frame. */
static void check_top_level_run(void) {
    static const test_file program[] = {
        {"main.ludo",
         "fn first() -> i32\n  $.print(\"init\")\n  7\nend\n"
         "fn total(xs: []i32) -> i32\n  s: i32 = 0\n  for x in xs do\n    s += x\n  end\n"
         "  s\nend\n"
         "fn step(n: !i32, xs: !List[i32]) -> i32\n  n! += 1\n  xs![0] = n\n"
         "  n + total(xs)\nend\n"
         "$.print(\"a\\tb\\u{e9}\")\n"
         "persist count: !i32 = first()\n"
         "$.print(\"\")\n"
         "persist kept: !List[i32] = List.from(heap, { count, 2 })\n"
         "raised := count + 1\n"
         "count! = raised * 2\n"
         "persist after: i32 = count\n"
         "if after == 16 then\n  $.print(\"sixteen\")\nend\n"
         "bytes: [2]u8 = { 104, 105 }\n"
         "$.print(bytes)\n",
         0},
    };
    static const char expected[] = "a\tb\xC3\xA9\ninit\n\nsixteen\nhi\n";
    recorder out;
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
    LUDO_CHECK(out.length == sizeof expected - 1 && memcmp(out.text, expected, out.length) == 0);
    if (in != NULL) {
        static const uint64_t sums[] = {17 + 17 + 2, 18 + 18 + 2};
        for (size_t turn = 0; turn < 2; turn++) {
            ludo_value args[2] = {{0}};
            ludo_value result = {0};
            LUDO_CHECK(ludo_interp_global(in, "count", &args[0]) == LUDO_INTERP_OK);
            LUDO_CHECK(ludo_interp_global(in, "kept", &args[1]) == LUDO_INTERP_OK);
            LUDO_CHECK(ludo_interp_call(in, "step", args, 2, &result) == LUDO_INTERP_OK);
            LUDO_CHECK(result.as.bits == sums[turn]);
            (void)ludo_interp_frame(in, ludo_stub_frame(&state));
            ludo_stub_next_frame(&state);
        }
        const ludo_value *count = persist_place(in, "count");
        const ludo_value *after = persist_place(in, "after");
        LUDO_CHECK(count != NULL && count->as.bits == 18);
        LUDO_CHECK(after != NULL && after->as.bits == 16);
        LUDO_CHECK(out.calls == 5); /* no initialiser and no statement ran again */
    }
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* ch5 2.4, 6.2.6: a fault at top level stops the program there. */
static void check_top_level_fault(void) {
    static const test_file program[] = {{"main.ludo",
                                         "$.print(\"before\")\n"
                                         "$.assert(false, \"no\")\n"
                                         "$.print(\"after\")\n",
                                         0}};
    recorder out;
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_FAULT);
    LUDO_CHECK(in != NULL && ludo_interp_fault(in) == LUDO_FAULT_ASSERT);
    LUDO_CHECK(out.length == 7 && memcmp(out.text, "before\n", 7) == 0);
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* ch5 8.2, 8.4: every module's assets resolve, each by its own declaration,
   and one that fails names it and stops the program before its first line. */
static void check_module_assets(void) {
    static const test_file program[] = {
        {"main.ludo", "use \"./side.ludo\"\nextern image rock = \"a.png\"\n$.print(\"ran\")\n", 0},
        {"side.ludo", "pub extern image rock = \"b.png\"\n", 0},
    };
    recorder out;
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    ludo_image_binding images[2] = {{.name = "rock", .id = 5u}, {.name = "rock", .id = 6u}};
    recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    constants.images = images;
    constants.image_count = 1u;
    /* A bare name is the entry file's, so the module's is missing. */
    LUDO_CHECK(start(&session, program, 2, &host, &constants, &checked, &in) == LUDO_INTERP_FAULT);
    if (in != NULL) {
        ludo_node_id theirs = ludo_checked_lookup(checked, "side.rock", 9);
        ludo_node_id ours = ludo_checked_lookup(checked, "rock", 4);
        ludo_value value = {0};
        LUDO_CHECK(theirs != 0 && ours != 0);
        LUDO_CHECK(ludo_interp_fault(in) == LUDO_FAULT_MISSING_ASSET);
        LUDO_CHECK(ludo_interp_fault_node(in) == theirs);
        LUDO_CHECK(out.calls == 0);
        ludo_interp_destroy(in);
        in = NULL;

        images[0].decl = ours;
        images[1].decl = theirs;
        constants.image_count = 2u;
        LUDO_CHECK(ludo_interp_create(checked, &host, &constants, &in) == LUDO_INTERP_OK);
        LUDO_CHECK(in != NULL && ludo_interp_global(in, "side.rock", &value) == LUDO_INTERP_OK &&
                   value.as.handle == 6u);
        LUDO_CHECK(in != NULL && ludo_interp_global(in, "rock", &value) == LUDO_INTERP_OK &&
                   value.as.handle == 5u);
        LUDO_CHECK(out.calls == 1);
    }
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* What is said before a run is what the run does. */
static void check_can_start(void) {
    static const struct {
        const char *source;
        bool starts;
    } cases[] = {
        {"$.print(\"ran\")\nframe(screen: !Target, scratch: !Scratch)\nend\n", true},
        /* A function a later band owns, which nothing calls. */
        {"fn sized()\n  size: $.vec2 = { 1.0, 2.0 }\nend\n"
         "frame(screen: !Target, scratch: !Scratch)\nend\n",
         true},
        {"size: $.vec2 = { 1.0, 2.0 }\nframe(screen: !Target, scratch: !Scratch)\nend\n", false},
        {"frame(screen: !Target, scratch: !Scratch)\n  size: $.vec2 = { 1.0, 2.0 }\nend\n", false},
        {"extern font f = \"f.ttf\"\nframe(screen: !Target, scratch: !Scratch)\nend\n", false},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const test_file program[] = {{"main.ludo", cases[i].source, 0}};
        recorder out;
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_session *session = NULL;
        const ludo_checked_program *checked = NULL;
        ludo_interp *in = NULL;
        recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
        ludo_stub_constants(&constants);
        ludo_interp_status status = start(&session, program, 1, &host, &constants, &checked, &in);
        if (status == LUDO_INTERP_OK) {
            status = ludo_interp_frame(in, ludo_stub_frame(&state));
        }
        LUDO_CHECK(status == (cases[i].starts ? LUDO_INTERP_OK : LUDO_INTERP_UNCHECKED));
        LUDO_CHECK(checked != NULL && ludo_program_can_start(checked) == cases[i].starts);
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
    }
}

/* ch6 4.2.2: the window opens with the style the program writes, or crisp. */
static void check_program_style(void) {
    static const struct {
        const char *source;
        ludo_style style;
    } cases[] = {
        {"$.graphics.set_canvas($.graphics.Style.smooth)\n", LUDO_STYLE_SMOOTH},
        {"$.graphics.set_canvas($.graphics.Style.crisp)\n", LUDO_STYLE_CRISP},
        {"$.print(\"smooth\")\n", LUDO_STYLE_CRISP},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const test_file program[] = {{"main.ludo", cases[i].source, 0}};
        recorder out;
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_session *session = NULL;
        const ludo_checked_program *checked = NULL;
        ludo_interp *in = NULL;
        recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
        ludo_stub_constants(&constants);
        LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
        LUDO_CHECK(checked != NULL && ludo_program_style(checked) == cases[i].style);
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
    }
}

/* ---- Band 6 (#148): the frame ---------------------------------------------- */

#define WHITE " #ffffffff alpha\n"
#define EDGE "reach 0.0001 banner 0.00005"

#define ROCK(at, size) "fill_sprite 3 image 7 " at " " size " (0.5,0.5) (0.5,0.5) 0 image 7 alpha\n"
#define SHIP(at, paint)                                                                            \
    "fill_sprite 3 image 2 " at " (32,32) (0.5,0.5) (0.5,0.5) 0 " paint " alpha\n"
#define TONE "play wave 1 440 Hz 0.4 pan 0 adsr 0 0 1 0 pitch 0 0\n"

/* The score, in a box as wide as the table's advance makes it. */
#define SCORE(score, box)                                                                          \
    "fill_text 3 'score " score "' font 1 16 (8,8) (0,0)" WHITE "measure_text 'score " score       \
    "' font 1 16 (8,8) (0,0)" WHITE "stroke_rect 3 2 (4,4) (" box ",24)" WHITE

#define CANVAS "fill_rect 3 (0,0) (1280,720) #0c0c10ff alpha\n"

/* And what it does once a second, after that. */
#define SECOND(seconds, live, scale)                                                               \
    "elapsed: " seconds ".0 (7 chars, " live " live)\n" EDGE "\n"                                  \
    "cursor\n" scale "write 3 '" EDGE "' of 32\n"

static size_t live_shots(ludo_interp *in) {
    /* Field is pos, vel, live. */
    const ludo_value *field = persist_place(in, "field");
    for (size_t i = 0; field != NULL && i < field->count; i++) {
        if (field->items[i].kind == LUDO_VALUE_INT) {
            return (size_t)field->items[i].as.bits;
        }
    }
    LUDO_CHECK(false);
    return SIZE_MAX;
}

static bool is_vec2(const ludo_value *value, double x, double y) {
    return value->count == 2 && value->items[0].as.number == x && value->items[1].as.number == y;
}

/* The rocks on the canvas at the first second and at the second one. The seed
   moves 2 a turn, and the nth, pushed at turn 30n, moves n % 3 + 2. */
#define ROCKS_60                                                                                   \
    ROCK("(1176,360)", "(32,32)") ROCK("(1206,243)", "(32,32)") ROCK("(1296,454)", "(32,32)")
#define ROCKS_120_REST ROCK("(1026,243)", "(32,32)") ROCK("(1056,454)", "(32,32)")
#define ROCK_3 ROCK("(1252,665)", "(64,64)")
#define ROCK_4 ROCK("(1296,220)", "(32,32)")

/* The turn's calls are the canvas, a shot at every fourth pixel, and `after`:
   the active table moves the ship 6 a turn and shoots on each, and a shot moves
   10. */
static void expect_volley(recorder *out, size_t turn, const char *after) {
    static char expected[sizeof out->text] = CANVAS;
    size_t used = sizeof CANVAS - 1;
    for (size_t fired = 1; fired <= turn && used < sizeof expected; fired++) {
        size_t x = 160 + 6 * fired + 16 + 10 * (turn - fired);
        used += (size_t)snprintf(expected + used, sizeof expected - used,
                                 "fill_ellipse 3 (%zu,356) (8,8) #dc5a28ff additive\n", x - 4);
    }
    LUDO_CHECK(used < sizeof expected);
    if (used < sizeof expected) {
        used += (size_t)snprintf(expected + used, sizeof expected - used, "%s", after);
    }
    LUDO_CHECK(used < sizeof expected);
    expect_calls(out, expected);
}

/* The reference program for two seconds under one table. Every turn draws; the
   60th and the 120th also do what happens once a second. */
static void run_band6(const ludo_checked_program *checked, size_t table,
                      ludo_host_constants *constants) {
    /* The active ones are what follows the canvas and the shots. */
    static const char quiet60[] =
        CANVAS ROCKS_60 SHIP("(160,360)", "image 2") SCORE("0", "8") SECOND("1", "0", "");
    static const char quiet120[] = CANVAS ROCK("(1056,360)", "(32,32)")
        ROCKS_120_REST ROCK_3 ROCK_4 SHIP("(160,360)", "image 2") SCORE("0", "8")
            SECOND("2", "0", "");
    static const char active60[] = ROCKS_60 SHIP("(520,360)", "image 2") SCORE("0", "32")
        SECOND("1", "60", "set_render_scale 0.5\n");
    /* The first shot met the seed on the 93rd turn, and swap_remove put rock 3
       in its place. */
    static const char active120[] =
        ROCK_3 ROCKS_120_REST ROCK_4 SHIP("(880,360)", "image 2") SCORE("1", "32");
    static recorder out;
    bool quiet = ludo_stub_tables[table] == &ludo_stub_answers_quiet;
    /* What `name` holds after: the write's rescue leaves before it. */
    size_t named = ludo_stub_tables[table] == &ludo_stub_answers_oversize ? 0 : 7;
    ludo_stub_state state;
    ludo_host host;
    ludo_interp *in = NULL;
    recording_host(&out, &state, &host, ludo_stub_tables[table]);
    LUDO_CHECK(ludo_interp_create(checked, &host, constants, &in) == LUDO_INTERP_OK);
    if (in == NULL) {
        return;
    }
    expect_calls(&out, "reference program\n");
    const ludo_value *tick = persist_place(in, "tick");
    const ludo_value *name = persist_place(in, "name");
    const ludo_value *trail = persist_place(in, "trail");
    const ludo_value *marks = persist_place(in, "marks");
    const ludo_value *rocks = persist_place(in, "rocks");
    for (size_t turn = 1; turn <= 121; turn++) {
        LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(&state)) == LUDO_INTERP_OK);
        ludo_stub_next_frame(&state);
        LUDO_CHECK(strstr(out.text, CANVAS) != NULL && strstr(out.text, "stroke_rect 3") != NULL);
        LUDO_CHECK((strstr(out.text, "cursor\n") != NULL) == (turn % 60 == 0));
        if (quiet && turn % 60 == 0) {
            expect_calls(&out, turn == 60 ? quiet60 : quiet120);
        } else if (turn == 60) {
            expect_volley(&out, turn, active60);
        } else if (turn == 120) {
            LUDO_CHECK(strstr(out.text, active120) != NULL);
            LUDO_CHECK(strstr(out.text, "set_render_scale") == NULL);
        }
        out.length = 0;
        out.text[0] = '\0';
        size_t second = turn / 60;
        /* Refilled each turn, never grown. */
        LUDO_CHECK(tick->as.bits == turn && marks->count == 2);
        LUDO_CHECK(is_vec2(&marks->items[0], 0.0, 0.0) && is_vec2(&marks->items[1], 1.0, 1.0));
        LUDO_CHECK(rocks->count == 1 + turn / 30 - (!quiet && turn >= 93 ? 1u : 0u));
        /* A press that finds the field full spawns nothing, and faults nothing. */
        size_t shots = live_shots(in);
        LUDO_CHECK(quiet ? shots == 0 : turn < 64 ? shots == turn : shots <= 64);
        /* Two points a second, each one down with every second it has seen. */
        LUDO_CHECK(trail->count == 1 + 2 * second);
        LUDO_CHECK(is_vec2(&trail->items[0], 0.0, (double)second));
        LUDO_CHECK(second == 0 || is_vec2(&trail->items[2], 1.0, 1.0 + (double)second));
        LUDO_CHECK(name->items[1].as.bits == (second == 0 ? 0 : named));
        /* ch6 7.11: what the program set, a later turn reads. */
        LUDO_CHECK(turn < 60 ||
                   ludo_stub_frame(&state)->render_scale == (quiet ? LUDO_RENDER_SCALE_MIN : 0.5f));
    }
    for (size_t i = 0; i < named; i++) {
        LUDO_CHECK(name->items[0].items[i].as.bits == (uint64_t) "elapsed"[i]);
    }
    ludo_interp_destroy(in);
}

/* ---- The play loop (#182) ------------------------------------------------- */

static const char *const play_declarations[] = {
    "clamp", "steer", "nth_rock", "drift", "spend", "strike", "crashed", "hush",
};

/* One turn with player 0's stick and button `one` as given, its calls recorded
   from an empty log. */
static void play_turn(ludo_interp *in, recorder *out, ludo_stub_state *state, float x, float y,
                      bool shoot) {
    uint16_t button = shoot ? 1u << LUDO_BUTTON_ONE : 0u;
    state->answers.frame.players[0].direction_left = (ludo_vec2){x, y};
    state->answers.frame.players[0].down = button;
    state->answers.frame.players[0].pressed = button;
    out->length = 0;
    out->text[0] = '\0';
    LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(state)) == LUDO_INTERP_OK);
    ludo_stub_next_frame(state);
    LUDO_CHECK(strstr(out->text, "fill_rect 3") != NULL); /* every turn draws */
}

static void add_executed(const ludo_checked_program *checked, const ludo_interp *in,
                         bool *executed) {
    const bool *bits = ludo_interp_executed(in);
    for (size_t n = 0; n < checked->ast.count; n++) {
        executed[n] = executed[n] || bits[n];
    }
}

/* One round, scripted: move, shoot the first rock, hear the tone stop, and be
   hit. The seed is at 1296 - 2t; the shot leaves (176,360) on turn 21 and moves
   10 a turn, so they are 1330 - 12t apart: less than the 20 of their radii from
   t = 110. */
static void run_round(const ludo_checked_program *checked, const ludo_host_constants *constants,
                      bool *executed) {
    enum { SHOT = 21, HIT = 110, TONE_TURNS = 6, FLASH_TURNS = 20, LIMIT = 3000 };
    static recorder out;
    ludo_stub_state state;
    ludo_host host;
    ludo_interp *in = NULL;
    recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
    LUDO_CHECK(ludo_interp_create(checked, &host, constants, &in) == LUDO_INTERP_OK);
    if (in == NULL) {
        return;
    }
    const ludo_value *ship = persist_place(in, "ship");
    const ludo_value *score = persist_place(in, "score");
    const ludo_value *rocks = persist_place(in, "rocks");
    size_t turn = 0;
    while (turn < SHOT - 1) {
        turn++;
        play_turn(in, &out, &state, 0.0f, turn <= 10 ? 1.0f : -1.0f, false);
        LUDO_CHECK(is_vec2(ship, 160.0, 360.0 + 6.0 * (double)(turn <= 10 ? turn : 20 - turn)));
    }
    while (turn < HIT + TONE_TURNS + 1) {
        turn++;
        play_turn(in, &out, &state, 0.0f, 0.0f, turn == SHOT);
        LUDO_CHECK(score->as.bits == (turn < HIT ? 0u : 1u));
        LUDO_CHECK(live_shots(in) == (turn >= SHOT && turn < HIT ? 1u : 0u));
        LUDO_CHECK(rocks->count == 1 + turn / 30 - (turn >= HIT ? 1u : 0u));
        LUDO_CHECK((strstr(out.text, TONE "set_voice 1 frequency 660\n") != NULL) == (turn == HIT));
        LUDO_CHECK((strstr(out.text, "stop 1\n") != NULL) == (turn == HIT + TONE_TURNS));
        LUDO_CHECK(strstr(out.text, turn < HIT ? "'score 0'" : "'score 1'") != NULL);
    }
    /* Nobody steers, so a rock on the ship's row arrives. */
    while (turn < LIMIT && score->as.bits == 1u) {
        turn++;
        play_turn(in, &out, &state, 0.0f, 0.0f, false);
    }
    LUDO_CHECK(turn < LIMIT && score->as.bits == 0u);
    LUDO_CHECK(rocks->count == (turn % 30 == 0 ? 1u : 0u));
    /* The flash is the one sprite with a paint, and it ends. */
    for (size_t i = 0; i <= FLASH_TURNS; i++) {
        LUDO_CHECK((strstr(out.text, SHIP("(160,360)", "#ffffffff")) != NULL) == (i < FLASH_TURNS));
        LUDO_CHECK((strstr(out.text, SHIP("(160,360)", "image 2")) != NULL) == (i == FLASH_TURNS));
        play_turn(in, &out, &state, 0.0f, 0.0f, false);
    }
    add_executed(checked, in, executed);
    ludo_interp_destroy(in);
}

/* A long session, steered round the edges of the canvas and shooting all the
   way. The ship never leaves it, and no voice is ever lost: one sounds at a time,
   none longer than a tone, and one cut short by the next hit is stopped first. */
static void run_session(const ludo_checked_program *checked, const ludo_host_constants *constants,
                        bool *executed) {
    enum { TURNS = 3000, LEG = 250, TONE_TURNS = 6 };
    static const float legs[][2] = {{0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f}};
    static recorder out;
    ludo_stub_state state;
    ludo_host host;
    ludo_interp *in = NULL;
    recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
    LUDO_CHECK(ludo_interp_create(checked, &host, constants, &in) == LUDO_INTERP_OK);
    if (in == NULL) {
        return;
    }
    const ludo_value *ship = persist_place(in, "ship");
    const ludo_value *score = persist_place(in, "score");
    unsigned voice = 0; /* the last one made */
    size_t began = 0;   /* the turn it was, or 0 once it is stopped */
    size_t cut_short = 0;
    size_t resets = 0;
    size_t wrong = 0;
    for (size_t turn = 1; turn <= TURNS; turn++) {
        const float *leg = legs[turn / LEG % 4];
        uint64_t before = score->as.bits;
        play_turn(in, &out, &state, leg[0], leg[1], turn % 4 == 0);
        double x = ship->items[0].as.number;
        double y = ship->items[1].as.number;
        wrong += x < 16.0 || x > 1264.0 || y < 16.0 || y > 704.0 ? 1u : 0u;
        resets += score->as.bits < before ? 1u : 0u;
        char stopped[32];
        (void)snprintf(stopped, sizeof stopped, "stop %u\n", voice);
        const char *stop = strstr(out.text, "stop ");
        const char *play = strstr(out.text, TONE);
        if (stop != NULL) {
            wrong += began == 0 || strncmp(stop, stopped, strlen(stopped)) != 0 ? 1u : 0u;
            wrong += play != NULL && play < stop ? 1u : 0u;
            cut_short += turn < began + TONE_TURNS ? 1u : 0u;
            began = 0;
        }
        if (play != NULL) {
            wrong += began != 0 ? 1u : 0u;
            began = turn;
            voice++;
        }
        wrong += began != 0 && turn >= began + TONE_TURNS ? 1u : 0u;
    }
    LUDO_CHECK(wrong == 0);
    LUDO_CHECK(voice > 10 && cut_short > 0 && resets > 0);
    add_executed(checked, in, executed);
    ludo_interp_destroy(in);
}

/* The reference program for fifty seconds under one table (#174). Its persists
   stop growing once the trail is full, and so must the memory: from there on it
   depends only on whether a tone sounds, because a `some` holds its voice and a
   `none` holds nothing. The trail keeps the oldest 64 points, two pushed each
   second and each a unit lower for every second since, the one it was pushed in
   included. */
static void run_long(const ludo_checked_program *checked, size_t table,
                     const ludo_host_constants *constants) {
    enum { FULL = 40, SECONDS = 50, TRAIL = 64 };
    ludo_stub_state state;
    ludo_host host;
    ludo_interp *in = NULL;
    ludo_stub_host(&state, &host, ludo_stub_tables[table]);
    LUDO_CHECK(ludo_interp_create(checked, &host, constants, &in) == LUDO_INTERP_OK);
    if (in == NULL) {
        return;
    }
    const ludo_value *tick = persist_place(in, "tick");
    const ludo_value *trail = persist_place(in, "trail");
    const ludo_value *marks = persist_place(in, "marks");
    const ludo_value *tone = persist_place(in, "tone");
    size_t settled[2] = {0}; /* without a tone, and with one */
    size_t grew = 0;
    size_t wrong = 0;
    for (size_t turn = 1; turn <= SECONDS * 60; turn++) {
        size_t second = turn / 60;
        LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(&state)) == LUDO_INTERP_OK);
        ludo_stub_next_frame(&state);
        size_t *seen = &settled[tone->tag == 1 ? 1 : 0];
        if (turn >= FULL * 60) {
            size_t held = ludo_interp_memory(in);
            *seen = *seen == 0 ? held : *seen;
            grew += held != *seen ? 1u : 0u;
        }
        size_t points = 1 + 2 * second < TRAIL ? 1 + 2 * second : TRAIL;
        wrong += tick->as.bits != turn || marks->count != 2 ||
                         !is_vec2(&marks->items[1], 1.0, 1.0) || trail->count != points
                     ? 1u
                     : 0u;
        for (size_t i = 0; i < points && i < trail->count; i++) {
            size_t pushed = (i + 1) / 2; /* the second it was pushed in; 0 is top level */
            double x = i != 0 && i % 2 == 0 ? 1.0 : 0.0;
            double fallen = (double)(pushed == 0 ? second : second - pushed + 1);
            wrong += is_vec2(&trail->items[i], x, x + fallen) ? 0u : 1u;
        }
    }
    LUDO_CHECK(settled[0] != 0);
    LUDO_CHECK(grew == 0);
    LUDO_CHECK(wrong == 0);
    ludo_interp_destroy(in);
}

static bool within(float a, float b, float slack) { return a - b <= slack && b - a <= slack; }

/* ch6 4.2.9.3: under any camera a point comes back, to what is left of a float's rounding on the
   canvas and in the world. The identity gives the very same bits. */
static void check_the_mappings_undo_each_other(void) {
    static const float places[] = {-20000.0f, -7.3f, 0.0f, 640.0f, 12345.6f};
    static const float zooms[] = {0.01f, 0.4f, 1.0f, 3.7f, 200.0f};
    static const float angles[] = {-9.0f, -1.5707964f, 0.0f, 0.3f, 3.1415927f, 100.0f};
    static const ludo_vec2 points[] = {{0.0f, 0.0f}, {1279.9f, 0.1f}, {-35.5f, 803.25f}};
    const ludo_vec2 canvas = {1280.0f, 720.0f};
    const ludo_camera identity = ludo_camera_identity(canvas);
    int wrong = 0;
    for (size_t i = 0; i < 5 * 5 * 5 * 6 * 3; i++) {
        const ludo_camera camera = {.position = {places[i % 5], places[i / 5 % 5]},
                                    .zoom = zooms[i / 25 % 5],
                                    .angle = angles[i / 125 % 6]};
        const ludo_vec2 point = points[i / 750];
        const ludo_vec2 world = ludo_camera_to_world(&camera, canvas, point);
        const ludo_vec2 back = ludo_camera_to_logical(&camera, canvas, world);
        const float slack = 0.004f * camera.zoom + 0.001f; /* two ulps of 20000 is 0.004 */
        const ludo_vec2 same = ludo_camera_to_logical(&identity, canvas, point);
        const ludo_vec2 same_world = ludo_camera_to_world(&identity, canvas, point);
        wrong += within(back.x, point.x, slack) && within(back.y, point.y, slack) &&
                         memcmp(&same, &point, sizeof point) == 0 &&
                         memcmp(&same_world, &point, sizeof point) == 0
                     ? 0
                     : 1;
    }
    LUDO_CHECK(wrong == 0);
}

/* Small programs, each run for some turns under one table: what they ask of
   the host, and how they stop. */
#define CAMERAS                                                                                    \
    "1 2\n"                                                                                        \
    "set_camera 3 (100,50) x2 turned 0\n660 360\n100 60\n"                                         \
    "set_camera 3 (640,360) x1 turned 1.5708\n640 260\n740 360\n"                                  \
    "set_camera 3 (640,360) x1 turned 0\n-3 7000\n"
#define SLICES                                                                                     \
    "slice_image 2 (0,32) (64,16) is 2147483648\n"                                                 \
    "slice_image 2147483648 (48,8) (16,8) is 2147483649\n"                                         \
    "fill_sprite 3 image 2147483649 (1,2) (3,4) (0.5,0.5) (0.5,0.5) 0 image 2147483649 alpha\n"

#define INTO_SMALL                                                                                 \
    "draw_into 1073741824 is 1073741824\n3.0 4.0\n"                                                \
    "set_camera 1073741824 (160,90) x2 turned 0\n160.0 92.0\n3.0 4.0\n"                            \
    "set_camera 3 (0,0) x1 turned 0\n"                                                             \
    "draw_into 1073741824 is 1073741824\n160.0 91.0\n"                                             \
    "fill_sprite 3 image 1073741824 (1,2) (3,4) (0.5,0.5) (0.5,0.5) 0 image 1073741824 alpha\n"

static void check_frames(void) {
    static const char target[] = "frame(screen: !Target, scratch: !Scratch)\n";
    static const struct {
        const ludo_stub_answers *table;
        size_t turns;
        const char *before; /* top level */
        const char *body;
        const char *calls;
        ludo_fault fault;
    } cases[] = {
        /* The latch: sides, players, and one past the last (ch6 6.3.1, 6.4.5). */
        {&ludo_stub_answers_active, 1, "",
         "  l := $.input.direction()\n"
         "  r := $.input.direction($.input.Side.right)\n"
         "  p := $.input.direction($.input.Side.left, 1)\n"
         "  $.print(\"moved\") if l.x == 1.0 and r.x == 0.0 and p.x == 0.0\n"
         "  $.print(\"one\") if $.input.button_pressed($.input.Button.one)\n"
         "  $.print(\"two\") if $.input.button_pressed($.input.Button.two)\n"
         "  $.print(\"player 1\") if $.input.button_pressed($.input.Button.one, 1)\n"
         "  $.print(\"player 9\") if $.input.button_pressed($.input.Button.one, 9)\n"
         "  $.print(\"player -1\") if $.input.button_pressed($.input.Button.one, -1)\n",
         "moved\none\n", LUDO_FAULT_NONE},
        /* A sprite's defaults, the paint its own image, and each written over. */
        {&ludo_stub_answers_quiet, 1, "",
         "  half: f32 = 0.5\n"
         "  screen!.fill_sprite({ image = $.graphics.debug_image, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0) })\n"
         "  $.graphics.fill_sprite(screen!, { image = $.graphics.debug_image,\n"
         "    position = $.vec2(1.0, 2.0), size = $.vec2(3.0, 4.0), anchor = $.vec2(0.0, 1.0),\n"
         "    rotation_anchor = $.vec2(1.0, 0.0), angle = half as $.Radians,\n"
         "    flip_horizontal = true, flip_vertical = true, paint = $.rgb8(1, 2, 3),\n"
         "    blend = $.graphics.Blend.multiply })\n",
         "fill_sprite 3 image 2 (1,2) (3,4) (0.5,0.5) (0.5,0.5) 0 image 2 alpha\n"
         "fill_sprite 3 image 2 (1,2) (3,4) (0,1) (1,0) 0.5 fliph flipv #010203ff multiply\n",
         LUDO_FAULT_NONE},
        /* A line, each end where it was written, and both blends. */
        {&ludo_stub_answers_quiet, 1, "",
         "  screen!.stroke_line({ point_a = $.vec2(1.0, 2.0), point_b = $.vec2(3.0, 4.0),\n"
         "    thickness = 0.5, paint = $.rgb8(1, 2, 3) })\n"
         "  $.graphics.stroke_line(screen!, { point_b = $.vec2(1.0, 2.0),\n"
         "    point_a = $.vec2(3.0, 4.0), thickness = 6.0, paint = $.rgb8(1, 2, 3),\n"
         "    blend = $.graphics.Blend.additive })\n",
         "stroke_line 3 0.5 (1,2) (3,4) #010203ff alpha\n"
         "stroke_line 3 6 (3,4) (1,2) #010203ff additive\n",
         LUDO_FAULT_NONE},
        /* ch6 4.3.7.2: every paint takes an alpha, and 255 is what $.rgb8 gives. */
        {&ludo_stub_answers_quiet, 1, "",
         "  at := $.vec2(1.0, 2.0)\n"
         "  screen!.fill_rect({ position = at, size = at, paint = $.rgba8(1, 2, 3, 0) })\n"
         "  screen!.fill_ellipse({ position = at, size = at, paint = $.rgba8(1, 2, 3, 255) })\n"
         "  screen!.stroke_line({ point_a = at, point_b = at, thickness = 6.0,\n"
         "    paint = $.rgba8(1, 2, 3, 128), blend = $.graphics.Blend.additive })\n"
         "  screen!.fill_sprite({ image = $.graphics.debug_image, position = at, size = at,\n"
         "    paint = $.rgba8(1, 2, 3, 127) })\n",
         "fill_rect 3 (1,2) (1,2) #01020300 alpha\n"
         "fill_ellipse 3 (1,2) (1,2) #010203ff alpha\n"
         "stroke_line 3 6 (1,2) (1,2) #01020380 additive\n"
         "fill_sprite 3 image 2 (1,2) (1,2) (0.5,0.5) (0.5,0.5) 0 #0102037f alpha\n",
         LUDO_FAULT_NONE},
        /* ch6 4.3.7.3: each channel reads back what the constructor took. */
        {&ludo_stub_answers_quiet, 1, "",
         "  at := $.vec2(1.0, 2.0)\n  c := $.rgba8(1, 128, 254, 7)\n  d := $.rgb8(c.a, c.b, c.g)\n"
         "  screen!.fill_rect({ position = at, size = at, paint = $.rgba8(c.a, c.b, c.g, c.r) })\n"
         "  screen!.fill_rect({ position = at, size = at, paint = $.rgba8(d.r, d.g, d.b, d.a) })\n",
         "fill_rect 3 (1,2) (1,2) #07fe8001 alpha\n"
         "fill_rect 3 (1,2) (1,2) #07fe80ff alpha\n",
         LUDO_FAULT_NONE},
        /* An ellipse's outline and the triangles, each point where it was written. */
        {&ludo_stub_answers_quiet, 1, "",
         "  screen!.stroke_ellipse({ position = $.vec2(1.0, 2.0), size = $.vec2(3.0, 4.0),\n"
         "    thickness = 0.5, paint = $.rgb8(1, 2, 3) })\n"
         "  screen!.fill_triangle({ point_c = $.vec2(5.0, 6.0), point_a = $.vec2(1.0, 2.0),\n"
         "    point_b = $.vec2(3.0, 4.0), paint = $.rgb8(1, 2, 3) })\n"
         "  $.graphics.stroke_triangle(screen!, { point_a = $.vec2(1.0, 2.0),\n"
         "    point_b = $.vec2(3.0, 4.0), point_c = $.vec2(5.0, 6.0), thickness = 6.0,\n"
         "    paint = $.rgb8(1, 2, 3), blend = $.graphics.Blend.additive })\n",
         "stroke_ellipse 3 0.5 (1,2) (3,4) #010203ff alpha\n"
         "fill_triangle 3 (1,2) (3,4) (5,6) #010203ff alpha\n"
         "stroke_triangle 3 6 (1,2) (3,4) (5,6) #010203ff additive\n",
         LUDO_FAULT_NONE},
        /* A sprite's outline has a sprite's defaults. */
        {&ludo_stub_answers_quiet, 1, "",
         "  half: f32 = 0.5\n"
         "  screen!.stroke_sprite({ image = $.graphics.debug_image, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0), thickness = 7.0 })\n"
         "  screen!.stroke_sprite({ image = $.graphics.debug_image, thickness = 8.0,\n"
         "    position = $.vec2(1.0, 2.0), size = $.vec2(3.0, 4.0), anchor = $.vec2(0.0, 1.0),\n"
         "    rotation_anchor = $.vec2(1.0, 0.0), angle = half as $.Radians,\n"
         "    flip_horizontal = true, flip_vertical = true, paint = $.rgb8(1, 2, 3),\n"
         "    blend = $.graphics.Blend.additive })\n",
         "stroke_sprite 3 7 image 2 (1,2) (3,4) (0.5,0.5) (0.5,0.5) 0 image 2 alpha\n"
         "stroke_sprite 3 8 image 2 (1,2) (3,4) (0,1) (1,0) 0.5 fliph flipv #010203ff additive\n",
         LUDO_FAULT_NONE},
        /* A handle that persists, a patch of one field and of all three. */
        {&ludo_stub_answers_quiet, 2, "persist voice: !?$.audio.Voice = none\n",
         "  match voice do\n"
         "    some(v) then\n"
         "      v.set({ amplitude = 2.0, pan = 1.0, frequency = 0.0 })\n"
         "      return\n"
         "    end\n"
         "    none then\n"
         "    end\n"
         "  end\n"
         "  made := $.audio.play({ waveform = $.audio.Waveform.noise, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = -1.0 })\n"
         "  made.set({ pan = 0.5 })\n"
         "  voice! = made\n",
         "play wave 4 1 Hz 1 pan -1 adsr 0 0 1 0 pitch 0 0\n"
         "set_voice 1 pan 0.5\n"
         "set_voice 1 frequency 0 amplitude 2 pan 1\n",
         LUDO_FAULT_NONE},
        /* ch6 5.2.1: each stop names its own voice, in either spelling. */
        {&ludo_stub_answers_quiet, 1, "",
         "  a := $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 0.5, pan = 0.0 })\n"
         "  b := $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 2.0,\n"
         "    amplitude = 0.5, pan = 0.0 })\n"
         "  $.audio.stop(b)\n"
         "  a.stop()\n",
         "play wave 0 1 Hz 0.5 pan 0 adsr 0 0 1 0 pitch 0 0\n"
         "play wave 0 2 Hz 0.5 pan 0 adsr 0 0 1 0 pitch 0 0\n"
         "stop 2\nstop 1\n",
         LUDO_FAULT_NONE},
        /* ch6 5.2.8.1: all seven, and then one alone beside its fellows' defaults. */
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 8.0,\n"
         "    amplitude = 1.0, pan = 0.0, attack = 0.5, decay = 0.25, sustain = 0.125,\n"
         "    release = 2.0, pitch_offset = -4.0, pitch_time = 3.0, looping = true })\n"
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 8.0,\n"
         "    amplitude = 1.0, pan = 0.0, decay = 0.25 })\n",
         "play wave 0 8 Hz 1 pan 0 adsr 0.5 0.25 0.125 2 pitch -4 3 loop\n"
         "play wave 0 8 Hz 1 pan 0 adsr 0 0.25 1 0 pitch 0 0\n",
         LUDO_FAULT_NONE},
        /* A filter, with what it leaves out; what a patch changes of it; and an end to them all. */
        {&ludo_stub_answers_quiet, 1, "",
         "  v := $.audio.play({ waveform = $.audio.Waveform.noise, frequency = 0.0,\n"
         "    amplitude = 1.0, pan = 0.0, filter = $.audio.FilterType.bandpass })\n"
         "  $.audio.set(v, { cutoff = 250.0 })\n"
         "  $.audio.set(v, { filter = $.audio.FilterType.highpass, resonance = 2.0 })\n"
         "  desc: $.audio.VoiceDesc = { waveform = $.audio.Waveform.noise, frequency = 0.0,\n"
         "    amplitude = 1.0, pan = 0.0, filter = $.audio.FilterType.lowpass, cutoff = 23999.0,\n"
         "    resonance = 4.0 }\n"
         "  if filter := desc.filter then\n"
         "    $.print(\"it has one\") if filter == $.audio.FilterType.lowpass\n"
         "  end\n"
         "  _ = $.audio.play(desc)\n"
         "  $.audio.stop_all()\n",
         "play wave 4 0 Hz 1 pan 0 adsr 0 0 1 0 pitch 0 0 filter 2 1000 Hz Q 0.7071\n"
         "set_voice 1 cutoff 250\n"
         "set_voice 1 filter 1 resonance 2\n"
         "it has one\n"
         "play wave 4 0 Hz 1 pan 0 adsr 0 0 1 0 pitch 0 0 filter 0 23999 Hz Q 4.0000\n"
         "stop_all\n",
         LUDO_FAULT_NONE},
        /* ch6 5.4.9, 5.4.10: a hold of 0 is one, and none is not. */
        {&ludo_stub_answers_quiet, 1, "",
         "  desc: !$.audio.VoiceDesc = { waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, delay = 0.25, hold = 0.0 }\n"
         "  _ = $.audio.play(desc)\n"
         "  desc!.delay = desc.delay * 2.0\n"
         "  desc!.hold = none\n"
         "  _ = $.audio.play(desc)\n",
         "play wave 0 1 Hz 1 pan 0 adsr 0 0 1 0 pitch 0 0 delay 0.25 hold 0\n"
         "play wave 0 1 Hz 1 pan 0 adsr 0 0 1 0 pitch 0 0 delay 0.5\n",
         LUDO_FAULT_NONE},
        /* ch6 5.2.4: what the host says of the voice, in either spelling. */
        {&ludo_stub_answers_active, 1, "",
         "  a := $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0 })\n"
         "  if same := $.audio.get(a) then\n    same.stop()\n  end\n",
         "play wave 0 1 Hz 1 pan 0 adsr 0 0 1 0 pitch 0 0\nvoice_is_live 1\nstop 1\n",
         LUDO_FAULT_NONE},
        {&ludo_stub_answers_quiet, 1, "",
         "  a := $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0 })\n"
         "  if same := a.get() then\n    same.stop()\n  end\n",
         "play wave 0 1 Hz 1 pan 0 adsr 0 0 1 0 pitch 0 0\nvoice_is_live 1\n", LUDO_FAULT_NONE},
        {&ludo_stub_answers_quiet, 1, "", /* ch6 5.7.8.2 */
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, delay = -0.5 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, hold = -0.5 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, hold = 1.0 / 0.0 })\n",
         "", LUDO_FAULT_ASSERT},
        /* ch6 5.10.6: half of the stub's 48000 is too much, with a filter or without. */
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, cutoff = 24000.0 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "", /* ch6 5.7.8.2 */
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, attack = -0.5 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, decay = 0.0 / 0.0 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, sustain = -0.5 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, release = 1.0 / 0.0 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, pitch_time = -1.0 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0, pan = 0.0, pitch_offset = 1.0 / 0.0 })\n",
         "", LUDO_FAULT_ASSERT},
        /* ch6 5.7.8: a bug faults before the host hears of it. */
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 0.0 / 0.0,\n"
         "    amplitude = 1.0, pan = 0.0 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = -0.5, pan = 0.0 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "", /* ch6 5.7.8.1 */
         "  _ = $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 0.0 / 0.0, pan = 0.0 })\n",
         "", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  v := $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 1.0 / 0.0, pan = 0.0 })\n"
         "  v.set({ amplitude = 0.0 / 0.0 })\n",
         "play wave 0 1 Hz inf pan 0 adsr 0 0 1 0 pitch 0 0\n", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "",
         "  v := $.audio.play({ waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
         "    amplitude = 0.5, pan = 0.0 })\n"
         "  v.set({ frequency = -1.0 })\n",
         "play wave 0 1 Hz 0.5 pan 0 adsr 0 0 1 0 pitch 0 0\n", LUDO_FAULT_ASSERT},
        /* The cursor moves with the frames, and becomes seconds by the rate. */
        {&ludo_stub_answers_active, 3, "",
         "  at := $.audio.seconds($.audio.cursor(), $.audio.sample_rate())\n"
         "  buf: ![32]u8 = { [_] = 0 }\n"
         "  $.print(format(buf!, \"{}\", at as f64))\n",
         "cursor\n0.0\ncursor\n0.016666666666666666\ncursor\n0.03333333333333333\n",
         LUDO_FAULT_NONE},
        /* What the metrics say, both quantities. */
        {&ludo_stub_answers_active, 1, "",
         "  buf: ![64]u8 = { [_] = 0 }\n"
         "  desc: $.graphics.TextDesc = { text = buf[0..<0], font = $.graphics.default_font,\n"
         "    font_size = 8.0, position = $.vec2(0.0, 0.0), anchor = $.vec2(0.0, 0.0),\n"
         "    paint = $.rgb8(0, 0, 0) }\n"
         "  m := $.graphics.measure_text(desc)\n"
         "  out: ![64]u8 = { [_] = 0 }\n"
         "  $.print(format(out!, \"{} {} {}\", m.advance, m.bounds.position.y, m.bounds.size.x))\n",
         "measure_text '' font 1 8 (0,0) (0,0) #000000ff alpha\n24.0 -12.0 24.0\n",
         LUDO_FAULT_NONE},
        /* ch6 4.2.9: a call replaces the camera, and each frame starts with the identity. The
           canvas points are worked out from 4.2.9.1 by hand. */
        {&ludo_stub_answers_quiet, 2,
         "fn nearest(n: f32) -> i32\n  (n + 10000.5) as i32 - 10000\nend\n"
         "fn told(at: $.vec2)\n"
         "  out: ![64]u8 = { [_] = 0 }\n"
         "  $.print(format(out!, \"{} {}\", nearest(at.x), nearest(at.y)))\nend\n",
         "  told(screen.to_logical($.vec2(1.0, 2.0)))\n"
         "  screen!.set_camera({ position = $.vec2(100.0, 50.0), zoom = 2.0 })\n"
         "  told(screen.to_logical($.vec2(110.0, 50.0)))\n"
         "  told(screen.to_world($.vec2(640.0, 380.0)))\n"
         "  screen!.set_camera({ angle = 1.5707964 as $.Radians })\n"
         "  told(screen.to_logical($.vec2(740.0, 360.0)))\n"
         "  told(screen.to_world($.vec2(640.0, 260.0)))\n"
         "  screen!.set_camera({})\n"
         "  told(screen.to_world($.vec2(-3.0, 7000.0)))\n",
         CAMERAS CAMERAS, LUDO_FAULT_NONE},
        /* ch6 4.2.9.4 */
        {&ludo_stub_answers_quiet, 1, "", "  screen!.set_camera({ zoom = 0.0 })\n", "",
         LUDO_FAULT_ASSERT},
        /* ch6 4.9.8: a slice of a slice is part of the image, and the same part is one image. */
        {&ludo_stub_answers_quiet, 2, "",
         "  row := $.graphics.slice_image($.graphics.debug_image, { position = $.vec2(0.0, 32.0),\n"
         "    size = $.vec2(64.0, 16.0) })\n"
         "  tile := row.slice_image({ position = $.vec2(48.0, 8.0), size = $.vec2(16.0, 8.0) })\n"
         "  screen!.fill_sprite({ image = tile, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0) })\n",
         SLICES SLICES, LUDO_FAULT_NONE},
        /* ch6 4.9.12: of a whole image, a slice, a slice of that, an empty one and a target image.
         */
        {&ludo_stub_answers_quiet, 1,
         "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(320.0, 180.0))\n"
         "fn part(of: $.graphics.Image, x: f32, y: f32, w: f32, h: f32) -> $.graphics.Image\n"
         "  of.slice_image({ position = $.vec2(x, y), size = $.vec2(w, h) })\nend\n"
         "fn told(image: $.graphics.Image)\n  out: ![64]u8 = { [_] = 0 }\n"
         "  size := $.graphics.image_size(image)\n"
         "  $.print(format(out!, \"{} {}\", size.x, size.y))\nend\n",
         "  whole := $.graphics.debug_image\n  row := part(whole, 0.0, 32.0, 64.0, 16.0)\n"
         "  told(whole)\n  told(row)\n  told(part(row, 48.0, 8.0, 5.0, 8.0))\n"
         "  told(part(row, 64.0, 0.0, 0.0, 3.0))\n  told(small)\n"
         "  told(part(small, 300.0, 0.0, 20.0, 180.0))\n",
         "create_target_image 320 by 180 is 1073741824\n"
         "slice_image 2 (0,32) (64,16) is 2147483648\n64.0 64.0\n64.0 16.0\n"
         "slice_image 2147483648 (48,8) (5,8) is 2147483649\n5.0 8.0\n"
         "slice_image 2147483648 (64,0) (0,3) is 2147483650\n0.0 3.0\n320.0 180.0\n"
         "slice_image 1073741824 (300,0) (20,180) is 2147483651\n20.0 180.0\n",
         LUDO_FAULT_NONE},
        /* ch6 4.9.8.1 */
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.graphics.slice_image($.graphics.debug_image, { position = $.vec2(60.0, 0.0),\n"
         "    size = $.vec2(4.0, 64.0) })\n"
         "  _ = $.graphics.slice_image($.graphics.debug_image, { position = $.vec2(60.0, 0.0),\n"
         "    size = $.vec2(5.0, 64.0) })\n",
         "slice_image 2 (60,0) (4,64) is 2147483648\n", LUDO_FAULT_ASSERT},
        /* ch6 4.12: made once, asked for in each frame, and drawn as any image. Each target has a
           camera of its own, whose centre is the middle of its picture, and which a second
           `draw_into` in the frame leaves as it is. */
        {&ludo_stub_answers_quiet, 2,
         "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(320.0, 180.0))\n"
         "fn told(at: $.vec2)\n  out: ![64]u8 = { [_] = 0 }\n"
         "  $.print(format(out!, \"{} {}\", at.x, at.y))\nend\n",
         "  page: !Target = $.graphics.draw_into(small!)\n"
         "  told(page.to_logical($.vec2(3.0, 4.0)))\n"
         "  page!.set_camera({ zoom = 2.0 })\n"
         "  told(page.to_logical($.vec2(160.0, 91.0)))\n"
         "  told(screen.to_logical($.vec2(3.0, 4.0)))\n"
         "  screen!.set_camera({ position = $.vec2(0.0, 0.0) })\n"
         "  again: !Target = $.graphics.draw_into(small!)\n"
         "  told(again.to_world($.vec2(160.0, 92.0)))\n"
         "  screen!.fill_sprite({ image = small, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0) })\n",
         "create_target_image 320 by 180 is 1073741824\n" INTO_SMALL INTO_SMALL, LUDO_FAULT_NONE},
        /* ch6 4.12.2: only before the first frame. */
        {&ludo_stub_answers_quiet, 1, "",
         "  _ = $.graphics.create_target_image($.vec2(320.0, 180.0))\n", "", LUDO_FAULT_ASSERT},
        /* ch6 4.12.3: no other image, and no part of one. */
        {&ludo_stub_answers_quiet, 1, "persist sheet: !$.graphics.Image = $.graphics.debug_image\n",
         "  _ = $.graphics.draw_into(sheet!)\n", "draw_into 2 is 0\n", LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1,
         "small: $.graphics.Image = $.graphics.create_target_image($.vec2(8.0, 8.0))\n"
         "persist part: !$.graphics.Image = small.slice_image({ position = $.vec2(0.0, 0.0),\n"
         "  size = $.vec2(8.0, 8.0) })\n",
         "  _ = $.graphics.draw_into(part!)\n",
         "create_target_image 8 by 8 is 1073741824\n"
         "slice_image 1073741824 (0,0) (8,8) is 2147483648\ndraw_into 2147483648 is 0\n",
         LUDO_FAULT_ASSERT},
        /* ch6 4.12.5: not into itself, whole or in part. */
        {&ludo_stub_answers_quiet, 1,
         "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(8.0, 8.0))\n",
         "  page: !Target = $.graphics.draw_into(small!)\n"
         "  page!.fill_sprite({ image = small, position = $.vec2(1.0, 2.0),\n"
         "    size = $.vec2(3.0, 4.0) })\n",
         "create_target_image 8 by 8 is 1073741824\ndraw_into 1073741824 is 1073741824\n",
         LUDO_FAULT_ASSERT},
        /* ch2 17.2.1: a descriptor's text written as a literal, and replaced. */
        {&ludo_stub_answers_active, 1, "",
         "  desc: !$.graphics.TextDesc = { text = \"hi\", font = $.graphics.default_font,\n"
         "    font_size = 8.0, position = $.vec2(0.0, 0.0), anchor = $.vec2(0.0, 0.0),\n"
         "    paint = $.rgb8(0, 0, 0) }\n"
         "  _ = $.graphics.measure_text(desc)\n"
         "  desc!.text = \"you\"\n"
         "  _ = $.graphics.measure_text(desc)\n",
         "measure_text 'hi' font 1 8 (0,0) (0,0) #000000ff alpha\n"
         "measure_text 'you' font 1 8 (0,0) (0,0) #000000ff alpha\n",
         LUDO_FAULT_NONE},
        /* ch6 7.12, 7.11: clamped, quantised, and read back a frame later. */
        {&ludo_stub_answers_quiet, 3, "",
         "  buf: ![32]u8 = { [_] = 0 }\n"
         "  $.print(format(buf!, \"{}\", $.video.render_scale()))\n"
         "  if $.video.render_scale() == 1.0 then\n"
         "    $.video.set_render_scale(0.3)\n"
         "  else\n"
         "    $.video.set_render_scale(4.0)\n"
         "  end\n",
         "0.25\nset_render_scale 4\n1.0\nset_render_scale 0.3\n0.3125\nset_render_scale 4\n",
         LUDO_FAULT_NONE},
        /* ch6 8.10: the error is a value; ch2 10.8.1: or the frame leaves,
           keeping what it had done. */
        {&ludo_stub_answers_oversize, 2, "extern storage save\npersist done: !i32 = 0\n",
         "  save.write(\"abc\") rescue e then\n"
         "    _ = e\n"
         "    $.print(\"too big\")\n"
         "    done! += 1\n"
         "    if done > 1 then\n"
         "      $.storage.write(save, \"d\") rescue return\n"
         "      $.print(\"never\")\n"
         "    end\n"
         "    return\n"
         "  end\n"
         "  $.print(\"fits\")\n",
         "write 9 'abc' of 3\ntoo big\nwrite 9 'abc' of 3\ntoo big\nwrite 9 'd' of 1\n",
         LUDO_FAULT_NONE},
        {&ludo_stub_answers_quiet, 1, "extern storage save\n",
         "  save.write(\"abc\") rescue return\n"
         "  $.print(\"fits\")\n",
         "write 9 'abc' of 3\nfits\n", LUDO_FAULT_NONE},
        /* ch6 6.4.1: held, went down this frame, came up this frame; and another
           player's are its own. */
        {&ludo_stub_answers_active, 1, "",
         "  one := $.input.Button.one\n"
         "  two := $.input.Button.two\n"
         "  $.assert($.input.button_down(one) and $.input.button_pressed(one), \"one\")\n"
         "  $.assert(not $.input.button_released(one), \"one is held\")\n"
         "  $.assert($.input.button_released(two) and not $.input.button_down(two), \"two\")\n"
         "  $.assert(not $.input.button_down(one, 1), \"player 1\")\n"
         "  $.assert(not $.input.button_released(two, 1), \"player 1\")\n",
         "", LUDO_FAULT_NONE},
        /* ch6 6.4.6.1, 6.4.8: of slot 0 where none is named, and no for what is no slot. */
        {&ludo_stub_answers_active, 1, "",
         "  $.assert($.input.connected() and $.input.gamepad_present(), \"slot 0\")\n"
         "  $.assert(not $.input.connected(1) and not $.input.gamepad_present(1), \"slot 1\")\n"
         "  $.assert(not $.input.connected(4) and not $.input.gamepad_present(-1), \"none\")\n",
         "", LUDO_FAULT_NONE},
        {&ludo_stub_answers_quiet, 1, "",
         "  $.assert(not $.input.connected() and not $.input.gamepad_present(), \"quiet\")\n", "",
         LUDO_FAULT_NONE},
        /* ch6 6.5: the same three for a key. The last of the list is the host's last. */
        {&ludo_stub_answers_active, 1, "",
         "  space := $.input.Key.space\n"
         "  last := $.input.Key.intl_yen\n"
         "  $.assert($.input.key_down(space) and $.input.key_pressed(space), \"space\")\n"
         "  $.assert($.input.key_down(last) and not $.input.key_pressed(last), \"yen\")\n"
         "  $.assert($.input.key_released($.input.Key.end_key), \"end\")\n"
         "  $.assert(not $.input.key_down($.input.Key.a), \"a\")\n",
         "", LUDO_FAULT_NONE},
        /* ch6 6.5.6: the bytes of what was typed. */
        {&ludo_stub_answers_active, 1, "",
         "  text := $.input.text()\n"
         "  $.assert(text.len == 3 and text[0] == 43 and text[2] == 0xA9, \"text\")\n"
         "  $.print(text)\n",
         "+\xC3\xA9\n", LUDO_FAULT_NONE},
        {&ludo_stub_answers_quiet, 1, "", "  $.assert($.input.text().len == 0, \"none\")\n", "",
         LUDO_FAULT_NONE},
        /* ch6 6.4.9 to 6.4.12, 6.6.3. */
        {&ludo_stub_answers_active, 1, "",
         "  at := $.input.pointer_position()\n"
         "  $.assert(at.x == 320.5 and at.y == -8.0, \"where, not clamped\")\n"
         "  $.assert(not $.input.pointer_over(), \"it is in a bar\")\n"
         "  turned := $.input.scroll()\n"
         "  $.assert(turned.x == -1.0 and turned.y == 2.5, \"scroll\")\n"
         "  left := $.input.PointerButton.left\n"
         "  right := $.input.PointerButton.right\n"
         "  $.assert($.input.pointer_down(left) and $.input.pointer_pressed(left), \"left\")\n"
         "  $.assert(not $.input.pointer_released(left), \"left is held\")\n"
         "  $.assert($.input.pointer_released(right) and not $.input.pointer_down(right), \"r\")\n"
         "  $.assert(not $.input.pointer_down($.input.PointerButton.middle), \"middle\")\n"
         "  $.assert($.input.last_source() == $.input.Source.mouse, \"the source\")\n"
         "  $.assert($.input.any_pressed(), \"a key and a button\")\n",
         "", LUDO_FAULT_NONE},
        /* ch6 6.4.11 to 6.4.11.2, and to a host that refuses the lock. */
        {&ludo_stub_answers_active, 2, "persist n: !i32 = 0\n",
         "  $.assert($.input.pointer_locked() == (n == 1), \"granted\")\n"
         "  $.assert($.input.cursor_visible() == (n == 0), \"hidden\")\n"
         "  far := $.input.pointer_motion()\n"
         "  $.assert(far.x == 3.25 and far.y == -4.0, \"motion\")\n"
         "  if n == 0 then\n    $.input.set_cursor_visible(false)\n"
         "    $.input.request_pointer_lock()\n  else\n    $.input.release_pointer_lock()\n  end\n"
         "  n! += 1\n",
         "hide the cursor\nrequest the lock\nrelease the lock\n", LUDO_FAULT_NONE},
        {&ludo_stub_answers_quiet, 2, "",
         "  $.assert(not $.input.pointer_locked(), \"refused\")\n"
         "  $.assert($.input.cursor_visible(), \"as it is at first\")\n"
         "  $.input.request_pointer_lock()\n",
         "request the lock\nrequest the lock\n", LUDO_FAULT_NONE},
        /* ch6 6.4.7.2: whose the keyboard is, or a bug, and then the host is not asked. */
        {&ludo_stub_answers_quiet, 1,
         "fn maybe(yes: bool) -> ?i32\n  return 3 if yes\n  none\nend\n",
         "  $.input.set_keyboard_player(none)\n"
         "  $.input.set_keyboard_player(0)\n"
         "  $.input.set_keyboard_player(maybe(true))\n"
         "  $.input.set_keyboard_player(maybe(false))\n",
         "the keyboard to -1\nthe keyboard to 0\nthe keyboard to 3\nthe keyboard to -1\n",
         LUDO_FAULT_NONE},
        {&ludo_stub_answers_quiet, 1, "", "  $.input.set_keyboard_player(4)\n", "",
         LUDO_FAULT_ASSERT},
        {&ludo_stub_answers_quiet, 1, "", "  $.input.set_keyboard_player(-1)\n", "",
         LUDO_FAULT_ASSERT},
        /* ch6 6.4.5: no mouse is one that does nothing. */
        {&ludo_stub_answers_quiet, 1, "",
         "  at := $.input.pointer_position() + $.input.scroll()\n"
         "  $.assert(at.x == 0.0 and at.y == 0.0 and not $.input.pointer_over(), \"idle\")\n"
         "  $.assert(not $.input.pointer_down($.input.PointerButton.left), \"up\")\n"
         "  $.assert($.input.last_source() == $.input.Source.keyboard, \"at first\")\n"
         "  $.assert(not $.input.any_pressed(), \"nothing\")\n",
         "", LUDO_FAULT_NONE},
        /* ch6 8.6, 8.13: absent until it is written, and then the last write. ch6
           8.6.1: a view read before a write keeps what it read. */
        {&ludo_stub_answers_quiet, 2, "extern storage save\n",
         "  match $.storage.read(save) do\n"
         "    none then\n"
         "      $.print(\"first launch\")\n"
         "      save.write(\"old\") rescue return\n"
         "    end\n"
         "    some(was) then\n"
         "      save.write(\"newer\") rescue return\n"
         "      $.print(was)\n"
         "      spare: [1]u8 = { 0 }\n"
         "      $.print(save.read() or spare)\n"
         "      save.write(\"\") rescue return\n"
         "      now := save.read() or spare\n"
         "      $.assert(now.len == 0 and was.len == 3, \"empty is not absent\")\n"
         "    end\n"
         "  end\n",
         "read 9\nfirst launch\nwrite 9 'old' of 3\n"
         "read 9\nwrite 9 'newer' of 5\nold\nread 9\nnewer\nwrite 9 '' of 0\nread 9\n",
         LUDO_FAULT_NONE},
        /* What was there before the run, read by top level and kept for every frame. */
        {&ludo_stub_answers_active, 2,
         "extern storage save\nspare: [1]u8 = { 0 }\n"
         "saved := $.storage.read(save) or spare[0..<1]\n",
         "  save.write(\"x\") rescue return\n"
         "  buf: ![32]u8 = { [_] = 0 }\n"
         "  $.print(format(buf!, \"{} {}\", saved.len, saved[3]))\n",
         "read 9\nwrite 9 'x' of 1\n4 4\nwrite 9 'x' of 1\n4 4\n", LUDO_FAULT_NONE},
        /* ch5 2.6: the frame reads the top level's bindings; its own are made
           again each turn. */
        {&ludo_stub_answers_quiet, 2, "hello: i32 = 41\npersist n: !i32 = hello\n",
         "  turn: i32 = 0\n"
         "  turn += 1\n"
         "  n! += turn\n"
         "  buf: ![32]u8 = { [_] = 0 }\n"
         "  $.print(format(buf!, \"{} {} {}\", hello, turn, n))\n",
         "41 1 42\n41 1 43\n", LUDO_FAULT_NONE},
        /* ch3 9.9, 9.11: a list from the frame arena, grown and walked. */
        {&ludo_stub_answers_quiet, 2, "",
         "  xs: !List[i32] = List.from(scratch!, { 1, 2 }) rescue return\n"
         "  xs!.push(3) rescue return\n"
         "  for x in xs! do\n"
         "    x! = x * 2\n"
         "  end\n"
         "  buf: ![32]u8 = { [_] = 0 }\n"
         "  $.print(format(buf!, \"{} {} {} of {}\", xs[0], xs[1], xs[2], xs.len))\n",
         "2 4 6 of 3\n2 4 6 of 3\n", LUDO_FAULT_NONE},
        /* A fault stops the turn where it is. */
        {&ludo_stub_answers_quiet, 1, "persist n: !i32 = 0\n",
         "  n! = 5\n  $.print(\"before\")\n  $.assert(n == 4, \"no\")\n  $.print(\"after\")\n",
         "before\n", LUDO_FAULT_ASSERT},
    };
    static const ludo_storage_binding slots[] = {{.name = "save", .id = 9u}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        static recorder out;
        char source[2048];
        (void)snprintf(source, sizeof source, "%s%s%send\n", cases[i].before, target,
                       cases[i].body);
        const test_file program[] = {{"main.ludo", source, 0}};
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_session *session = NULL;
        const ludo_checked_program *checked = NULL;
        ludo_interp *in = NULL;
        ludo_arena memory = {0};
        recording_host(&out, &state, &host, cases[i].table);
        state.memory = &memory;
        ludo_stub_constants(&constants);
        constants.storage_slots = slots;
        constants.storage_slot_count = 1u;
        LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
        for (size_t turn = 0; in != NULL && turn < cases[i].turns; turn++) {
            ludo_interp_status status = ludo_interp_frame(in, ludo_stub_frame(&state));
            LUDO_CHECK(status ==
                       (cases[i].fault == LUDO_FAULT_NONE ? LUDO_INTERP_OK : LUDO_INTERP_FAULT));
            LUDO_CHECK(ludo_interp_fault(in) == cases[i].fault);
            LUDO_CHECK(cases[i].fault == LUDO_FAULT_NONE || ludo_interp_fault_node(in) != 0);
            ludo_stub_next_frame(&state);
        }
        if (in == NULL) {
            (void)fprintf(stderr, "refused:\n%s\n", source);
        }
        expect_calls(&out, cases[i].calls);
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
        ludo_arena_destroy(&memory);
    }
}

#define FRAME "frame(screen: !Target, scratch: !Scratch)\n"
#define STEP "persist tick: !i32 = 0\n"

/* What a turn gives back, nothing may still read (#174). Each program checks its
   own persists as every turn begins, against what the turn's number says they
   hold: a value left behind in reclaimed memory is not that, under `make check`
   least of all, where the memory is overwritten. A failed check is a fault. */
static void check_reclaimed(void) {
    static const char *const programs[] = {
        /* A List that grew in the frame and in a function, of elements that each
           hold more memory, made from the frame's own temporaries. */
        STEP "type Row = struct\n"
             "  at: $.vec2\n"
             "  cells: [3]i32\n"
             "  last: ?$.vec2\n"
             "end\n"
             "fn put(rows: !List[Row], n: i32)\n"
             "  x := n as f32\n"
             "  rows!.push({ at = $.vec2(x, x), cells = { n, [_] = n + 1 }, last = $.vec2(x, 0.0) "
             "}) rescue return\n"
             "end\n"
             "persist rows: !List[Row] = List.from(heap, { { at = $.vec2(0.0, 0.0),\n"
             "  cells = { 0, 1, 1 }, last = $.vec2(0.0, 0.0) } })\n" FRAME "  n: i32 = 0\n"
             "  for r in rows do\n"
             "    x := n as f32\n"
             "    $.assert(r.at.x == x and r.cells[0] == n and r.cells[2] == n + 1, \"row\")\n"
             "    $.assert((r.last?.x or 9.0) == x, \"last\")\n"
             "    n += 1\n"
             "  end\n"
             "  $.assert(n == tick + 1 or n == 40, \"len\")\n"
             "  tick! += 1\n"
             "  put(rows!, n) if n < 40\n"
             "end\n",
        /* A List emptied in the turn that grew it, and refilled a turn later. */
        STEP "persist xs: !List[$.vec2] = List.from(heap, { $.vec2(0.0, 0.0) })\n" FRAME
             "  tick! += 1\n"
             "  if tick % 2 == 1 then\n"
             "    from: i32 = 0\n"
             "    for i in from..<20 do\n"
             "      xs!.push($.vec2(1.0, i as f32)) rescue return\n"
             "    end\n"
             "    xs!.truncate(0)\n"
             "    return\n"
             "  end\n"
             "  $.assert(xs.len == 0, \"emptied\")\n"
             "  xs!.push($.vec2(2.0, 2.0)) rescue return\n"
             "  $.assert(xs[0].x == 2.0, \"refilled\")\n"
             "end\n",
        /* Out of a scratch List, by index, by a loop, and by swap_remove. */
        STEP "type P = struct\n"
             "  at: $.vec2\n"
             "end\n"
             "persist a: !P = { at = $.vec2(0.0, 0.0) }\n"
             "persist b: !P = { at = $.vec2(0.0, 0.0) }\n"
             "persist c: !P = { at = $.vec2(0.0, 0.0) }\n"
             "persist xs: !List[P] = List.from(heap, { { at = $.vec2(0.0, 0.0) } })\n" FRAME
             "  x := tick as f32\n"
             "  $.assert(a.at.x == x and b.at.x == x and c.at.x == x, \"copied\")\n"
             "  $.assert(xs[0].at.x == x and xs.len == 1, \"pushed\")\n"
             "  tick! += 1\n"
             "  y := tick as f32\n"
             "  made: !List[P] = List.from(scratch!, { { at = $.vec2(y, 0.0) } }) rescue return\n"
             "  a! = made[0]\n"
             "  for p in made do\n"
             "    b! = p\n"
             "    xs!.push(p) rescue return\n"
             "  end\n"
             "  _ = xs!.swap_remove(0)\n"
             "  c! = made!.swap_remove(0)\n"
             "end\n",
        /* Through every kind of place: a view, a loop's element, a parameter, a
           compound assignment, and one persist's value put in another. */
        STEP "persist a: ![4]$.vec2 = { [_] = $.vec2(0.0, 0.0) }\n"
             "persist b: ![4]$.vec2 = { [_] = $.vec2(0.0, 0.0) }\n"
             "persist sum: !$.vec2 = $.vec2(0.0, 0.0)\n"
             "fn set(v: ![]$.vec2, to: $.vec2)\n"
             "  v![0] = to\n"
             "end\n"
             "fn one(p: !$.vec2, to: $.vec2)\n"
             "  p! = to\n"
             "end\n" FRAME "  x := tick as f32\n"
             "  $.assert(a[0].x == x and a[1].x == x and a[2].x == x and a[3].x == x, \"a\")\n"
             "  $.assert(b[0].x == x and b[3].x == x and sum.y == x, \"b\")\n"
             "  tick! += 1\n"
             "  to := $.vec2(tick as f32, 0.0)\n"
             "  w: ![]$.vec2 = a![0..<2]\n"
             "  w![0] = to\n"
             "  set(a![1..<4], to)\n"
             "  one(a![2], to)\n"
             "  a![3] = a[2]\n"
             "  for p in b! do\n"
             "    p! = p + $.vec2(1.0, 0.0)\n"
             "  end\n"
             "  b! = a\n"
             "  sum! += $.vec2(0.0, 1.0)\n"
             "end\n",
        /* An element an earlier turn left in one persist, taken out and put in
           others, declared before it and after it. */
        STEP "persist before: !$.vec2 = $.vec2(0.0, 0.0)\n"
             "persist xs: !List[$.vec2] = List.from(heap, { $.vec2(1.0, 1.0), $.vec2(1.0, 0.0) })\n"
             "persist after: !List[$.vec2] = List.from(heap, { $.vec2(0.0, 0.0) })\n" FRAME
             "  x := tick as f32\n"
             "  $.assert(before.x == x and before.y == x, \"before\")\n"
             "  $.assert(after.len == 1 and after[0].x == x and xs.len == 2, \"after\")\n"
             "  tick! += 1\n"
             "  y := tick as f32 + 1.0\n"
             "  before! = xs!.swap_remove(0)\n"
             "  after!.truncate(0)\n"
             "  after!.push(xs!.swap_remove(0)) rescue return\n"
             "  xs!.push($.vec2(y, y)) rescue return\n"
             "  xs!.push($.vec2(y, 0.0)) rescue return\n"
             "end\n",
        /* Text: a TextBuf appended to and replaced whole, and a string. */
        STEP "persist name: !TextBuf[8] = {}\n"
             "persist kept: !TextBuf[8] = {}\n"
             "persist word: !string = \"even\"\n" FRAME
             "  $.assert(name.len == (tick % 4) as usize and kept.len == name.len, \"text\")\n"
             "  n: usize = 0\n"
             "  for c in word.chars() do\n"
             "    _ = c\n"
             "    n += 1\n"
             "  end\n"
             "  $.assert(n == 4 - (tick % 2) as usize, \"word\")\n"
             "  tick! += 1\n"
             "  if tick % 2 == 1 then\n"
             "    word! = \"odd\"\n"
             "  else\n"
             "    word! = \"even\"\n"
             "  end\n"
             "  name!.append(\"x\")\n"
             "  if tick % 4 == 0 then\n"
             "    fresh: TextBuf[8] = {}\n"
             "    name! = fresh\n"
             "  end\n"
             "  kept! = name\n"
             "end\n",
        /* A top-level binding, and top-level views: of another binding, of a
           literal, and of persists the frame reads and never marks. */
        STEP "persist held: ![3]$.vec2 = { [_] = $.vec2(5.0, 6.0) }\n"
             "persist listed: List[i32] = List.from(heap, { 7, 8 })\n"
             "persist other: !List[i32] = List.from(heap, { 0 })\n"
             "base: [3]i32 = { 1, 2, 3 }\n"
             "part := base[1..<3]\n"
             "fn text(p: []u8) -> []u8\n"
             "  \"abc\"\n"
             "end\n"
             "bytes := text(\"\")\n"
             "maybe := some(held[1..<3])\n"
             "items := listed[0..<2]\n" FRAME
             "  $.assert(base[0] == 1 and part.len == 2 and part[1] == 3, \"part\")\n"
             "  $.assert(bytes.len == 3 and bytes[2] == 99, \"bytes\")\n"
             "  $.assert(items[1] == 8 and listed[0] == 7 and held[2].y == 6.0, \"items\")\n"
             "  match maybe do\n"
             "    some(v) then\n"
             "      $.assert(v[1].x == 5.0, \"maybe\")\n"
             "    end\n"
             "    none then\n"
             "      $.panic(\"none\")\n"
             "    end\n"
             "  end\n"
             "  tick! += 1\n"
             "  other!.truncate(0)\n"
             "  from: i32 = 0\n"
             "  for i in from..<30 do\n"
             "    other!.push(i) rescue return\n"
             "  end\n"
             "end\n",
        /* A variant's payload and an optional, each there every other turn. */
        STEP "type Shape = enum\n"
             "  dot\n"
             "  line($.vec2, $.vec2)\n"
             "end\n"
             "persist shape: !Shape = Shape.dot\n"
             "persist maybe: !?$.vec2 = none\n" FRAME "  odd := tick % 2 == 1\n"
             "  x := tick as f32\n"
             "  $.assert((maybe?.x or -1.0) == x, \"maybe\") if odd\n"
             "  match shape do\n"
             "    line(a, b) then\n"
             "      $.assert(odd and a.x == x and b.y == x, \"line\")\n"
             "    end\n"
             "    dot then\n"
             "      $.assert(not odd, \"dot\")\n"
             "    end\n"
             "  end\n"
             "  tick! += 1\n"
             "  y := tick as f32\n"
             "  if odd then\n"
             "    shape! = Shape.dot\n"
             "    maybe! = none\n"
             "  else\n"
             "    shape! = Shape.line($.vec2(y, 0.0), $.vec2(0.0, y))\n"
             "    maybe! = $.vec2(y, 0.0)\n"
             "  end\n"
             "end\n",
        /* ch2 4.6.3: a qualified variant inside a payload, beside one that binds. */
        STEP "type Shape = enum\n"
             "  dot\n"
             "  ring(i32)\n"
             "end\n"
             "type Hit = enum\n"
             "  miss\n"
             "  far\n"
             "  on(Shape)\n"
             "end\n"
             "fn score(h: Hit) -> i32\n"
             "  match h do\n"
             "    on(Shape.dot) then\n"
             "      return 1\n"
             "    end\n"
             "    _ then\n"
             "      return 2\n"
             "    end\n"
             "  end\n"
             "end\n" FRAME "  $.assert(score(Hit.on(Shape.dot)) == 1, \"dot\")\n"
             "  $.assert(score(Hit.on(Shape.ring(3))) == 2, \"ring\")\n"
             "  $.assert(score(Hit.miss) == 2, \"miss\")\n"
             "  tick! += 1\n"
             "end\n",
        /* ch2 16.2.1: enums, a distinct type over one, a facade's, and an error. */
        STEP "type Phase = enum\n"
             "  title\n"
             "  playing\n"
             "  over\n"
             "end\n"
             "type Mode = distinct Phase\n"
             "type Game = struct\n"
             "  phase: Phase = Phase.title\n"
             "end\n"
             "fn start(p: Phase) -> i32 rescue Phase\n"
             "  return p if p != Phase.playing\n"
             "  1\n"
             "end\n"
             "fn failed_over(p: Phase) -> bool\n"
             "  n := start(p) rescue e then\n"
             "    return e == Phase.over\n"
             "  end\n"
             "  n == 0\n"
             "end\n" FRAME "  g: !Game = {}\n"
             "  $.assert(g.phase == Phase.title, \"same\")\n"
             "  $.assert(not (g.phase == Phase.over), \"other\")\n"
             "  g!.phase = Phase.over\n"
             "  $.assert(g.phase != Phase.title, \"not same\")\n"
             "  $.assert(not (Phase.over != g.phase), \"not other\")\n"
             "  a := Phase.over as Mode\n"
             "  $.assert(a == g.phase as Mode, \"distinct\")\n"
             "  b := $.graphics.Blend.additive\n"
             "  $.assert(b == $.graphics.Blend.additive, \"facade\")\n"
             "  $.assert(b != $.graphics.Blend.alpha, \"facade other\")\n"
             "  $.assert(failed_over(Phase.over), \"error\")\n"
             "  $.assert(not failed_over(Phase.title), \"error other\")\n"
             "  $.assert(not failed_over(Phase.playing), \"success\")\n"
             "  tick! += 1\n"
             "end\n",
    };
    enum { TURNS = 200, SETTLED = 150 };
    for (size_t i = 0; i < sizeof programs / sizeof programs[0] * LUDO_STUB_TABLE_COUNT; i++) {
        const char *source = programs[i / LUDO_STUB_TABLE_COUNT];
        const test_file program[] = {{"main.ludo", source, 0}};
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_session *session = NULL;
        const ludo_checked_program *checked = NULL;
        ludo_interp *in = NULL;
        size_t settled = 0;
        ludo_stub_host(&state, &host, ludo_stub_tables[i % LUDO_STUB_TABLE_COUNT]);
        ludo_stub_constants(&constants);
        ludo_interp_status status = start(&session, program, 1, &host, &constants, &checked, &in);
        size_t turn = 0;
        while (in != NULL && status == LUDO_INTERP_OK && turn < TURNS) {
            status = ludo_interp_frame(in, ludo_stub_frame(&state));
            ludo_stub_next_frame(&state);
            settled = ++turn == SETTLED ? ludo_interp_memory(in) : settled;
        }
        bool held = status == LUDO_INTERP_OK && turn == TURNS && settled != 0 &&
                    ludo_interp_memory(in) == settled &&
                    persist_place(in, "tick")->as.bits == TURNS;
        LUDO_CHECK(held);
        if (!held) {
            (void)fprintf(stderr, "status %d after turn %zu of:\n%s\n", (int)status, turn, source);
        }
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
    }
}

/* A turn that stops early, by a fault or by a call that found no memory, leaves
   its persists where it stopped (ch5 6.2.3), readable after its memory is gone.
   Each turn pushes three points, (turn, 0) to (turn, 2). The program faults in
   the middle of its fourth, and nth is the push that fails, or 0. */
static void check_stopped_turns(void) {
    enum { PUSHES = 3, WHOLE = 3, LAST = WHOLE * PUSHES + 2 };
    static const test_file program[] = {
        {"main.ludo",
         STEP "fn put(xs: !List[$.vec2], p: $.vec2) -> i32 rescue OutOfMemory\n"
              "  xs!.push(p) rescue return\n"
              "  1\n"
              "end\n"
              "persist xs: !List[$.vec2] = List.from(heap, { $.vec2(0.0, 0.0) })\n"
              "persist seen: !?$.vec2 = none\n" FRAME "  tick! += 1\n"
              "  x := tick as f32\n"
              "  for i in 0..<tick do\n"
              "    seen! = $.vec2(x, i as f32)\n"
              "  end\n"
              "  _ = put(xs!, $.vec2(x, 0.0)) rescue return\n"
              "  _ = put(xs!, $.vec2(x, 1.0)) rescue return\n"
              "  $.assert(tick < 4, \"stop\")\n"
              "  _ = put(xs!, $.vec2(x, 2.0)) rescue return\n"
              "end\n",
         0}};
    for (size_t i = 0; i < (LAST + 1) * LUDO_STUB_TABLE_COUNT; i++) {
        size_t nth = i / LUDO_STUB_TABLE_COUNT;
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_session *session = NULL;
        const ludo_checked_program *checked = NULL;
        ludo_interp *in = NULL;
        ludo_stub_host(&state, &host, ludo_stub_tables[i % LUDO_STUB_TABLE_COUNT]);
        ludo_stub_constants(&constants);
        constants.failing_allocation = nth == 0 ? 0 : nth + 1; /* the first is the persist's */
        LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
        const ludo_value *xs = in != NULL ? persist_place(in, "xs") : NULL;
        const ludo_value *seen = in != NULL ? persist_place(in, "seen") : NULL;
        size_t calls = 0;
        size_t count = 1;
        double held[LAST + 1][2] = {{0.0, 0.0}};
        for (size_t turn = 1; in != NULL && turn <= WHOLE + 1; turn++) {
            bool failed = false;
            for (size_t k = 0; !failed && k < (turn <= WHOLE ? PUSHES : 2); k++) {
                failed = ++calls == nth;
                if (!failed) {
                    held[count][0] = (double)turn;
                    held[count++][1] = (double)k;
                }
            }
            bool faults = turn > WHOLE && !failed;
            LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(&state)) ==
                       (faults ? LUDO_INTERP_FAULT : LUDO_INTERP_OK));
            LUDO_CHECK(ludo_interp_fault(in) == (faults ? LUDO_FAULT_ASSERT : LUDO_FAULT_NONE));
            ludo_stub_next_frame(&state);
            LUDO_CHECK(xs->count == count);
            for (size_t k = 0; k < count && k < xs->count; k++) {
                LUDO_CHECK(is_vec2(&xs->items[k], held[k][0], held[k][1]));
            }
            LUDO_CHECK(seen->tag == 1 && seen->count == 1 &&
                       is_vec2(&seen->items[0], (double)turn, (double)(turn - 1)));
        }
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
    }
}

/* What a caller builds, and what a call it makes between two frames leaves in a
   persist, is not the turn's: it outlives every frame. */
static void check_calls_between_frames(void) {
    static const test_file program[] = {
        {"main.ludo",
         STEP "fn put(xs: !List[$.vec2], p: $.vec2) -> bool\n"
              "  xs!.push(p) rescue e then\n"
              "    return false\n"
              "  end\n"
              "  true\n"
              "end\n"
              "persist xs: !List[$.vec2] = List.from(heap, { $.vec2(0.0, 0.0) })\n"
              "persist unmarked: !List[$.vec2] = List.from(heap, { $.vec2(0.0, 0.0) })\n" FRAME
              "  tick! += 1\n"
              "  $.assert(unmarked.len == tick as usize, \"unmarked\")\n"
              "  _ = put(xs!, $.vec2(tick as f32, 1.0))\n"
              "end\n",
         0}};
    for (size_t t = 0; t < LUDO_STUB_TABLE_COUNT; t++) {
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_session *session = NULL;
        const ludo_checked_program *checked = NULL;
        ludo_interp *in = NULL;
        ludo_stub_host(&state, &host, ludo_stub_tables[t]);
        ludo_stub_constants(&constants);
        LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
        ludo_value built = in != NULL ? ludo_value_vec2(in, 7.0f, 8.0f) : (ludo_value){0};
        static const char *const names[] = {"xs", "unmarked"};
        for (size_t turn = 1; in != NULL && turn <= 20; turn++) {
            LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(&state)) == LUDO_INTERP_OK);
            ludo_stub_next_frame(&state);
            LUDO_CHECK(is_vec2(&built, turn > 10 ? 10.0 : 7.0, 8.0));
            built = turn == 10 ? ludo_value_vec2(in, 10.0f, 8.0f) : built;
            for (size_t i = 0; i < 2; i++) {
                ludo_value args[2] = {{0}, ludo_value_vec2(in, (float)turn, 2.0f)};
                ludo_value result = {0};
                LUDO_CHECK(ludo_interp_global(in, names[i], &args[0]) == LUDO_INTERP_OK);
                LUDO_CHECK(ludo_interp_call(in, "put", args, 2, &result) == LUDO_INTERP_OK);
                LUDO_CHECK(result.as.boolean);
            }
            const ludo_value *xs = persist_place(in, "xs");
            const ludo_value *unmarked = persist_place(in, "unmarked");
            LUDO_CHECK(xs->count == 1 + 2 * turn && unmarked->count == 1 + turn);
            for (size_t k = 1; k <= turn && xs->count == 1 + 2 * turn; k++) {
                LUDO_CHECK(is_vec2(&xs->items[2 * k - 1], (double)k, 1.0));
                LUDO_CHECK(is_vec2(&xs->items[2 * k], (double)k, 2.0));
                LUDO_CHECK(is_vec2(&unmarked->items[k], (double)k, 2.0));
            }
        }
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
    }
}

/* A caller moves an element between two persists, and the next frame marks only
   the one it left. */
static void check_moved_between_persists(void) {
    static const test_file program[] = {
        {"main.ludo",
         STEP "fn move(from: !List[$.vec2], to: !$.vec2)\n"
              "  to! = from!.swap_remove(0)\n"
              "end\n"
              "persist from: !List[$.vec2] = List.from(heap, { $.vec2(0.0, 0.0) })\n"
              "persist to: !$.vec2 = $.vec2(0.0, 0.0)\n" FRAME "  tick! += 1\n"
              "  from!.push($.vec2(tick as f32, 5.0)) rescue return\n"
              "end\n",
         0}};
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
    for (size_t turn = 1; in != NULL && turn <= 4; turn++) {
        ludo_value args[2] = {{0}};
        ludo_value result = {0};
        LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(&state)) == LUDO_INTERP_OK);
        ludo_stub_next_frame(&state);
        /* The first call takes top level's point; each later one, an earlier turn's. */
        LUDO_CHECK(is_vec2(persist_place(in, "to"), turn <= 2 ? 0.0 : (double)turn - 2.0,
                           turn <= 2 ? 0.0 : 5.0));
        LUDO_CHECK(ludo_interp_global(in, "from", &args[0]) == LUDO_INTERP_OK);
        LUDO_CHECK(ludo_interp_global(in, "to", &args[1]) == LUDO_INTERP_OK);
        LUDO_CHECK(ludo_interp_call(in, "move", args, 2, &result) == LUDO_INTERP_OK);
    }
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* A List handed on whole keeps the room it had and no more than it has, so a
   push into it stays inside its own memory. */
static void check_moved_list(void) {
    static const test_file program[] = {{"main.ludo",
                                         "fn t(xs: !List[i32]) -> i32\n"
                                         "  xs!.reserve(20) rescue e then\n"
                                         "    return 0\n"
                                         "  end\n"
                                         "  xs!.push(5) rescue e then\n"
                                         "    return 0\n"
                                         "  end\n"
                                         "  xs[0]\n"
                                         "end\n"
                                         "fn moved(xs: List[i32]) -> i32\n"
                                         "  ys: !List[i32] = xs\n"
                                         "  guard: [2]i32 = { 3, 4 }\n"
                                         "  n: i32 = 0\n"
                                         "  for i in n..<12 do\n"
                                         "    ys!.push(i + 10) rescue e then\n"
                                         "      return 0\n"
                                         "    end\n"
                                         "  end\n"
                                         "  guard[0] * 10 + guard[1]\n"
                                         "end\n",
                                         0}};
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
    if (in != NULL) {
        ludo_value one = {
            .kind = LUDO_VALUE_INT, .type = LUDO_TYPE_ID_OF(LUDO_TYPE_I32), .as.bits = 1};
        ludo_value list = {0};
        ludo_value result = {0};
        LUDO_CHECK(ludo_interp_make_list(in, &one, 1, &list) == LUDO_INTERP_OK);
        ludo_value place = ludo_value_ref(&list);
        LUDO_CHECK(ludo_interp_call(in, "t", &place, 1, &result) == LUDO_INTERP_OK);
        LUDO_CHECK(result.as.bits == 1u);
        LUDO_CHECK(ludo_interp_call(in, "moved", &list, 1, &result) == LUDO_INTERP_OK);
        LUDO_CHECK(result.as.bits == 34u);
    }
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* A program with no frame has none to run. */
static void check_no_frame(void) {
    static const test_file program[] = {{"main.ludo", "$.print(\"once\")\n", 0}};
    recorder out;
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    recording_host(&out, &state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_OK);
    LUDO_CHECK(in != NULL &&
               ludo_interp_frame(in, ludo_stub_frame(&state)) == LUDO_INTERP_UNCHECKED);
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* The entry file's own top level, statements, persists and extern items: every
   node of it ran, whichever table was behind it. */
static void check_top_level_reached(const ludo_checked_program *checked, const bool *executed,
                                    const ludo_coverage_exempt *exempt, ludo_node_id *stack) {
    const ludo_ast *ast = &checked->file->ast;
    size_t seen = 0;
    for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
         it = ast->nodes[it].next_sibling) {
        ludo_ast_kind kind = ast->nodes[it].kind;
        if (kind == LUDO_AST_PERSIST || kind == LUDO_AST_EXPR_STMT ||
            kind == LUDO_AST_EXTERN_ITEM) {
            seen++;
            LUDO_CHECK(checked->facts[it].state == LUDO_CHECK_CHECKED);
            LUDO_CHECK(ludo_coverage_unreached(ast, executed, exempt, it, stack, print_region,
                                               (void *)ast) == 0);
        } else if (kind != LUDO_AST_FRAME) {
            LUDO_CHECK(checked->facts[it].state != LUDO_CHECK_PENDING);
        }
    }
    LUDO_CHECK(seen == 15);
}

/* The frame body (#148): every node of it ran, once an allocation has failed at
   each call that allocates (run_failing). */
static void check_frame_reached(const ludo_checked_program *checked, const bool *executed,
                                const ludo_coverage_exempt *exempt, ludo_node_id *stack) {
    const ludo_ast *ast = &checked->file->ast;
    size_t frames = 0;
    for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
         it = ast->nodes[it].next_sibling) {
        if (ast->nodes[it].kind != LUDO_AST_FRAME) {
            continue;
        }
        frames++;
        LUDO_CHECK(checked->facts[it].state == LUDO_CHECK_CHECKED);
        LUDO_CHECK(ludo_coverage_unreached(ast, executed, exempt, it, stack, print_region,
                                           (void *)ast) == 0);
    }
    LUDO_CHECK(frames == 1);
}

/* The reference program, with no memory for its nth allocating call: each of
   the persists first, then the two pushes every turn makes, then the rock the
   30th turn adds, and what the 60th does. A failure in a persist is a fault that names it
   (ch5 4.6.1); in the frame it is a value, whose `rescue return` ends that turn alone. */
static void run_failing(const ludo_checked_program *checked, ludo_host_constants constants,
                        bool *executed) {
    enum {
        PERSISTS = 3,
        EACH_TURN = 2,
        FIRST_ROCK = PERSISTS + 30 * EACH_TURN,
        LATE = FIRST_ROCK + 1 + 30 * EACH_TURN
    };
    static const struct {
        size_t nth;
        const char *persist;
        size_t turn;  /* the turn it ends */
        size_t marks; /* and what that turn had pushed: every push but the failed */
        size_t trail;
    } cases[] = {
        {1, "trail", 0, 0, 0},         {2, "rocks", 0, 0, 0},
        {3, "marks", 0, 0, 0},         {PERSISTS + 1, NULL, 1, 0, 1},
        {PERSISTS + 2, NULL, 1, 1, 1}, {FIRST_ROCK + 1, NULL, 30, 2, 1},
        {LATE + 1, NULL, 60, 2, 1},    {LATE + 2, NULL, 60, 2, 1},
        {LATE + 3, NULL, 60, 2, 1},    {LATE + 4, NULL, 60, 2, 2},
        {LATE + 5, NULL, 60, 2, 3},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        ludo_stub_state state;
        ludo_host host;
        ludo_interp *in = NULL;
        ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
        constants.failing_allocation = cases[i].nth;
        ludo_interp_status status = ludo_interp_create(checked, &host, &constants, &in);
        if (in != NULL && cases[i].persist != NULL) {
            const char *name = cases[i].persist;
            LUDO_CHECK(status == LUDO_INTERP_FAULT);
            LUDO_CHECK(ludo_interp_fault(in) == LUDO_FAULT_ALLOCATION);
            LUDO_CHECK(ludo_interp_fault_node(in) ==
                       ludo_checked_lookup(checked, name, strlen(name)));
        } else if (in != NULL) {
            const ludo_value *marks = persist_place(in, "marks");
            const ludo_value *trail = persist_place(in, "trail");
            for (size_t turn = 1; turn <= cases[i].turn + 1; turn++) {
                LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(&state)) == LUDO_INTERP_OK);
                ludo_stub_next_frame(&state);
                bool failed = turn == cases[i].turn;
                LUDO_CHECK(marks->count == (failed ? cases[i].marks : 2));
                LUDO_CHECK(!failed || trail->count == cases[i].trail);
            }
        }
        LUDO_CHECK(in != NULL);
        if (in != NULL) {
            add_executed(checked, in, executed);
        }
        ludo_interp_destroy(in);
    }
}

static void check_bands(void) {
    static const char *const paths[] = {
        "reference.ludo", "hud.ludo", "libs/vec-utils/vec-utils.ludo", "libs/vec-utils/scale.ludo"};
    char *sources[4] = {0};
    test_file program[4] = {0};
    test_program files;
    ludo_session *session = NULL;
    const ludo_parsed_file *file = NULL;
    const ludo_checked_program *checked = NULL;
    bool union_bits[1u << 16] = {0};
    for (size_t i = 0; i < 4; i++) {
        char path[128];
        (void)snprintf(path, sizeof path, "docs/spec/reference/%s", paths[i]);
        program[i].path = paths[i];
        program[i].source = sources[i] = read_text(path, &program[i].length);
        LUDO_CHECK(sources[i] != NULL);
        if (sources[i] == NULL) {
            goto done;
        }
    }
    LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
    checked = test_program_check(session, program, 4, &files);
    LUDO_CHECK(checked != NULL);
    if (checked == NULL) {
        goto done;
    }
    file = checked->file;
    LUDO_CHECK(checked->diagnostic_count == 0);
    LUDO_CHECK(checked->ast.count <= sizeof union_bits / sizeof union_bits[0]);

    for (size_t i = 0; i < sizeof band1_declarations / sizeof band1_declarations[0]; i++) {
        const char *name = band1_declarations[i];
        ludo_node_id decl = ludo_checked_lookup(checked, name, strlen(name));
        LUDO_CHECK(decl != 0 && checked->facts[decl].state == LUDO_CHECK_CHECKED);
    }

    for (size_t i = 0; i < sizeof band2_declarations / sizeof band2_declarations[0]; i++) {
        const char *name = band2_declarations[i];
        ludo_node_id decl = ludo_checked_lookup(checked, name, strlen(name));
        LUDO_CHECK(decl != 0 && checked->facts[decl].state == LUDO_CHECK_CHECKED);
    }
    for (size_t i = 0; i < sizeof band3_declarations / sizeof band3_declarations[0]; i++) {
        const char *name = band3_declarations[i];
        ludo_node_id decl = ludo_checked_lookup(checked, name, strlen(name));
        LUDO_CHECK(decl != 0 && checked->facts[decl].state == LUDO_CHECK_CHECKED);
    }
    for (size_t i = 0; i < sizeof band4_declarations / sizeof band4_declarations[0]; i++) {
        const char *name = band4_declarations[i];
        ludo_node_id decl = ludo_checked_lookup(checked, name, strlen(name));
        LUDO_CHECK(decl != 0 && checked->facts[decl].state == LUDO_CHECK_CHECKED);
    }
    /* impl Rock: Ranked[Rock], discharged by rank. */
    ludo_node_id rank_decl = ludo_checked_lookup(checked, "rank", 4);
    LUDO_CHECK(checked->impl_count == 1);
    LUDO_CHECK(checked->impl_count == 1 && checked->impls[0].member_count == 1 &&
               checked->impls[0].discharge[0] == rank_decl &&
               checked->facts[checked->impls[0].node].state == LUDO_CHECK_CHECKED);

    /* ch2 5.1: one instance of first, keyed by (first, Rock). */
    ludo_node_id first_decl = ludo_checked_lookup(checked, "first", 5);
    ludo_node_id rock_decl = ludo_checked_lookup(checked, "Rock", 4);
    LUDO_CHECK(checked->instance_count == 1);
    LUDO_CHECK(checked->instance_count == 1 && checked->instances[0].decl == first_decl &&
               checked->instances[0].arg_count == 1 &&
               checked->instances[0].args[0] == checked->facts[rock_decl].type);

    /* #134: every table, and the union of their bits is the coverage. */
    for (size_t t = 0; t < LUDO_STUB_TABLE_COUNT; t++) {
        static const ludo_image_binding images[] = {{.name = "rock", .id = 7u}};
        static const ludo_storage_binding slots[] = {{.name = "save1", .id = 3u}};
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_interp *in = NULL;
        ludo_stub_host(&state, &host, ludo_stub_tables[t]);
        ludo_stub_constants(&constants);
        constants.images = images;
        constants.image_count = 1u;
        constants.storage_slots = slots;
        constants.storage_slot_count = 1u;
        LUDO_CHECK(ludo_interp_create(checked, &host, &constants, &in) == LUDO_INTERP_OK);
        if (in == NULL) {
            continue;
        }
        run_band1(in);
        run_band2(in, checked->facts[rock_decl].type);
        run_band3(in, file, sources[0]);
        run_band4(in);
        run_band5(in, &state);
        /* Two seconds, so that a turn follows each that does the once-a-second work. */
        for (size_t turn = 1; turn < 121; turn++) {
            LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(&state)) == LUDO_INTERP_OK);
            ludo_stub_next_frame(&state);
        }
        add_executed(checked, in, union_bits);
        ludo_interp_destroy(in);
        run_band6(checked, t, &constants);
        run_long(checked, t, &constants);
        if (t == 0) {
            run_failing(checked, constants, union_bits);
            run_round(checked, &constants, union_bits);
            run_session(checked, &constants, union_bits);
        }
    }

    ludo_coverage_exempt exempt;
    static ludo_node_id stack[1u << 16];
    LUDO_CHECK(load_exempt(&exempt));
    static const char *const *const bands[] = {band1_declarations, band2_declarations,
                                               band3_declarations, play_declarations};
    static const size_t band_sizes[] = {
        sizeof band1_declarations / sizeof band1_declarations[0],
        sizeof band2_declarations / sizeof band2_declarations[0],
        sizeof band3_declarations / sizeof band3_declarations[0],
        sizeof play_declarations / sizeof play_declarations[0],
    };
    for (size_t b = 0; b < sizeof bands / sizeof bands[0]; b++) {
        for (size_t i = 0; i < band_sizes[b]; i++) {
            const char *name = bands[b][i];
            ludo_node_id decl = ludo_checked_lookup(checked, name, strlen(name));
            LUDO_CHECK(decl != 0);
            if (decl == 0) {
                continue;
            }
            LUDO_CHECK(ludo_coverage_unreached(&file->ast, union_bits, &exempt, decl, stack,
                                               print_region, (void *)&file->ast) == 0);
        }
    }

    check_modules_reached(checked, union_bits, &exempt, stack);
    check_top_level_reached(checked, union_bits, &exempt, stack);
    check_frame_reached(checked, union_bits, &exempt, stack);

    /* ch5 8.4: a declared asset the host cannot resolve faults at top level. */
    {
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_interp *in = NULL;
        ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
        ludo_stub_constants(&constants);
        LUDO_CHECK(ludo_interp_create(checked, &host, &constants, &in) == LUDO_INTERP_FAULT);
        LUDO_CHECK(in != NULL && ludo_interp_fault(in) == LUDO_FAULT_MISSING_ASSET);
        LUDO_CHECK(in != NULL &&
                   ludo_interp_fault_node(in) == ludo_checked_lookup(checked, "save1", 5));
        ludo_interp_destroy(in);
    }

done:
    ludo_session_destroy(session);
    for (size_t i = 0; i < 4; i++) {
        free(sources[i]); /* ludo-allow-malloc */
    }
}

/* A report on one line: code|entity|message|kind|frame|operation|values|expression|text|
   path|type|calls|persists, a call as `source>callee`. */
static void expect_report(const ludo_diagnostic *of, const char *source, const char *want) {
    char line[1024];
    const ludo_fault_report *it = of->fault;
    const char *none = "";
    int used = snprintf(line, sizeof line, "%s|%s|%s|%s|%llu|%s|", of->code, of->entity,
                        of->message, it->kind, (unsigned long long)it->frame,
                        it->operation != NULL ? it->operation : none);
    for (size_t i = 0; i < it->value_count; i++) {
        used += snprintf(line + used, sizeof line - (size_t)used, "%s%s=%lld", i == 0 ? "" : " ",
                         it->values[i].name, (long long)it->values[i].bits);
    }
    used +=
        snprintf(line + used, sizeof line - (size_t)used, "|%s|%s|%s|%s|",
                 it->expression != NULL ? it->expression : none, it->text != NULL ? it->text : none,
                 it->path != NULL ? it->path : none, it->type != NULL ? it->type : none);
    for (size_t i = 0; i < it->call_count; i++) {
        used += snprintf(line + used, sizeof line - (size_t)used, "%s%.*s>%s", i == 0 ? "" : " ",
                         (int)it->calls[i].span.length, source + it->calls[i].span.offset,
                         it->calls[i].callee);
    }
    used += snprintf(line + used, sizeof line - (size_t)used, "|");
    for (size_t i = 0; i < it->persist_count; i++) {
        used += snprintf(line + used, sizeof line - (size_t)used, "%s%s:%s", i == 0 ? "" : " ",
                         it->persists[i].name, it->persists[i].type);
    }
    LUDO_CHECK(of->producer == LUDO_PRODUCER_FAULT && of->severity == LUDO_SEVERITY_ERROR);
    LUDO_CHECK(of->primary.file == 1 && of->primary.length != 0);
    if (strcmp(line, want) != 0) {
        (void)fprintf(stderr, "want %s\ngot  %s\n", want, line);
    }
    LUDO_CHECK(strcmp(line, want) == 0);
}

/* ch5 6.1.9: calls without an end are a fault of the call that cannot start, twice over because
   the first gives back all that it took. How deep that is, the host decides. */
static void check_calls_without_an_end(void) {
    static const struct {
        const char *source;
        const char *callee;    /* that cannot start; NULL where two of them take turns */
        const char *outermost; /* the call that began it */
    } cases[] = {
        {"fn up(n: i32) -> i32\n  up(n + 1) + 1\nend\n"
         "frame(screen: !Target, scratch: !Scratch)\n  _ = up(0)\nend\n",
         "up", "up(0)"},
        {"fn ping(n: i32) -> i32\n  pong(n)\nend\nfn pong(n: i32) -> i32\n  if n > 0 then\n"
         "    return ping(n)\n  end\n  0\nend\n"
         "frame(screen: !Target, scratch: !Scratch)\n  _ = ping(1)\nend\n",
         NULL, "ping(1)"},
        {"fn again(of: fn(i32) -> i32, n: i32) -> i32\n  of(n)\nend\n"
         "fn on(n: i32) -> i32\n  again(on, n)\nend\n"
         "frame(screen: !Target, scratch: !Scratch)\n  _ = on(1)\nend\n",
         NULL, "on(1)"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const test_file program[] = {{.path = "test.ludo", .source = cases[i].source}};
        ludo_session *session = NULL;
        ludo_interp *in = NULL;
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        test_program files;
        ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
        ludo_stub_constants(&constants);
        LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
        const ludo_checked_program *checked = test_program_check(session, program, 1, &files);
        const bool fine = checked != NULL && checked->diagnostic_count == 0 &&
                          ludo_interp_create(checked, &host, &constants, &in) == LUDO_INTERP_OK;
        LUDO_CHECK(fine);
        for (int turn = 1; fine && turn <= 2; turn++) {
            ludo_diagnostic report = {0};
            LUDO_CHECK(ludo_interp_frame(in, ludo_stub_frame(&state)) == LUDO_INTERP_FAULT);
            LUDO_CHECK(ludo_interp_fault_report(in, &report) && report.fault != NULL);
            const ludo_fault_report *it = report.fault;
            if (it == NULL) {
                continue;
            }
            LUDO_CHECK(strcmp(it->kind, "call-depth") == 0 && it->frame == (uint64_t)turn);
            LUDO_CHECK(cases[i].callee == NULL || strcmp(it->callee, cases[i].callee) == 0);
            /* A chain of two ends, and how many calls are between them. */
            LUDO_CHECK(it->call_count == 16 && it->calls[7].left_out > 50);
            LUDO_CHECK(it->calls[6].left_out == 0 && it->calls[8].left_out == 0);
            char message[160];
            (void)snprintf(message, sizeof message,
                           "no memory is left to call %s: %zu calls have not returned", it->callee,
                           it->calls[7].left_out + 16);
            LUDO_CHECK(strcmp(report.message, message) == 0);
            const ludo_span began = it->calls[15].span;
            LUDO_CHECK(strncmp(cases[i].source + began.offset, cases[i].outermost, began.length) ==
                       0);
            char json[4096];
            const size_t length = ludo_diagnostic_json(session, &report, json, sizeof json - 1);
            LUDO_CHECK(length < sizeof json);
            json[length < sizeof json ? length : 0] = '\0';
            (void)snprintf(message, sizeof message, ",\"left_out\":%zu}", it->calls[7].left_out);
            LUDO_CHECK(strstr(json, message) != NULL);
            (void)snprintf(message, sizeof message, "\"frame\":%d,\"callee\":\"%s\"", turn,
                           it->callee);
            LUDO_CHECK(strstr(json, message) != NULL);
        }
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
    }
}

/* ch5 6.5.1: what each of the other seven kinds carries, as the stream has it. The part before
   the entity is the envelope's, which test_parser reads. */
static void check_fault_reports(void) {
    static const struct {
        const char *source;
        size_t failing_allocation;
        const char *want; /* from the code on, the places left out */
    } cases[] = {
        /* The chain, innermost first, on a later frame than the first. */
        {"persist n: !u8 = 253\n"
         "persist names: !List[?i32] = List.from(heap, { none })\n"
         "fn bump(v: !u8)\n  v! += 1\nend\n"
         "fn twice(v: !u8)\n  bump(v!)\n  bump(v!)\nend\n"
         "frame(screen: !Target, scratch: !Scratch)\n  twice(n!)\nend\n",
         0,
         "bootstrap:fault-overflow|bump|integer overflow: 255 + 1|overflow|2|+|left=255 right=1|"
         "||||bump(v!)>bump twice(n!)>twice|n:u8 names:List[?i32]"},
        {"fn negate(v: i8) -> i8\n  -v\nend\n"
         "frame(screen: !Target, scratch: !Scratch)\n  _ = negate(-128)\nend\n",
         0,
         "bootstrap:fault-overflow|negate|integer overflow: -(-128)|overflow|1|-|operand=-128|"
         "||||negate(-128)>negate|"},
        {"fn over(a: i32, b: i32) -> i32\n  a / b\nend\n_ = over(-7, 0)\n", 0,
         "bootstrap:fault-divide-by-zero|over|integer divide by zero: -7 / 0|divide-by-zero|0|/|"
         "left=-7 right=0|||||over(-7, 0)>over|"},
        {"fn at(xs: []i32, i: usize) -> i32\n  xs[i]\nend\n"
         "three: [3]i32 = { 1, 2, 3 }\n_ = at(three, 3)\n",
         0,
         "bootstrap:fault-out-of-bounds|at|the index 3 is out of bounds: the length is 3|"
         "out-of-bounds|0||index=3 length=3|||||at(three, 3)>at|"},
        {"fn part(xs: []i32, a: usize, b: usize) -> usize\n  xs[a..<b].len\nend\n"
         "three: [3]i32 = { 1, 2, 3 }\n_ = part(three, 1, 5)\n",
         0,
         "bootstrap:fault-out-of-bounds|part|the slice 1..<5 is out of bounds: the length is 3|"
         "out-of-bounds|0||from=1 to=5 length=3|||||part(three, 1, 5)>part|"},
        {"persist xs: !List[i32] = List.from(heap, { 1 })\n"
         "frame(screen: !Target, scratch: !Scratch)\n  _ = xs!.swap_remove(1)\nend\n",
         0,
         "bootstrap:fault-out-of-bounds|frame|the index 1 is out of bounds: the length is 1|"
         "out-of-bounds|1||index=1 length=1||||||xs:List[i32]"},
        {"n: i32 = 4\n$.assert(n  <  3, \"\\\"n\\\" is small\")\n", 0,
         "bootstrap:fault-assert|test.ludo|assert failed: \"n\" is small|assert|0|||n  <  3|"
         "\"n\" is small||||"},
        {"$.panic(\"no way on\")\n", 0,
         "bootstrap:fault-panic|test.ludo|panic: no way on|panic|0||||no way on||||"},
        {"persist xs: !List[i32] = List.from(heap, { 1 })\n", 1,
         "bootstrap:fault-allocation|xs|no memory for this persist|allocation-failure|0|||||"
         "|List[i32]||xs:List[i32]"},
        {"extern image rock = \"rock.png\"\n", 0,
         "bootstrap:fault-asset|rock|cannot load art/rock.png: no such file|"
         "asset-resolution-failure|0|||||art/rock.png|||"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const test_file program[] = {{.path = "test.ludo", .source = cases[i].source}};
        ludo_session *session = NULL;
        const ludo_checked_program *checked = NULL;
        ludo_interp *in = NULL;
        ludo_stub_state state;
        ludo_host host;
        ludo_host_constants constants;
        ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
        ludo_stub_constants(&constants);
        constants.failing_allocation = cases[i].failing_allocation;
        /* The one image is the program's first node after its root, or is not there. */
        ludo_image_binding image = {
            .name = "rock", .path = "art/rock.png", .problem = "no such file"};
        constants.images = &image;
        constants.image_count = 1;
        LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
        test_program files;
        checked = test_program_check(session, program, 1, &files);
        LUDO_CHECK(checked != NULL && checked->diagnostic_count == 0);
        if (checked != NULL && checked->diagnostic_count == 0) {
            image.decl = ludo_checked_lookup(checked, "rock", 4);
            ludo_interp_status status = ludo_interp_create(checked, &host, &constants, &in);
            for (int turn = 0; status == LUDO_INTERP_OK && turn < 3; turn++) {
                status = ludo_interp_frame(in, ludo_stub_frame(&state));
            }
            ludo_diagnostic report = {0};
            LUDO_CHECK(status == LUDO_INTERP_FAULT);
            LUDO_CHECK(ludo_interp_fault_report(in, &report));
            if (report.fault != NULL) {
                expect_report(&report, cases[i].source, cases[i].want);
                /* The same through JSON, whose length is what it says. */
                char json[2048];
                size_t length = ludo_diagnostic_json(session, &report, json, sizeof json - 1);
                LUDO_CHECK(length < sizeof json);
                json[length < sizeof json ? length : 0] = '\0';
                LUDO_CHECK(strncmp(json, "{\"version\":1,\"producer\":\"fault\",", 32) == 0);
            }
        }
        ludo_interp_destroy(in);
        ludo_session_destroy(session);
    }
}

static void expect_fault_text(const char *source, const char *want) {
    const test_file program[] = {{.path = "test.ludo", .source = source}};
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    ludo_diagnostic report = {0};
    ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    LUDO_CHECK(start(&session, program, 1, &host, &constants, &checked, &in) == LUDO_INTERP_FAULT);
    LUDO_CHECK(in != NULL && ludo_interp_fault_report(in, &report));
    const char *text = report.fault != NULL ? report.fault->text : NULL;
    if (text == NULL || strcmp(text, want) != 0) {
        (void)fprintf(stderr, "want %s\ngot  %s\nof   %s\n", want, text != NULL ? text : "none",
                      source);
    }
    LUDO_CHECK(text != NULL && strcmp(text, want) == 0);
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
}

/* ch6 12.2.9: the text that the report of a message has. Each is worked out, or a literal. */
static void check_fault_texts(void) {
    char long_a[600];
    memset(long_a, 'a', sizeof long_a);
    static const struct {
        const char *message; /* bytes of which there are `count` before it, all `a` */
        size_t count;
        size_t kept; /* how many `a` the text begins with */
        const char *rest;
    } cases[] = {
        {"", 512, 512, ""},
        {"b", 511, 511, "b"},
        {"b", 512, 512, ""},
        {"\\u{e9}b", 510, 510, "\u00E9"},
        /* The cut falls inside a character, and what would fit after it goes too. */
        {"\\u{e9}b", 511, 511, ""},
        {"\\u{1f600}b", 509, 509, ""},
        {"\\u{0}b", 3, 3, ""},
    };
    for (size_t i = 0; i < 2 * (sizeof cases / sizeof cases[0]); i++) {
        const size_t at = i / 2;
        const bool literal = i % 2 == 0;
        char source[1024];
        char want[600];
        (void)snprintf(source, sizeof source,
                       literal ? "$.panic(\"%.*s%s\")\n"
                               : "fn stop()\n  room: ![700]u8 = { [_] = 0 }\n"
                                 "  $.panic(format(room!, \"{}{}\", \"%.*s\", \"%s\"))\n"
                                 "end\nstop()\n",
                       (int)cases[at].count, long_a, cases[at].message);
        (void)snprintf(want, sizeof want, "%.*s%s", (int)cases[at].kept, long_a, cases[at].rest);
        expect_fault_text(source, want);
    }
    expect_fault_text("bad: [6]u8 = { 97, 255, 226, 130, 98, 195 }\n$.assert(bad.len == 5, bad)\n",
                      "a\uFFFD\uFFFDb\uFFFD");
    expect_fault_text("n: i32 = 7\nroom: ![40]u8 = { [_] = 0 }\n"
                      "$.assert(n == 8, format(room!, \"expected {}, got {}\", 8 as i32, n))\n",
                      "expected 8, got 7");
}

/* ---- A project library (ADR-0066): libs/, called as a game calls it ---------- */

/* The report's message, and the line's own call where the assert is in a function. */
static void print_fault(const ludo_diagnostic *report, const char *entry) {
    const ludo_fault_report *fault = report->fault;
    const ludo_span *at =
        fault->call_count != 0 ? &fault->calls[fault->call_count - 1].span : &report->primary;
    (void)fprintf(stderr, "%s: %.*s\n", report->message, (int)at->length, entry + at->offset);
}

/* A library's files after the entry file, whose place is first and differs from run to run. */
typedef struct library {
    test_file program[TEST_PROGRAM_ROOM];
    char *sources[TEST_PROGRAM_ROOM];
    size_t count; /* the entry file too */
    bool draws;   /* its own test program has a `frame` */
} library;

/* All the files it has: without one, the `use` of it does not check. */
static library open_library(const char *const *paths, size_t count) {
    library it = {.program = {{.path = "main.ludo"}}, .count = count + 1};
    LUDO_CHECK(it.count <= TEST_PROGRAM_ROOM);
    for (size_t i = 1; i < it.count; i++) {
        it.program[i].path = paths[i - 1];
        it.sources[i] = read_text(paths[i - 1], &it.program[i].length);
        it.program[i].source = it.sources[i] != NULL ? it.sources[i] : "";
        LUDO_CHECK(it.sources[i] != NULL);
    }
    return it;
}

static void close_library(library *it) {
    for (size_t i = 1; i < it->count; i++) {
        free(it->sources[i]); /* ludo-allow-malloc */
    }
}

/* Runs an entry file beside a copy of the library, and one frame if it `draws`. It ends in
   an assert or a panic with the message `want`, or does not fault where that is NULL. */
static void run_with_library(library *with, const char *entry, size_t length, bool draws,
                             const char *want) {
    with->program[0].source = entry;
    with->program[0].length = length;
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
    ludo_session *session = NULL;
    const ludo_checked_program *checked = NULL;
    ludo_interp *in = NULL;
    ludo_diagnostic report = {0};
    ludo_stub_host(&state, &host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&constants);
    ludo_arena memory = {0}; /* the host's, for the parts of an image */
    state.memory = &memory;
    ludo_interp_status status =
        start(&session, with->program, with->count, &host, &constants, &checked, &in);
    if (status == LUDO_INTERP_OK && draws) {
        status = ludo_interp_frame(in, ludo_stub_frame(&state));
    }
    bool faulted = status == LUDO_INTERP_FAULT && ludo_interp_fault_report(in, &report);
    if (want == NULL) {
        LUDO_CHECK(status == LUDO_INTERP_OK);
        if (faulted) {
            print_fault(&report, entry);
        }
    } else {
        LUDO_CHECK(faulted && (ludo_interp_fault(in) == LUDO_FAULT_ASSERT ||
                               ludo_interp_fault(in) == LUDO_FAULT_PANIC));
        LUDO_CHECK(faulted && strcmp(report.fault->text, want) == 0);
    }
    for (ludo_node_id it = 1; checked != NULL && it < checked->ast.count; it++) {
        LUDO_CHECK(checked->facts[it].state != LUDO_CHECK_PENDING);
    }
    ludo_interp_destroy(in);
    ludo_session_destroy(session);
    ludo_arena_destroy(&memory);
}

/* The entry file does not check: one diagnostic, with this code. */
static void refuse_with_library(library *with, const char *entry, const char *code) {
    with->program[0].source = entry;
    with->program[0].length = 0;
    test_program files;
    ludo_session *session = NULL;
    const ludo_diagnostic *refused = NULL;
    size_t refusals = 0;
    const ludo_checked_program *checked = NULL;
    LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
    LUDO_CHECK(test_program_parse(session, with->program, with->count, &files));
    LUDO_CHECK(ludo_session_supply(session, &files.mapping, &refused, &refusals) ==
               LUDO_FRONTEND_OK);
    LUDO_CHECK(ludo_check_program(session, files.files[0], &checked) == LUDO_FRONTEND_OK);
    LUDO_CHECK(checked != NULL && checked->diagnostic_count == 1 &&
               strcmp(checked->diagnostics[0].code, code) == 0);
    ludo_session_destroy(session);
}

typedef struct library_mistake {
    const char *entry;
    const char *want;
} library_mistake;

/* The library's own test program, then each mistake it stops with a message. */
static void check_library(library *with, const char *entry_path, const library_mistake *mistakes,
                          size_t mistake_count) {
    size_t length = 0;
    char *entry = read_text(entry_path, &length);
    LUDO_CHECK(entry != NULL);
    if (entry != NULL) {
        run_with_library(with, entry, length, with->draws, NULL);
    }
    for (size_t i = 0; i < mistake_count; i++) {
        run_with_library(with, mistakes[i].entry, 0, false, mistakes[i].want);
    }
    free(entry); /* ludo-allow-malloc */
}

static void check_math_library(void) {
    static const library_mistake mistakes[] = {
        {"use \"math\"\n_ = math.clamp(5.0, 1.0, 0.0)\n", "math.clamp: low is above high"},
        {"use \"math\"\n_ = math.sqrt(-1.0)\n", "math.sqrt: the value is below zero"},
        {"use \"math\"\n_ = math.decay(1.0, 0.0, -5.0, 0.1)\n",
         "math.decay: the rate is below zero"},
        {"use \"math\"\n_ = math.decay(1.0, 0.0, 5.0, -0.1)\n",
         "math.decay: the time is below zero"},
    };
    static const char *const files[] = {"libs/math/math.ludo"};
    library with = open_library(files, 1);
    check_library(&with, "src/interp/tests/libraries/math.ludo", mistakes,
                  sizeof mistakes / sizeof mistakes[0]);
    refuse_with_library(&with, "use \"math\"\ndegrees: f32 = 90.0\n_ = math.sin(degrees)\n",
                        "bootstrap:check-mismatch");
    close_library(&with);
}

static void check_precise_library(void) {
    static const library_mistake mistakes[] = {
        {"use \"precise\"\n_ = precise.clamp(5.0, 1.0, 0.0)\n", "precise.clamp: low is above high"},
        {"use \"precise\"\n_ = precise.sqrt(-1.0)\n", "precise.sqrt: the value is below zero"},
    };
    static const char *const files[] = {"libs/precise/precise.ludo"};
    library with = open_library(files, 1);
    check_library(&with, "src/interp/tests/libraries/precise.ludo", mistakes,
                  sizeof mistakes / sizeof mistakes[0]);
    refuse_with_library(&with, "use \"precise\"\nx: f32 = 90.0\n_ = precise.sin(x)\n",
                        "bootstrap:check-mismatch");
    close_library(&with);
}

/* No call of it is a mistake: text that does not fit is cut. */
static void check_text_library(void) {
    static const char *const files[] = {"libs/text/text.ludo"};
    library with = open_library(files, 1);
    check_library(&with, "src/interp/tests/libraries/text.ludo", NULL, 0);
    close_library(&with);
}

#define WITH_DICE "use \"random\"\npersist dice: !random.Generator = random.seeded(7)\n"

static void check_random_library(void) {
    static const library_mistake mistakes[] = {
        {WITH_DICE "_ = dice!.roll(6, 1)\n", "random.roll: low is above high"},
        {WITH_DICE "_ = dice!.between(5.0, 2.0)\n", "random.between: low is above high"},
        {WITH_DICE "_ = dice!.between(-3.0e38, 3.0e38)\n",
         "random.between: low and high are too far apart"},
        {WITH_DICE "_ = dice!.chance(50.0)\n", "random.chance: the probability is not from 0 to 1"},
        {WITH_DICE "_ = dice!.chance(-0.1)\n", "random.chance: the probability is not from 0 to 1"},
        {WITH_DICE "items: [0]i32 = {}\n_ = dice!.pick(items)\n",
         "random.pick: there is nothing to pick from"},
        {WITH_DICE "weights: [2]f32 = { 3.0, -1.0 }\n_ = dice!.weighted(weights)\n",
         "random.weighted: a weight is below zero"},
        {WITH_DICE "weights: [2]f32 = { 0.0, 0.0 }\n_ = dice!.weighted(weights)\n",
         "random.weighted: no weight is above zero"},
        {WITH_DICE "weights: [2]f32 = { 3.0e38, 3.0e38 }\n_ = dice!.weighted(weights)\n",
         "random.weighted: the weights add up to too much"},
        {WITH_DICE "weights: [0]f32 = {}\n_ = dice!.weighted(weights)\n",
         "random.weighted: no weight is above zero"},
    };
    static const char *const files[] = {"libs/random/random.ludo"};
    library with = open_library(files, 1);
    check_library(&with, "src/interp/tests/libraries/random.ludo", mistakes,
                  sizeof mistakes / sizeof mistakes[0]);
    close_library(&with);
}

#define WITH_ENGINE "use \"nekomata\"\n"

/* A sheet of 18 by 19 has 8 cells of 8 by 4, and what is left over is none. */
#define WITH_SHEET                                                                                 \
    WITH_ENGINE "picture := $.graphics.slice_image($.graphics.debug_image, { "                     \
                "position = $.vec2(0.0, 0.0), size = $.vec2(18.0, 19.0) })\n"                      \
                "sheet: nekomata.Sheet = { image = picture, cell = $.vec2(8.0, 4.0) }\n"

static void check_nekomata_library(void) {
    static const library_mistake mistakes[] = {
        {WITH_ENGINE "_ = nekomata.start({ size = $.vec2(320.0, 200.0) })\n",
         "nekomata.start: the size is not 16 by 9"},
        {WITH_ENGINE "_ = nekomata.start({ size = $.vec2(0.0, 0.0) })\n",
         "nekomata.start: the size is not 16 by 9"},
        {WITH_ENGINE "_ = nekomata.zoom_of($.vec2(270.0, 480.0))\n",
         "nekomata.zoom_of: the size is not 16 by 9"},
        {WITH_ENGINE "s: !nekomata.Shake = {}\ns!.screen_shake(0.0, 4.0)\n",
         "nekomata.screen_shake: it lasts no time"},
        {WITH_ENGINE "s: !nekomata.Shake = {}\ns!.screen_shake(0.5, -4.0)\n",
         "nekomata.screen_shake: the pixels are below zero"},
        {WITH_ENGINE "n: !nekomata.Engine = nekomata.start({ size = $.vec2(320.0, 180.0) })\n"
                     "n!.flash(0.0, $.rgb8(255, 0, 77))\n",
         "nekomata.flash: it lasts no time"},
        {WITH_ENGINE "p: !nekomata.Players = {}\np!.hand_out(p.pads, false, { 1, 1 })\n",
         "nekomata.hand_out: the order does not name each player once"},
        {WITH_ENGINE "p: !nekomata.Players = {}\np!.hand_out(p.pads, false, { 1, 2 })\n",
         "nekomata.hand_out: the order does not name each player once"},
        {WITH_ENGINE "p: nekomata.Players = {}\n_ = p.playing(2, true)\n",
         "nekomata.playing: there is no such player"},
        {WITH_ENGINE "n: !nekomata.Engine = nekomata.start({ size = $.vec2(320.0, 180.0) })\n"
                     "_ = n!.let_through(2, true)\n",
         "nekomata.let_through: there is no such player"},
        {WITH_ENGINE "v: nekomata.Volumes = {}\n_ = v.loudness(11)\n",
         "nekomata.loudness: the volume is above full"},
        {WITH_ENGINE "_ = nekomata.key(\"A\").one_of(1)\n",
         "nekomata.one_of: there is no such key"},
        {WITH_ENGINE "_ = nekomata.sprite({ image = $.graphics.debug_image, "
                     "cell = $.vec2(8.0, 0.0) }, 1)\n",
         "nekomata.sprite: a cell has no size"},
        {WITH_ENGINE "bytes: ![26]u8 = { [_] = 0 }\nnekomata.put_entry(bytes!, 2, 7, 3)\n",
         "nekomata.put_entry: there is no entry 2, as the save has room for 2 from 0"},
        {WITH_SHEET "_ = nekomata.sprite(sheet, 9)\n",
         "nekomata.sprite: there is no sprite 9, only 1 to 8"},
        {WITH_SHEET "_ = nekomata.sprite(sheet, 0)\n",
         "nekomata.sprite: there is no sprite 0, only 1 to 8"},
        {WITH_ENGINE "_ = nekomata.colour({ name = \"sky\", colour = 0xff1d2b53 })\n",
         "nekomata.colour: \"sky\" has more than the six digits of a colour"},
        {WITH_ENGINE "slots: [1]nekomata.PaletteSlot = "
                     "{ { name = \"sky\", painted = 0xff1d2b53, colour = 0x1d2b53 } }\n"
                     "_ = nekomata.recoloured($.graphics.debug_image, slots)\n",
         "nekomata.recoloured: \"sky\" has more than the six digits of a colour"},
        {WITH_ENGINE "slots: [257]nekomata.PaletteSlot = "
                     "{ [_] = { name = \"sky\", colour = 0x1d2b53 } }\n"
                     "_ = nekomata.recoloured($.graphics.debug_image, slots)\n",
         "nekomata.recoloured: a palette has 256 slots at most"},
        {WITH_ENGINE "r: !nekomata.Recoloured = nekomata.recoloured($.graphics.debug_image, {})\n"
                     "slots: [1]nekomata.PaletteSlot = "
                     "{ { name = \"sky\", painted = 1, colour = 0xff1d2b53 } }\n"
                     "r!.follow($.graphics.debug_image, slots)\n",
         "nekomata.follow: \"sky\" has more than the six digits of a colour"},
    };
    static const char *const files[] = {
        "libs/nekomata/nekomata.ludo",  "libs/nekomata/picture.ludo", "libs/nekomata/players.ludo",
        "libs/nekomata/saves.ludo",     "libs/nekomata/sheets.ludo",  "libs/nekomata/letters.ludo",
        "libs/nekomata/palettes.ludo",  "libs/nekomata/prompts.ludo", "libs/nekomata/pause.ludo",
        "libs/nekomata/pause_look.ludo"};
    library with = open_library(files, sizeof files / sizeof files[0]);
    with.draws = true;
    check_library(&with, "src/interp/tests/libraries/nekomata.ludo", mistakes,
                  sizeof mistakes / sizeof mistakes[0]);
    close_library(&with);
}

static void check_slices(void) {
    ludo_slices slices = {0};
    ludo_arena arena = {0};
    const ludo_rect row = {.position = {0.0f, 32.0f}, .size = {640.0f, 16.0f}};
    const ludo_image_id first = ludo_slices_add(&slices, &arena, 7u, &row);
    LUDO_CHECK(ludo_slice_of(&slices, 7u) == NULL);
    ludo_image_id tiles[600] = {0};
    for (size_t round = 0; round < 2; round++) {
        for (size_t i = 0; i < 600; i++) {
            const ludo_rect tile = {.position = {(float)i, 8.0f}, .size = {16.0f, 8.0f}};
            const ludo_image_id made = ludo_slices_add(&slices, &arena, first, &tile);
            LUDO_CHECK(round == 0 || made == tiles[i]); /* asked for again, it is no other */
            tiles[i] = made;
            const ludo_slice *it = ludo_slice_of(&slices, made);
            LUDO_CHECK(it != NULL && it->image == 7u && it->x == (int32_t)i && it->y == 40 &&
                       it->width == 16 && it->height == 8);
        }
    }
    LUDO_CHECK(slices.count == 601);
    ludo_arena_destroy(&arena);

    /* What the fault says (ch6 4.9.8.1). */
    const ludo_rect outside = {.position = {60.0f, 0.0f}, .size = {8.0f, 8.0f}};
    const char *says = ludo_slice_problem(&arena, (ludo_vec2){64.0f, 32.0f}, &outside);
    LUDO_CHECK(says != NULL && strcmp(says, "the region at (60, 0), 8 by 8, is not all inside the "
                                            "image, which is 64 by 32") == 0);
    const ludo_rect between = {.position = {0.5f, 0.0f}, .size = {8.0f, 8.0f}};
    says = ludo_slice_problem(&arena, (ludo_vec2){64.0f, 32.0f}, &between);
    LUDO_CHECK(says != NULL && strcmp(says, "the region at (0.5, 0), 8 by 8, is not of whole "
                                            "pixels") == 0);
    ludo_arena_destroy(&arena);
}

LUDO_TEST_MAIN({
    ludo_host host;
    ludo_host zeroed = {0};
    ludo_stub_state state;

    LUDO_CHECK(strcmp(ludo_interp_version(), "") != 0);

    /* A complete vtable passes; a partial one is rejected at wiring, not
       mid-frame, and NULL never means no-op. */
    ludo_stub_host(&state, &host, &ludo_stub_answers_active);
    LUDO_CHECK(ludo_host_check(&host) == LUDO_HOST_OK);
    host.measure_text = NULL;
    LUDO_CHECK(ludo_host_check(&host) == LUDO_HOST_ERR_INCOMPLETE);
    ludo_stub_host(&state, &host, &ludo_stub_answers_active);
    host.print = NULL;
    LUDO_CHECK(ludo_host_check(&host) == LUDO_HOST_ERR_INCOMPLETE);
    LUDO_CHECK(ludo_host_check(&zeroed) == LUDO_HOST_ERR_INCOMPLETE);
    LUDO_CHECK(ludo_host_check(NULL) == LUDO_HOST_ERR_INCOMPLETE);

    /* A host mints handles, and LUDO_HANDLE_NONE is never one it mints. */
    ludo_stub_host(&state, &host, &ludo_stub_answers_active);
    LUDO_CHECK(host.play(host.context, NULL) != LUDO_HANDLE_NONE);

    check_constants();
    check_float_text();
    check_latch();
    check_render_scale_grid();
    check_stub_tables();
    check_stub_state();
    check_file_paths();
    check_stub_folder();
    check_slices();
    check_exempt_parse();
    check_regions();
    check_bands();
    check_qualified_names();
    check_behaviours();
    check_built_constants();
    check_typed_literals();
    check_top_level_run();
    check_top_level_fault();
    check_fault_reports();
    check_fault_texts();
    check_calls_without_an_end();
    check_module_assets();
    check_can_start();
    check_program_style();
    check_the_mappings_undo_each_other();
    check_frames();
    check_reclaimed();
    check_stopped_turns();
    check_calls_between_frames();
    check_moved_between_persists();
    check_moved_list();
    check_no_frame();
    check_math_library();
    check_precise_library();
    check_text_library();
    check_random_library();
    check_nekomata_library();
})
