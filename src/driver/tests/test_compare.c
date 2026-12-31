/* Programs played twice and compared (compare.h). A new one gets a check of its own here:
   open it, say how it is played, and LUDO_CHECK(plays_the_same(...)). */
#include "compare.h"
#include "test.h"

#include <string.h>

/* Room for the longest difference a test spells out. */
enum { WHY = 1024 };

/* What the comparison says of two programs, each on the interpreter. */
static void expect_difference(const char *first, const char *second, const play *how,
                              const char *expected) {
    subject a;
    subject b;
    char why[WHY] = "";
    LUDO_CHECK(subject_from_source(&a, "test.ludo", first));
    LUDO_CHECK(subject_from_source(&b, "test.ludo", second));
    if (a.checked != NULL && b.checked != NULL) {
        LUDO_CHECK(!compare_runs((side){&interpreter, &a}, (side){&interpreter, &b}, how, why,
                                 sizeof why));
        if (strcmp(why, expected) != 0) {
            (void)fprintf(stderr, "expected: %s\ngot:      %s\n", expected, why);
        }
        LUDO_CHECK(strcmp(why, expected) == 0);
    }
    subject_close(&a);
    subject_close(&b);
}

#define DRAWN_AT(x)                                                                                \
    "persist n: !i32 = 0\n"                                                                        \
    "frame(screen: !Target, scratch: !Scratch)\n"                                                  \
    "  n! += 1\n"                                                                                  \
    "  if n == 2 then\n"                                                                           \
    "    screen!.fill_rect({ position = $.vec2(" x ", 20.0), size = $.vec2(8.0, 8.0),\n"           \
    "                        paint = $.rgb8(1, 2, 3) })\n"                                         \
    "  end\n"                                                                                      \
    "end\n"

static void check_a_drawn_coordinate(void) {
    const play three = {.frames = 3};
    expect_difference(DRAWN_AT("40.0"), DRAWN_AT("41.0"), &three,
                      "frame 2, fill_rect: position.x=40 (0x42200000) in the first run, "
                      "position.x=41 (0x42240000) in the second");
    /* The next f32 up, and the two zeros, which are equal. */
    expect_difference(DRAWN_AT("0.1"), DRAWN_AT("0.10000001"), &three,
                      "frame 2, fill_rect: position.x=0.100000001 (0x3dcccccd) in the first run, "
                      "position.x=0.100000009 (0x3dccccce) in the second");
    expect_difference(DRAWN_AT("0.0"), DRAWN_AT("-0.0"), &three,
                      "frame 2, fill_rect: position.x=0 (0x00000000) in the first run, "
                      "position.x=-0 (0x80000000) in the second");
}

#define SAYS(line)                                                                                 \
    "$.print(\"up\")\nframe(screen: !Target, scratch: !Scratch)\n  $.print(\"" line "\")\nend\n"

static void check_a_printed_line(void) {
    const play one = {.frames = 1};
    expect_difference(SAYS("score 10"), SAYS("score 11"), &one,
                      "frame 1, print: line='score 10' in the first run, line='score 11' in the "
                      "second");
    /* A call that only one of them makes. */
    expect_difference("$.print(\"a\")\n", "$.print(\"a\")\n$.print(\"b\")\n", &(play){0},
                      "nothing more in the first run, before the first frame, print line='b' in "
                      "the second");
    expect_difference(SAYS("up"), DRAWN_AT("1.0"), &one,
                      "before the first frame, print line='up' in the first run, nothing more in "
                      "the second");
}

#define DIVIDES(n)                                                                                 \
    "fn over(a: i32, b: i32) -> i32\n  a / b\nend\n"                                               \
    "frame(screen: !Target, scratch: !Scratch)\n  _ = over(" n ", 0)\nend\n"

static void check_a_fault_value(void) {
    const play fails = {.frames = 5, .fault = "divide-by-zero"};
    /* The message has the value too, and comes first in the report. */
    expect_difference(DIVIDES("7"), DIVIDES("8"), &fails,
                      "frame 1, fault: \"message\":\"integer divide by zero: 7 / 0\" in the first "
                      "run, \"message\":\"integer divide by zero: 8 / 0\" in the second");
}

/* Two runs that agree have still shown nothing if they did not get where they were to. */
static void check_the_end(void) {
    const char *const plays = SAYS("on");
    const char *const fails = DIVIDES("7");
    expect_difference(plays, plays, &(play){.frames = 2, .fault = "overflow"},
                      "the first run ended in frame 2 with no fault, and not with overflow");
    expect_difference(fails, fails, &(play){.frames = 2},
                      "the first run ended in frame 1 with divide-by-zero, and not with no fault");
    expect_difference("$.print(\"a\")\n", "$.print(\"a\")\n", &(play){.frames = 1},
                      "the first run ended in frame 1 with something not built yet, and not with "
                      "no fault");
}

static void check_the_reference_program(void) {
    subject reference;
    LUDO_CHECK(subject_open(&reference, "docs/spec/reference/reference.ludo"));
    for (size_t t = 0; reference.checked != NULL && t < LUDO_STUB_TABLE_COUNT; t++) {
        /* Two seconds and one, as `ludo coverage` has. */
        const play how = {.frames = 121, .answers = ludo_stub_tables[t]};
        LUDO_CHECK(plays_the_same(&reference, &interpreter, &interpreter, &how));
    }
    subject_close(&reference);
}

/* turn.ludo prints the edges of button one, and button two is a fault. */
static void check_scripted_input(void) {
    static const held presses[] = {{.frames = 2},
                                   {.frames = 3, .buttons = 1u << LUDO_BUTTON_ONE},
                                   {.frames = 1},
                                   {.frames = 1, .buttons = 1u << LUDO_BUTTON_TWO}};
    const play how = {
        .frames = 100, .script = presses, .script_count = 4, .fault = "out-of-bounds"};
    const play cut_off = {.frames = 5, .script = presses, .script_count = 4};
    subject turn;
    subject silent;
    char why[WHY] = "";
    LUDO_CHECK(subject_open(&turn, "src/driver/tests/turn.ludo"));
    LUDO_CHECK(subject_from_source(&silent, "silent.ludo",
                                   "frame(screen: !Target, scratch: !Scratch)\nend\n"));
    if (turn.checked != NULL && silent.checked != NULL) {
        LUDO_CHECK(plays_the_same(&turn, &interpreter, &interpreter, &how));
        LUDO_CHECK(plays_the_same(&turn, &interpreter, &interpreter, &cut_off));
        LUDO_CHECK(!compare_runs((side){&interpreter, &turn}, (side){&interpreter, &silent},
                                 &cut_off, why, sizeof why));
        LUDO_CHECK(strcmp(why, "frame 3, print line='pressed' in the first run, nothing more in "
                               "the second") == 0);
    }
    subject_close(&turn);
    subject_close(&silent);
}

/* ---- Every value of every call ---------------------------------------------------------- */

/* An engine that asks the host for everything once, and changes the one value it is told
   to: a value the comparison did not look at would hide a wrong instruction for good. */
static struct {
    ludo_host host;
    size_t changed; /* from 1; 0 changes none */
    size_t values;  /* so far */
} asks;

static bool turn_of(void) { return ++asks.values == asks.changed; }
static float real(float value) { return turn_of() ? value + 1.0f : value; }
static uint32_t whole(uint32_t value) { return turn_of() ? value + 1u : value; }
static bool flag(bool value) { return turn_of() ? !value : value; }

static ludo_vec2 vec2(float x, float y) {
    const float first = real(x); /* one after the other */
    return (ludo_vec2){first, real(y)};
}

static ludo_blend blend(void) { return turn_of() ? LUDO_BLEND_ADDITIVE : LUDO_BLEND_ALPHA; }

static ludo_paint plain(void) {
    ludo_paint paint = {.kind = LUDO_PAINT_COLOR};
    paint.color.r = (uint8_t)whole(1);
    paint.color.g = (uint8_t)whole(2);
    paint.color.b = (uint8_t)whole(3);
    paint.color.a = (uint8_t)whole(4);
    return paint;
}

static ludo_paint textured(void) {
    ludo_paint paint = {.kind = LUDO_PAINT_TEXTURE};
    paint.texture.image = whole(1);
    paint.texture.mapping = turn_of() ? LUDO_MAPPING_TILE : LUDO_MAPPING_STRETCH;
    paint.texture.offset = vec2(1.0f, 2.0f);
    return paint;
}

static ludo_text_desc words(void) {
    ludo_text_desc desc = {.text = (const uint8_t *)(turn_of() ? "ab\xff" : "ab\xfe"),
                           .text_len = 3};
    desc.font = whole(1);
    desc.font_size = real(16.0f);
    desc.position = vec2(1.0f, 2.0f);
    desc.anchor = vec2(0.5f, 1.0f);
    desc.paint = plain();
    desc.blend = blend();
    return desc;
}

static void ask_for_shapes(void) {
    const ludo_host *host = &asks.host;
    ludo_camera camera = {.position = vec2(1.0f, 2.0f)};
    camera.zoom = real(3.0f);
    camera.angle = real(0.5f);
    host->set_camera(host->context, whole(3), &camera);
    ludo_rect_desc rect = {.position = vec2(1.0f, 2.0f)};
    rect.size = vec2(3.0f, 4.0f);
    rect.paint = textured();
    rect.blend = blend();
    host->fill_rect(host->context, whole(3), &rect);
    ludo_ellipse_desc ellipse = {.position = vec2(1.0f, 2.0f)};
    ellipse.size = vec2(3.0f, 4.0f);
    ellipse.paint = plain();
    ellipse.blend = blend();
    host->fill_ellipse(host->context, whole(3), &ellipse);
    ludo_rect_stroke_desc stroke = {.position = vec2(1.0f, 2.0f)};
    stroke.size = vec2(3.0f, 4.0f);
    stroke.thickness = real(2.0f);
    stroke.paint = plain();
    stroke.blend = blend();
    host->stroke_rect(host->context, whole(3), &stroke);
    ludo_line_desc line = {.point_a = vec2(1.0f, 2.0f)};
    line.point_b = vec2(3.0f, 4.0f);
    line.thickness = real(2.0f);
    line.paint = plain();
    line.blend = blend();
    host->stroke_line(host->context, whole(3), &line);
}

static void ask_for_more_shapes(void) {
    const ludo_host *host = &asks.host;
    ludo_ellipse_stroke_desc ring = {.position = vec2(1.0f, 2.0f)};
    ring.size = vec2(3.0f, 4.0f);
    ring.thickness = real(2.0f);
    ring.paint = plain();
    ring.blend = blend();
    host->stroke_ellipse(host->context, whole(3), &ring);
    ludo_triangle_desc triangle = {.point_a = vec2(1.0f, 2.0f)};
    triangle.point_b = vec2(3.0f, 4.0f);
    triangle.point_c = vec2(5.0f, 6.0f);
    triangle.paint = plain();
    triangle.blend = blend();
    host->fill_triangle(host->context, whole(3), &triangle);
    ludo_triangle_stroke_desc frame = {.point_a = vec2(1.0f, 2.0f)};
    frame.point_b = vec2(3.0f, 4.0f);
    frame.point_c = vec2(5.0f, 6.0f);
    frame.thickness = real(2.0f);
    frame.paint = plain();
    frame.blend = blend();
    host->stroke_triangle(host->context, whole(3), &frame);
}

static ludo_sprite_desc some_sprite(void) {
    ludo_sprite_desc sprite = {.image = whole(1)};
    sprite.position = vec2(1.0f, 2.0f);
    sprite.size = vec2(3.0f, 4.0f);
    sprite.anchor = vec2(0.5f, 0.25f);
    sprite.rotation_anchor = vec2(0.75f, 0.125f);
    sprite.angle = real(1.5f);
    sprite.flip_horizontal = flag(true);
    sprite.flip_vertical = flag(false);
    sprite.paint = plain();
    sprite.blend = blend();
    return sprite;
}

static void ask_for_text_and_sprites(void) {
    const ludo_host *host = &asks.host;
    const ludo_text_desc drawn = words();
    host->fill_text(host->context, whole(3), &drawn);
    const ludo_text_desc measured = words();
    (void)host->measure_text(host->context, &measured);
    (void)host->image_size(host->context, whole(1));
    static uint32_t pixels[64 * 64];
    (void)host->read_pixels(host->context, whole(1), pixels);
    (void)host->image_version(host->context, whole(1));
    ludo_rect region = {.position = vec2(1.0f, 2.0f)};
    region.size = vec2(3.0f, 4.0f);
    (void)host->slice_image(host->context, whole(1), &region);
    const int32_t width = (int32_t)whole(5);
    (void)host->create_pixel_image(host->context, width, (int32_t)whole(6));
    (void)host->get_pixels(host->context, whole(1));
    (void)host->resize_image(host->context, whole(1), (int32_t)whole(5), (int32_t)whole(6));
    const uint8_t *picture = (const uint8_t *)(turn_of() ? "a" : "b");
    (void)host->decode_image(host->context, whole(1), picture, 1);
    (void)host->create_target_image(host->context, (int32_t)whole(5), (int32_t)whole(6));
    (void)host->draw_into(host->context, whole(1));
    const ludo_sprite_desc sprite = some_sprite();
    host->fill_sprite(host->context, whole(3), &sprite);
    ludo_sprite_stroke_desc outlined = {.sprite = some_sprite()};
    outlined.thickness = real(2.0f);
    host->stroke_sprite(host->context, whole(3), &outlined);
}

static void ask_for_the_rest(void) {
    const ludo_host *host = &asks.host;
    ludo_voice_desc voice = {.waveform = turn_of() ? LUDO_WAVEFORM_SAW : LUDO_WAVEFORM_SINE};
    voice.frequency = real(440.0f);
    voice.amplitude = real(0.5f);
    voice.pan = real(0.0f);
    voice.amplitude_envelope.attack = real(0.1f);
    voice.amplitude_envelope.decay = real(0.2f);
    voice.amplitude_envelope.sustain = real(0.3f);
    voice.amplitude_envelope.release = real(0.4f);
    voice.pitch_envelope.start_offset = real(5.0f);
    voice.pitch_envelope.time = real(0.6f);
    voice.looping = flag(true);
    voice.has_filter = flag(true);
    voice.filter = turn_of() ? LUDO_FILTER_HIGHPASS : LUDO_FILTER_LOWPASS;
    voice.cutoff = real(700.0f);
    voice.resonance = real(0.8f);
    voice.delay = real(0.7f);
    voice.has_hold = flag(true);
    voice.hold = real(0.9f);
    (void)host->play(host->context, &voice);
    host->stop(host->context, whole(1));
    ludo_voice_patch patch = {.has_frequency = flag(true)};
    patch.frequency = real(220.0f);
    patch.has_amplitude = flag(true);
    patch.amplitude = real(0.5f);
    patch.has_pan = flag(true);
    patch.pan = real(0.5f);
    patch.has_filter = flag(true);
    patch.filter = turn_of() ? LUDO_FILTER_BANDPASS : LUDO_FILTER_LOWPASS;
    patch.has_cutoff = flag(true);
    patch.cutoff = real(800.0f);
    patch.has_resonance = flag(true);
    patch.resonance = real(0.9f);
    host->set_voice(host->context, whole(1), &patch);
    if (flag(true)) {
        host->stop_all(host->context);
    }
    (void)host->voice_is_live(host->context, whole(1));
    if (flag(true)) {
        (void)host->audio_cursor(host->context);
    }
    host->set_render_scale(host->context, real(0.5f));
    host->set_cursor_visible(host->context, flag(true));
    if (flag(true)) {
        host->request_pointer_lock(host->context);
    }
    if (flag(true)) {
        host->release_pointer_lock(host->context);
    }
    host->set_keyboard_player(host->context, turn_of() ? 1 : LUDO_NO_PLAYER);
    const uint8_t *stored = (const uint8_t *)(turn_of() ? "\0a" : "\0b");
    (void)host->storage_write(host->context, whole(1), stored, whole(2) == 2 ? 2 : 1);
    size_t length = 0;
    (void)host->storage_read(host->context, whole(1), &stored, &length);
    host->print(host->context, (const uint8_t *)(turn_of() ? "a\nb" : "a\tb"), 3);
}

static ludo_interp_status asks_open(const ludo_checked_program *program, void **out) {
    (void)program;
    *out = &asks;
    return LUDO_INTERP_OK;
}

static ludo_interp_status asks_start(void *run, const ludo_host *host,
                                     const ludo_host_constants *constants) {
    (void)run;
    (void)constants;
    asks.host = *host;
    asks.values = 0;
    ask_for_shapes();
    ask_for_more_shapes();
    ask_for_text_and_sprites();
    ask_for_the_rest();
    return LUDO_INTERP_OK;
}

static ludo_interp_status asks_unchanged(void *run, const ludo_host *host,
                                         const ludo_host_constants *constants) {
    const size_t changed = asks.changed;
    asks.changed = 0;
    const ludo_interp_status status = asks_start(run, host, constants);
    asks.changed = changed;
    return status;
}

static ludo_interp_status asks_frame(void *run, const ludo_frame_input *input) {
    (void)run;
    (void)input;
    return LUDO_INTERP_OK;
}

static bool asks_report(void *run, ludo_diagnostic *out) {
    (void)run;
    (void)out;
    return false;
}

static void asks_stop(void *run) { LUDO_CHECK(run == &asks); }

static void check_every_value(void) {
    const engine changed = {.name = "changed",
                            .open = asks_open,
                            .start = asks_start,
                            .frame = asks_frame,
                            .report = asks_report,
                            .stop = asks_stop};
    engine unchanged = changed;
    unchanged.name = "unchanged";
    unchanged.start = asks_unchanged;
    subject any;
    char why[WHY];
    LUDO_CHECK(subject_from_source(&any, "any.ludo", "$.print(\"\")\n"));
    asks.changed = 0;
    LUDO_CHECK(plays_the_same(&any, &unchanged, &changed, &(play){0}));
    const size_t values = asks.values;
    LUDO_CHECK(values > 100);
    for (asks.changed = 1; asks.changed <= values; asks.changed++) {
        const bool equal = compare_runs((side){&unchanged, &any}, (side){&changed, &any},
                                        &(play){0}, why, sizeof why);
        LUDO_CHECK(!equal);
        if (equal) {
            (void)fprintf(stderr, "value %zu is not compared\n", asks.changed);
        }
    }
    subject_close(&any);
}

/* The host's made-up failure (ch3 11.6): each call that allocates is one, in the order they run,
   and only the one that is named finds no memory. */
static void check_a_failing_allocation(void) {
    static const char source[] = "persist xs: !List[i32] = List.from(heap, { 1 })\n"
                                 "frame(screen: !Target, scratch: !Scratch)\n"
                                 "  xs!.push(2) rescue err then\n"
                                 "    $.print(\"no memory\")\n"
                                 "    return\n"
                                 "  end\n"
                                 "  $.print(\"pushed\")\n"
                                 "end\n";
    subject lists;
    char why[WHY] = "";
    LUDO_CHECK(subject_from_source(&lists, "lists.ludo", source));
    for (size_t nth = 0; lists.checked != NULL && nth <= 3; nth++) {
        const play how = {.frames = 2,
                          .failing_allocation = nth,
                          .fault = nth == 1 ? "allocation-failure" : NULL};
        LUDO_CHECK(plays_the_same(&lists, &interpreter, &interpreter, &how));
        const play otherwise = {.frames = 2,
                                .failing_allocation = nth,
                                .fault = nth == 1 ? NULL : "allocation-failure"};
        LUDO_CHECK(!compare_runs((side){&interpreter, &lists}, (side){&interpreter, &lists},
                                 &otherwise, why, sizeof why));
    }
    subject_close(&lists);
    /* What the frame that found none printed is what tells it from one that found some. */
    expect_difference(source,
                      "frame(screen: !Target, scratch: !Scratch)\n  $.print(\"pushed\")\nend\n",
                      &(play){.frames = 1, .failing_allocation = 2},
                      "frame 1, print: line='no memory' in the first run, line='pushed' in the "
                      "second");
}

/* A script that is meant to get somewhere, and did not: two runs that agree are not enough. */
static void check_what_a_run_shows(void) {
    static const char *const shows[] = {"line='up'", "line='down'"};
    subject up;
    char why[WHY] = "";
    LUDO_CHECK(subject_from_source(&up, "up.ludo", "$.print(\"up\")\n"));
    const side it = {&interpreter, &up};
    LUDO_CHECK(compare_runs(it, it, &(play){.shows = shows, .show_count = 1}, why, sizeof why));
    LUDO_CHECK(!compare_runs(it, it, &(play){.shows = shows, .show_count = 2}, why, sizeof why));
    LUDO_CHECK(strcmp(why, "neither run shows line='down'") == 0);
    subject_close(&up);
}

/* What a game in pixels of its own draws, where the camera puts it on the canvas: as if it had
   multiplied. The next frame begins with no camera. */
static void check_where_a_camera_puts_things(void) {
    static const char source[] =
        "persist n: !i32 = 0\n"
        "frame(screen: !Target, scratch: !Scratch)\n"
        "  n! += 1\n"
        "  if n == 1 then\n"
        "    screen!.set_camera({ position = $.vec2(228.0, 135.0), zoom = 1280.0 / 480.0 })\n"
        "  end\n"
        "  screen!.stroke_line({ point_a = $.vec2(72.0, 24.0), point_b = $.vec2(73.0, 27.0),\n"
        "                        thickness = 3.0, paint = $.rgb8(1, 2, 3) })\n"
        "  screen!.fill_text({ text = \"up\", font = $.graphics.default_font, font_size = 6.0,\n"
        "                      position = $.vec2(78.0, 3.0), anchor = $.vec2(0.5, 1.0),\n"
        "                      paint = $.rgb8(1, 2, 3) })\n"
        "end\n";
    static const char *const on_canvas[] = {"frame 1, stroke_line\ttarget=3\tpoint_a.x=224 ",
                                            "point_a.y=64 (0x42800000)\tpoint_b.x=226.666",
                                            "\tthickness=8 ",
                                            "font_size=16 ",
                                            "position.x=240 ",
                                            "position.y=8 (0x41000000)\tanchor.x=0.5 ",
                                            "frame 2, stroke_line\ttarget=3\tpoint_a.x=72 "};
    static const char *const as_passed[] = {"frame 1, stroke_line\ttarget=3\tpoint_a.x=72 "};
    subject pixels;
    char why[WHY] = "";
    LUDO_CHECK(subject_from_source(&pixels, "pixels.ludo", source));
    if (pixels.checked != NULL) {
        LUDO_CHECK(plays_the_same(&pixels, &interpreter, &interpreter,
                                  &(play){.frames = 2,
                                          .on_canvas = true,
                                          .shows = on_canvas,
                                          .show_count = sizeof on_canvas / sizeof on_canvas[0]}));
        LUDO_CHECK(plays_the_same(&pixels, &interpreter, &interpreter,
                                  &(play){.frames = 2, .shows = as_passed, .show_count = 1}));
    }
    subject_close(&pixels);
    LUDO_CHECK(subject_from_source(&pixels, "turned.ludo",
                                   "frame(screen: !Target, scratch: !Scratch)\n"
                                   "  screen!.set_camera({ angle = 1.0 as $.Radians })\nend\n"));
    const side turned = {&interpreter, &pixels};
    LUDO_CHECK(
        !compare_runs(turned, turned, &(play){.frames = 1, .on_canvas = true}, why, sizeof why));
    LUDO_CHECK(strcmp(why, "on_canvas does not know a turned camera") == 0);
    subject_close(&pixels);
}

LUDO_TEST_MAIN({
    check_what_a_run_shows();
    check_where_a_camera_puts_things();
    check_a_drawn_coordinate();
    check_a_printed_line();
    check_a_fault_value();
    check_the_end();
    check_the_reference_program();
    check_scripted_input();
    check_every_value();
    check_a_failing_allocation();
})
