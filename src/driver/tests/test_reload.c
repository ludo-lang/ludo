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
    return run_open(at("main.ludo"), NULL, 0, RUN_FILES_BY_PATH, on);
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

/* ch4 8.1: its folder is made after the save that uses it, with nothing saved after that. */
static void check_a_library_that_comes_later(void) {
    char path[512];
    (void)remove(at("libs/later/later.ludo")); /* what an earlier run left */
    (void)remove(at("libs/later/notes.txt"));
    (void)snprintf(path, sizeof path, "%s/libs/later", folder);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/libs", folder);
    (void)mkdir(path, 0777);
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", "use \"later\"\n" GAME("later.RED"));
    frames(r, NOTICED);
    LUDO_CHECK(heard() >= 1 && host.rect.paint.color.r == 1);
    (void)snprintf(path, sizeof path, "%s/libs/later", folder);
    LUDO_CHECK(mkdir(path, 0777) == 0);
    listen();
    frames(r, NOTICED); /* a folder that is empty for a while */
    (void)heard();
    save("libs/later/later.ludo", "library later\npub const RED: u8 = 2\n");
    until_red(r, 2);

    /* Nothing is missing now, so what else goes on in the folders is no save. */
    const size_t count = run_reloaded(r).count;
    save("libs/later/notes.txt", "to do");
    frames(r, NOTICED);
    LUDO_CHECK(run_reloaded(r).count == count);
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
    int played = 0;
    for (; played < NOTICED && run_turn(r) && run_status(r) == 0; played++) {
        host.now += SECOND / 60 + 1;
    }
    char expected[64];
    (void)snprintf(expected, sizeof expected, "\"frame\":%d", 10 + played + 1); /* it goes on */
    LUDO_CHECK(heard() == 1 && strstr(told, "\"callee\":\"up\"") != NULL);
    LUDO_CHECK(strstr(told, "\"offset\":21,\"length\":5") != NULL);
    LUDO_CHECK(strstr(told, expected) != NULL);
    LUDO_CHECK(finish(r) == 1);
}

/* Until a save has been seen and its first frame faulted. */
static void until_over(runner *r) {
    for (int i = 0; i < NOTICED && run_turn(r) && run_status(r) == 0; i++) {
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

/* ---- A fault pauses (#250) ------------------------------------------------------------------- */

/* So many turns of a run that is paused, or comes to be. */
static void turns(runner *r, int count) {
    for (int i = 0; i < count; i++) {
        LUDO_CHECK(run_turn(r));
        host.now += SECOND / 60 + 1;
    }
}

static bool shows_text(const char *text) {
    const bool is = strstr(host.overlay, text) != NULL;
    if (!is) {
        (void)fprintf(stderr, "over the picture is:\n%sand not:\n%s\n", host.overlay, text);
    }
    return is;
}

/* Faults on the fourth frame, after it has written `persist`. */
#define SHARE(body)                                                                                \
    "persist left: !i32 = 3\npersist x: !f32 = 0.0\nfn share(n: i32) -> i32\n  " body              \
    "\nend\n" FRAME("  x! += 1.0\n  _ = share(left)\n  left! -= 1\n" DRAW("$.rgb8(1, 0, 0)"))

static void check_a_fault_pauses_and_a_fix_goes_on(void) {
    save("main.ludo", SHARE("12 / n"));
    runner *r = play(&compiled);
    listen();
    turns(r, 3);
    LUDO_CHECK(host.shown == 3 && host.overlay[0] == '\0' && host.keeps_picture);
    LUDO_CHECK(host.freed == 0);
    turns(r, 10);
    /* Shown at once, printed once, saved once, and no frame ran after it. */
    LUDO_CHECK(heard() == 1 && strstr(told, "\"kind\":\"divide-by-zero\",\"frame\":4") != NULL);
    LUDO_CHECK(host.shown == 3 && host.shown_again == 10 && host.flushed == 1);
    LUDO_CHECK(host.freed == 1); /* the pointer is the player's again (ch6 6.4.11.4) */
    LUDO_CHECK(host.rect.position.x == 3.0f && run_status(r) == 1);
    LUDO_CHECK(shows_text("\nmain.ludo:4\ninteger divide by zero: 12 / 0\n"));
    LUDO_CHECK(shows_text("\nleft = 12, right = 0\nshare, called at main.ludo:8\n"));
    LUDO_CHECK(shows_text("F5"));
    /* `persist` as the faulting frame left it: x is 4 and left is 0. */
    save("main.ludo", SHARE("12 + n"));
    turns(r, NOTICED);
    LUDO_CHECK(host.overlay[0] == '\0' && run_status(r) == 0 && host.shown > 3);
    LUDO_CHECK(host.rect.position.x == 4.0f + (float)(host.shown - 3));
    LUDO_CHECK(run_reloaded(r).count == 1 && host.restarted == 0);
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);
}

/* ch5 6.1.9: a pause like any other, whose chain is short enough to read. */
static void check_calls_without_an_end_pause(void) {
#define STEPS(end)                                                                                 \
    "persist x: !f32 = 0.0\nfn step(n: i32) -> i32\n  return n if " end                            \
    "\n  step(n + 1)\nend\n" FRAME("  x! += 1.0\n  _ = step(0)\n" DRAW("$.rgb8(1, 0, 0)"))
    save("main.ludo", STEPS("n < 0"));
    runner *r = play(&compiled);
    listen();
    turns(r, 5);
    LUDO_CHECK(heard() == 1 && strstr(told, "\"kind\":\"call-depth\",\"frame\":1") != NULL);
    LUDO_CHECK(shows_text("\nmain.ludo:4\nno memory is left to call step: "));
    LUDO_CHECK(shows_text("\nstep, called at main.ludo:4 (8 times)\n"));
    LUDO_CHECK(shows_text(" more calls\nstep, called at main.ludo:4 (7 times)\n"
                          "step, called at main.ludo:8\n"));
    LUDO_CHECK(host.shown == 0 && run_status(r) == 1);
    save("main.ludo", STEPS("n == 9"));
    turns(r, NOTICED);
    LUDO_CHECK(host.overlay[0] == '\0' && run_status(r) == 0 && host.shown > 0);
    LUDO_CHECK(host.rect.position.x == 1.0f + (float)host.shown);
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);
#undef STEPS
}

/* Each save that is no fix leaves the pause and the state of the fault as they were, also one whose
   top level wrote `persist` before it faulted (ch5 6.2.6). */
static void check_a_save_that_is_no_fix(void) {
    save("main.ludo", SHARE("12 / n"));
    runner *r = play(&compiled);
    listen();
    turns(r, 4);
    (void)heard();
    listen();
    save("main.ludo", SHARE("12 + m"));
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "`m`") != NULL && run_status(r) == 1);
    LUDO_CHECK(shows_text("does not play\nmain.ludo:4\n") && shows_text("`m`"));
    LUDO_CHECK(shows_text("\n\nmain.ludo:4\ninteger divide by zero: 12 / 0\n")); /* still */
    listen();
    save("main.ludo", "persist left: !i32 = 3\npersist x: !f32 = 0.0\nx! = 500.0\nleft! = 9\n"
                      "none: [1]u8 = { 0 }\nat: usize = left as usize\n_ = none[at]\n" FRAME(""));
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && shows_text("\nmain.ludo:7\nthe index 9 is out of bounds"));
    LUDO_CHECK(shows_text("integer divide by zero: 12 / 0\n"));
    LUDO_CHECK(host.shown == 3 && run_status(r) == 1);
    save("main.ludo", SHARE("12 + n"));
    turns(r, NOTICED);
    LUDO_CHECK(host.overlay[0] == '\0');
    LUDO_CHECK(host.rect.position.x == 4.0f + (float)(host.shown - 3));
    /* It can fault again, and is told of again. */
    listen();
    save("main.ludo", SHARE("12 / 0"));
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && run_status(r) == 1 && shows_text("\nleft = 12, right = 0\n"));
    LUDO_CHECK(host.flushed == 2);
    host.flushed = 1;
    LUDO_CHECK(finish(r) == 1);
}

/* No frame has run, so there is no state to go on from: a fix starts the program, and every
   initialiser runs, also those the first one never came to. */
static void check_a_fault_before_the_first_frame(void) {
#define LATE(index)                                                                                \
    "persist early: !i32 = 1\nearly! = 2\n$.print(\"up\")\nthree: [3]i32 = { 1, 2, 3 }\n"          \
    "fn pick(xs: []i32, i: usize) -> i32\n  xs[i]\nend\n_ = pick(three, " index ")\n"              \
    "persist late: !f32 = 40.0\nearly! += 1\n$.print(\"on\") if early == 3\n" FRAME(               \
        "  x: f32 = late\n" DRAW("$.rgb8(1, 0, 0)"))
    save("main.ludo", LATE("3"));
    listen();
    runner *r = play(&compiled);
    LUDO_CHECK(host.open == 1);
    turns(r, 5);
    LUDO_CHECK(heard() == 1 && strstr(told, "\"frame\":0") != NULL);
    LUDO_CHECK(host.shown == 0 && host.shown_again == 5 && run_status(r) == 1);
    LUDO_CHECK(shows_text("the index 3 is out of bounds: the length is 3\nindex = 3, length = 3\n"
                          "pick, called at main.ludo:8\n"));
    /* One that faults elsewhere, one that does not compile, one that cannot be compiled yet. */
    listen();
    save("main.ludo", LATE("4"));
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && shows_text("the index 4 is") && !strstr(host.overlay, "index 3"));
    LUDO_CHECK(shows_text("Paused: save a fix"));
    listen();
    save("main.ludo", LATE("true"));
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && shows_text("the last save does not play"));
    LUDO_CHECK(shows_text("the index 4 is"));
    listen();
    save("main.ludo", GAME("9") "fn later()\n  defer $.print(\"\")\nend\nlater()\n");
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && shows_text("defer") && shows_text("the index 4 is"));
    LUDO_CHECK(host.shown == 0);
    save("main.ludo", LATE("0"));
    turns(r, NOTICED);
    LUDO_CHECK(host.shown > 0 && host.rect.position.x == 40.0f && host.overlay[0] == '\0');
    LUDO_CHECK(strcmp(host.printed, "up up up on ") == 0);
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);
}

/* ---- F5 (#250) ---------------------------------------------------------------------------- */

static void press_f5(runner *r) {
    host.f5 = true;
    turns(r, 1);
}

static void check_f5_starts_again(void) {
    save("main.ludo", "persist x: !f32 = 0.0\n$.print(\"top\")\n" FRAME(
                          "  x! += 1.0\n" DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    turns(r, 5);
    LUDO_CHECK(host.rect.position.x == 5.0f && host.restarted == 0);
    press_f5(r);
    LUDO_CHECK(host.rect.position.x == 6.0f);
    turns(r, 1);
    LUDO_CHECK(host.rect.position.x == 1.0f && host.restarted == 1);
    LUDO_CHECK(strcmp(host.printed, "top top ") == 0);
    turns(r, 3); /* held, it is one press */
    host.f5 = false;
    turns(r, 3);
    LUDO_CHECK(host.rect.position.x == 7.0f && host.restarted == 1 && host.shown == 13);
    LUDO_CHECK(host.open == 1 && host.flushed == 0);
    LUDO_CHECK(finish(r) == 0);
}

/* ch6 6.4.7.4: a save keeps it, and F5 does not; both run top level again, so what is set there
   counts again. */
static void check_whose_the_keyboard_is(void) {
    save("main.ludo",
         "x := 0.0 as f32\n$.input.set_keyboard_player(none)\n" FRAME(DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    turns(r, 2);
    LUDO_CHECK(host.keyboard_player == LUDO_NO_PLAYER);
    host.keyboard_player = 2; /* as a frame of the program may have left it */
    press_f5(r);
    host.f5 = false;
    turns(r, 2);
    LUDO_CHECK(host.restarted == 1 && host.keyboard_player == LUDO_NO_PLAYER);
    host.keyboard_player = 2;
    save("main.ludo",
         "x := 1.0 as f32\n$.input.set_keyboard_player(none)\n" FRAME(DRAW("$.rgb8(1, 0, 0)")));
    turns(r, NOTICED);
    LUDO_CHECK(run_reloaded(r).count == 1 && host.keyboard_player == LUDO_NO_PLAYER);
    save("main.ludo", "x := 0.0 as f32\n" FRAME(DRAW("$.rgb8(0, 1, 0)")));
    turns(r, NOTICED);
    LUDO_CHECK(run_reloaded(r).count == 2 && host.keyboard_player == LUDO_NO_PLAYER);
    press_f5(r);
    host.f5 = false;
    turns(r, 2);
    LUDO_CHECK(host.restarted == 2 && host.keyboard_player == 0);
    LUDO_CHECK(finish(r) == 0);
}

static void check_f5_after_a_fault(void) {
    save("main.ludo", SHARE("12 / n"));
    runner *r = play(&compiled);
    listen();
    turns(r, 10);
    press_f5(r);
    host.f5 = false;
    turns(r, 1);
    LUDO_CHECK(run_status(r) == 0 && host.overlay[0] == '\0' && host.rect.position.x == 1.0f);
    turns(r, 10); /* and the same fault comes again, on the same frame */
    LUDO_CHECK(heard() == 2 && run_status(r) == 1 && host.shown == 6);
    const char *first = strstr(told, "\"frame\":4");
    LUDO_CHECK(first != NULL && strstr(first + 1, "\"frame\":4") != NULL);
    /* A save that does not play stays unplayed, and said. */
    listen();
    save("main.ludo", "frame(");
    turns(r, NOTICED);
    press_f5(r);
    host.f5 = false;
    turns(r, 2);
    LUDO_CHECK(heard() >= 1 && run_status(r) == 0 && host.rect.position.x == 2.0f);
    LUDO_CHECK(strncmp(host.overlay, "main.ludo:1\n", 12) == 0);
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);
}

/* An assert's condition and message, and a text longer than the message has room for. */
static void check_the_report_is_whole(void) {
    save("main.ludo",
         "fn check(n: u8)\n  $.assert(n < 9, \"too many rocks\")\nend\n" FRAME("  check(9)\n"));
    runner *r = play(&compiled);
    listen();
    turns(r, 2);
    LUDO_CHECK(heard() == 1 && shows_text("\nmain.ludo:2\nassert failed: too many rocks\nn < 9\n"
                                          "check, called at main.ludo:5\n"));
    LUDO_CHECK(finish(r) == 1);
    /* A message with values in it, from a buffer that is gone by the time it is shown. */
    save("main.ludo",
         "fn check(n: u8)\n  room: ![40]u8 = { [_] = 0 }\n"
         "  $.assert(n < 9, format(room!, \"expected under 9, got {}\", n))\nend\n" FRAME(
             "  check(12)\n"));
    r = play(&compiled);
    listen();
    turns(r, 2);
    LUDO_CHECK(heard() == 1 && shows_text("\nassert failed: expected under 9, got 12\nn < 9\n"));
    LUDO_CHECK(finish(r) == 1);
    char text[401];
    char source[1024];
    memset(text, 'm', sizeof text - 1);
    text[sizeof text - 1] = '\0';
    (void)snprintf(source, sizeof source, FRAME("  $.panic(\"%s\")\n"), text);
    save("main.ludo", source);
    r = play(&compiled);
    listen();
    turns(r, 2);
    LUDO_CHECK(heard() == 1 && shows_text("\npanic: mmm") && shows_text(text));
    LUDO_CHECK(finish(r) == 1);
    /* A function that calls itself is one line, so that what called it first is seen too. */
    save("main.ludo",
         "fn down(n: i32) -> i32\n  return 1 / n if n == 0\n  down(n - 1)\nend\n" FRAME(
             "  _ = down(3000)\n"));
    r = play(&compiled);
    listen();
    turns(r, 2);
    (void)heard(); /* longer than told */
    LUDO_CHECK(shows_text("\ndown, called at main.ludo:3 (3000 times)\n"
                          "down, called at main.ludo:6\n"));
    LUDO_CHECK(finish(r) == 1);
}

static void check_a_frame_limit_and_the_window(void) {
    save("main.ludo", SHARE("12 / n"));
    listen();
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX};
    LUDO_CHECK(run(at("main.ludo"), NULL, 60, &compiled) == 1);
    LUDO_CHECK(heard() == 1 && host.shown == 3 && host.shown_again == 0 && !host.keeps_picture);
    LUDO_CHECK(host.entered == 4 && host.open == 0 && host.flushed == 1);
    listen();
    save("main.ludo", LATE("3"));
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX};
    LUDO_CHECK(run(at("main.ludo"), NULL, 60, &compiled) == 1);
    LUDO_CHECK(heard() == 1 && host.shown == 0 && host.entered == 0 && host.shown_again == 0);
    /* The interpreter has no pause, with no limit either, and no F5. */
    listen();
    save("main.ludo", SHARE("12 / n"));
    runner *r = play(&interpreter);
    host.f5 = true;
    turns(r, 3);
    LUDO_CHECK(!run_turn(r) && host.shown_again == 0 && host.restarted == 0 && !host.keeps_picture);
    LUDO_CHECK(heard() == 1 && finish(r) == 1);
    /* Closing the window of a paused program. */
    listen();
    r = play(&compiled);
    turns(r, 10);
    host.close_requested = true;
    LUDO_CHECK(!run_turn(r) && !run_turn(r));
    LUDO_CHECK(heard() == 1 && finish(r) == 1);
    /* A top level with no frame has no window to leave open. */
    listen();
    save("main.ludo", "n: u8 = 255\n_ = n + 1\n");
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .misused = -1};
    LUDO_CHECK(run(at("main.ludo"), NULL, 0, &compiled) == 1);
    LUDO_CHECK(heard() == 1 && host.shown_again == 0 && host.open == 0);
}

/* ---- What the host cannot draw (#171) -------------------------------------------------------- */

/* On a line of its own, below one that the host can do. */
#define MULTIPLY(more)                                                                             \
    "persist x: !f32 = 0.0\n" FRAME(                                                               \
        "  x! += 1.0\n" DRAW("$.rgb8(9, 0, 0)") more                                               \
        "  screen!.fill_rect({ position = $.vec2(x, 0.0), size = $.vec2(1.0, 1.0),\n"              \
        "    paint = $.rgb8(8, 0, 0), blend = $.graphics.Blend.multiply })\n")
#define CANNOT "this build cannot do this yet: fill_rect with the multiply blend"

/* Whether what was told is at MULTIPLY("")'s last call. */
static bool told_at_the_call(void) {
    static const char source[] = MULTIPLY("");
    const char *call = source;
    for (const char *it = source; it != NULL; it = strstr(it + 1, "screen!.fill_rect")) {
        call = it;
    }
    char offset[40];
    (void)snprintf(offset, sizeof offset, "\"offset\":%zu,", (size_t)(call - source));
    return strstr(told, offset) != NULL;
}

/* It is no fault, and waits for a fix as one does: the state is what the frame left. */
static void check_what_the_host_cannot_draw_pauses(void) {
    save("main.ludo", GAME("1"));
    runner *r = play(&compiled);
    frames(r, 5);
    listen();
    save("main.ludo", MULTIPLY(""));
    turns(r, NOTICED);
    const int shown = host.shown;
    LUDO_CHECK(heard() == 1 && strstr(told, "bootstrap:run-unsupported") != NULL);
    LUDO_CHECK(told_at_the_call() && run_status(r) == 1);
    LUDO_CHECK(shows_text("Paused: save a fix, or F5 to restart\nmain.ludo:5\n" CANNOT "\n"));
    LUDO_CHECK(host.shown_again > 0 && host.flushed == 1);
    LUDO_CHECK(host.rect.position.x == (float)shown + 1.0f); /* one frame ran, and is not shown */
    /* No fix: said again, at its new place. */
    listen();
    save("main.ludo", MULTIPLY("\n"));
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && shows_text("restart\nmain.ludo:6\n" CANNOT "\n"));
    LUDO_CHECK(host.rect.position.x == (float)shown + 2.0f && run_status(r) == 1);
    /* A save that does not compile is told of too, and the pause's own text stays. */
    listen();
    save("main.ludo", "frame(");
    turns(r, NOTICED);
    LUDO_CHECK(heard() >= 1 && shows_text("does not play\nmain.ludo:1\n"));
    LUDO_CHECK(shows_text("\n\nmain.ludo:6\n" CANNOT "\n"));
    save("main.ludo", GAME("2"));
    turns(r, NOTICED);
    LUDO_CHECK(run_status(r) == 0 && host.overlay[0] == '\0' && host.rect.paint.color.r == 2);
    LUDO_CHECK(host.rect.position.x == (float)host.shown + 2.0f && host.restarted == 0);
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);
}

static void check_what_the_host_cannot_draw_and_f5(void) {
    save("main.ludo", MULTIPLY(""));
    runner *r = play(&compiled);
    listen();
    turns(r, 5);
    press_f5(r);
    host.f5 = false;
    turns(r, 5);
    LUDO_CHECK(heard() == 2 && run_status(r) == 1 && host.restarted == 1);
    LUDO_CHECK(host.shown == 0 && host.rect.position.x == 1.0f);
    host.flushed = 0;
    (void)run_close(r);
    /* With nobody there to mend it, and in the interpreter, which cannot reload, it ends. */
    const engine *const engines[] = {&compiled, &interpreter};
    for (size_t i = 0; i < 2; i++) {
        listen();
        host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX};
        LUDO_CHECK(run(at("main.ludo"), NULL, 60, engines[i]) == 1);
        LUDO_CHECK(heard() == 1 && told_at_the_call());
        LUDO_CHECK(host.entered == 1 && host.shown == 1 && host.shown_again == 0);
        LUDO_CHECK(host.open == 0 && host.flushed == 1);
    }
}

static bool printed_is(const char *expected) {
    const bool is = strcmp(host.printed, expected) == 0;
    if (!is) {
        (void)fprintf(stderr, "printed: %s\nand not: %s\n", host.printed, expected);
    }
    return is;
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

/* #247: a List goes on with the items it has, in other Lists and in what else holds one. One of
   items of another type is fresh. */
#define LISTS(item)                                                                                \
    "type Bag = struct\n  n: i32\n  items: List[i32]\nend\n"                                       \
    "persist bags: !List[Bag] = List.from(heap, { { n = 1, items = List.from(heap, { 1 }) },\n"    \
    "  { n = 2, items = List.from(heap, { 2 }) }, { n = 3, items = List.from(heap, { 3 }) } })\n"  \
    "persist spare: !List[Bag] = List.from(heap, {})\n"                                            \
    "persist maybe: !?List[i32] = some(List.from(heap, { 4, 5 }))\n"                               \
    "persist flat: !List[" item "] = List.from(heap, { 1, 2 })\n"                                  \
    "persist name: !TextBuf[8] = {}\npersist turn: !i32 = 0\n"
#define MORE_LISTS                                                                                 \
    "  turn! += 1\n  bags![0].items.push(turn) rescue return\n"                                    \
    "  bags![1].items.push(-turn) rescue return\n  flat!.push(9) rescue return\n"                  \
    "  if turn == 3 then\n    bag := bags!.swap_remove(2)\n    spare!.push(bag) rescue return\n"   \
    "  end\n  name!.clear()\n  name!.append(\"rocks\")\n  x: f32 = 0.0\n"
#define SAYS_WHAT_IS_KEPT                                                                          \
    "fn total(xs: []i32) -> i32\n  n: i32 = 0\n  for x in xs do\n    n += x\n  end\n  n\nend\n"    \
    "sum := turn * (turn + 1) / 2\n$.print(\"kept\") if bags.len == 2 and "                        \
    "total(bags[0].items) == 1 + sum and total(bags[1].items) == 2 - sum\n"                        \
    "$.print(\"flat\") if flat.len as i32 == turn + 2\n"                                           \
    "$.print(\"moved\") if spare.len == 1 and spare[0].n == 3 and spare[0].items[0] == 3\n"        \
    "if held := maybe?.len then\n  $.print(\"some\") if held == 2\nend\n"                          \
    "$.print(\"name\") if name.len == 5\n"

static void check_lists_go_on(void) {
    save("main.ludo", LISTS("i32") FRAME(MORE_LISTS DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    frames(r, 500);
    save("main.ludo", LISTS("i32") SAYS_WHAT_IS_KEPT FRAME(MORE_LISTS DRAW("$.rgb8(2, 0, 0)")));
    until_red(r, 2);
    LUDO_CHECK(strcmp(host.printed, "kept flat moved some name ") == 0);
    frames(r, 500);
    save("main.ludo", LISTS("u8") SAYS_WHAT_IS_KEPT FRAME(MORE_LISTS DRAW("$.rgb8(3, 0, 0)")));
    until_red(r, 3);
    LUDO_CHECK(strcmp(host.printed, "kept flat moved some name kept moved some name ") == 0);
    LUDO_CHECK(finish(r) == 0);
}

/* ch5 6.2.6: a top level that wrote in Lists, grew them, emptied them and then faulted. */
static void check_a_top_level_that_faults_in_the_middle_of_lists(void) {
    static const char spoils[] =
        "bags![0].items[0] = 77\nbags![0].items.push(5) rescue $.panic(\"\")\n"
        "bags![1].items.truncate(0)\n"
        "fn spoil(bags: !List[Bag], spare: !List[Bag], maybe: !?List[i32], flat: !List[i32])\n"
        "  for i in 0..<(2000 as usize) do\n    flat!.push(3) rescue return\n  end\n"
        "  bag := bags!.swap_remove(1)\n  bags!.push(bag) rescue return\n"
        "  maybe! = none\n  _ = bags!.swap_remove(0)\n  _ = "
        "spare!.swap_remove(0)\nend\nspoil(bags!, spare!, maybe!, flat!)\n"
        "name!.clear()\nbig: u8 = 255\nbigger := big + 1\n";
    char source[4096];
    save("main.ludo", LISTS("i32") FRAME(MORE_LISTS DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    frames(r, 20);
    for (int again = 0; again < 3; again++) {
        listen();
        (void)snprintf(source, sizeof source, "%s%s%s", LISTS("i32"), spoils,
                       again % 2 == 0 ? GAME("9") : GAME("8"));
        save("main.ludo", source);
        frames(r, NOTICED);
        LUDO_CHECK(heard() == 1 && strstr(told, "\"kind\":\"overflow\",\"frame\":0") != NULL);
        LUDO_CHECK(host.rect.paint.color.r == 1);
    }
    save("main.ludo",
         LISTS("i32") SAYS_WHAT_IS_KEPT FRAME("  x: f32 = 0.0\n" DRAW("$.rgb8(2, 0, 0)")));
    until_red(r, 2);
    LUDO_CHECK(strcmp(host.printed, "kept flat moved some name ") == 0);
    LUDO_CHECK(finish(r) == 0);
}

/* A List as the frame that faulted left it, which the fix goes on with. */
static void check_a_fix_goes_on_with_lists(void) {
#define THIRD(index)                                                                               \
    "persist xs: !List[f32] = List.from(heap, { 1.0 })\n" FRAME(                                   \
        "  xs!.push(xs.len as f32 + 1.0) rescue return\n  x := xs[" index                          \
        "]\n" DRAW("$.rgb8(1, 0, 0)"))
    save("main.ludo", THIRD("(xs.len - 1) % 3 + xs.len / 4 * 9"));
    runner *r = play(&compiled);
    listen();
    turns(r, 5);
    LUDO_CHECK(heard() == 1 && run_status(r) == 1 && host.shown == 2);
    save("main.ludo", THIRD("xs.len - 1"));
    turns(r, NOTICED);
    LUDO_CHECK(run_status(r) == 0 && host.rect.position.x == (float)(host.shown - 2 + 4));
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);
}

/* #251, ch5 5.7: a `persist` whose type changed, field by field. Each field that is as it was goes
   on, wherever it is now, and what is new, renamed or of another type has what the initialiser
   says. */
static void check_a_changed_struct_keeps_its_fields(void) {
    save("main.ludo",
         "type Gun = struct\n  heat: f32\n  shots: i32\n  kind: u8\nend\n"
         "type Ship = struct\n  gun: Gun\n  hp: i32\nend\n"
         "type World = struct\n  score: i32\n  lives: i32\n  speed: f32\n  gone: u64\n"
         "  at: $.vec2\n  ship: Ship\n  name: string\nend\n"
         "persist world: !World = { score = 0, lives = 0, speed = 0.0, gone = 0, "
         "at = $.vec2(0.0, 0.0), ship = { gun = { heat = 0.0, shots = 0, kind = 0 }, "
         "hp = 0 }, name = \"\" }\npersist beside: !i32 = 0\n" FRAME(
             "  world! = { score = 1, lives = 2, speed = 3.0, gone = 4, "
             "at = $.vec2(5.0, 6.0), ship = { gun = { heat = 7.0, shots = 8, kind = 9 }, "
             "hp = 10 }, name = \"old\" }\n  beside! = 11\n"
             "  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    frames(r, 2);
    /* World: `gone` is gone, `lives` is renamed, `speed` is of another type, `added` is new, and
       the order is another. The same in the Gun of its Ship, whose own fields have not changed. */
    save("main.ludo",
         "#align(32)\ntype Gun = struct\n  kind: u8\n  more: u64\n  shots: u32\n  heat: f32\nend\n"
         "type Ship = struct\n  gun: Gun\n  hp: i32\nend\n"
         "type World = struct\n  added: u8\n  name: string\n  ship: Ship\n  at: $.vec2\n"
         "  speed: f64\n  left: i32\n  score: i32\nend\n"
         "persist world: !World = { added = 101, name = \"new\", ship = { gun = { kind = 102, "
         "more = 103, shots = 104, heat = 105.0 }, hp = 106 }, at = $.vec2(107.0, 108.0), "
         "speed = 109.0, left = 110, score = 111 }\npersist beside: !i32 = 0\n"
         "$.print(\"moved\") if world.score == 1 and world.at.x == 5.0 and world.at.y == 6.0\n"
         "$.print(world.name)\n"
         "$.print(\"fresh\") if world.added == 101 and world.speed == 109.0 and world.left == 110\n"
         "gun := world.ship.gun\n"
         "$.print(\"nested\") if gun.kind == 9 and gun.heat == 7.0 and world.ship.hp == 10\n"
         "$.print(\"nested fresh\") if gun.more == 103 and gun.shots == 104\n"
         "$.print(\"beside\") if beside == 11\n" FRAME("  x: f32 = 0.0\n" DRAW("$.rgb8(2, 0, 0)")));
    until_red(r, 2);
    LUDO_CHECK(printed_is("moved old fresh nested nested fresh beside "));
    LUDO_CHECK(finish(r) == 0);
}

/* ch5 5.7.5: a type is what it is made of. Its name is not part of it, and a field that is of
   another struct now has what the two share. */
static void check_a_type_is_what_it_is_made_of(void) {
    save("main.ludo", "type Gun = struct\n  heat: f32\n  shots: i32\nend\n"
                      "type Ship = struct\n  gun: Gun\n  hp: i32\nend\n"
                      "persist gun: !Gun = { heat = 1.0, shots = 1 }\n"
                      "persist ship: !Ship = { gun = gun, hp = 1 }\n" FRAME(
                          "  gun! = { heat = 2.0, shots = 3 }\n  ship! = { gun = gun, hp = 4 }\n"
                          "  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    frames(r, 2);
    save("main.ludo",
         "type Laser = struct\n  heat: f32\n  shots: i32\nend\n"
         "type Beam = struct\n  width: f32\n  heat: f32\nend\n"
         "type Ship = struct\n  gun: Beam\n  hp: i32\nend\n"
         "fn laser() -> Laser\n  $.print(\"built\")\n  { heat = 0.0, shots = 0 }\nend\n"
         "persist gun: !Laser = laser()\n"
         "persist ship: !Ship = { gun = { width = 9.0, heat = 9.0 }, hp = 9 }\n"
         "$.print(\"renamed\") if gun.heat == 2.0 and gun.shots == 3\n"
         "$.print(\"shared\") if ship.gun.heat == 2.0 and ship.gun.width == 9.0 and ship.hp == "
         "4\n" FRAME("  x: f32 = 0.0\n" DRAW("$.rgb8(2, 0, 0)")));
    until_red(r, 2);
    LUDO_CHECK(printed_is("renamed shared "));
    LUDO_CHECK(finish(r) == 0);
}

/* An array or a TextBuf of which any part changed is fresh, whole, and one of which none did goes
   on, also in a struct that changed. */
static void check_what_is_taken_whole(void) {
#define WHOLE(field, size)                                                                         \
    "type Rock = struct\n  hp: i32\n" field "end\n"                                                \
    "type World = struct\n  rocks: [2]Rock\n  name: TextBuf[" size "]\n  same: [2]i32\n"           \
    "  numbers: List[i32]\n  other: ?i32\nend\n"
#define IS_WHOLE(rock, hp)                                                                         \
    "persist world: !World = { rocks = { [_] = " rock " }, name = {}, same = { 0, 0 }, "           \
    "numbers = List.from(heap, { 0 }), other = none }\n"                                           \
    "persist rocks: ![2]Rock = { [_] = " rock " }\n"                                               \
    "$.print(\"array\") if world.rocks[1].hp == " hp " and rocks[1].hp == " hp "\n"                \
    "$.print(\"text\") if world.name.len == 0\n"                                                   \
    "$.print(\"kept\") if world.same[1] == 8 and world.numbers.len == 2 and "                      \
    "world.numbers[1] == 9 and (world.other or 0) == 10\n"
    save("main.ludo",
         WHOLE("", "8") IS_WHOLE("{ hp = 1 }", "1")
             FRAME("  world!.rocks[1].hp = 2\n  rocks![1].hp = 2\n"
                   "  world!.name.clear()\n  world!.name.append(\"six\")\n  world!.same[1] = 8\n"
                   "  if world.numbers.len == 1 then\n    world!.numbers.push(9) rescue return\n"
                   "  end\n  world!.other = some(10)\n  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    frames(r, 2);
    LUDO_CHECK(printed_is("array text "));
    save("main.ludo", WHOLE("  spin: f32 = 0.0\n", "9") IS_WHOLE("{ hp = 7 }", "7")
                          FRAME("  x: f32 = 0.0\n" DRAW("$.rgb8(2, 0, 0)")));
    until_red(r, 2);
    LUDO_CHECK(printed_is("array text array text kept "));
    LUDO_CHECK(finish(r) == 0);
}

/* ch5 5.7.6: of which only the length changed, too. */
static void check_another_length_is_fresh(void) {
#define LENGTHS(array, text, start)                                                                \
    "persist cells: ![" array "]i32 = { [_] = " start " }\n"                                       \
    "persist name: !TextBuf[" text "] = {}\n"                                                      \
    "$.print(\"cells\") if cells[0] == " start "\n$.print(\"name\") if name.len == 0\n"
    save("main.ludo", LENGTHS("3", "8", "1") FRAME(
                          "  cells![0] = 5\n  name!.clear()\n"
                          "  name!.append(\"six\")\n  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)")));
    runner *r = play(&compiled);
    frames(r, 2);
    LUDO_CHECK(printed_is("cells name "));
    save("main.ludo", LENGTHS("4", "9", "7") FRAME("  x: f32 = 0.0\n" DRAW("$.rgb8(2, 0, 0)")));
    until_red(r, 2);
    LUDO_CHECK(printed_is("cells name cells name "));
    LUDO_CHECK(finish(r) == 0);
#undef LENGTHS
}

/* ---- Lists and sum types whose type changed (#258, ch5 5.7.1 to 5.7.4) --------------------- */

/* Plays the first source for some frames and then the second, whose top level prints. */
static runner *change(const char *was, const char *now) {
    save("main.ludo", was);
    runner *r = play(&compiled);
    frames(r, 3);
    (void)memset(host.printed, 0, sizeof host.printed);
    save("main.ludo", now);
    until_red(r, 2);
    return r;
}

#define RED(red) FRAME("  x: f32 = 0.0\n" DRAW("$.rgb8(" red ", 0, 0)"))

/* Each item is rebuilt by the rules for a struct's fields, and the Lists in it too. */
static void check_a_list_keeps_its_items(void) {
    runner *r = change(
        "type Kid = struct\n  n: i32\nend\ntype Gun = struct\n  heat: f32\n  shots: i32\nend\n"
        "type Rock = struct\n  hp: i32\n  old: i32\n  speed: f32\n  gone: u64\n  gun: Gun\n"
        "  kids: List[Kid]\n  same: List[i32]\nend\n"
        "persist rocks: !List[Rock] = List.from(heap, {})\npersist turn: !i32 = 0\n"
        "fn grow(rocks: !List[Rock], rock: Rock)\n  rocks!.push(rock) rescue return\nend\n"
        "persist more: !List[Rock] = List.from(heap, { "
        "{ hp = 1, old = 2, speed = 3.0, gone = 4, gun = { heat = 5.0, shots = 6 }, "
        "kids = List.from(heap, { { n = 7 }, { n = 8 } }), same = List.from(heap, { 9 }) }, "
        "{ hp = 11, old = 12, speed = 13.0, gone = 14, gun = { heat = 15.0, shots = 16 }, "
        "kids = List.from(heap, {}), same = List.from(heap, { 18, 19 }) } })\n" FRAME(
            "  if more.len > 0 then\n    grow(rocks!, more!.swap_remove(0))\n  end\n"
            "  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)")),
        "type Kid = struct\n  m: u8 = 70\n  n: i32\nend\n"
        "type Gun = struct\n  shots: i32\n  more: u64 = 50\n  heat: f64 = 51.0\nend\n"
        "fn sixty() -> i32\n  $.print(\"once\")\n  60\nend\n"
        "type Rock = struct\n  same: List[i32]\n  spin: i32 = sixty()\n  kids: List[Kid]\n"
        "  new: i32 = 61\n  gun: Gun\n  speed: i32 = 62\n  hp: i32\nend\n"
        "persist rocks: !List[Rock] = List.from(heap, {})\n"
        "fn tell(rocks: []Rock, i: usize)\n  out: ![160]u8 = { [_] = 0 }\n"
        "  hp := rocks[i].hp\n  gun := rocks[i].gun\n"
        "  $.print(format(out!, \"{} {} {} {} |\", hp, rocks[i].new, rocks[i].speed, "
        "rocks[i].spin))\n"
        "  $.print(format(out!, \"{} {} {} |\", gun.shots, gun.more, gun.heat))\n"
        "  for kid in rocks[i].kids do\n    $.print(format(out!, \"{} {},\", kid.n, kid.m))\n"
        "  end\n  for n in rocks[i].same do\n    $.print(format(out!, \"{};\", n))\n  end\nend\n"
        "for i in 0..<rocks.len do\n  tell(rocks, i)\nend\n"
        "rocks![0].kids.push({ n = 1 }) rescue $.panic(\"no\")\n"
        "rocks!.push(rocks!.swap_remove(0)) rescue $.panic(\"no\")\n" RED("2"));
    LUDO_CHECK(printed_is("once 1 61 62 60 | 6 50 51.0 | 7 70, 8 70, 9; "
                          "11 61 62 60 | 16 50 51.0 | 18; 19; "));
    LUDO_CHECK(host.overlay[0] == '\0');
    frames(r, 100);
    LUDO_CHECK(finish(r) == 0);
}

/* The variant that is held is found again by its name, wherever it and its payload are now. */
static void check_an_enum_keeps_its_value(void) {
#define PHASES                                                                                     \
    "fn number(phase: Phase) -> i32\n  match phase do\n    over(n) then\n      return n\n    "     \
    "end\n"                                                                                        \
    "    _ then\n      return -1\n    end\n  end\nend\n"                                           \
    "persist phase: !Phase = Phase.title\npersist other: !Phase = Phase.title\n"                   \
    "persist plain: !Phase = Phase.over(3)\n"                                                      \
    "persist all: !List[Phase] = List.from(heap, {})\n"
    static const char was[] =
        "type Phase = enum\n  title\n  over(i32)\n  won(u8)\nend\n" PHASES FRAME(
            "  phase! = Phase.over(4)\n  other! = Phase.won(5)\n  plain! = Phase.title\n"
            "  if all.len < 2 then\n    all!.push(Phase.over(6)) rescue return\n"
            "    all!.push(Phase.title) rescue return\n  end\n"
            "  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)"));
    static const char tells[] =
        "fn tell(what: Phase)\n  out: ![32]u8 = { [_] = 0 }\n"
        "  $.print(format(out!, \"{}\", number(what)))\nend\n"
        "tell(phase)\ntell(other)\ntell(plain)\nfor it in all do\n  tell(it)\nend\n";
    static const struct {
        const char *type;
        const char *print;
    } cases[] = {
        /* At the end; in the middle, with a wider payload, so that all of them move. */
        {"  title\n  over(i32)\n  won(u8)\n  paused\n", "4 -1 -1 6 -1 "},
        {"  wide(u64)\n  won(u8)\n  title\n  paused\n  over(i32)\n", "4 -1 -1 6 -1 "},
        /* What is held has gone: fresh. What is not held does not count. */
        {"  over(i32)\n  title\n", "4 -1 -1 6 -1 "},
        /* And its payload changed. A List has nothing to take its place. */
        {"  title\n  over(i32, i32)\n  won(u8)\n", "-1 -1 -1 "},
    };
    char source[2048];
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const bool last = i == 3;
        (void)snprintf(source, sizeof source, "type Phase = enum\n%send\n%s%s" RED("2"),
                       cases[i].type,
                       last ? "fn number(phase: Phase) -> i32\n  -1\nend\n"
                              "persist phase: !Phase = Phase.title\n"
                              "persist other: !Phase = Phase.title\n"
                              "persist plain: !Phase = Phase.over(3, 3)\n"
                              "persist all: !List[Phase] = List.from(heap, {})\n"
                            : PHASES,
                       tells);
        listen();
        runner *r = change(was, source);
        LUDO_CHECK(heard() == (last ? 1 : 0) && printed_is(cases[i].print));
        LUDO_CHECK(!last || shows_text("`all` starts empty: an item holds a variant that is gone"));
        LUDO_CHECK(finish(r) == 0);
    }
}

/* `none` stays, and what is there follows the rules for its own type. */
static void check_an_optional_keeps_its_value(void) {
#define BOSS(fields, value)                                                                        \
    "type Boss = struct\n" fields "end\ntype World = struct\n  near: ?Boss\n  far: ?Boss\nend\n"   \
    "persist boss: !?Boss = none\npersist nobody: !?Boss = some(" value ")\n"                      \
    "persist world: !World = { near = none, far = some(" value ") }\n"
    static const char was[] = BOSS("  hp: i32\n", "{ hp = 1 }")
        FRAME("  boss! = some({ hp = 2 })\n  nobody! = none\n"
              "  world! = { near = some({ hp = 3 }), far = none }\n"
              "  x: f32 = 0.0\n" DRAW("$.rgb8(1, 0, 0)"));
#define TELL_BOSSES                                                                                \
    "fn tell(it: ?Boss)\n  out: ![32]u8 = { [_] = 0 }\n  if boss := it then\n"                     \
    "    $.print(format(out!, \"{} {}\", boss.hp, boss.age))\n  else\n    $.print(\"none\")\n"     \
    "  end\nend\ntell(boss)\ntell(nobody)\ntell(world.near)\ntell(world.far)\n"
    listen();
    runner *r = change(was, BOSS("  age: u8 = 9\n  hp: i32\n", "{ hp = 1 }") TELL_BOSSES RED("2"));
    LUDO_CHECK(heard() == 0 && printed_is("2 9 none 3 9 none "));
    LUDO_CHECK(finish(r) == 0);
    /* Nothing gives the field a value: fresh, and it is told. */
    listen();
    r = change(was, BOSS("  age: u8\n  hp: i32\n", "{ hp = 1, age = 8 }") TELL_BOSSES RED("2"));
    LUDO_CHECK(heard() == 2 && printed_is("none none none none "));
    LUDO_CHECK(shows_text("main.ludo:2\n`boss` starts fresh: the field `age` has no value from "
                          "before and no default\n"));
    LUDO_CHECK(shows_text("`world` starts fresh: "));
    LUDO_CHECK(finish(r) == 0);
}

/* An item gained a field that nothing gives a value: the List starts empty, whatever its
   initialiser says, and a message names the field until the next save that plays. */
static void check_a_field_without_a_default(void) {
#define NEW_ROCKS(field, more, red)                                                                \
    "type Rock = struct\n  hp: i32\n" field "end\n"                                                \
    "type Cave = struct\n  depth: i32\n  rocks: List[Rock]\nend\n"                                 \
    "persist rocks: !List[Rock] = List.from(heap, { { hp = 1" more " } })\n"                       \
    "persist cave: !Cave = { depth = 0, rocks = List.from(heap, { { hp = 1" more " } }) }\n"       \
    "persist unused: !List[Rock] = List.from(heap, { { hp = 1" more " } })\n"                      \
    "fn tell(n: usize)\n  out: ![32]u8 = { [_] = 0 }\n  $.print(format(out!, \"{}\", n))\nend\n"   \
    "tell(rocks.len)\ntell(cave.rocks.len)\ntell(unused.len)\ntell(cave.depth as usize)\n" FRAME(  \
        "  cave!.depth = 5\n  unused!.truncate(0)\n  x := rocks.len as f32\n" DRAW("$.rgb8(" red   \
                                                                                   ", 0, 0)"))
    listen();
    runner *r = change(NEW_ROCKS("", "", "1"), NEW_ROCKS("  spin: f32\n", ", spin = 0.0", "2"));
    LUDO_CHECK(printed_is("0 0 0 5 "));
    LUDO_CHECK(heard() == 2 && strstr(told, "\"severity\":\"warning\"") != NULL &&
               strstr(told, "\"code\":\"bootstrap:run-not-kept\"") != NULL &&
               strstr(told, "\"entity\":\"rocks\"") != NULL);
    LUDO_CHECK(shows_text("main.ludo:3\n`rocks` starts empty: the field `spin` has no value from "
                          "before and no default\n"));
    LUDO_CHECK(shows_text("a List in `cave` starts empty: the field `spin`"));
    LUDO_CHECK(run_status(r) == 0);
    /* The game goes on under it, also under a save that does not play, and one that does ends it.
     */
    listen();
    save("main.ludo", "none := 1\n");
    frames(r, NOTICED);
    LUDO_CHECK(heard() != 0 && shows_text("starts empty"));
    save("main.ludo", NEW_ROCKS("  spin: f32\n", ", spin = 0.0", "3"));
    until_red(r, 3);
    LUDO_CHECK(host.overlay[0] == '\0' && finish(r) == 0);
}

/* A type that has a List of itself, over and over: what each reload makes is given back once. */
static void check_a_tree_changes_again_and_again(void) {
#define TREE(fields, red)                                                                          \
    "type Node = struct\n" fields "  kids: List[Node]\nend\n"                                      \
    "persist tree: !List[Node] = List.from(heap, { { n = 1, kids = List.from(heap, { "             \
    "{ n = 2, kids = List.from(heap, { { n = 3, kids = List.from(heap, {}) } }) }, "               \
    "{ n = 4, kids = List.from(heap, {}) } }) } })\n"                                              \
    "fn sum(nodes: []Node) -> i32\n  total: !i32 = 0\n  for i in 0..<nodes.len do\n"               \
    "    total! += nodes[i].n + sum(nodes[i].kids)\n  end\n  total\nend\n" FRAME(                  \
        "  tree![0].kids[1].n += 1\n  x := sum(tree) as f32\n" DRAW("$.rgb8(" red ", 0, 0)"))
    save("main.ludo", TREE("  n: i32\n", "1"));
    runner *r = play(&compiled);
    frames(r, 2);
    for (int i = 0; i < 8; i++) {
        save("main.ludo",
             i % 2 == 0 ? TREE("  more: u64 = 5\n  n: i32\n", "2") : TREE("  n: i32\n", "1"));
        until_red(r, i % 2 == 0 ? 2 : 1);
        frames(r, 50);
    }
    LUDO_CHECK(host.rect.position.x == (float)(10 + host.shown));
    LUDO_CHECK(finish(r) == 0);
}

/* ch5 6.2.6: a top level that rebuilt Lists, wrote in what they share with the old ones and then
   faulted. The old values are as they were. */
static void check_lists_that_were_rebuilt_for_nothing(void) {
#define PACKS(fields, top, red)                                                                    \
    "type Pack = struct\n" fields "  xs: List[i32]\nend\n"                                         \
    "persist packs: !List[Pack] = List.from(heap, { { n = 1, xs = List.from(heap, { 0 }) } "       \
    "})\n" top FRAME(                                                                              \
        "  n := packs[0].xs.len as i32\n  packs![0].xs.push(n) rescue return\n"                    \
        "  same: !bool = true\n  for i in 0..<packs[0].xs.len do\n"                                \
        "    same! = same and packs[0].xs[i] == i as i32\n  end\n"                                 \
        "  x: !f32 = 0.0\n  x! = packs[0].xs.len as f32 if same\n" DRAW("$.rgb8(" red ", 0, 0)"))
    save("main.ludo", PACKS("  n: i32\n", "", "1"));
    runner *r = play(&compiled);
    frames(r, 20);
    for (int i = 0; i < 3; i++) {
        listen();
        save("main.ludo", PACKS("  more: u8 = 1\n  n: i32\n",
                                "packs![0].xs[1] = 77\npacks![0].xs.push(5) rescue $.panic(\"\")\n"
                                "packs!.truncate(0)\n$.panic(\"late\")\n",
                                "9"));
        frames(r, NOTICED);
        LUDO_CHECK(heard() == 1 && shows_text("late") && host.rect.paint.color.r == 1);
        LUDO_CHECK(host.rect.position.x == (float)(host.shown + 1));
    }
    save("main.ludo", PACKS("  more: u8 = 1\n  n: i32\n", "", "2"));
    until_red(r, 2);
    LUDO_CHECK(host.rect.position.x == (float)(host.shown + 1));
    LUDO_CHECK(finish(r) == 0);
}

/* A text file of the project's, until the next one is read. */
static const char *read_text(const char *path) {
    static char text[1 << 17];
    FILE *file = fopen(path, "rb");
    LUDO_CHECK(file != NULL);
    text[file != NULL ? fread(text, 1, sizeof text - 1, file) : 0] = '\0';
    if (file != NULL) {
        (void)fclose(file);
    }
    return text;
}

/* One of the reference program's, for the test to change. */
static const char *read_reference(const char *name) {
    char path[128];
    (void)snprintf(path, sizeof path, "docs/spec/reference/%s", name);
    return read_text(path);
}

/* The rocks of the reference program fly on where they were when a Rock gains a field: the game
   draws all that it would have. */
static void check_the_reference_program_keeps_its_rocks(void) {
    static const char *const beside[] = {"hud.ludo", "libs/vec-utils/vec-utils.ludo",
                                         "libs/vec-utils/scale.ludo"};
    static const char ROCK[] = "type Rock = struct\n";
    static char changed[1 << 17];
    uint64_t asked[3] = {0};
    (void)mkdir(at("libs"), 0777);
    (void)mkdir(at("libs/vec-utils"), 0777);
    (void)mkdir(at("art"), 0777);
    for (size_t i = 0; i < sizeof beside / sizeof beside[0]; i++) {
        save(beside[i], read_reference(beside[i]));
    }
    save("art/rock.png", PICTURE "rock");
    const char *source = read_reference("reference.ludo");
    const char *rock = strstr(source, ROCK);
    LUDO_CHECK(rock != NULL);
    for (int i = 0; rock != NULL && i < 3; i++) {
        const int before = (int)(rock - source) + (int)strlen(ROCK);
        (void)snprintf(changed, sizeof changed, "%.*s%s%s%s", before, source,
                       i == 0 ? "  -- the same\n" : "  spin: f32 = 0.5\n", source + before,
                       i == 2 ? "rocks!.truncate(0)\n" : "");
        save("main.ludo", source);
        runner *r = play(&compiled);
        frames(r, 90);
        save("main.ludo", changed);
        frames(r, 60);
        LUDO_CHECK(run_reloaded(r).count == 1 && host.overlay[0] == '\0');
        asked[i] = host.asked;
        host.flushed = 0; /* the game saves as it plays, and draws what this host does not have */
        host.misused = 0;
        LUDO_CHECK(finish(r) == 0);
    }
    LUDO_CHECK(asked[0] == asked[1] && asked[0] != asked[2]); /* the last lost its rocks */
}

/* ch5 4.4.3: an initialiser runs for a type that changed and for a new declaration, in source
   order, and for no other. One type after another, also back to the first. */
static void check_type_after_type(void) {
#define SHIP(fields, values, more, red)                                                            \
    "type Ship = struct\n" fields "end\n"                                                          \
    "fn first(word: string) -> i32\n  $.print(word)\n  0\nend\n"                                   \
    "persist same: !i32 = first(\"same\")\npersist ship: !Ship = { " values " }\n" more FRAME(     \
        "  ship!.n += 1\n  same! += 1\n  x := ship.n as f32\n" DRAW("$.rgb8(" red ", 0, 0)"))
    save("main.ludo", SHIP("  n: i32\n", "n = first(\"ship\")", "", "1"));
    runner *r = play(&compiled);
    frames(r, 5);
    LUDO_CHECK(printed_is("same ship "));
    save("main.ludo", SHIP("  hp: u8\n  n: i32\n", "hp = 3, n = first(\"hp\")",
                           "persist late: !i32 = first(\"late\")\n", "2"));
    until_red(r, 2);
    LUDO_CHECK(printed_is("same ship hp late "));
    save("main.ludo", SHIP("  hp: u8\n  n: i32\n  at: $.vec2\n",
                           "hp = 3, n = first(\"at\"), at = $.vec2(1.0, 2.0)", "", "3"));
    until_red(r, 3);
    save("main.ludo", SHIP("  hp: u8\n  n: i32\n  at: $.vec2\n",
                           "hp = 9, n = first(\"no\"), at = $.vec2(1.0, 2.0)",
                           "$.print(\"still\") if ship.hp == 3\n", "4"));
    until_red(r, 4);
    save("main.ludo", SHIP("  n: i32\n", "n = first(\"back\")",
                           "$.print(\"even\") if ship.n == same\n"
                           "persist late: !i32 = first(\"late\")\n",
                           "5"));
    until_red(r, 5);
    LUDO_CHECK(printed_is("same ship hp late at still back even late "));
    LUDO_CHECK(host.rect.position.x == (float)host.shown); /* no frame's step was lost */
    LUDO_CHECK(finish(r) == 0);
}

/* A `distinct` struct is walked as its base is, and is another type than that. */
static void check_a_distinct_struct(void) {
#define LAP(more, n, type, says, red)                                                              \
    "type Lap = struct\n" more "  n: i32\nend\ntype Best = distinct Lap\n"                         \
    "fn lap_of(n: i32) -> Lap\n  { n = n }\nend\npersist lap: !" type " = lap_of(" n ") as " type  \
    "\n$.print(\"" says "\") if (lap as Lap).n == 2\n" FRAME(                                      \
        "  lap! = lap_of(2) as " type "\n  x: f32 = 0.0\n" DRAW("$.rgb8(" red ", 0, 0)"))
    save("main.ludo", LAP("", "1", "Best", "early", "1"));
    runner *r = play(&compiled);
    frames(r, 1);
    save("main.ludo", LAP("  more: u8 = 0\n", "3", "Best", "walked", "2"));
    until_red(r, 2);
    save("main.ludo", LAP("  more: u8 = 0\n", "3", "Lap", "the same", "3"));
    until_red(r, 3);
    LUDO_CHECK(printed_is("walked "));
    LUDO_CHECK(finish(r) == 0);
}

/* A List that a changed struct keeps has the items it had, and the run gives them back once only,
   whatever grows or drops it later. */
#define HOLD(fields, values, red)                                                                  \
    "type Hold = struct\n" fields "end\n"                                                          \
    "persist hold: !Hold = { " values " }\n$.print(\"whole\") if whole(hold.xs)\n"                 \
    "fn whole(xs: []i32) -> bool\n  for i in 0..<xs.len do\n    return false if xs[i] != i as "    \
    "i32\n  end\n"                                                                                 \
    "  xs.len > 1\nend\n" FRAME("  hold!.xs.push(hold.xs.len as i32) rescue return\n"              \
                                "  x := hold.xs.len as f32\n" DRAW("$.rgb8(" red ", 0, 0)"))

static void check_a_kept_list_lives_on(void) {
    save("main.ludo", HOLD("  xs: List[i32]\n", "xs = List.from(heap, { 0 })", "0"));
    runner *r = play(&compiled);
    frames(r, 2500);
    for (int i = 0; i < 6; i++) {
        save("main.ludo",
             i % 2 == 0 ? HOLD("  more: List[i32]\n  xs: List[i32]\n",
                               "more = List.from(heap, { 1 }), xs = List.from(heap, { 0 })", "1")
                        : HOLD("  xs: List[i32]\n", "xs = List.from(heap, { 0 })", "2"));
        until_red(r, i % 2 + 1);
        frames(r, 1000);
    }
    LUDO_CHECK(printed_is("whole whole whole whole whole whole "));
    LUDO_CHECK(host.rect.position.x == (float)(host.shown + 1));
    LUDO_CHECK(finish(r) == 0);
}

/* A new type whose top level faults: the old value is whole again, with what its Lists hold, though
   top level wrote in both. */
static void check_a_changed_type_that_does_not_play(void) {
#define SPOILS                                                                                     \
    "hold!.xs[1] = 77\nhold!.xs.push(5) rescue $.panic(\"\")\nhold!.n = 500\n"                     \
    "big: u8 = 255\nbigger := big + 1\n"
    static const char *const wrong[] = {
        HOLD("  n: i32\n  more: i32\n  xs: List[i32]\n",
             "n = 0, more = 0, xs = List.from(heap, { 0 })", "9") SPOILS,
        /* And one whose initialiser faults, after another declaration was brought over. */
        HOLD("  more: i32\n  xs: List[i32]\n  n: i32\n",
             "more = 0, xs = List.from(heap, { 0 }), n = 0",
             "9") "hold!.xs.truncate(0)\nfn none_of(n: i32) -> i32\n  1 / n\nend\n"
                  "persist step: !f32 = none_of(0) as f32\n",
    };
    save("main.ludo", HOLD("  xs: List[i32]\n  n: i32\n", "xs = List.from(heap, { 0 }), n = 1",
                           "1") "persist step: !i32 = 4\n");
    runner *r = play(&compiled);
    frames(r, 20);
    for (size_t i = 0; i < 4; i++) {
        listen();
        save("main.ludo", wrong[i % 2]);
        frames(r, NOTICED);
        LUDO_CHECK(heard() == 1 && strstr(told, "\"frame\":0") != NULL);
        LUDO_CHECK(host.rect.paint.color.r == 1);
        LUDO_CHECK(host.rect.position.x == (float)(host.shown + 1));
    }
    (void)memset(host.printed, 0, sizeof host.printed);
    save("main.ludo",
         HOLD("  xs: List[i32]\n  n: i32\n  z: u8\n", "xs = List.from(heap, { 0 }), n = 7, z = 0",
              "2") "persist step: !i32 = 5\n$.print(\"as it was\") if hold.n == 1 and step == 4\n");
    until_red(r, 2);
    LUDO_CHECK(printed_is("whole as it was "));
    LUDO_CHECK(finish(r) == 0);
}

/* The same while paused on a fault: what goes on is the fault's values (ch5 6.2.3). */
static void check_a_type_that_changes_while_paused(void) {
#define TURN(fields, values, top, step)                                                            \
    "type Turn = struct\n" fields "end\npersist turn: !Turn = { " values " }\n" top FRAME(         \
        "  turn!.x += 1.0\n  turn!.left -= 1\n  turn!.xs.push(turn.left) rescue return\n  _ = "    \
        "12 / " step "\n  x := turn.x\n" DRAW("$.rgb8(1, 0, 0)"))
#define TURN_WAS "  left: i32\n  x: f32\n  xs: List[i32]\n"
#define TURN_IS "  x: f32\n  bonus: i32\n  xs: List[i32]\n  left: i32\n"
#define TURN_STARTS "x = 0.0, bonus = 6, xs = List.from(heap, {}), left = 9"
    save("main.ludo",
         TURN(TURN_WAS, "left = 4, x = 0.0, xs = List.from(heap, {})", "", "turn.left"));
    runner *r = play(&compiled);
    listen();
    turns(r, 10);
    LUDO_CHECK(heard() == 1 && host.shown == 3 && run_status(r) == 1);
    /* A top level that faults, after it wrote in what it was given. */
    listen();
    save("main.ludo",
         TURN(TURN_IS, TURN_STARTS,
              "turn!.xs[0] = 50\nturn!.x = 90.0\n$.assert(turn.bonus == 0, \"bonus\")\n",
              "turn.bonus"));
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && shows_text("assert failed: bonus") && shows_text("12 / 0"));
    LUDO_CHECK(host.shown == 3 && run_status(r) == 1);
    save("main.ludo", TURN(TURN_IS, TURN_STARTS,
                           "$.print(\"goes on\") if turn.left == 0 and turn.bonus == 6 and "
                           "turn.xs.len == 4 and turn.xs[0] == 3 and turn.xs[3] == 0\n",
                           "turn.bonus"));
    turns(r, NOTICED);
    LUDO_CHECK(printed_is("goes on "));
    LUDO_CHECK(run_status(r) == 0 && host.overlay[0] == '\0' && host.shown > 3);
    LUDO_CHECK(host.rect.position.x == 4.0f + (float)(host.shown - 3));
    host.flushed = 0;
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

/* This engine only looks at what it is given. */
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
static int times_started;
static bool f5_pressed;
static bool f5_down;

static ludo_interp_status see_open(const ludo_checked_program *program, void **out) {
    seen = program;
    *out = &seen;
    return LUDO_INTERP_OK;
}

static ludo_interp_status see_start(void *run, const ludo_host *to,
                                    const ludo_host_constants *constants) {
    (void)run;
    (void)to;
    times_started++;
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

static bool see_notice(void *run, size_t index, ludo_diagnostic *out) {
    (void)run;
    (void)index;
    (void)out;
    return false;
}

static ludo_interp_status see_frame(void *run, const ludo_frame_input *input) {
    (void)run;
    f5_pressed = input->keys.pressed[LUDO_KEY_F5];
    f5_down = input->keys.down[LUDO_KEY_F5];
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
                              .notice = see_notice,
                              .report = see_report,
                              .stop = see_stop};

/* ch6 6.5.6.3: as the version that plays has it, also in a function's body and in a restart. */
static void check_text_is_taken_where_it_is_read(void) {
    save("main.ludo", FRAME(""));
    runner *r = play(&seeing);
    LUDO_CHECK(!host.takes_text);
    save("main.ludo",
         "fn typed[T](v: T)\n  _ = v\n  _ = $.input.text()\nend\n" FRAME("  typed(true)\n"));
    frames(r, NOTICED);
    LUDO_CHECK(host.takes_text);
    host.f5 = true;
    frames(r, 2);
    LUDO_CHECK(host.restarted == 1 && host.takes_text);
    save("main.ludo", FRAME(""));
    frames(r, NOTICED);
    LUDO_CHECK(!host.takes_text);
    LUDO_CHECK(finish(r) == 0);
}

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

/* The new code has the ids that its own version is bound to, wherever the declarations are now. */
static void check_a_compiled_slot_after_a_reload(void) {
#define TELL(slot) "if was := $.storage.read(" slot ") then\n  $.print(was)\nend\n"
    save("main.ludo", "extern storage best\nextern storage save\n" FRAME(
                          "  $.storage.write(best, \"B\") rescue return\n"
                          "  $.storage.write(save, \"S\") rescue return\n"));
    runner *r = play(&compiled);
    ludo_arena kept = {0};
    host.stub.memory = &kept;
    frames(r, 2);
    save("main.ludo", "extern storage third\nextern storage save\nextern storage best\n"
                      "$.print(\"now\")\n" TELL("third") TELL("save") TELL("best") FRAME(""));
    frames(r, NOTICED);
    LUDO_CHECK(strcmp(host.printed, "now S B ") == 0);
    LUDO_CHECK(finish(r) == 0);
    ludo_arena_destroy(&kept);
#undef TELL
}

/* ch6 8.14.1: a slot that a `persist` holds is still the same one, wherever it is declared now, and
   also when it no longer is. */
static void check_a_kept_slot_after_a_reload(void) {
#define KEPT "persist kept: !$.storage.Slot = save\n"
#define TELL "if was := kept.read() then\n  $.print(was)\nend\n"
    save("main.ludo", "extern storage best\nextern storage save\n" KEPT FRAME(
                          "  $.storage.write(best, \"B\") rescue return\n"
                          "  kept.write(\"S\") rescue return\n"));
    runner *r = play(&compiled);
    ludo_arena kept = {0};
    host.stub.memory = &kept;
    frames(r, 2);
    save("main.ludo", "extern storage save\nextern storage best\n" KEPT TELL FRAME(""));
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("S "));
    save("main.ludo", "extern storage best\npersist kept: !$.storage.Slot = best\n"
                      "_ = kept.write(\"T\")\n" TELL FRAME(""));
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("S T "));
    LUDO_CHECK(finish(r) == 0);
    ludo_arena_destroy(&kept);
#undef TELL
#undef KEPT
}

/* ch5 6.2.6.2: a top level that faulted is undone in `persist`, and what it wrote to a slot is
   written. */
static void check_a_slot_is_not_undone(void) {
    save("main.ludo", "extern storage best\npersist n: !i32 = 1\n" FRAME(""));
    runner *r = play(&compiled);
    ludo_arena kept = {0};
    host.stub.memory = &kept;
    frames(r, 1);
    listen();
    save("main.ludo", "extern storage best\npersist n: !i32 = 1\nn! = 2\n"
                      "_ = $.storage.write(best, \"B\")\n$.panic(\"no\")\n" FRAME(""));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "\"kind\":\"panic\"") != NULL);
    save("main.ludo", "extern storage best\npersist n: !i32 = 1\n$.print(\"one\") if n == 1\n"
                      "if was := $.storage.read(best) then\n  $.print(was)\nend\n" FRAME(""));
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("one B "));
    LUDO_CHECK(finish(r) == 0);
    ludo_arena_destroy(&kept);
}

/* The frame that has the press is still the old run's, as it is without a runner, and the slots
   that the new run is given are the open ones. */
static void check_f5_is_the_programs_key_too(void) {
    times_started = 0;
    save("main.ludo", "extern storage best\n" FRAME(""));
    runner *r = play(&seeing);
    turns(r, 3);
    LUDO_CHECK(!f5_pressed && times_started == 1);
    press_f5(r);
    LUDO_CHECK(f5_pressed && f5_down && times_started == 1);
    slots_seen_count = 0;
    turns(r, 1);
    LUDO_CHECK(!f5_pressed && f5_down && times_started == 2);
    LUDO_CHECK(slots_seen_count == 1 && slots_seen[0] == 1 && host.slots_opened == 1);
    LUDO_CHECK(finish(r) == 0);
}

/* ---- Images (#252, ch5 8.6, 8.7) ------------------------------------------------------------ */

#define SPRITE(image)                                                                              \
    "  screen!.fill_sprite({ image = " image ", position = $.vec2(x, 0.0), size = $.vec2(8.0, "    \
    "8.0) })\n"
#define MOVES "  x! += 1.0\n"
#define ROCK_IMAGE "extern image rock = \"rock.png\"\npersist x: !f32 = 0.0\n"

static bool draws(const char *picture) {
    const bool is = strcmp(host.sprite, picture) == 0;
    if (!is) {
        (void)fprintf(stderr, "the sprite is %s, not %s\n", host.sprite, picture);
    }
    return is;
}

static void check_an_edited_image_shows(void) {
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, NOTICED);
    LUDO_CHECK(draws("grey") && host.images_read == 1);
    listen();
    save("rock.png", PICTURE "red");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && draws("red") && host.overlay[0] == '\0');
    /* The same program goes on: nothing was compiled, or started again. */
    LUDO_CHECK(host.sprite_position.x == (float)(2 * NOTICED) && run_reloaded(r).count == 0);
    LUDO_CHECK(host.images_read == 2 && host.image_count == 1);
    LUDO_CHECK(replace_file(at("rock.png"), PICTURE "blue"));
    frames(r, NOTICED);
    LUDO_CHECK(draws("blue") && host.images_read == 3);
    LUDO_CHECK(finish(r) == 0);
}

/* ch6 4.9.8.2: a slice reads its image as it is now, the one that top level made and the one that a
   `persist` has kept since code that is gone (ch5 8.8). */
static void check_an_edited_image_shows_in_its_slices(void) {
#define PART(x) "rock.slice_image({ position = $.vec2(" x ", 8.0), size = $.vec2(4.0, 2.0) })"
#define SLICED(x, image)                                                                           \
    "extern image rock = \"rock.png\"\npersist x: !f32 = 0.0\n"                                    \
    "persist kept: !$.graphics.Image = " PART("1.0") "\nmade := " PART(x) "\n" FRAME(              \
        MOVES SPRITE(image))
    ludo_arena kept = {0};
    save("rock.png", PICTURE "grey");
    save("main.ludo", SLICED("2.0", "made"));
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .has_slots = true};
    host.stub.memory = &kept;
    runner *r = run_open(at("main.ludo"), NULL, 0, RUN_FILES_BY_PATH, &compiled);
    frames(r, NOTICED);
    LUDO_CHECK(draws("grey") && host.sprite_part.x == 2 && host.sprite_part.width == 4);
    listen();
    save("rock.png", PICTURE "red");
    frames(r, NOTICED);
    LUDO_CHECK(draws("red") && host.sprite_part.x == 2 && run_reloaded(r).count == 0);
    save("main.ludo", SLICED("3.0", "made"));
    frames(r, NOTICED);
    LUDO_CHECK(draws("red") && host.sprite_part.x == 3 && run_reloaded(r).count == 1);
    save("main.ludo", SLICED("3.0", "kept"));
    save("rock.png", PICTURE "blue");
    frames(r, NOTICED);
    LUDO_CHECK(draws("blue") && host.sprite_part.x == 1 && run_reloaded(r).count == 2);
    LUDO_CHECK(heard() == 0 && host.sprite_position.x > (float)(3 * NOTICED));
    LUDO_CHECK(finish(r) == 0);
    ludo_arena_destroy(&kept);
#undef SLICED
#undef PART
}

/* ch6 4.9.12.1: a program that goes on asks again and has the new size, and a slice keeps its
   region's. What it kept from before is the old number. A broken file changes nothing. */
static void check_an_edited_image_has_its_new_size(void) {
#define TOLD(size) "  $.print(format(text!, \"{} {}\", " size ".x, " size ".y))\n"
    ludo_arena kept = {0};
    save("rock.png", PICTURE "48x16");
    save("main.ludo",
         "extern image rock = \"rock.png\"\npersist last: !f32 = 0.0\n"
         "first := rock.image_size()\n"
         "part := rock.slice_image({ position = $.vec2(40.0, 0.0), size = $.vec2(8.0, 4.0) "
         "})\n" FRAME("  size := rock.image_size()\n  return if size.x == last\n  last! = size.x\n"
                      "  text: ![64]u8 = { [_] = 0 }\n  corner := part.image_size()\n" TOLD("size")
                          TOLD("corner") TOLD("first")));
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .has_slots = true};
    host.stub.memory = &kept;
    runner *r = run_open(at("main.ludo"), NULL, 0, RUN_FILES_BY_PATH, &compiled);
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("48.0 16.0 8.0 4.0 48.0 16.0 "));
    save("rock.png", PICTURE "20x200");
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("48.0 16.0 8.0 4.0 48.0 16.0 20.0 200.0 8.0 4.0 48.0 16.0 "));
    listen();
    save("rock.png", "half");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1);
    LUDO_CHECK(printed_is("48.0 16.0 8.0 4.0 48.0 16.0 20.0 200.0 8.0 4.0 48.0 16.0 "));
    LUDO_CHECK(run_reloaded(r).count == 0 && finish(r) == 0);
    ludo_arena_destroy(&kept);
#undef TOLD
}

/* ch6 4.9.14: what a program made of the pixels is made again when the file was edited, and only
   then. In a slice of the image it asks the same. */
static void check_an_edited_image_has_another_version(void) {
    ludo_arena kept = {0};
    save("rock.png", PICTURE "2x2");
    save("main.ludo",
         "extern image rock = \"rock.png\"\npersist seen: !u32 = 0\n"
         "part := rock.slice_image({ position = $.vec2(0.0, 0.0), size = $.vec2(2.0, 2.0) "
         "})\n" FRAME("  return if part.image_version() == seen\n  seen! = rock.image_version()\n"
                      "  text: ![64]u8 = { [_] = 0 }\n"
                      "  $.print(format(text!, \"{}: {} of {}\", seen, rock.read_pixels().len,\n"
                      "    rock.read_pixels()[0] & 0xffffff))\n"));
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .has_slots = true};
    host.stub.memory = &kept;
    runner *r = run_open(at("main.ludo"), NULL, 0, RUN_FILES_BY_PATH, &compiled);
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("1: 4 of 1 "));
    save("rock.png", PICTURE "3x5");
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("1: 4 of 1 2: 15 of 2 "));
    listen();
    save("rock.png", "half");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && printed_is("1: 4 of 1 2: 15 of 2 "));
    LUDO_CHECK(run_reloaded(r).count == 0 && finish(r) == 0);
    ludo_arena_destroy(&kept);
}

/* Sprites follow their palette (#365), by the copy of nekomata that Rooftops has: after a save of
   the palette and after one of the PNG. It is here too, as a reload that loses the image is ludo's
   mistake. The made-up host paints every pixel of a PNG in its version: 0x000001, and 0x000002 once
   edited. */
static void check_sprites_follow_their_palette(void) {
#define ROOFTOPS "examples/rooftops/"
#define PALETTE(first)                                                                             \
    "use \"nekomata\"\npub const SLOTS: [2]nekomata.PaletteSlot = {\n"                             \
    "  { name = \"coat\", painted = 1, colour = " first " },\n"                                    \
    "  { name = \"scarf\", painted = 2, colour = 7 },\n}\n"
    static const char *const parts[] = {"nekomata", "letters", "palettes", "pause", "pause_look",
                                        "picture",  "players", "prompts",  "saves", "sheets"};
    char to[512];
    (void)snprintf(to, sizeof to, "%s/libs", folder);
    (void)mkdir(to, 0777);
    (void)snprintf(to, sizeof to, "%s/libs/nekomata", folder);
    (void)mkdir(to, 0777);
    ludo_arena kept = {0};
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) {
        char from[128];
        (void)snprintf(from, sizeof from, ROOFTOPS "libs/nekomata/%s.ludo", parts[i]);
        save(from + strlen(ROOFTOPS), read_text(from));
    }
    save("cat.png", PICTURE "2x2");
    save("palette.ludo", PALETTE("1"));
    save("main.ludo",
         "use \"nekomata\"\nuse \"./palette.ludo\"\nextern image cat = \"cat.png\"\n"
         "persist cats: !nekomata.Recoloured = nekomata.recoloured(cat, palette.SLOTS)\n"
         "persist seen: !u32 = 0\n" FRAME(
             "  cats!.follow(cat, palette.SLOTS)\n  pixels := cats.image.read_pixels()\n"
             "  now := pixels[pixels.len - 1] & 0xffffff\n  return if now == seen\n"
             "  seen! = now\n  text: ![64]u8 = { [_] = 0 }\n"
             "  $.print(format(text!, \"{} of {}\", pixels.len, now))\n"));
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .has_slots = true};
    host.stub.memory = &kept;
    runner *r = run_open(at("main.ludo"), NULL, 0, RUN_FILES_BY_PATH, &compiled);
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("4 of 1 "));
    save("palette.ludo", PALETTE("9"));
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("4 of 1 4 of 9 "));
    save("cat.png", PICTURE "3x5");
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("4 of 1 4 of 9 15 of 7 "));
    LUDO_CHECK(host.stub.pixel_images.count == 1);
    LUDO_CHECK(finish(r) == 0);
    ludo_arena_destroy(&kept);
#undef PALETTE
#undef ROOFTOPS
}

/* ch6 4.12.2: an image to draw into is its `persist`'s, so a save goes on with the same one, and
   new code may ask for another before its first frame. */
static void check_a_target_image_outlives_a_save(void) {
#define SMALL                                                                                      \
    "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(32.0, 18.0))\n"
#define LARGE                                                                                      \
    "persist large: !$.graphics.Image = $.graphics.create_target_image($.vec2(64.0, 36.0))\n"
#define DRAWN(image, color)                                                                        \
    "  " image "_page: !Target = $.graphics.draw_into(" image "!)\n"                               \
    "  " image                                                                                     \
    "_page!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(8.0, 8.0), paint = " color      \
    " })\n" SPRITE(image)
    ludo_arena kept = {0};
    save("main.ludo",
         "persist x: !f32 = 0.0\n" SMALL FRAME(MOVES DRAWN("small", "$.rgb8(1, 2, 3)")));
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .has_slots = true};
    host.stub.memory = &kept;
    runner *r = run_open(at("main.ludo"), NULL, 0, RUN_FILES_BY_PATH, &compiled);
    frames(r, NOTICED);
    listen();
    save("main.ludo",
         "persist x: !f32 = 0.0\n" SMALL FRAME(MOVES DRAWN("small", "$.rgb8(3, 2, 1)")));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && run_reloaded(r).count == 1 && host.stub.target_images.count == 1);
    save("main.ludo", "persist x: !f32 = 0.0\n" SMALL LARGE FRAME(MOVES DRAWN(
                          "small", "$.rgb8(3, 2, 1)") DRAWN("large", "$.rgb8(1, 2, 3)")));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && run_reloaded(r).count == 2 && host.stub.target_images.count == 2);
    LUDO_CHECK(draws("drawn into") && host.sprite_position.x > (float)(2 * NOTICED));
    LUDO_CHECK(finish(r) == 0);
    ludo_arena_destroy(&kept);
#undef DRAWN
#undef LARGE
#undef SMALL
}

/* ch6 4.9.3.1: so is a pixel image, with what was written to it. New code makes no other. */
static void check_a_pixel_image_outlives_a_save(void) {
#define PAINTED(colour)                                                                            \
    "persist own: !$.graphics.Image = $.graphics.create_pixel_image($.vec2(2.0, 1.0))\n"           \
    "persist painted: !bool = false\npersist told: !u64 = 0\n" FRAME(                              \
        "  if not painted then\n    pixels: ![]u32 = own!.get_pixels()\n"                          \
        "    pixels![1] = " colour "\n    painted! = true\n  end\n"                                \
        "  return if told == " colour "\n  told! = " colour "\n"                                   \
        "  text: ![32]u8 = { [_] = 0 }\n"                                                          \
        "  $.print(format(text!, \"" colour ": {}\", own.read_pixels()[1]))\n")
    ludo_arena kept = {0};
    save("main.ludo", PAINTED("5"));
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX, .has_slots = true};
    host.stub.memory = &kept;
    runner *r = run_open(at("main.ludo"), NULL, 0, RUN_FILES_BY_PATH, &compiled);
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("5: 5 "));
    save("main.ludo", PAINTED("6"));
    frames(r, NOTICED);
    LUDO_CHECK(printed_is("5: 5 6: 5 ") && host.stub.pixel_images.count == 1);
    LUDO_CHECK(run_reloaded(r).count == 1 && finish(r) == 0);
    ludo_arena_destroy(&kept);
#undef PAINTED
}

#define STAYS "the last good picture stays: made up"

static void check_a_broken_image_keeps_the_last_good_one(void) {
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, 1);
    /* Broken, broken again, and gone: each is said once, over the picture until it is mended. */
    for (int i = 0; i < 3; i++) {
        listen();
        if (i < 2) {
            save("rock.png", "half");
        } else {
            LUDO_CHECK(remove_file(at("rock.png")));
        }
        frames(r, 2 * NOTICED);
        LUDO_CHECK(heard() == 1 && strstr(told, "rock.png: made up") != NULL);
        LUDO_CHECK(strstr(told, "\"producer\":\"run\"") != NULL && strstr(told, "warning") == NULL);
        LUDO_CHECK(strstr(told, "\"entity\":\"rock\"") != NULL);
        LUDO_CHECK(draws("grey") && banner_is("rock.png", STAYS));
    }
    LUDO_CHECK(host.sprite_position.x == (float)(1 + 6 * NOTICED));
    listen();
    save("rock.png", PICTURE "red");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && draws("red") && host.overlay[0] == '\0');
    LUDO_CHECK(finish(r) == 0);
}

/* ch5 8.7.1: the last good picture is the runner's, so a restart has it too. */
static void check_a_restart_keeps_the_last_good_image(void) {
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, 3);
    listen();
    LUDO_CHECK(remove_file(at("rock.png")));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && draws("grey"));
    press_f5(r);
    host.f5 = false;
    frames(r, 1);
    LUDO_CHECK(host.sprite_position.x <= 2.0f && run_status(r) == 0); /* it began again */
    LUDO_CHECK(draws("grey") && banner_is("rock.png", STAYS));
    LUDO_CHECK(finish(r) == 0);
}

/* The first look finds half a file, and that is not read. */
static void check_an_image_that_takes_its_time(void) {
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    for (int i = 0; i < 10; i++) {
        save("rock.png", "half");
        frames(r, 5); /* less than the time between two looks */
    }
    save("rock.png", PICTURE "red");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && draws("red") && host.images_read == 2);
    LUDO_CHECK(finish(r) == 0);
}

#define TWO_IMAGES "extern image ship = \"ship.png\"\n" ROCK_IMAGE

/* An image that a save has just declared comes with it. One that is not there leaves the old code
   playing, and once it is there the save plays, with nothing more to be done. */
static void check_an_image_that_an_edit_declares(void) {
    (void)remove_file(at("ship.png")); /* what an earlier run left */
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("ship")));
    frames(r, 2 * NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "\"kind\":\"asset-resolution-failure\"") != NULL);
    LUDO_CHECK(strncmp(host.overlay, "main.ludo:1\ncannot load ", 24) == 0);
    LUDO_CHECK(strstr(host.overlay, "ship.png: made up\n") != NULL);
    LUDO_CHECK(draws("grey") && host.sprite_position.x == (float)(1 + 2 * NOTICED));
    /* There, but no picture: another save, so it is said again. */
    listen();
    save("ship.png", "half");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && draws("grey") && run_reloaded(r).count == 0);
    /* The old code's image can still be edited. */
    listen();
    save("rock.png", PICTURE "red");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && draws("red") && host.overlay[0] != '\0');
    const uint64_t saved = host.now;
    save("ship.png", PICTURE "ship");
    frames(r, NOTICED);
    LUDO_CHECK(draws("ship") && host.overlay[0] == '\0' && run_reloaded(r).count == 1);
    LUDO_CHECK(run_reloaded(r).save_to_screen < SECOND / 4 && host.now > saved);
    LUDO_CHECK(host.sprite_position.x == (float)(1 + 5 * NOTICED));
    /* The first one's handle is as it was, wherever it is declared now. */
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("rock")));
    frames(r, NOTICED);
    LUDO_CHECK(draws("red") && host.image_count == 2);
    LUDO_CHECK(finish(r) == 0);
}

/* A save that no longer needs the image is not waited for: the image then changes nothing. */
static void check_an_image_that_no_save_wants_any_more(void) {
    (void)remove_file(at("ship.png"));
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("ship")));
    frames(r, NOTICED);
    save("main.ludo", "frame(");
    frames(r, NOTICED);
    LUDO_CHECK(heard() >= 2);
    listen();
    save("ship.png", PICTURE "ship");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && draws("grey") && run_reloaded(r).count == 0);
    LUDO_CHECK(strncmp(host.overlay, "main.ludo:1\n", 12) == 0);
    LUDO_CHECK(finish(r) == 0);
}

/* The source and its new image, saved in the same moment. */
static void check_a_source_and_its_image_together(void) {
    (void)remove_file(at("ship.png"));
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("ship")));
    save("rock.png", PICTURE "red");
    save("ship.png", PICTURE "ship");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && draws("ship") && run_reloaded(r).count == 1);
    listen(); /* and a source that is still being written when the image it waited for is there */
    save("main.ludo", "extern image boat = \"boat.png\"\n" ROCK_IMAGE FRAME(MOVES SPRITE("boat")));
    (void)remove_file(at("boat.png"));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && draws("ship"));
    listen();
    save("boat.png", PICTURE "boat");
    for (int i = 0; i < 10; i++) {
        save("main.ludo", "extern image boat = \"bo");
        frames(r, 5);
    }
    save("main.ludo", "extern image boat = \"boat.png\"\n" ROCK_IMAGE FRAME(MOVES SPRITE("boat")));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && draws("boat") && run_reloaded(r).count == 2);
    LUDO_CHECK(finish(r) == 0);
}

/* The file goes, and then the source is saved: what is open stays open (ch5 8.7, 8.8), whether the
   new code still draws it or not. Only an edit that declares it anew has to find it. */
static void check_an_image_that_goes_missing(void) {
    save("ship.png", PICTURE "ship");
    save("rock.png", PICTURE "grey");
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    LUDO_CHECK(remove_file(at("rock.png"))); /* both in one look */
    save("main.ludo", TWO_IMAGES FRAME("  x! += 2.0\n" SPRITE("rock")));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "\"producer\":\"run\"") != NULL);
    LUDO_CHECK(draws("grey") && banner_is("rock.png", STAYS));
    LUDO_CHECK(run_reloaded(r).count == 1 && host.sprite_position.x > (float)(NOTICED + 10));
    listen();
    save("main.ludo", TWO_IMAGES FRAME("  x! = 7.0\n" SPRITE("rock"))); /* it is still gone */
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && draws("grey") && host.sprite_position.x == 7.0f);
    LUDO_CHECK(banner_is("rock.png", STAYS) && run_reloaded(r).count == 2);
    /* No longer declared: nothing to say of it, and nothing said when it is saved. */
    listen();
    save("main.ludo",
         "extern image ship = \"ship.png\"\npersist x: !f32 = 0.0\n" FRAME(MOVES SPRITE("ship")));
    frames(r, NOTICED);
    LUDO_CHECK(draws("ship") && host.overlay[0] == '\0');
    save("rock.png", "half");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 0 && host.overlay[0] == '\0');
    /* Declared again, the old picture is no answer; and it comes as soon as the file does. */
    listen();
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("rock")));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "asset-resolution-failure") != NULL && draws("ship"));
    save("rock.png", PICTURE "red");
    frames(r, NOTICED);
    LUDO_CHECK(draws("red") && host.overlay[0] == '\0' && host.image_count == 2);
    LUDO_CHECK(finish(r) == 0);
}

/* What was edited while no code declared it is not shown as it was. */
static void check_an_image_edited_while_nothing_uses_it(void) {
    save("ship.png", PICTURE "ship");
    save("rock.png", PICTURE "grey");
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("ship")));
    runner *r = play(&compiled);
    frames(r, 1);
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    frames(r, NOTICED);
    save("ship.png", PICTURE "boat");
    frames(r, NOTICED);
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("ship")));
    frames(r, NOTICED);
    LUDO_CHECK(draws("boat") && host.image_count == 2);
    LUDO_CHECK(finish(r) == 0);
}

/* A mistake in the source and a broken image, and each mended alone. */
static void check_two_things_are_wrong(void) {
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&compiled);
    frames(r, 1);
    listen();
    save("main.ludo", ROCK_IMAGE FRAME("  y: i32 = 1.0\n"));
    frames(r, NOTICED);
    save("rock.png", "half");
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 2 && draws("grey"));
    LUDO_CHECK(banner_is("main.ludo:4",
                         "a float literal where an integer is expected: `1.0`\nrock.png\n" STAYS));
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    frames(r, NOTICED);
    LUDO_CHECK(banner_is("rock.png", STAYS));
    save("rock.png", PICTURE "red");
    frames(r, NOTICED);
    LUDO_CHECK(draws("red") && host.overlay[0] == '\0');
    LUDO_CHECK(finish(r) == 0);
}

/* The last picture stays as it was drawn. The new image is in the first frame after a fix, or after
   F5, and one that is broken is told of under the pause, whose own text stays. */
static void check_an_image_edited_while_paused(void) {
#define FAULTS(by)                                                                                 \
    ROCK_IMAGE "persist left: !i32 = 2\n" FRAME(                                                   \
        MOVES SPRITE("rock") "  left! -= 1\n  _ = 12 / (" by ")\n")
    save("rock.png", PICTURE "grey");
    save("main.ludo", FAULTS("left"));
    listen();
    runner *r = play(&compiled);
    turns(r, 5);
    LUDO_CHECK(heard() == 1 && host.shown == 1 && run_status(r) == 1);
    listen();
    save("rock.png", PICTURE "red");
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 0 && host.images_read == 2 && run_status(r) == 1);
    LUDO_CHECK(host.shown == 1 && draws("grey")); /* no frame was run */
    LUDO_CHECK(shows_text("Paused: save a fix, or F5 to restart\nmain.ludo:8\n"));
    listen();
    save("rock.png", "half");
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "rock.png: made up") != NULL && run_status(r) == 1);
    LUDO_CHECK(shows_text("Paused: save a fix, or F5 to restart\nrock.png\n" STAYS
                          "\n\nmain.ludo:8\ninteger divide by zero"));
    listen();
    save("rock.png", PICTURE "blue");
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 0 && host.shown == 1 && !strstr(host.overlay, "rock.png"));
    save("main.ludo", FAULTS("left * 0 + 1"));
    turns(r, NOTICED);
    LUDO_CHECK(run_status(r) == 0 && draws("blue") && host.overlay[0] == '\0');
    LUDO_CHECK(host.sprite_position.x == (float)(1 + host.shown)); /* from the fault's values */
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);

    save("main.ludo", FAULTS("left"));
    listen();
    r = play(&compiled);
    turns(r, 5);
    save("rock.png", "half");
    turns(r, NOTICED);
    press_f5(r); /* the image has gone, but it is open (ch5 8.8) */
    host.f5 = false;
    turns(r, 1);
    LUDO_CHECK(heard() == 2 && run_status(r) == 0 && host.shown == 2 && draws("blue"));
    LUDO_CHECK(banner_is("rock.png", STAYS));
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);
}

/* ch5 8.4: no frame has run. The image's own save is the fix, also when the source was saved with
   a mistake meanwhile. */
static void check_an_image_missing_at_the_start(void) {
    (void)remove_file(at("ship.png"));
    save("rock.png", PICTURE "grey");
    save("main.ludo", TWO_IMAGES FRAME(MOVES SPRITE("ship")));
    listen();
    runner *r = play(&compiled);
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && run_status(r) == 1 && host.shown == 0 && shows_text("ship.png"));
    listen(); /* one that is no picture is the same fault again */
    save("ship.png", "half");
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "asset-resolution-failure") != NULL);
    LUDO_CHECK(run_status(r) == 1 && host.shown == 0);
    listen(); /* another image is no fix */
    save("rock.png", PICTURE "red");
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 0 && run_status(r) == 1 && host.shown == 0);
    listen();
    save("main.ludo", "frame(");
    turns(r, NOTICED);
    LUDO_CHECK(heard() >= 1 && run_status(r) == 1);
    listen();
    save("ship.png", PICTURE "ship");
    turns(r, NOTICED);
    LUDO_CHECK(heard() == 0 && run_status(r) == 0 && draws("ship"));
    LUDO_CHECK(host.sprite_position.x == (float)host.shown);
    LUDO_CHECK(strncmp(host.overlay, "main.ludo:1\n", 12) == 0); /* that save still does not play */
    host.flushed = 0;
    LUDO_CHECK(finish(r) == 0);
}

/* The interpreter does not look for saves, of images no more than of sources. */
static void check_the_interpreter_reads_an_image_once(void) {
    save("rock.png", PICTURE "grey");
    save("main.ludo", ROCK_IMAGE FRAME(MOVES SPRITE("rock")));
    runner *r = play(&interpreter);
    frames(r, 1);
    save("rock.png", PICTURE "red");
    frames(r, NOTICED);
    LUDO_CHECK(draws("grey") && host.images_read == 1);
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

/* ---- A tool (ch6 8.19) ------------------------------------------------------------------- */

#define TOOL(body) "extern folder project\n" FRAME(body)

/* Tries to start main.ludo on this folder, or on NULL, which must come to nothing. */
static void expect_refused(const engine *on, const char *works_in, run_files files,
                           const char *why) {
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX};
    listen();
    runner *r = run_open(at("main.ludo"), works_in, 0, files, on);
    LUDO_CHECK(!run_turn(r) && run_close(r) == 2);
    LUDO_CHECK(heard() == 1);
    char expected[1024];
    (void)snprintf(expected, sizeof expected, why, at("main.ludo"), at("main.ludo"));
    if (strcmp(told, expected) != 0) {
        (void)fprintf(stderr, "expected:\n%sgot:\n%s", expected, told);
    }
    LUDO_CHECK(strcmp(told, expected) == 0);
    LUDO_CHECK(host.open == 0 && host.entered == 0 && host.printed[0] == '\0');
}

static void check_who_starts_a_tool(void) {
    static const engine *const engines[] = {&interpreter, &compiled};
    for (size_t i = 0; i < 2; i++) {
        save("main.ludo", "$.print(\"ran\")\n" TOOL(""));
        expect_refused(engines[i], NULL, RUN_FILES_BY_PATH,
                       "ludo: %s is a tool, and works in a folder: ludo tool %s FOLDER\n");
        expect_refused(engines[i], NULL, RUN_FILES_BY_NAME,
                       "ludo: %s is a tool, and no tool runs in a browser\n");
        expect_refused(engines[i], "no/such", RUN_FILES_BY_PATH,
                       "ludo: there is no folder: no/such\n");
        save("main.ludo", "$.print(\"ran\")\n" FRAME(""));
        expect_refused(engines[i], MADE_UP_FOLDER, RUN_FILES_BY_PATH,
                       "ludo: %s declares no folder, so it is no tool: ludo %s\n");
    }
}

/* What a save changes is the tool: the folder, and the listing that it goes on with, stay. */
static void check_a_tool_is_reloaded(void) {
#define LISTER(word)                                                                               \
    "persist count: !usize = 0\n" TOOL(                                                            \
        "  if count == 0 then\n    count! = project.list_files() rescue return\n  end\n"           \
        "  bytes := project.read_file(\"b.txt\") rescue return\n"                                  \
        "  $.print(\"" word "\")\n  $.print(project.listed_file(count - 1))\n  $.print(bytes)\n")
    save("main.ludo", LISTER("old"));
    host = (ludo_platform){.now = 5 * SECOND, .shortest = UINT64_MAX};
    LUDO_CHECK(ludo_stub_folder_put(&host.folder, "a.txt", "one", 3) &&
               ludo_stub_folder_put(&host.folder, "b.txt", "two", 3));
    runner *r = run_open(at("main.ludo"), MADE_UP_FOLDER, 0, RUN_FILES_BY_PATH, &compiled);
    LUDO_CHECK(strcmp(host.works_in, MADE_UP_FOLDER) == 0);
    frames(r, 1);
    LUDO_CHECK(strcmp(host.printed, "old b.txt two ") == 0);
    LUDO_CHECK(ludo_stub_folder_put(&host.folder, "b.txt", "three", 5) &&
               ludo_stub_folder_put(&host.folder, "c.txt", "", 0));
    save("main.ludo", LISTER("new"));
    for (int i = 0; strstr(host.printed, "new") == NULL && i < NOTICED; i++) {
        host.printed[0] = '\0';
        memset(host.printed, 0, sizeof host.printed);
        frames(r, 1);
    }
    LUDO_CHECK(strcmp(host.printed, "new b.txt three ") == 0);
    /* F5 starts it again, and then nothing is listed yet. */
    memset(host.printed, 0, sizeof host.printed);
    host.f5 = true;
    frames(r, 1);
    host.f5 = false;
    memset(host.printed, 0, sizeof host.printed);
    frames(r, 1);
    LUDO_CHECK(strcmp(host.printed, "new c.txt three ") == 0);
    ludo_stub_folder_destroy(&host.folder);
    LUDO_CHECK(finish(r) == 0);
}

/* The folder came with the start. */
static void check_a_save_makes_no_tool(void) {
    save("main.ludo", GAME("9"));
    runner *r = play(&compiled);
    until_red(r, 9);
    listen();
    save("main.ludo", "extern folder project\n" GAME("8"));
    frames(r, NOTICED);
    LUDO_CHECK(heard() == 1 && strstr(told, "become a tool while the program runs") != NULL);
    LUDO_CHECK(host.rect.paint.color.r == 9);
    save("main.ludo", GAME("7"));
    until_red(r, 7);
    LUDO_CHECK(finish(r) == 0);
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
    check_a_library_that_comes_later();
    check_a_save_that_takes_its_time();
    check_a_reload_is_timed();
    check_what_cannot_play_leaves_the_old();
    check_a_save_that_does_not_compile_shows_a_banner();
    check_the_banner_says_why();
    check_the_program_cannot_see_the_banner();
    check_a_top_level_that_faults();
    check_a_fault_after_a_reload_is_in_the_new_source();
    check_what_a_fault_keeps_after_a_reload();
    check_a_fault_pauses_and_a_fix_goes_on();
    check_calls_without_an_end_pause();
    check_a_save_that_is_no_fix();
    check_a_fault_before_the_first_frame();
    check_f5_starts_again();
    check_whose_the_keyboard_is();
    check_f5_after_a_fault();
    check_the_report_is_whole();
    check_a_frame_limit_and_the_window();
    check_what_the_host_cannot_draw_pauses();
    check_what_the_host_cannot_draw_and_f5();
    check_each_declaration_by_name_and_type();
    check_values_of_declared_types();
    check_lists_go_on();
    check_a_top_level_that_faults_in_the_middle_of_lists();
    check_a_fix_goes_on_with_lists();
    check_a_changed_struct_keeps_its_fields();
    check_a_type_is_what_it_is_made_of();
    check_what_is_taken_whole();
    check_another_length_is_fresh();
    check_a_list_keeps_its_items();
    check_an_enum_keeps_its_value();
    check_an_optional_keeps_its_value();
    check_a_field_without_a_default();
    check_a_tree_changes_again_and_again();
    check_lists_that_were_rebuilt_for_nothing();
    check_the_reference_program_keeps_its_rocks();
    check_type_after_type();
    check_a_distinct_struct();
    check_a_kept_list_lives_on();
    check_a_changed_type_that_does_not_play();
    check_a_type_that_changes_while_paused();
    check_text_of_earlier_builds();
    check_old_code_goes();
    check_text_is_taken_where_it_is_read();
    check_slots_are_opened_once();
    check_a_compiled_slot_after_a_reload();
    check_a_kept_slot_after_a_reload();
    check_a_slot_is_not_undone();
    check_f5_is_the_programs_key_too();
    check_an_edited_image_shows();
    check_an_edited_image_shows_in_its_slices();
    check_an_edited_image_has_its_new_size();
    check_an_edited_image_has_another_version();
    check_sprites_follow_their_palette();
    check_a_target_image_outlives_a_save();
    check_a_pixel_image_outlives_a_save();
    check_a_broken_image_keeps_the_last_good_one();
    check_a_restart_keeps_the_last_good_image();
    check_an_image_that_takes_its_time();
    check_an_image_that_an_edit_declares();
    check_an_image_that_no_save_wants_any_more();
    check_a_source_and_its_image_together();
    check_an_image_that_goes_missing();
    check_an_image_edited_while_nothing_uses_it();
    check_two_things_are_wrong();
    check_an_image_edited_while_paused();
    check_an_image_missing_at_the_start();
    check_the_interpreter_reads_an_image_once();
    check_who_starts_a_tool();
    check_a_tool_is_reloaded();
    check_a_save_makes_no_tool();
    check_structures();
    if (ludo_test_failures != 0) {
        (void)fprintf(stderr, "%d check(s) failed\n", ludo_test_failures);
        return 1;
    }
    (void)puts("ok");
    return 0;
}
