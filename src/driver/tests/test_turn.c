/* The edges, and the runner's turns over a made-up host: run.c is the one players have,
   and what it plays on here has a made-up clock, button and screen. */
#include "../engine.h"
#include "../run.h"
#include "../turn.h"
#include "ludo_compiler.h"
#include "made_up_host.h"
#include "test.h"

#include <string.h>

static const char *const PROGRAM = "src/driver/tests/turn.ludo";

static runner *start(void) {
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX};
    return run_open(PROGRAM, NULL, 0, RUN_FILES_BY_PATH, &interpreter);
}

static int finish(runner *r) {
    const int status = run_close(r);
    LUDO_CHECK(host.open == 0 && host.flushed == 1 && host.freed == 1 && host.misused == 0);
    return status;
}

typedef struct screen {
    uint64_t millihertz;
    uint64_t jitter;    /* each call is up to this much early or late */
    uint64_t spike;     /* and some are this much later still */
    uint32_t per_mille; /* how many of a thousand are */
} screen;

/* One call a screen refresh, for so many seconds, and at most one turn a call. A call that
   the frame before has kept busy comes when that is done. Gives how many calls there were. */
static uint64_t draw_on(runner *r, screen at, uint64_t seconds) {
    const uint64_t start = host.now;
    const uint64_t calls = at.millihertz * seconds / 1000;
    uint32_t random = 1;
    for (uint64_t i = 0; i < calls; i++) {
        random = random * 1664525u + 1013904223u;
        uint64_t when = start + i * 1000 * SECOND / at.millihertz;
        when += at.jitter != 0 ? (random >> 8) % (2 * at.jitter + 1) : 0;
        random = random * 1664525u + 1013904223u;
        when += (random >> 8) % 1000 < at.per_mille ? at.spike : 0;
        host.now = when > host.now ? when : host.now;
        const int before = host.entered;
        LUDO_CHECK(run_turn(r));
        LUDO_CHECK(host.entered - before <= 1);
    }
    return calls;
}

static void draw_at(runner *r, uint64_t rate, uint64_t seconds, uint64_t jitter) {
    (void)draw_on(r, (screen){.millihertz = rate * 1000, .jitter = jitter}, seconds);
}

/* ---- The edges ------------------------------------------------------------------------ */

static void check_edges(void) {
    enum { ONE = 1u << LUDO_BUTTON_ONE, TWELVE = 1u << LUDO_BUTTON_TWELVE };
    enum { RIGHT = 1u << LUDO_POINTER_RIGHT };
    static const struct {
        uint16_t down, pressed, released;
    } turns[] = {
        {0, 0, 0},
        {ONE, ONE, 0},
        {ONE, 0, 0}, /* held: exactly one frame has the edge (ch6 6.4.2) */
        {TWELVE, TWELVE, ONE},
        {0, 0, TWELVE},
        {0, 0, 0},
    };
    levels down = {0};
    for (size_t i = 0; i < sizeof turns / sizeof turns[0]; i++) {
        ludo_frame_input input = {0};
        input.players[2].down = turns[i].down;
        input.keys.down[LUDO_KEY_INTL_YEN] = turns[i].down == ONE;
        input.pointer.down = turns[i].down == ONE ? RIGHT : 0;
        find_edges(&down, &input);
        LUDO_CHECK(input.keys.pressed[LUDO_KEY_INTL_YEN] == (turns[i].pressed == ONE));
        LUDO_CHECK(input.keys.released[LUDO_KEY_INTL_YEN] == (turns[i].released == ONE));
        LUDO_CHECK(!input.keys.pressed[LUDO_KEY_A] && !input.keys.released[LUDO_KEY_A]);
        LUDO_CHECK(input.pointer.pressed == (turns[i].pressed == ONE ? RIGHT : 0));
        LUDO_CHECK(input.pointer.released == (turns[i].released == ONE ? RIGHT : 0));
        LUDO_CHECK(input.players[2].pressed == turns[i].pressed);
        LUDO_CHECK(input.players[2].released == turns[i].released);
        LUDO_CHECK(input.players[2].down == turns[i].down);
        LUDO_CHECK(input.players[0].pressed == 0 && input.players[0].released == 0);
    }
}

/* The keyboard goes to another player as its keys hold ONE, and TWELVE goes up on player 2's pad
   (ch6 6.4.7.3). */
static void check_edges_as_the_keyboard_moves(void) {
    enum { ONE = 1u << LUDO_BUTTON_ONE, TWELVE = 1u << LUDO_BUTTON_TWELVE };
    levels down = {0};
    ludo_frame_input input = {0};
    input.players[2].down = ONE | TWELVE;
    find_edges(&down, &input);
    input = (ludo_frame_input){0};
    input.players[2].moved = ONE;
    input.players[1].moved = ONE;
    input.players[1].down = ONE;
    find_edges(&down, &input);
    LUDO_CHECK(input.players[2].pressed == 0 && input.players[2].released == TWELVE);
    LUDO_CHECK(input.players[1].pressed == 0 && input.players[1].released == 0);
    input = (ludo_frame_input){0};
    find_edges(&down, &input);
    LUDO_CHECK(input.players[2].pressed == 0 && input.players[2].released == 0);
    LUDO_CHECK(input.players[1].pressed == 0 && input.players[1].released == ONE);
}

/* ch6 6.6.5: each by itself, then held, and then with what counts for nothing. */
static void check_any_pressed(void) {
    static const struct {
        ludo_frame_input holds;
        bool any;
    } turns[] = {
        {{0}, false},
        {{.keys.down = {[LUDO_KEY_INTL_YEN] = true}}, true},
        {{.keys.down = {[LUDO_KEY_INTL_YEN] = true}}, false},
        {{.keys.down = {[LUDO_KEY_INTL_YEN] = true, [LUDO_KEY_A] = true}}, true}, /* one more */
        {{.keys.down = {[LUDO_KEY_A] = true}}, false},                            /* letting go */
        {{.pointer.down = 1u << LUDO_POINTER_LEFT}, true},
        {{.pointer.down = 1u << LUDO_POINTER_LEFT}, false},
        {{.pointer.down = 1u << LUDO_POINTER_MIDDLE}, true},
        {{.pointer.down = 1u << LUDO_POINTER_RIGHT}, true},
        {{.players[3].pad_down = 1u << LUDO_BUTTON_ONE}, true},
        {{.players[3].pad_down = 1u << LUDO_BUTTON_ONE}, false},
        {{.players[2].pad_down = 1u << LUDO_BUTTON_EIGHT}, true},
        {{.players[1].pad_down = LUDO_PAD_DOWN}, true},
        {{.players[1].pad_down = LUDO_PAD_DOWN}, false},
        {{.players[1].pad_down = LUDO_PAD_DOWN | LUDO_PAD_LEFT}, true},
        {{.pointer = {.motion = {3, 1}, .scroll = {0, 1}, .over = true},
          .players[0].direction_left = {1, 0},
          .players[1].direction_right = {0, 1},
          .source = LUDO_SOURCE_GAMEPAD},
         false},
        /* a key at a Button's place that has no Key (ch6 6.6.5.1) */
        {{.players[0].down = 1u << LUDO_BUTTON_ONE}, false},
    };
    levels down = {0};
    for (size_t i = 0; i < sizeof turns / sizeof turns[0]; i++) {
        ludo_frame_input input = turns[i].holds;
        find_edges(&down, &input);
        LUDO_CHECK(ludo_input_any_pressed(&input) == turns[i].any);
    }
    LUDO_CHECK(!ludo_input_any_pressed(NULL));
}

/* ---- The native runner ---------------------------------------------------------------- */

static void check_a_native_run(void) {
    enum { FRAMES = 60 * 60 };
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .work = 5 * MS};
    LUDO_CHECK(run(PROGRAM, NULL, FRAMES, &interpreter) == 0);
    LUDO_CHECK(host.entered == FRAMES && host.shown == FRAMES && host.open == 0);
    LUDO_CHECK(host.now == 65 * SECOND); /* a minute, to the nanosecond */
    LUDO_CHECK(host.shortest == SECOND / 60);
}

static void check_the_player_closes_the_window(void) {
    runner *r = start();
    LUDO_CHECK(run_turn(r));
    host.close_requested = true;
    host.now += SECOND;
    LUDO_CHECK(!run_turn(r) && !run_turn(r));
    LUDO_CHECK(host.shown == 1);
    LUDO_CHECK(finish(r) == 0);
}

static void check_late_turns(void) {
    const uint64_t step = SECOND / 60;
    pace p = {0};
    LUDO_CHECK(begin_turn(&p, SECOND) && next_turn(&p) == SECOND + step);
    /* Late by half a step: the schedule stands. */
    LUDO_CHECK(begin_turn(&p, SECOND + step + step / 2));
    LUDO_CHECK(next_turn(&p) == SECOND + 2 * SECOND / 60);
    /* Late by ten: the one after is a whole step on. */
    LUDO_CHECK(begin_turn(&p, SECOND + 12 * step));
    LUDO_CHECK(next_turn(&p) == SECOND + 13 * step);
}

/* ---- A host that calls at the screen's rate -------------------------------------------- */

static void check_screens(void) {
    static const uint64_t rates[] = {60, 120, 144};
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; i++) {
        runner *r = start();
        draw_at(r, rates[i], 60, 0);
        LUDO_CHECK(host.entered == 60 * 60 && host.shown == 60 * 60);
        LUDO_CHECK(finish(r) == 0);
    }
}

static void check_jitter(void) {
    enum { SECONDS = 20 * 60 };
    runner *r = start();
    draw_at(r, 60, SECONDS, 2 * MS);
    LUDO_CHECK(host.entered == 60 * SECONDS);
    LUDO_CHECK(finish(r) == 0);
    /* Twice the rate and the same jitter: every second call, and never two in a row. */
    r = start();
    draw_at(r, 120, 60, MS);
    LUDO_CHECK(host.entered == 60 * 60);
    LUDO_CHECK(host.shortest > SECOND / 60 - 3 * MS);
    LUDO_CHECK(finish(r) == 0);
}

/* A screen a little slower than 60 Hz falls a whole step behind every 17 s. Each of its calls
   is a turn all the same, also when some come late just then. */
static void check_a_screen_below_60(void) {
    static const screen screens[] = {
        {.millihertz = 59940},
        {.millihertz = 59940, .jitter = 2 * MS},
        {.millihertz = 59940, .jitter = MS, .spike = 5 * MS, .per_mille = 3},
        {.millihertz = 59940, .jitter = MS, .spike = 6 * MS, .per_mille = 20},
        {.millihertz = 59940, .jitter = MS, .spike = 12 * MS, .per_mille = 20},
    };
    for (size_t i = 0; i < sizeof screens / sizeof screens[0]; i++) {
        runner *r = start();
        const uint64_t calls = draw_on(r, screens[i], 10 * 60);
        LUDO_CHECK((uint64_t)host.entered == calls);
        LUDO_CHECK(finish(r) == 0);
    }
}

/* A 119.88 Hz screen's calls slide past a schedule of 60 Hz: each picture stays for two of its
   refreshes all the same, and never for one or three. So with 240 Hz and four, once it has begun.
 */
static void check_multiples_of_60(void) {
    static const struct {
        uint64_t millihertz, refreshes;
    } screens[] = {{119880, 2}, {119990, 2}, {120000, 2}, {120100, 2}, {240000, 4}};
    for (size_t i = 0; i < sizeof screens / sizeof screens[0]; i++) {
        runner *r = start();
        const uint64_t begun = host.now;
        uint64_t last = 0;
        int uneven = 0;
        for (uint64_t call = 0; call < 60 * 5 * 60 * screens[i].refreshes; call++) {
            host.now = begun + call * 1000 * SECOND / screens[i].millihertz;
            const int before = host.entered;
            LUDO_CHECK(run_turn(r));
            if (host.entered != before) {
                uneven += call != 0 && call - last != screens[i].refreshes ? 1 : 0;
                last = call;
            }
        }
        LUDO_CHECK(uneven <= (screens[i].refreshes == 4 ? 1 : 0));
        LUDO_CHECK(finish(r) == 0);
    }
}

/* What a slow screen is allowed must not make a fast one faster. */
static void check_late_calls_of_a_fast_screen(void) {
    enum { TURNS = 60 * 10 * 60 };
    static const uint64_t rates[] = {120000, 143980, 144000};
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; i++) {
        runner *r = start();
        (void)draw_on(
            r, (screen){.millihertz = rates[i], .jitter = MS, .spike = 6 * MS, .per_mille = 20},
            10 * 60);
        LUDO_CHECK(host.entered >= TURNS - 1 && host.entered <= TURNS + 1);
        LUDO_CHECK(finish(r) == 0);
    }
}

static void check_a_slow_machine(void) {
    runner *r = start();
    host.work = 40 * MS;
    draw_at(r, 60, 10, 0);
    LUDO_CHECK(host.entered == 600); /* a turn a call: the calls themselves come late */
    LUDO_CHECK(host.shortest == 40 * MS);
    LUDO_CHECK(host.now == 5 * SECOND + 600 * 40 * MS);
    LUDO_CHECK(finish(r) == 0);
}

static void check_a_hidden_tab(void) {
    runner *r = start();
    draw_at(r, 144, 1, 0);
    host.now += 5 * 60 * SECOND;
    host.entered = 0;
    LUDO_CHECK(run_turn(r) && host.entered == 1);
    host.now += MS;
    LUDO_CHECK(run_turn(r) && host.entered == 1);
    host.now += SECOND / 60;
    host.entered = 0;
    draw_at(r, 144, 1, 0);
    LUDO_CHECK(host.entered == 60);
    LUDO_CHECK(finish(r) == 0);
}

static void check_input_between_turns(void) {
    runner *r = start();
    LUDO_CHECK(run_turn(r));
    host.now += 5 * MS;
    host.tapped = 1u << LUDO_BUTTON_ONE; /* and up again before any turn */
    LUDO_CHECK(run_turn(r));
    LUDO_CHECK(host.entered == 1 && host.shown == 1 && host.printed[0] == '\0');
    host.now += 12 * MS;
    LUDO_CHECK(run_turn(r) && strcmp(host.printed, "pressed ") == 0);
    host.now += 5 * MS;
    LUDO_CHECK(run_turn(r) && strcmp(host.printed, "pressed ") == 0);
    host.now += 12 * MS;
    LUDO_CHECK(run_turn(r) && strcmp(host.printed, "pressed released ") == 0);
    LUDO_CHECK(finish(r) == 0);
}

/* ---- What ends a run ------------------------------------------------------------------- */

static void check_endings(void) {
    runner *r = start();
    LUDO_CHECK(run_turn(r));
    host.held = 1u << LUDO_BUTTON_TWO;
    host.now += SECOND;
    LUDO_CHECK(!run_turn(r)); /* its report is on stderr */
    host.now += SECOND;
    LUDO_CHECK(!run_turn(r));
    LUDO_CHECK(host.entered == 2 && host.shown == 1);
    LUDO_CHECK(host.flushed == 1); /* already: a browser never closes the run */
    LUDO_CHECK(finish(r) == 1);

    r = start();
    host.screen_fails = true;
    LUDO_CHECK(!run_turn(r) && !run_turn(r));
    LUDO_CHECK(host.entered == 1);
    LUDO_CHECK(finish(r) == 2);

    host = (ludo_platform){0};
    r = run_open("src/driver/tests/no-such-file.ludo", NULL, 0, RUN_FILES_BY_PATH, &interpreter);
    LUDO_CHECK(!run_turn(r));
    LUDO_CHECK(run_close(r) == 2);
}

/* ---- What runs the program ------------------------------------------------------------- */

/* An engine that is told what to answer: the runner knows no more of one than this. */
static struct {
    int opened;
    int started;
    int frames;
    int reports_read;
    int stopped;
    bool open_when_stopped;
    uint16_t pressed;
    bool refuses;
    int faults_on; /* the frame, or 0 for top level */
} told;

static ludo_interp_status told_open(const ludo_checked_program *program, void **out) {
    LUDO_CHECK(program != NULL && host.open == 0);
    told.opened++;
    *out = &told;
    return told.refuses ? LUDO_INTERP_UNCHECKED : LUDO_INTERP_OK;
}

static ludo_interp_status told_start(void *state, const ludo_host *to,
                                     const ludo_host_constants *constants) {
    LUDO_CHECK(state == &told && ludo_host_check(to) == LUDO_HOST_OK);
    LUDO_CHECK(ludo_constants_check(constants) == LUDO_HOST_OK);
    told.started++;
    return told.faults_on == 0 ? LUDO_INTERP_FAULT : LUDO_INTERP_OK;
}

static ludo_interp_status told_frame(void *state, const ludo_frame_input *input) {
    LUDO_CHECK(state == &told);
    told.frames++;
    told.pressed = input->players[0].pressed;
    return told.frames == told.faults_on ? LUDO_INTERP_FAULT : LUDO_INTERP_OK;
}

static bool told_report(void *state, ludo_diagnostic *out) {
    LUDO_CHECK(state == &told);
    told.reports_read++;
    *out = (ludo_diagnostic){.code = "bootstrap:fault-panic", .message = "told to", .entity = "t"};
    return true;
}

static void told_stop(void *state) {
    LUDO_CHECK(state == &told);
    told.stopped++;
    told.open_when_stopped = host.open == 1;
}

static const engine told_engine = {.name = "told",
                                   .open = told_open,
                                   .start = told_start,
                                   .frame = told_frame,
                                   .report = told_report,
                                   .stop = told_stop};

static void check_the_runner_drives_the_engine_it_is_given(void) {
    host = (ludo_platform){.now = SECOND, .shortest = UINT64_MAX};
    told.faults_on = 2;
    runner *r = run_open(PROGRAM, NULL, 0, RUN_FILES_BY_PATH, &told_engine);
    LUDO_CHECK(told.opened == 1 && told.started == 1 && told.frames == 0);
    host.held = 1u << LUDO_BUTTON_THREE;
    LUDO_CHECK(run_turn(r) && told.frames == 1 && told.reports_read == 0);
    LUDO_CHECK(told.pressed == 1u << LUDO_BUTTON_THREE);
    host.now += SECOND;
    LUDO_CHECK(!run_turn(r) && told.frames == 2 && told.reports_read == 1);
    LUDO_CHECK(told.pressed == 0 && host.shown == 1 && told.stopped == 0);
    LUDO_CHECK(finish(r) == 1);
    LUDO_CHECK(told.stopped == 1 && told.open_when_stopped);

    /* At top level: the frame entry never runs. */
    memset(&told, 0, sizeof told);
    host = (ludo_platform){.now = SECOND};
    r = run_open(PROGRAM, NULL, 0, RUN_FILES_BY_PATH, &told_engine);
    LUDO_CHECK(!run_turn(r) && told.frames == 0 && told.reports_read == 1);
    LUDO_CHECK(finish(r) == 1 && told.stopped == 1);

    /* A program it cannot run is told of before there is a window. */
    memset(&told, 0, sizeof told);
    told.refuses = true;
    host = (ludo_platform){
        .now = SECOND,
    };
    r = run_open(PROGRAM, NULL, 0, RUN_FILES_BY_PATH, &told_engine);
    LUDO_CHECK(!run_turn(r) && told.started == 0 && told.reports_read == 1);
    LUDO_CHECK(host.entered == 0 && host.flushed == 0 && host.open == 0);
    LUDO_CHECK(run_close(r) == 2 && told.stopped == 1);
}

/* The rectangle (#241), as machine code and as `ludo --compiled` runs it. */
static void check_a_compiled_run(void) {
    if (!ludo_compiler_runs_here()) {
        (void)fprintf(stderr, "skipped: a compiled run, there is no generator for this machine\n");
        return;
    }
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX};
    LUDO_CHECK(run("examples/rectangle/rectangle.ludo", NULL, 600, &compiled) == 0);
    LUDO_CHECK(host.entered == 600 && host.shown == 600 && host.open == 0);
}

LUDO_TEST_MAIN({
    check_edges();
    check_edges_as_the_keyboard_moves();
    check_any_pressed();
    check_a_native_run();
    check_the_player_closes_the_window();
    check_late_turns();
    check_screens();
    check_jitter();
    check_a_screen_below_60();
    check_multiples_of_60();
    check_late_calls_of_a_fast_screen();
    check_a_slow_machine();
    check_a_hidden_tab();
    check_input_between_turns();
    check_endings();
    check_the_runner_drives_the_engine_it_is_given();
    check_a_compiled_run();
})
