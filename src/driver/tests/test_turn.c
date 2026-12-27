/* The edges, and the runner's turns over a made-up host: run.c is the one players have,
   and what it plays on here has a made-up clock, button and screen. */
#include "../engine.h"
#include "../run.h"
#include "../turn.h"
#include "ludo_compiler.h"
#include "ludo_platform.h"
#include "test.h"

#include <string.h>

static const char *const PROGRAM = "src/driver/tests/turn.ludo";
static const uint64_t SECOND = 1000000000u;
static const uint64_t MS = 1000000u;

/* ---- The made-up host -------------------------------------------------------------- */

struct ludo_platform {
    ludo_stub_state stub;
    uint64_t now;
    uint64_t work; /* how long each frame takes */
    uint64_t last; /* when the last turn began */
    uint64_t shortest;
    int entered;
    int shown;
    int flushed;
    int open;
    uint16_t held;
    uint16_t tapped; /* as the real one: down and up again, until the latch */
    bool screen_fails;
    bool close_requested;
    char printed[64];
};

static ludo_platform host;

static void host_print(void *context, const uint8_t *bytes, size_t length) {
    (void)context;
    const size_t used = strlen(host.printed);
    LUDO_CHECK(used + length + 1 < sizeof host.printed);
    if (used + length + 1 < sizeof host.printed) {
        memcpy(host.printed + used, bytes, length);
        host.printed[used + length] = ' ';
    }
}

bool ludo_platform_open(const ludo_platform_config *config, ludo_platform **out) {
    LUDO_CHECK(config->windowed);
    host.open++;
    *out = &host;
    return true;
}

void ludo_platform_close(ludo_platform *p) { p->open--; }

bool ludo_platform_user_directory(const char *name, char *out, size_t capacity) {
    return snprintf(out, capacity, "%s", name) < (int)capacity;
}

uint64_t ludo_platform_now(void) { return host.now; }

void ludo_platform_wait_until(uint64_t when) { host.now = when > host.now ? when : host.now; }

const char *ludo_platform_error(void) { return "made up"; }

void ludo_platform_wire(ludo_platform *p, ludo_host *vtable, ludo_host_constants *constants) {
    ludo_stub_host(&p->stub, vtable, &ludo_stub_answers_quiet);
    ludo_stub_constants(constants);
    vtable->print = host_print;
}

ludo_image_id ludo_platform_load_image(ludo_platform *p, const char *path) {
    (void)p;
    (void)path;
    return LUDO_HANDLE_NONE;
}

ludo_storage_id ludo_platform_open_slot(ludo_platform *p, const char *name) {
    (void)p;
    (void)name;
    return LUDO_HANDLE_NONE;
}

bool ludo_platform_begin_frame(ludo_platform *p, ludo_frame_input *input) {
    if (p->entered > 0 && p->now - p->last < p->shortest) {
        p->shortest = p->now - p->last;
    }
    p->entered++;
    p->last = p->now;
    *input = (ludo_frame_input){.render_scale = LUDO_RENDER_SCALE_MAX};
    input->players[0].down = p->held | p->tapped;
    p->tapped = 0;
    p->now += p->work;
    return !p->close_requested;
}

bool ludo_platform_present(ludo_platform *p) {
    p->shown++;
    return !p->screen_fails;
}

const char *ludo_platform_unsupported(const ludo_platform *p) {
    (void)p;
    return NULL;
}

void ludo_platform_flush(ludo_platform *p) { p->flushed++; }

const char *ludo_platform_storage_failure(const ludo_platform *p, ludo_storage_id *slot) {
    (void)p;
    (void)slot;
    return NULL;
}

static runner *start(void) {
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX};
    return run_open(PROGRAM, 0, RUN_FILES_BY_PATH, &interpreter);
}

static int finish(runner *r) {
    const int status = run_close(r);
    LUDO_CHECK(host.open == 0 && host.flushed == 1);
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
        find_edges(&down, &input);
        LUDO_CHECK(input.keys.pressed[LUDO_KEY_INTL_YEN] == (turns[i].pressed == ONE));
        LUDO_CHECK(input.keys.released[LUDO_KEY_INTL_YEN] == (turns[i].released == ONE));
        LUDO_CHECK(!input.keys.pressed[LUDO_KEY_A] && !input.keys.released[LUDO_KEY_A]);
        LUDO_CHECK(input.players[2].pressed == turns[i].pressed);
        LUDO_CHECK(input.players[2].released == turns[i].released);
        LUDO_CHECK(input.players[2].down == turns[i].down);
        LUDO_CHECK(input.players[0].pressed == 0 && input.players[0].released == 0);
    }
}

/* ---- The native runner ---------------------------------------------------------------- */

static void check_a_native_run(void) {
    enum { FRAMES = 60 * 60 };
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .work = 5 * MS};
    LUDO_CHECK(run(PROGRAM, FRAMES, &interpreter) == 0);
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
    r = run_open("src/driver/tests/no-such-file.ludo", 0, RUN_FILES_BY_PATH, &interpreter);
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
    runner *r = run_open(PROGRAM, 0, RUN_FILES_BY_PATH, &told_engine);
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
    r = run_open(PROGRAM, 0, RUN_FILES_BY_PATH, &told_engine);
    LUDO_CHECK(!run_turn(r) && told.frames == 0 && told.reports_read == 1);
    LUDO_CHECK(finish(r) == 1 && told.stopped == 1);

    /* A program it cannot run is told of before there is a window. */
    memset(&told, 0, sizeof told);
    told.refuses = true;
    host = (ludo_platform){
        .now = SECOND,
    };
    r = run_open(PROGRAM, 0, RUN_FILES_BY_PATH, &told_engine);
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
    LUDO_CHECK(run("examples/rectangle/rectangle.ludo", 600, &compiled) == 0);
    LUDO_CHECK(host.entered == 600 && host.shown == 600 && host.open == 0);
}

LUDO_TEST_MAIN({
    check_edges();
    check_a_native_run();
    check_the_player_closes_the_window();
    check_late_turns();
    check_screens();
    check_jitter();
    check_a_screen_below_60();
    check_late_calls_of_a_fast_screen();
    check_a_slow_machine();
    check_a_hidden_tab();
    check_input_between_turns();
    check_endings();
    check_the_runner_drives_the_engine_it_is_given();
    check_a_compiled_run();
})
