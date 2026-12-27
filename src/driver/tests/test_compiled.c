/* Programs played interpreted and compiled, which must do the same, and what the compiler
   refuses. compiled.h says how to add one. */
#include "compare.h"
#include "compiled.h"
#include "compiler/support.h"
#include "ludo_compiler.h"
#include "test.h"

#include <string.h>

static void check_programs(const compiled_programs *programs) {
    for (size_t i = 0; i < programs->count; i++) {
        const compiled_program *it = &programs->items[i];
        subject program;
        LUDO_CHECK(subject_from_source(&program, it->name, it->source));
        LUDO_CHECK(program.checked != NULL);
        for (size_t nth = 0; program.checked != NULL && nth <= it->allocations; nth++) {
            const bool stops = nth != 0 && nth <= it->persist_allocations;
            const play how = {.frames = it->frames,
                              .failing_allocation = nth,
                              .fault = stops ? "allocation-failure" : it->fault};
            LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
        }
        subject_close(&program);
    }
}

static void check_the_rectangle(void) {
    subject rectangle;
    LUDO_CHECK(subject_open(&rectangle, "examples/rectangle/rectangle.ludo"));
    for (size_t t = 0; rectangle.checked != NULL && t < LUDO_STUB_TABLE_COUNT; t++) {
        const play how = {.frames = 1000, .answers = ludo_stub_tables[t]};
        LUDO_CHECK(plays_the_same(&rectangle, &interpreter, &compiled, &how));
    }
    subject_close(&rectangle);
}

/* ---- What is not built yet -------------------------------------------------------------- */

typedef struct refusal {
    const char *source;
    const char *message; /* after "compiled code cannot do this yet: " */
    const char *at;      /* what the place says in the source */
    const char *entity;
} refusal;

static const refusal refusals[] = {
    {FRAME("  x: ?$.audio.VoicePatch = none\n  _ = x\n"), "a value of type `VoicePatch`",
     "x: ?$.audio.VoicePatch", "frame"},
    {"type Box = struct\n  held: ?$.audio.VoicePatch = none\nend\npersist box: !Box = {}\n" FRAME(
         ""),
     "a value of type `VoicePatch`", "persist box", "box"},
    /* Its instances have no end, though the program's run does. */
    {"fn deeper[T](x: T, n: i32) -> i32\n  return n if n > 9\n  y: ?T = x\n"
     "  deeper(y, n + 1)\nend\n" FRAME("  n: i32 = 0\n  _ = deeper(n, n)\n"),
     "a generic function with this many sets of types", "deeper(y", "deeper"},
    {"fn f(xs: []?$.audio.VoicePatch) -> usize\n  xs.len\nend\n" FRAME("  _ = f({ none })\n"),
     "a value of type `VoicePatch`", "{ none", "frame"},
    {"fn far(xs: [268435457]f32) -> f32\n  xs[0]\nend\n" FRAME("  _ = far({ [_] = 0.0 })\n"),
     "a value as large as a `[268435457]f32`", "{ [_]", "frame"},
    {"a: [200000000]f32 = { [_] = 0.0 }\nb: [200000000]f32 = { [_] = 0.0 }\n" FRAME(""),
     "this much memory for constants and top-level bindings", "b:", "refused.ludo"},
    {FRAME("  screen!.fill_text({ text = \"a\", font = $.graphics.default_font,\n"
           "    font_size = 9.0, position = $.vec2(0.0, 0.0), anchor = $.vec2(0.0, 0.0),\n"
           "    paint = $.rgb8(0, 0, 0) })\n"),
     "a call of `fill_text`", "screen!.fill_text", "frame"},
    {"extern storage best\n" FRAME(""), "a declared asset or slot", "extern storage best", "best"},
    /* What the checker leaves pending too. */
    {"fn tidy()\n  defer $.print(\"bye\")\nend\n" FRAME("  tidy()\n"), "`defer`", "defer", "tidy"},
};

static void check_refusal(const refusal *it) {
    subject program;
    void *run = NULL;
    ludo_diagnostic found = {0};
    char expected[128];
    LUDO_CHECK(subject_from_source(&program, "refused.ludo", it->source));
    if (program.checked != NULL) {
        LUDO_CHECK(compiled.open(program.checked, &run) == LUDO_INTERP_UNCHECKED);
        const bool told = compiled.report(run, &found);
        LUDO_CHECK(told);
        (void)snprintf(expected, sizeof expected, "compiled code cannot do this yet: %s",
                       it->message);
        if (told) {
            const char *place = it->source + found.primary.offset;
            const bool right = strcmp(found.message, expected) == 0 &&
                               strncmp(place, it->at, strlen(it->at)) == 0 &&
                               strcmp(found.entity, it->entity) == 0;
            LUDO_CHECK(right);
            if (!right) {
                (void)fprintf(stderr, "expected: %s\ngot:      %s, in %s, at %.30s\n", expected,
                              found.message, found.entity, place);
            }
        }
        compiled.stop(run);
    }
    subject_close(&program);
}

/* ---- The instruction list --------------------------------------------------------------- */

static size_t times(const char *text, const char *part) {
    size_t count = 0;
    for (const char *it = strstr(text, part); it != NULL; it = strstr(it + 1, part)) {
        count++;
    }
    return count;
}

/* One function for each set of types that a reached call uses, and none that is not reached. */
static void check_the_list(void) {
    static const char source[] =
        "fn same[T](x: T) -> T\n  x\nend\nfn unused()\n  while true do\n  end\nend\n" FRAME(
            "  a: f32 = 1.0\n  b: i64 = 2\n  _ = same(a)\n  _ = same(b)\n  _ = same(a)\n");
    subject program;
    ludo_arena arena = {0};
    ludo_diagnostic none;
    const char *text = "";
    size_t length = 0;
    LUDO_CHECK(subject_from_source(&program, "list.ludo", source));
    if (program.checked != NULL) {
        LUDO_CHECK(ludo_compiled_print(program.checked, LUDO_COMPILED_LIST, &arena, &text, &length,
                                       &none) == LUDO_INTERP_OK);
        LUDO_CHECK(strlen(text) == length);
        LUDO_CHECK(times(text, "\nfn same[f32]\n") == 1);
        LUDO_CHECK(times(text, "\nfn same[i64]\n") == 1);
        LUDO_CHECK(times(text, "\nfn ") == 2);
        LUDO_CHECK(ludo_compiled_print(program.checked, LUDO_COMPILED_CODE, &arena, &text, &length,
                                       &none) == LUDO_INTERP_OK);
        LUDO_CHECK(times(text, "\nfn ") == 2);
    }
    ludo_arena_destroy(&arena);
    subject_close(&program);
}

/* ch2 5.1, 6.3: also where a generic calls another, with a type that it makes, and what a
   constraint provides is called by its name. */
static void check_the_instances(void) {
    static const char source[] =
        "type Rock = struct\n  radius: f32\nend\n"
        "type Ranked[T] = interface\n  fn rank(v: T) -> f32\nend\nimpl Rock: Ranked[Rock]\n"
        "fn rank(v: Rock) -> f32\n  v.radius\nend\n"
        "fn ranked[T: Ranked[T]](x: T) -> f32\n  _ = present(x)\n  rank(x) + rank(x)\nend\n"
        "fn present[T](x: T) -> ?T\n  held(some(x))\nend\n"
        "fn held[T](x: ?T) -> ?T\n  kept(x)\nend\nfn kept[T](x: T) -> T\n  x\nend\n" FRAME(
            "  r: Rock = { radius = 1.0 }\n  n: i64 = 2\n  _ = ranked(r)\n  _ = ranked(r)\n"
            "  _ = present(r)\n  _ = present(n)\n  m: ?i64 = n\n  _ = kept(m)\n");
    subject program;
    ludo_arena arena = {0};
    ludo_diagnostic none;
    const char *text = "";
    size_t length = 0;
    LUDO_CHECK(subject_from_source(&program, "instances.ludo", source));
    if (program.checked != NULL) {
        LUDO_CHECK(ludo_compiled_print(program.checked, LUDO_COMPILED_LIST, &arena, &text, &length,
                                       &none) == LUDO_INTERP_OK);
        static const char *const once[] = {"\nfn ranked[Rock]\n",  "\nfn rank\n",
                                           "\nfn present[Rock]\n", "\nfn present[i64]\n",
                                           "\nfn held[Rock]\n",    "\nfn held[i64]\n",
                                           "\nfn kept[?Rock]\n",   "\nfn kept[?i64]\n"};
        for (size_t i = 0; i < sizeof once / sizeof once[0]; i++) {
            LUDO_CHECK(times(text, once[i]) == 1);
        }
        LUDO_CHECK(times(text, "\nfn ") == sizeof once / sizeof once[0]);
        LUDO_CHECK(times(text, "call f32 fn rank(") == 2);
        LUDO_CHECK(times(text, "call at") == 0);
    }
    ludo_arena_destroy(&arena);
    subject_close(&program);
}

/* ---- How values lie in memory (ch3 8) --------------------------------------------------- */

typedef struct laid_out {
    const char *name; /* of a top-level binding */
    size_t size;
    size_t align;
} laid_out;

/* What C makes of the same declarations, which ch3 8.2 says a struct is laid out as. */
typedef struct mixed {
    uint8_t a;
    double b;
    bool c;
    uint16_t d;
    float at[2];
    uint8_t e;
} mixed;

typedef struct nested {
    bool on;
    mixed inner[2];
    uint8_t tail[3];
} nested;

typedef struct shape {
    uint8_t tag;
    union {
        float circle;
        struct {
            uint8_t n;
            int64_t at;
            bool on;
        } tile;
    } held;
} shape;

typedef struct absence {
    uint8_t is_there;
    mixed held;
} absence;

typedef struct failure {
    uint8_t failed;
    union {
        uint16_t success;
        shape error;
    } held;
} failure;

typedef struct aligned {
    _Alignas(64) float x;
} aligned;

typedef struct holder {
    uint8_t n;
    aligned it;
} holder;

typedef struct buffer { /* ch2 17.6 */
    uint8_t bytes[5];
    uint64_t len;
} buffer;

/* Read off the printed list, where a binding has its size, and a field's write its offset. */
static void check_layouts(void) {
    static const char source[] =
        "const LINE: usize = 16 * 4\n"
        "type Mixed = struct\n  a: u8\n  b: f64\n  c: bool\n  d: u16\n  at: $.vec2\n  e: u8\nend\n"
        "type Nested = struct\n  on: bool\n  inner: [2]Mixed\n  tail: [3]u8\nend\n"
        "type Kind = enum\n  a\n  b\nend\n"
        "type Shape = enum\n  point\n  circle(f32)\n  tile(u8, i64, bool)\nend\n"
        "type Small = enum\n  one(u8)\n  two(bool, u8)\nend\n"
        "#align(LINE)\ntype Aligned = struct\n  x: f32\nend\n"
        "#align(4)\ntype Wide = enum\n  a\n  b\nend\n"
        "type Holder = struct\n  n: u8\n  it: Aligned\nend\n"
        "fn mix() -> Mixed\n  { a = 11, b = 0.0, c = true, d = 12, at = $.vec2(1.0, 1.0), e = 13 "
        "}\n"
        "end\n"
        "mixed := mix()\nnested: Nested = { on = true, inner = { [_] = mix() }, tail = { 1, 2, 3 } "
        "}\n"
        "kind := Kind.b\nshape := Shape.tile(21, 22, true)\nsmall := Small.two(true, 5)\n"
        "wide: [3]Wide = { [_] = Wide.a }\n"
        "aligned: Aligned = { x = 1.0 }\nholder: Holder = { n = 1, it = aligned }\n"
        "small_one: ?bool = true\nabsent: ?Mixed = none\nfunction := mix\n"
        "fn may_fail() -> u16 rescue Shape\n  5\nend\nfn hold[T](x: T) -> ??T\n  some(x)\nend\n"
        "tried := may_fail()\nheld := hold(kind)\n"
        "text := \"text\"\ncell := $.ivec2(1, 2)\nshapes: [5]Shape = { [_] = Shape.point }\n"
        "persist numbers: !List[u8] = List.from(heap, {})\npersist name: !TextBuf[5] = {}\n"
        "name!.append(\"ab\")\n";
    const laid_out expected[] = {{"mixed: Mixed", sizeof(mixed), _Alignof(mixed)},
                                 {"nested: Nested", sizeof(nested), _Alignof(nested)},
                                 {"kind: Kind", 1, 1},
                                 {"shape: Shape", sizeof(shape), _Alignof(shape)},
                                 {"small: Small", 3, 1},
                                 {"wide: [3]Wide", 12, 4},
                                 {"aligned: Aligned", sizeof(aligned), _Alignof(aligned)},
                                 {"holder: Holder", sizeof(holder), _Alignof(holder)},
                                 {"small_one: ?bool", 2, 1},
                                 {"absent: ?Mixed", sizeof(absence), _Alignof(absence)},
                                 {"function: fn", 8, 8},
                                 {"tried: u16 rescue Shape", sizeof(failure), _Alignof(failure)},
                                 {"held: ??Kind", 3, 1},
                                 {"text: string", sizeof(support_view), _Alignof(support_view)},
                                 {"cell: $.ivec2", 8, 4},
                                 {"shapes: [5]Shape", 5 * sizeof(shape), _Alignof(shape)},
                                 {"numbers: List[u8]", sizeof(support_list), 8},
                                 {"name: TextBuf[5]", sizeof(buffer), _Alignof(buffer)}};
    const struct {
        const char *type;
        size_t offset;
    } writes[] = {{"f64", offsetof(mixed, b)},
                  {"u16", offsetof(mixed, d)},
                  {"u8", offsetof(mixed, e)},
                  {"f32", offsetof(mixed, at) + 4}};
    subject program;
    ludo_arena arena = {0};
    ludo_diagnostic none;
    const char *text = "";
    size_t length = 0;
    LUDO_CHECK(subject_from_source(&program, "layout.ludo", source));
    if (program.checked != NULL) {
        LUDO_CHECK(ludo_compiled_print(program.checked, LUDO_COMPILED_LIST, &arena, &text, &length,
                                       &none) == LUDO_INTERP_OK);
        for (size_t i = 0; i < sizeof expected / sizeof expected[0]; i++) {
            char line[128];
            (void)snprintf(line, sizeof line, " %s, %zu bytes, aligned to %zu\n", expected[i].name,
                           expected[i].size, expected[i].align);
            LUDO_CHECK(times(text, line) == 1);
        }
        const char *mix = strstr(text, "\nfn mix\n");
        LUDO_CHECK(mix != NULL);
        for (size_t i = 0; mix != NULL && i < sizeof writes / sizeof writes[0]; i++) {
            char write[64];
            (void)snprintf(write, sizeof write, "store %s [%%1 + %zu] =", writes[i].type,
                           writes[i].offset);
            LUDO_CHECK(strstr(mix, write) != NULL);
        }
    }
    ludo_arena_destroy(&arena);
    subject_close(&program);
}

/* ---- The memory it runs in -------------------------------------------------------------- */

typedef struct made_up {
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
} made_up;

static void make_up(made_up *out) {
    ludo_stub_host(&out->state, &out->host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&out->constants);
}

/* No memory of this process may be written and run at once, before, during or after. */
static void check_no_memory_is_open_to_both(void) {
    subject program;
    void *run = NULL;
    made_up on;
    char line[512];
    size_t runnable = 0;
    make_up(&on);
    LUDO_CHECK(subject_from_source(&program, "memory.ludo", FRAME(SHOW("1.0", "2.0"))));
    LUDO_CHECK(compiled.open(program.checked, &run) == LUDO_INTERP_OK);
    LUDO_CHECK(compiled.start(run, &on.host, &on.constants) == LUDO_INTERP_OK);
    LUDO_CHECK(compiled.frame(run, ludo_stub_frame(&on.state)) == LUDO_INTERP_OK);
    FILE *maps = fopen("/proc/self/maps", "r");
    LUDO_CHECK(maps != NULL);
    while (maps != NULL && fgets(line, sizeof line, maps) != NULL) {
        LUDO_CHECK(strstr(line, " rwx") == NULL);
        /* Of no file, which is what the generator's is. */
        runnable += strstr(line, " r-xp 00000000 00:00 0") != NULL && strchr(line, '[') == NULL;
    }
    LUDO_CHECK(runnable >= 1);
    if (maps != NULL) {
        (void)fclose(maps);
    }
    compiled.stop(run);
    subject_close(&program);
}

/* No clause has a kind for it, so this is not compared: the interpreter overflows its own stack.
   Compiled code stops without writing over anything. */
static void check_endless_recursion(const char *source) {
    subject program;
    void *run = NULL;
    made_up on;
    ludo_diagnostic none;
    make_up(&on);
    LUDO_CHECK(subject_from_source(&program, "endless.ludo", source));
    LUDO_CHECK(compiled.open(program.checked, &run) == LUDO_INTERP_OK);
    LUDO_CHECK(compiled.start(run, &on.host, &on.constants) == LUDO_INTERP_OK);
    for (int i = 0; i < 2; i++) { /* the second finds the memory of the first given back */
        LUDO_CHECK(compiled.frame(run, ludo_stub_frame(&on.state)) == LUDO_INTERP_OUT_OF_MEMORY);
        LUDO_CHECK(!compiled.report(run, &none));
    }
    compiled.stop(run);
    subject_close(&program);
}

static ludo_fault_report turn_that_faults(const engine *with, void *run, const made_up *on) {
    ludo_diagnostic found = {0};
    LUDO_CHECK(with->frame(run, ludo_stub_frame(&on->state)) == LUDO_INTERP_FAULT);
    const bool told = with->report(run, &found) && found.fault != NULL;
    LUDO_CHECK(told);
    return told ? *found.fault : (ludo_fault_report){.kind = ""};
}

/* ch5 6.2.3: `persist` is as the broken frame left it, half way through its work. No engine is
   asked for a turn after a fault but here, where the next one says what it finds. */
static void check_persist_after_a_fault(const engine *with) {
    static const char source[] =
        "persist n: !i32 = 0\npersist at: !$.vec2 = $.vec2(0.0, 0.0)\n"
        "fn spoil(n: !i32, by: i32) -> i32\n  n! = 41\n  n! += 1\n  n / by\nend\n" FRAME(
            "  $.panic(\"kept\") if n == 42 and at.x == 0.0 and at.y == 2.0\n"
            "  at!.y = 2.0\n  at!.x = spoil(n!, 0) as f32\n");
    subject program;
    void *run = NULL;
    made_up on;
    make_up(&on);
    LUDO_CHECK(subject_from_source(&program, "kept.ludo", source));
    LUDO_CHECK(with->open(program.checked, &run) == LUDO_INTERP_OK);
    LUDO_CHECK(with->start(run, &on.host, &on.constants) == LUDO_INTERP_OK);
    const ludo_fault_report first = turn_that_faults(with, run, &on);
    LUDO_CHECK(strcmp(first.kind, "divide-by-zero") == 0 && first.frame == 1);
    LUDO_CHECK(first.call_count == 1);
    const ludo_fault_report next = turn_that_faults(with, run, &on);
    LUDO_CHECK(strcmp(next.kind, "panic") == 0 && strcmp(next.text, "kept") == 0);
    LUDO_CHECK(next.frame == 2 && next.call_count == 0);
    with->stop(run);
    subject_close(&program);
}

/* A turn takes scratch, grows and cuts Lists, asks for more and more room and moves Lists between
   others, for five minutes at 60 frames a second. The most the run ever held was held early. */
static void check_a_long_run_does_not_grow(void) {
    static const char source[] =
        "type Node = struct\n  n: i32\n  kids: List[Node]\nend\n"
        "persist tree: !List[Node] = List.from(heap, { { n = 1, kids = List.from(heap, {}) },\n"
        "  { n = 2, kids = List.from(heap, { { n = 3, kids = List.from(heap, {}) } }) } })\n"
        "persist grown: !List[i32] = List.from(heap, {})\n"
        "persist roomy: !List[u8] = List.from(heap, { 9 })\n"
        "persist turn: !i32 = 0\npersist name: !TextBuf[32] = {}\n" FRAME(
            "  turn! += 1\n"
            "  near: !List[i32] = List.from(scratch!, {}) rescue return\n"
            "  for i in 0..<(500 as usize) do\n    near!.push(turn) rescue return\n  end\n"
            "  for n in near do\n    grown!.push(n) rescue return\n  end\n"
            "  grown!.truncate(3) if grown.len > 5000\n"
            "  roomy!.reserve((turn % 1900) as usize * 16) rescue return\n"
            "  first := tree!.swap_remove(0)\n  tree![0].kids.push(first) rescue return\n"
            "  back := tree![0].kids.swap_remove(0)\n  tree!.push(back) rescue return\n"
            "  $.panic(\"tree\") if tree.len != 2 or tree[0].kids.len + tree[1].kids.len > 2\n"
            "  $.panic(\"changed\") if roomy[0] != 9 or grown[0] != 1\n"
            "  out: ![32]u8 = { [_] = 0 }\n"
            "  name!.clear()\n  name!.append(format(out!, \"turn {}\", turn))\n");
    enum { TURNS = 18000, EARLY = 2000 };
    subject program;
    void *run = NULL;
    made_up on;
    size_t most[2] = {0, 0};
    ludo_interp_status status = LUDO_INTERP_OK;
    make_up(&on);
    LUDO_CHECK(subject_from_source(&program, "long.ludo", source));
    LUDO_CHECK(compiled.open(program.checked, &run) == LUDO_INTERP_OK);
    LUDO_CHECK(compiled.start(run, &on.host, &on.constants) == LUDO_INTERP_OK);
    for (int i = 0; i < TURNS && status == LUDO_INTERP_OK; i++) {
        status = compiled.frame(run, ludo_stub_frame(&on.state));
        size_t *of = &most[i < EARLY ? 0 : 1];
        const size_t held = ludo_compiled_memory(run);
        *of = held > *of ? held : *of;
    }
    LUDO_CHECK(status == LUDO_INTERP_OK);
    const bool level = most[1] <= most[0] && most[0] < (size_t)4 * 1024 * 1024;
    LUDO_CHECK(level);
    if (!level) {
        (void)fprintf(stderr, "held %zu bytes at most, and later %zu\n", most[0], most[1]);
    }
    compiled.stop(run);
    subject_close(&program);
}

static void check_what_plays(void) {
    if (!ludo_compiler_runs_here()) {
        (void)puts("skipped: compiled code runs on Linux on x86-64 only");
        return;
    }
    check_programs(&programs_numbers);
    check_programs(&programs_integers);
    check_programs(&programs_casts);
    check_programs(&programs_faults);
    check_programs(&programs_functions);
    check_programs(&programs_globals);
    check_programs(&programs_loops);
    check_programs(&programs_structs);
    check_programs(&programs_enums);
    check_programs(&programs_arrays);
    check_programs(&programs_views);
    check_programs(&programs_values);
    check_programs(&programs_large);
    check_programs(&programs_optionals);
    check_programs(&programs_failures);
    check_programs(&programs_generics);
    check_programs(&programs_lists);
    check_programs(&programs_text);
    check_the_rectangle();
    check_no_memory_is_open_to_both();
    check_endless_recursion("fn on(n: u64) -> u64\n  on(n) + 1\nend\n" FRAME("  _ = on(0)\n"));
    check_endless_recursion(
        "fn on(xs: [10000000]u64) -> u64\n  on(xs) + 1\nend\n" FRAME("  _ = on({ [_] = 0 })\n"));
    check_persist_after_a_fault(&interpreter);
    check_persist_after_a_fault(&compiled);
    check_a_long_run_does_not_grow();
}

LUDO_TEST_MAIN({
    for (size_t i = 0; i < sizeof refusals / sizeof refusals[0]; i++) {
        check_refusal(&refusals[i]);
    }
    check_the_list();
    check_the_instances();
    check_layouts();
    check_what_plays();
})
