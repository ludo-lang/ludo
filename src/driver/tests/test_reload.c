/* Saving a file changes the running game (#243, ch5 5): the runner and the compiler that
   players have, over the made-up host and clock. */
#include "../engine.h"
#include "../load.h"
#include "../report.h"
#include "../run.h"
#include "compiler/persist.h"
#include "ludo_compiler.h"
#include "made_up_host.h"
#include "test.h"

#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---- A program in files of its own ------------------------------------------------------- */

static char folder[256];

/* A file of the test's folder. The text is good until the fourth call after it. */
static const char *at(const char *name) {
    static char paths[4][512];
    static size_t next;
    char *out = paths[next++ % 4];
    (void)snprintf(out, sizeof paths[0], "%s/%s", folder, name);
    return out;
}

static void save(const char *name, const char *text) { LUDO_CHECK(save_file(at(name), text)); }

/* Plays on a fresh host. The first frame has not run. */
static runner *play(const engine *on) {
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .has_slots = true};
    return run_open(at("main.ludo"), 0, RUN_FILES_BY_PATH, on);
}

/* So many frames, as `ludo` waits for them. */
static void frames(runner *r, int count) {
    for (const int until = host.shown + count; host.shown < until && run_status(r) == 0;) {
        const bool goes_on = run_turn(r);
        LUDO_CHECK(goes_on);
        host.now += SECOND / 60 + 1;
    }
}

/* Long enough for a save to be seen and to have settled. */
enum { NOTICED = 30 };

static int finish(runner *r) {
    const int status = run_close(r);
    LUDO_CHECK(host.open == 0 && host.flushed == 1 && host.misused == 0);
    return status;
}

/* ---- What an edit changes ---------------------------------------------------------------- */

#define FRAME(body) "frame(screen: !Target, scratch: !Scratch)\n" body "end\n"
#define DRAW(paint)                                                                                \
    "  screen!.fill_rect({ position = $.vec2(x, 0.0), size = $.vec2(1.0, 1.0), paint = " paint     \
    " })\n"

static void check_an_edit_shows_and_the_state_is_kept(void) {
    save("main.ludo",
         "const SPEED: f32 = 1.0\nred := $.rgb8(255, 0, 0)\npersist x: !f32 = 100.0\n" FRAME(
             "  x! += SPEED\n" DRAW("red")));
    runner *r = play(&compiled);
    frames(r, 5);
    LUDO_CHECK(host.rect.position.x == 105.0f && host.rect.paint.color.r == 255);
    save("main.ludo",
         "const SPEED: f32 = 1000.0\nred := $.rgb8(7, 0, 0)\npersist x: !f32 = 0.0\n" FRAME(
             "  x! += SPEED\n" DRAW("red")));
    int steps = 0;
    for (; host.rect.paint.color.r == 255 && steps < NOTICED; steps++) {
        frames(r, 1);
    }
    LUDO_CHECK(host.rect.paint.color.r == 7);
    /* One slow step for each frame before the swap, and one fast one. */
    LUDO_CHECK(host.rect.position.x == 105.0f + (float)(steps - 1) + 1000.0f);
    LUDO_CHECK(finish(r) == 0);
}

/* Plays on until the picture is of another red than it was, or the save had time enough. */
static void until_red(runner *r, int red) {
    for (int i = 0; run_status(r) == 0 && host.rect.paint.color.r != red && i < NOTICED; i++) {
        frames(r, 1);
    }
    LUDO_CHECK(host.rect.paint.color.r == red);
}

/* A frame that draws in a red, and goes one to the right. */
#define GAME(red) "persist x: !f32 = 0.0\n" FRAME("  x! += 1.0\n" DRAW("$.rgb8(" red ", 0, 0)"))

/* ---- stderr ------------------------------------------------------------------------------ */

static char told[8192];
static int real_stderr;

static void listen(void) {
    (void)fflush(stderr);
    real_stderr = dup(STDERR_FILENO);
    LUDO_CHECK(freopen(at("stderr"), "wb", stderr) != NULL);
}

/* What came since, in told. How many lines. */
static int heard(void) {
    (void)fflush(stderr);
    (void)dup2(real_stderr, STDERR_FILENO);
    (void)close(real_stderr);
    FILE *file = fopen(at("stderr"), "rb");
    const size_t length = file != NULL ? fread(told, 1, sizeof told - 1, file) : 0;
    told[length] = '\0';
    if (file != NULL) {
        (void)fclose(file);
    }
    int lines = 0;
    for (const char *it = told; *it != '\0'; it++) {
        lines += *it == '\n' ? 1 : 0;
    }
    return lines;
}

/* ---- Which saves count ------------------------------------------------------------------- */

static void check_every_file_counts(void) {
    static const char uses[] = "use \"./shades.ludo\"\nuse \"paint\"\n" FRAME(
        "  x: f32 = 0.0\n" DRAW("$.rgb8(shades.RED + paint.MORE, 0, 0)"));
    char path[512];
    (void)snprintf(path, sizeof path, "%s/libs", folder);
    (void)mkdir(path, 0777);
    (void)snprintf(path, sizeof path, "%s/libs/paint", folder);
    (void)mkdir(path, 0777);
    save("libs/paint/paint.ludo",
         "library paint\nuse \"./more.ludo\"\npub const MORE: u8 = more.MORE\n");
    save("libs/paint/more.ludo", "pub const MORE: u8 = 0\n");
    save("shades.ludo", "pub const RED: u8 = 10\n");
    save("main.ludo", uses);
    runner *r = play(&compiled);
    frames(r, 1);
    LUDO_CHECK(host.rect.paint.color.r == 10);
    save("shades.ludo", "pub const RED: u8 = 20\n");
    until_red(r, 20);
    save("libs/paint/more.ludo", "pub const MORE: u8 = 1\n");
    until_red(r, 21);
    LUDO_CHECK(replace_file(at("shades.ludo"), "pub const RED: u8 = 30\n"));
    until_red(r, 31);

    /* A `use` that a save adds: its file is watched from then on, and before it is there. */
    (void)remove(at("deep.ludo")); /* what an earlier run left */
    listen();
    save("shades.ludo", "use \"./deep.ludo\"\npub const RED: u8 = deep.RED\n");
    frames(r, NOTICED);
    LUDO_CHECK(heard() >= 1);
    LUDO_CHECK(host.rect.paint.color.r == 31);
    save("deep.ludo", "pub const RED: u8 = 40\n");
    until_red(r, 41);
    save("deep.ludo", "pub const RED: u8 = 50\n");
    until_red(r, 51);
    LUDO_CHECK(run_reloaded(r).count == 5);

    /* One that the program no longer uses. */
    save("main.ludo", GAME("60"));
    until_red(r, 60);
    save("deep.ludo", "pub const RED: u8 = 70\n");
    frames(r, NOTICED);
    LUDO_CHECK(run_reloaded(r).count == 6);
    LUDO_CHECK(finish(r) == 0);
}

/* The first look finds half a file, and the program is not made of that. */
static void check_a_save_that_takes_its_time(void) {
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", "persist x: !f32");
    for (int i = 0; i < 10; i++) {
        frames(r, 5); /* less than the time between two looks */
        save("main.ludo", i % 2 == 0 ? "" : "persist x: !f32 = 0.0\nfra");
    }
    save("main.ludo", GAME("2"));
    until_red(r, 2);
    LUDO_CHECK(heard() == 0 && run_reloaded(r).count == 1);
    LUDO_CHECK(finish(r) == 0);
}

static void check_a_reload_is_timed(void) {
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, 20);
    LUDO_CHECK(run_reloaded(r).count == 0);
    const uint64_t saved = host.now;
    save("main.ludo", GAME("2"));
    until_red(r, 2);
    /* The clock went on by a step after the frame was shown. */
    LUDO_CHECK(run_reloaded(r).count == 1);
    LUDO_CHECK(run_reloaded(r).save_to_screen == host.now - (SECOND / 60 + 1) - saved);
    LUDO_CHECK(run_reloaded(r).save_to_screen < SECOND / 4);
    LUDO_CHECK(finish(r) == 0);
}

/* ---- Saves that cannot play --------------------------------------------------------------- */

static void check_what_cannot_play_leaves_the_old(void) {
    static const struct {
        const char *source;
        int lines;
        const char *says;
    } wrong[] = {
        {"persist x: !f32 = 0.0\nframe(", 1, "bootstrap:parse-syntax"},
        {"persist x: !f32 = true\n" FRAME("  y: i32 = 1.0\n"), 2, "main.ludo"},
        {"use \"./nowhere.ludo\"\n" GAME("9"), 1, "nowhere"},
        {"persist x: !f32 = 0.0\n" FRAME("  defer $.print(\"\")\n"), 1,
         "bootstrap:compile-unsupported"},
        {"", 1, "go on without a `frame`"},
        {"$.graphics.set_canvas($.graphics.Style.smooth)\n" GAME("9"), 1, "canvas's style"},
    };
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, 1);
    float x = 1.0f;
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        for (int again = 0; again < 2; again++) { /* once for each save, the same one too */
            listen();
            save("main.ludo", wrong[i].source);
            frames(r, 2 * NOTICED);
            x += (float)(2 * NOTICED);
            const int lines = heard();
            const bool right = lines >= 1 && strstr(told, wrong[i].says) != NULL &&
                               (lines == wrong[i].lines || i == 0);
            LUDO_CHECK(right);
            if (!right) {
                (void)fprintf(stderr, "case %zu told %d line(s):\n%s", i, lines, told);
            }
            LUDO_CHECK(host.rect.paint.color.r == 1 && host.rect.position.x == x);
        }
    }
    LUDO_CHECK(run_reloaded(r).count == 0);
    save("main.ludo", GAME("2"));
    until_red(r, 2);
    LUDO_CHECK(host.rect.position.x > x);
    LUDO_CHECK(finish(r) == 0);
}

/* ---- The banner (#244) --------------------------------------------------------------------- */

static bool banner_is(const char *place, const char *message) {
    char expected[1024];
    (void)snprintf(expected, sizeof expected, "%s\n%s\n", place, message);
    const bool is = strcmp(host.overlay, expected) == 0;
    if (!is) {
        (void)fprintf(stderr, "the banner is:\n%swant:\n%s", host.overlay, expected);
    }
    return is;
}

static void check_a_save_that_does_not_compile_shows_a_banner(void) {
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, NOTICED);
    LUDO_CHECK(host.overlay[0] == '\0');
    listen();
    save("main.ludo", "persist x: !f32 = 0.0\n\n" FRAME("  y: i32 = 1.0\n  z: i32 = true\n"));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 2);
    LUDO_CHECK(banner_is("main.ludo:4", "a float literal where an integer is expected: `1.0`"));
    save("main.ludo", GAME("2"));
    until_red(r, 2);
    LUDO_CHECK(host.overlay[0] == '\0');
    LUDO_CHECK(finish(r) == 0);
}

/* Each way a save can be refused, one after another: the banner is always the last one's. */
static void check_the_banner_says_why(void) {
    static const struct {
        const char *source; /* NULL: the file is gone */
        const char *place;
        const char *message;
    } refused[] = {
        {"persist x: !f32 = 0.0\nuse \"./nowhere.ludo\"\n" GAME("9"), "main.ludo:2\n", "nowhere"},
        {"persist x: !f32 = 0.0\n" FRAME("  defer $.print(\"\")\n"), "main.ludo:3\n", "defer"},
        {"", "main.ludo:1\n", "go on without a `frame`"},
        {NULL, "main.ludo\n", "cannot read"},
        {"\n\nn: u8 = 255\nm := n + 1\n" GAME("9"), "main.ludo:4\n", "overflow"},
        {"use \"paint\"\n" GAME("paint.MORE"), "libs/paint/paint.ludo:2\n", "`missing`"},
    };
    save("libs/paint/paint.ludo", "library paint\npub const MORE: u8 = missing\n");
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        if (refused[i].source != NULL) {
            save("main.ludo", refused[i].source);
        } else {
            LUDO_CHECK(remove_file(at("main.ludo")));
        }
        frames(r, NOTICED);
        const size_t length = strlen(refused[i].place); /* from the entry file's folder on */
        const bool right = strncmp(host.overlay, refused[i].place, length) == 0 &&
                           strstr(host.overlay, refused[i].message) != NULL;
        LUDO_CHECK(right);
        if (!right) {
            (void)fprintf(stderr, "case %zu shows:\n%s", i, host.overlay);
        }
    }
    LUDO_CHECK(heard() >= 6);
    save("libs/paint/paint.ludo",
         "library paint\npub const MORE: u8 = 2\n"); /* mended in another file than the entry */
    until_red(r, 2);
    LUDO_CHECK(host.overlay[0] == '\0');
    LUDO_CHECK(finish(r) == 0);
}

/* The program plays the same frames, with a refused save among them and without. */
static void check_the_program_cannot_see_the_banner(void) {
    uint64_t asked[2];
    for (int banner = 0; banner < 2; banner++) {
        save("main.ludo", "persist x: !f32 = 0.0\n" FRAME(
                              "  x! += 1.0\n  $.print(\"turn\")\n" DRAW("$.rgb8(1, 0, 0)")));
        runner *r = play(&compiled);
        frames(r, 5);
        listen();
        if (banner == 1) {
            save("main.ludo", "frame(");
        }
        frames(r, NOTICED);
        LUDO_CHECK((heard() > 0) == (banner == 1));
        LUDO_CHECK((host.overlay[0] != '\0') == (banner == 1));
        LUDO_CHECK(host.rect.position.x == (float)(5 + NOTICED));
        asked[banner] = host.asked;
        LUDO_CHECK(finish(r) == 0);
    }
    LUDO_CHECK(asked[0] == asked[1] && asked[0] != 0);
}

/* ch5 6.2.6, of a top level that did reach `persist`. */
static void check_a_top_level_that_faults(void) {
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", "persist more: !f32 = 7.0\npersist x: !f32 = 0.0\nx! = 5000.0\nmore! = x\n"
                      "$.print(\"reached\")\npersist big: !u8 = 255\nbig! += 1\n" FRAME(
                          "  x! += 1.0\n" DRAW("$.rgb8(9, 0, 0)")));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "\"kind\":\"overflow\",\"frame\":0") != NULL);
    LUDO_CHECK(strcmp(host.printed, "reached ") == 0);
    LUDO_CHECK(host.rect.paint.color.r == 1 && host.rect.position.x == (float)(1 + NOTICED));
    save("main.ludo", GAME("2"));
    until_red(r, 2);
    LUDO_CHECK(host.rect.position.x > (float)(1 + NOTICED) && host.rect.position.x < 100.0f);
    LUDO_CHECK(finish(r) == 0);
}

static void check_a_fault_after_a_reload_is_in_the_new_source(void) {
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, 10);
    listen();
    save("main.ludo", "fn up(n: u8) -> u8\n  n + 1\nend\n" FRAME("  _ = up(255)\n"));
    int turns = 0;
    for (; turns < NOTICED && run_turn(r); turns++) {
        host.now += SECOND / 60 + 1;
    }
    char expected[64];
    (void)snprintf(expected, sizeof expected, "\"frame\":%d", 10 + turns + 1); /* it goes on */
    LUDO_CHECK(heard() == 1 && strstr(told, "\"callee\":\"up\"") != NULL);
    LUDO_CHECK(strstr(told, "\"offset\":21,\"length\":5") != NULL);
    LUDO_CHECK(strstr(told, expected) != NULL);
    LUDO_CHECK(finish(r) == 1);
}

/* Until a save has been seen and its first frame faulted. */
static void until_over(runner *r) {
    for (int i = 0; i < NOTICED && run_turn(r); i++) {
        host.now += SECOND / 60 + 1;
    }
}

/* What a fault keeps of the values it saw is the new build's: a message that was worked out, from
   the text of an earlier build too, and the numbers. */
static void check_what_a_fault_keeps_after_a_reload(void) {
    save("main.ludo", "persist why: !string = \"of the first\"\n" GAME("1"));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", "persist why: !string = \"\"\nfn word() -> string\n  \"at top level\"\nend\n"
                      "$.panic(word())\n" GAME("9"));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "at top level") != NULL);
    LUDO_CHECK(strstr(told, "\"kind\":\"panic\",\"frame\":0") != NULL);
    LUDO_CHECK(host.rect.paint.color.r == 1);
    listen();
    save("main.ludo", "persist why: !string = \"\"\n" FRAME("  $.panic(why)\n"));
    until_over(r);
    LUDO_CHECK(heard() == 1 && strstr(told, "of the first") != NULL);
    LUDO_CHECK(strstr(told, "\"kind\":\"panic\"") != NULL && strstr(told, "at top") == NULL);
    LUDO_CHECK(finish(r) == 1);

    save("main.ludo", "persist left: !i32 = 40\n" GAME("1"));
    r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", "persist left: !i32 = 0\n" FRAME("  _ = left as u8 - 41\n"));
    until_over(r);
    LUDO_CHECK(heard() == 1 && strstr(told, "\"kind\":\"overflow\"") != NULL);
    LUDO_CHECK(strstr(told, "40") != NULL && strstr(told, "41") != NULL);
    LUDO_CHECK(finish(r) == 1);
}

/* ---- What `persist` keeps ----------------------------------------------------------------- */

static void check_each_declaration_by_name_and_type(void) {
    save("main.ludo",
         "persist a: !i32 = 1\npersist gone: !i32 = 1\npersist b: !$.vec2 = $.vec2(1.0, "
         "1.0)\npersist c: !i32 = 1\n" FRAME(
             "  a! = 11\n  b! = $.vec2(12.0, 13.0)\n  c! = 14\n  gone! = a\n"
             "  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    frames(r, 2);
    /* In another order, with one more, one fewer, and one that is of another type now. */
    save("main.ludo", "persist c: !u32 = 3\npersist b: !$.vec2 = $.vec2(2.0, 2.0)\n"
                      "persist new: !i8 = 5\npersist a: !i32 = 2\n"
                      "$.print(\"kept\") if a == 11 and b.x == 12.0 and b.y == 13.0\n"
                      "$.print(\"fresh\") if c == 3 and new == 5\n" FRAME(
                          "  x: f32 = 0.0\n" DRAW("$.rgb8(2, 0, 0)")));
    until_red(r, 2);
    LUDO_CHECK(strcmp(host.printed, "kept fresh ") == 0);
    /* What was dropped is new when it comes back. */
    save("main.ludo", "persist gone: !i32 = 4\n$.print(\"new\") if gone == 4\n" FRAME(
                          "  x: f32 = 0.0\n" DRAW("$.rgb8(3, 0, 0)")));
    until_red(r, 3);
    LUDO_CHECK(strcmp(host.printed, "kept fresh new ") == 0);
    LUDO_CHECK(finish(r) == 0);
}

/* #245: what is made of other types, down to an item of an array in a struct, is the same memory.
   One whose array has another length is fresh, and the one beside it is not. */
static void check_values_of_declared_types(void) {
#define GAME_TYPES(size)                                                                           \
    "type Phase = enum\n  title\n  dying(u32, $.vec2)\nend\n"                                      \
    "type Rock = struct\n  at: $.vec2\n  phase: Phase = Phase.title\nend\n"                        \
    "persist rocks: ![3]Rock = { [_] = { at = $.vec2(1.0, 2.0) } }\n"                              \
    "persist flags: ![" size "]bool = { [_] = false }\n"                                           \
    "fn left(r: Rock) -> u32\n  match r.phase do\n    title then\n      return 0\n    end\n"       \
    "    dying(n, at) then\n      return n + at.y as u32\n    end\n  end\nend\n"
    save("main.ludo",
         GAME_TYPES("4") FRAME("  rocks![2] = { at = $.vec2(7.0, 8.0), "
                               "phase = Phase.dying(40, $.vec2(0.0, 2.0)) }\n  flags![1] = true\n"
                               "  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    frames(r, 2);
    save("main.ludo", GAME_TYPES("4") "$.print(\"kept\") if left(rocks[2]) == 42 and flags[1]\n"
                                      "$.print(\"all\") if rocks[0].at.x == 1.0 and "
                                      "rocks[2].at.y == 8.0 and left(rocks[1]) == 0\n" FRAME(
                                          "  x: f32 = 0.0\n" DRAW("$.rgb8(2, 0, 0)")));
    until_red(r, 2);
    LUDO_CHECK(strcmp(host.printed, "kept all ") == 0);
    save("main.ludo",
         GAME_TYPES("5") "$.print(\"one\") if left(rocks[2]) == 42 and not flags[1]\n" FRAME(
             "  x: f32 = 0.0\n" DRAW("$.rgb8(3, 0, 0)")));
    until_red(r, 3);
    LUDO_CHECK(strcmp(host.printed, "kept all one ") == 0);
    LUDO_CHECK(finish(r) == 0);
}

static void check_text_of_earlier_builds(void) {
    static const char *const sources[] = {
        "persist first: !string = \"one\"\npersist last: !string = \"\"\nlast! = \"uno\"\n",
        ("persist first: !string = \"other\"\npersist last: !string = \"\"\n$.print(last)\n"
         "last! = \"due, and longer\"\n"),
        "persist first: !string = \"\"\npersist last: !string = "
        "\"\"\n$.print(first)\n$.print(last)\n",
    };
    char source[1024];
    runner *r = NULL;
    for (int i = 0; i < 12; i++) {
        const char *top = sources[i < 2 ? i : 2];
        (void)snprintf(source, sizeof source,
                       "%s" FRAME("  x: f32 = 0.0\n" DRAW("$.rgb8(%d, 0, 0)")), top, i + 1);
        save("main.ludo", source);
        if (i == 0) {
            r = play(&compiled);
        }
        until_red(r, i + 1);
        LUDO_CHECK(strncmp(host.printed,
                           i == 0   ? ""
                           : i == 1 ? "uno "
                                    : "one due, and longer ",
                           i == 0   ? 0
                           : i == 1 ? 4
                                    : 20) == 0);
        (void)memset(host.printed, 0, sizeof host.printed);
    }
    LUDO_CHECK(finish(r) == 0);
}

/* The code of a build that was replaced, or never came to play, is given back. */
static int code_areas(void) {
    char line[512];
    int count = 0;
    FILE *maps = fopen("/proc/self/maps", "r");
    while (maps != NULL && fgets(line, sizeof line, maps) != NULL) {
        count += strstr(line, " r-xp 00000000 00:00 0") != NULL && strchr(line, '[') == NULL;
    }
    if (maps != NULL) {
        (void)fclose(maps);
    }
    return count;
}

static void check_old_code_goes(void) {
    const int before = code_areas();
    save("main.ludo", GAME("0"));
    runner *r = play(&compiled);
    frames(r, 1);
    const int one = code_areas();
    char source[512];
    for (int i = 1; i <= 10; i++) {
        listen();
        save("main.ludo", "x: u8 = 255\ny := x + 1\n" GAME("0"));
        frames(r, NOTICED);
        LUDO_CHECK(heard() == 1 && code_areas() == one);
        (void)snprintf(source, sizeof source, GAME("%d"), i);
        save("main.ludo", source);
        until_red(r, i);
        LUDO_CHECK(code_areas() == one);
    }
    LUDO_CHECK(finish(r) == 0);
    LUDO_CHECK(code_areas() == before && one > before);
}

/* ---- Slots -------------------------------------------------------------------------------- */

/* The compiler takes no `extern` yet (#248), so this engine only looks at what it is given. */
static ludo_storage_id slots_seen[4];
static size_t slots_seen_count;

static void see_slots(const ludo_host_constants *constants, const ludo_checked_program *program) {
    for (size_t i = 0; i < constants->storage_slot_count; i++) {
        const ludo_storage_binding *slot = &constants->storage_slots[i];
        LUDO_CHECK(ludo_storage_of(constants, program, slot->decl) == slot->id);
        slots_seen[i] = slot->id;
    }
    slots_seen_count = constants->storage_slot_count;
}

static const ludo_checked_program *seen;

static ludo_interp_status see_open(const ludo_checked_program *program, void **out) {
    seen = program;
    *out = &seen;
    return LUDO_INTERP_OK;
}

static ludo_interp_status see_start(void *run, const ludo_host *to,
                                    const ludo_host_constants *constants) {
    (void)run;
    (void)to;
    see_slots(constants, seen);
    return LUDO_INTERP_OK;
}

static ludo_interp_status see_reload(void *run, const ludo_checked_program *program,
                                     const ludo_host_constants *constants, ludo_diagnostic *why) {
    (void)run;
    (void)why;
    see_slots(constants, program);
    return LUDO_INTERP_OK;
}

static ludo_interp_status see_frame(void *run, const ludo_frame_input *input) {
    (void)run;
    (void)input;
    return LUDO_INTERP_OK;
}

static bool see_report(void *run, ludo_diagnostic *out) {
    (void)run;
    (void)out;
    return false;
}

static void see_stop(void *run) { (void)run; }

static const engine seeing = {.name = "seeing",
                              .open = see_open,
                              .start = see_start,
                              .frame = see_frame,
                              .reload = see_reload,
                              .report = see_report,
                              .stop = see_stop};

/* A slot opened again would be read from the disk again, and lose what is not there yet. */
static void check_slots_are_opened_once(void) {
    save("main.ludo", "extern storage best\nextern storage save\n" FRAME(""));
    runner *r = play(&seeing);
    LUDO_CHECK(slots_seen_count == 2 && slots_seen[0] == 1 && slots_seen[1] == 2);
    save("main.ludo", "extern storage third\nextern storage save\nextern storage best\n" FRAME(""));
    frames(r, NOTICED);
    LUDO_CHECK(slots_seen_count == 3 && slots_seen[0] == 3);
    LUDO_CHECK(slots_seen[1] == 2 && slots_seen[2] == 1 && host.slots_opened == 3);
    LUDO_CHECK(finish(r) == 0);
}

/* ---- The structure of a type --------------------------------------------------------------- */

/* The types that have no layout yet (#245), as two programs' checkers have them. */
static bool same(const char *before, const char *after) {
    const char *const sources[] = {before, after};
    loaded_program loaded[2];
    const ludo_checked_program *checked[2] = {NULL, NULL};
    ludo_type_id types[2] = {0, 0};
    for (size_t i = 0; i < 2; i++) {
        char source[1024];
        (void)snprintf(source, sizeof source, "%s\n" FRAME(""), sources[i]);
        save("types.ludo", source);
        LUDO_CHECK(load_and_check(at("types.ludo"), NULL, &loaded[i], &checked[i]) == 0);
        LUDO_CHECK(checked[i] != NULL);
        LUDO_CHECK(print_diagnostics(loaded[i].session, checked[i]->diagnostics,
                                     checked[i]->diagnostic_count));
        LUDO_CHECK(checked[i]->diagnostic_count == 0);
        for (ludo_node_id it = 1; checked[i] != NULL && it < checked[i]->ast.count; it++) {
            if (checked[i]->ast.nodes[it].kind == LUDO_AST_PERSIST) {
                types[i] = checked[i]->facts[it].type;
                LUDO_CHECK(checked[i]->facts[it].state == LUDO_CHECK_CHECKED);
            }
        }
    }
    const bool is = ludo_same_structure(checked[0], types[0], checked[1], types[1]);
    LUDO_CHECK(ludo_same_structure(checked[1], types[1], checked[0], types[0]) == is);
    unload_program(&loaded[0]);
    unload_program(&loaded[1]);
    return is;
}

#define ROCK(fields) "type Rock = struct\n" fields "end\n"
#define ROCKS "persist rocks: ![2]?Rock = { [_] = none }\n"

static void check_structures(void) {
    static const char rock[] = ROCK("  at: $.vec2\n  hp: i32 = 3\n") ROCKS;
    static const char sum[] = "type Kind = enum\n  none_yet\n  hurt(i32, f32)\nend\n"
                              "persist kind: !Kind = Kind.none_yet\n";
    LUDO_CHECK(same(rock, rock) && same(sum, sum));
    /* Neither where it is declared, nor a default, nor what else there is. */
    LUDO_CHECK(same(rock, "type Ship = struct\n  n: u8\nend\nconst N: i32 = 1\n" ROCK(
                              "  at: $.vec2\n  hp: i32 = 99\n") ROCKS));
    LUDO_CHECK(!same(rock, ROCK("  at: $.vec2\n  hp: i32 = 3\n  spin: f32\n") ROCKS));
    LUDO_CHECK(!same(rock, ROCK("  at: $.vec2\n") ROCKS));
    LUDO_CHECK(!same(rock, ROCK("  hp: i32 = 3\n  at: $.vec2\n") ROCKS));
    LUDO_CHECK(!same(rock, ROCK("  at: $.vec2\n  health: i32 = 3\n") ROCKS));
    LUDO_CHECK(!same(rock, ROCK("  at: $.vec2\n  hp: u32 = 3\n") ROCKS));
    LUDO_CHECK(!same(rock, "#align(16)\n" ROCK("  at: $.vec2\n  hp: i32 = 3\n") ROCKS));
    LUDO_CHECK(!same(
        rock, ROCK("  at: $.vec2\n  hp: i32 = 3\n") "persist rocks: ![3]?Rock = { [_] = none }\n"));
    /* An #align by what it is worth, not by how it is written: here the second moves q, and
       leaves the whole struct's size and alignment as they were. */
#define PACKED(name, n)                                                                            \
    "const " name ": usize = " n "\n#align(" name ")\ntype In = struct\n  n: u8\nend\n"            \
    "type Out = struct\n  p: u64\n  own: In\n  q: u8\nend\npersist o: ![2]Out = { [_] = "          \
    "{ p = 1, own = { n = 2 }, q = 3 } }\n"
    LUDO_CHECK(!same(PACKED("N", "1"), PACKED("N", "4")));
    LUDO_CHECK(same(PACKED("N", "4"), PACKED("M", "2 * 2")));
    /* A struct inside a struct. */
    LUDO_CHECK(!same("type In = struct\n  n: u8\nend\n" ROCK("  inner: In\n") ROCKS,
                     "type In = struct\n  m: u8\nend\n" ROCK("  inner: In\n") ROCKS));
    LUDO_CHECK(!same(sum, "type Kind = enum\n  none_yet\n  hurt(i32, i32)\nend\n"
                          "persist kind: !Kind = Kind.none_yet\n"));
    LUDO_CHECK(!same(sum, "type Kind = enum\n  hurt(i32, f32)\n  none_yet\nend\n"
                          "persist kind: !Kind = Kind.none_yet\n"));
    LUDO_CHECK(!same(sum, "type Kind = enum\n  none_yet\n  hurt(i32)\nend\n"
                          "persist kind: !Kind = Kind.none_yet\n"));
    LUDO_CHECK(!same("persist t: !TextBuf[8] = {}\n", "persist t: !TextBuf[9] = {}\n"));
    LUDO_CHECK(!same("type M = distinct numeric f32\npersist t: !M = 1.0 as M\n",
                     "persist t: !f32 = 1.0\n"));
}

int main(int argc, char **argv) {
    if (!ludo_compiler_runs_here()) {
        (void)puts("skipped: only compiled code is reloaded, and there is no generator here");
        return 0;
    }
    (void)snprintf(folder, sizeof folder, "%s.files", argc > 0 ? argv[0] : "test_reload");
    (void)mkdir(folder, 0777);
    check_an_edit_shows_and_the_state_is_kept();
    check_every_file_counts();
    check_a_save_that_takes_its_time();
    check_a_reload_is_timed();
    check_what_cannot_play_leaves_the_old();
    check_a_save_that_does_not_compile_shows_a_banner();
    check_the_banner_says_why();
    check_the_program_cannot_see_the_banner();
    check_a_top_level_that_faults();
    check_a_fault_after_a_reload_is_in_the_new_source();
    check_what_a_fault_keeps_after_a_reload();
    check_each_declaration_by_name_and_type();
    check_values_of_declared_types();
    check_text_of_earlier_builds();
    check_old_code_goes();
    check_slots_are_opened_once();
    check_structures();
    if (ludo_test_failures != 0) {
        (void)fprintf(stderr, "%d check(s) failed\n", ludo_test_failures);
        return 1;
    }
    (void)puts("ok");
    return 0;
}
