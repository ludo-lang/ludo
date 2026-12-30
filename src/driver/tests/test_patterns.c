/* The ludo skill's patterns (#308): each program in patterns.md is taken from the page, checked,
   and played interpreted and compiled, and must do what the page says it does. A program with
   no row here, or a row with no program, fails. */
#include "compare.h"
#include "ludo_compiler.h"
#include "test.h"

#include <string.h>

#define PAGE ".agents/skills/ludo/references/patterns.md"
#define NOTE(when, frequency) when ", play\twaveform=2\tfrequency=" frequency " "

enum { SHOWS_MAX = 10 };

/* One way to play a program, and lines of the record it must leave. */
typedef struct expected {
    const char *heading; /* the section of the page that has the program */
    uint64_t frames;
    uint64_t cursor_step; /* sample frames heard in one frame, at 48000 a second */
    bool second_visit;
    const char *shows[SHOWS_MAX]; /* and then NULL */
} expected;

/* Button one goes down in the second frame. */
static const held press[] = {{.frames = 1}, {.frames = 30, .buttons = 1u << LUDO_BUTTON_ONE}};

/* Rows of one heading stand together, in the page's order. */
static const expected rows[] = {
    /* Notes are an eighth of a second apart, seven and a half frames, so every other one is due
       between two frames. The second is played in frame 6, two and a half frames early. */
    {"A song in time",
     22,
     800,
     false,
     {NOTE("frame 1", "220"), NOTE("frame 6", "261.630005"), "delay=0.0416666",
      NOTE("frame 21", "440")}},
    /* Each frame is as long as two notes, and no note is lost. */
    {"A song in time",
     5,
     12000,
     false,
     {NOTE("frame 1", "220"), NOTE("frame 2", "261.630005"), NOTE("frame 2", "329.630005"),
      NOTE("frame 3", "440"), NOTE("frame 3", "392"), NOTE("frame 4", "329.630005"),
      NOTE("frame 4", "293.660004"), NOTE("frame 5", "246.940002"), NOTE("frame 5", "220")}},
    {"A slide by semitones",
     20,
     800,
     false,
     {NOTE("frame 2", "130"), "frame 3, set_voice\tvoice=1\tfrequency=145.920059 ",
      "frame 14, set_voice\tvoice=1\tfrequency=520 "}},
    {"A seed that changes between visits",
     2,
     800,
     false,
     {"storage_write\tslot=1\tbytes='\\x01\\x00\\x00\\x00'", "position.x=1 "}},
    {"A seed that changes between visits",
     2,
     800,
     true,
     {"storage_write\tslot=1\tbytes='\\xbay7\\x9e'", "position.x=10 "}},
};
enum { ROWS = sizeof rows / sizeof rows[0] };

/* A line of the page, ended in place; *at moves on to the next. NULL at the end. */
static char *next_line(char **at) {
    char *line = *at;
    if (*line == '\0') {
        return NULL;
    }
    char *end = strchr(line, '\n');
    if (end != NULL) {
        *end = '\0';
        *at = end + 1;
    } else {
        *at = line + strlen(line);
    }
    return line;
}

/* The next program, and the heading it is under, which stays when the section has two. */
static char *next_program(char **at, const char **heading) {
    for (char *line = next_line(at); line != NULL; line = next_line(at)) {
        if (strncmp(line, "## ", 3) == 0) {
            *heading = line + 3;
        } else if (strcmp(line, "```ludo") == 0) {
            char *program = *at;
            char *end = strstr(program, "\n```\n");
            if (end == NULL) {
                return NULL;
            }
            end[1] = '\0';
            *at = end + strlen("\n```\n");
            return program;
        }
    }
    return NULL;
}

/* What `ludo check` prints a `pending` line for. */
static bool all_checked(const ludo_checked_program *checked) {
    const ludo_module *module = &checked->modules[0];
    const ludo_ast *ast = &module->file->ast;
    bool all = checked->module_count == 1;
    for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
         it = ast->nodes[it].next_sibling) {
        all = all && checked->facts[module->base + it].state != LUDO_CHECK_PENDING;
    }
    return all;
}

static bool plays(const subject *program, const expected *row) {
    /* Where there is no compiler, the interpreter alone is tested. */
    const engine *second = ludo_compiler_runs_here() ? &compiled : &interpreter;
    ludo_stub_answers answers = ludo_stub_answers_quiet;
    answers.audio_cursor_step = row->cursor_step;
    size_t show_count = 0;
    while (show_count < SHOWS_MAX && row->shows[show_count] != NULL) {
        show_count++;
    }
    const play how = {.frames = row->frames,
                      .answers = &answers,
                      .script = press,
                      .script_count = sizeof press / sizeof press[0],
                      .stored_by = row->second_visit ? &interpreter : NULL,
                      .shows = row->shows,
                      .show_count = show_count};
    return plays_the_same(program, &interpreter, second, &how);
}

int main(void) {
    ludo_arena arena = {0};
    size_t length = 0;
    char *page = read_file(&arena, PAGE, &length);
    LUDO_CHECK(page != NULL);
    if (page != NULL) {
        page[length] = '\0'; /* read_file leaves room for it */
    }
    const char *heading = "";
    size_t row = 0;
    for (char *source = NULL; page != NULL && (source = next_program(&page, &heading)) != NULL;) {
        subject program;
        LUDO_CHECK(subject_from_source(&program, heading, source));
        LUDO_CHECK(program.checked != NULL && all_checked(program.checked));
        const size_t first = row;
        for (; row < ROWS && strcmp(rows[row].heading, heading) == 0; row++) {
            LUDO_CHECK(program.checked != NULL && plays(&program, &rows[row]));
        }
        if (row == first) {
            (void)fprintf(stderr, PAGE ": nothing says what to expect of `%s`\n", heading);
        }
        LUDO_CHECK(row != first);
        subject_close(&program);
    }
    LUDO_CHECK(row == ROWS);
    ludo_arena_destroy(&arena);
    if (ludo_test_failures != 0) {
        (void)fprintf(stderr, "%d check(s) failed\n", ludo_test_failures);
        return 1;
    }
    (void)puts("ok");
    return 0;
}
