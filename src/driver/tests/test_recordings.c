/* mypong's recorded Matches (#271): each is played by examples/mypong/replay.ludo, interpreted
   and compiled, which compares every step with what the original did.

     build/test_recordings                  all, then unrecorded.ludo, heard*.ludo, changed rules
     build/test_recordings plain_returns    one or some

   A recording is text (examples/mypong/recordings/README.md) and is never edited. The program
   finds it in its slot as bytes, made here: examples/mypong/replay/recording.ludo says what they
   are. This knows no name of the game's. */
#include "compare.h"
#include "ludo_compiler.h"
#include "test.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MYPONG "examples/mypong/"

static const char *const recordings[] = {
    "plain_returns",
    "smashes",
    "blocks",
    "staggers",
    "side_touches",
    "english_at_speed",
    "extra_serve",
    "playground_end_walls",
    "playground_top_speed",
    "playground_by_hand",
    "cpu_rookie",
    "cpu_club",
    "cpu_pro",
    "cpu_champion",
    "cpu_on_both_sides",
    "cpu_adaptive",
    "attract_mode",
};

/* More than the longest one needs, at replay.ludo's 120 steps a frame. */
enum { FRAMES = 100 };

/* Where `part` is in a text that does not end in a zero, or its length. */
static size_t find(const char *text, size_t length, const char *part) {
    const size_t size = strlen(part);
    for (size_t at = 0; at + size <= length; at++) {
        if (memcmp(text + at, part, size) == 0) {
            return at;
        }
    }
    return length;
}

/* ---- A recording as bytes --------------------------------------------------------------- */

enum { END, STEP, FIELD, EVENT, CONTROL };
enum { WORD, WHOLE, NEGATIVE, REAL, MINUS };
enum { NAMES_MAX = 255, NAME_MAX_LENGTH = 32, WHOLE_MAX = 65535 };

typedef struct packed {
    ludo_arena arena;
    uint8_t *bytes;
    size_t length;
    size_t capacity;
    char names[NAMES_MAX][NAME_MAX_LENGTH]; /* so far, each at its number */
    size_t name_count;
    bool failed;
} packed;

static void put(packed *out, unsigned byte) {
    uint8_t *bytes =
        ludo_arena_grow(&out->arena, out->bytes, out->length, &out->capacity, sizeof *out->bytes);
    if (bytes == NULL) {
        out->failed = true;
        return;
    }
    out->bytes = bytes;
    out->bytes[out->length++] = (uint8_t)byte;
}

/* The lowest byte first. */
static void put_whole(packed *out, uint64_t value, int size) {
    for (int i = 0; i < size; i++) {
        put(out, (unsigned)(value >> (8 * i)) & 0xFFu);
    }
}

static void put_text(packed *out, const char *text) {
    const size_t length = strlen(text);
    out->failed = out->failed || length >= NAME_MAX_LENGTH;
    put(out, (unsigned)length);
    for (size_t i = 0; i < length; i++) {
        put(out, (unsigned char)text[i]);
    }
}

static void put_name(packed *out, const char *name) {
    size_t i = 0;
    while (i < out->name_count && strcmp(out->names[i], name) != 0) {
        i++;
    }
    put(out, (unsigned)i);
    if (i < out->name_count) {
        return;
    }
    put_text(out, name);
    if (i == NAMES_MAX || strlen(name) >= NAME_MAX_LENGTH) {
        out->failed = true;
        return;
    }
    (void)strcpy(out->names[out->name_count++], name);
}

static void put_number(packed *out, double value) {
    const double size = fabs(value);
    if (size <= (double)WHOLE_MAX && size == floor(size)) {
        put(out, value < 0 ? NEGATIVE : WHOLE);
        put_whole(out, (uint64_t)size, 2);
        return;
    }
    /* size is digits / 2^halvings, with 53 bits of digits at most. */
    int exponent = 0;
    uint64_t digits = (uint64_t)ldexp(frexp(size, &exponent), 53);
    int halvings = 53 - exponent;
    while (halvings > 0 && digits % 2 == 0) {
        digits /= 2;
        halvings--;
    }
    out->failed =
        out->failed || halvings < 0 || halvings > 255 || ldexp((double)digits, -halvings) != size;
    put(out, value < 0 ? MINUS : REAL);
    put(out, (unsigned)halvings & 0xFFu);
    put_whole(out, digits, 7);
}

/* `name=value` */
static void put_field(packed *out, char *field) {
    char *value = strchr(field, '=');
    if (value == NULL) {
        out->failed = true;
        return;
    }
    *value++ = '\0';
    put(out, FIELD);
    put_name(out, field);
    char *end = value;
    const double number = strtod(value, &end);
    if (end != value && *end == '\0') {
        put_number(out, number);
    } else {
        put(out, WORD);
        put_name(out, value);
    }
}

/* One line but the first, which is a comment. The step's number comes first, if it has one. */
static void put_line(packed *out, char *line, bool is_step) {
    for (char *word = strtok(line, " "); word != NULL; word = strtok(NULL, " ")) {
        if (is_step) {
            const unsigned long step = strtoul(word, NULL, 10);
            out->failed = out->failed || step > WHOLE_MAX;
            put(out, STEP);
            put_whole(out, step, 2);
            is_step = false;
        } else if (word[0] == '!') {
            put(out, EVENT);
            put_name(out, word + 1);
        } else if (word[0] == '>') {
            put(out, CONTROL);
            put_name(out, word + 1);
        } else {
            put_field(out, word);
        }
    }
}

/* False when the recording is not there or cannot be said in these bytes. */
static bool pack(packed *out, const char *name) {
    char path[256];
    size_t length = 0;
    (void)snprintf(path, sizeof path, MYPONG "recordings/%s.txt", name);
    *out = (packed){0};
    char *text = read_file(&out->arena, path, &length);
    if (text == NULL) {
        return false;
    }
    put_text(out, name);
    size_t line = 0;
    for (size_t from = 0, to = 0; to < length; to++) {
        if (text[to] == '\n') {
            text[to] = '\0';
            if (line > 0) {
                put_line(out, text + from, line > 1);
            }
            line++;
            from = to + 1;
        }
    }
    put(out, END);
    return !out->failed && line > 2;
}

/* ---- Playing it --------------------------------------------------------------------------- */

/* False when the runs differ, or did not end in `fault`, or never said `shows`. */
static bool replays(const subject *program, const char *name, const char *fault,
                    const char *shows) {
    /* Where there is no compiler, the interpreter is what plays, so it alone is tested. */
    const engine *second = ludo_compiler_runs_here() ? &compiled : &interpreter;
    packed recording;
    bool played = pack(&recording, name);
    if (!played) {
        (void)fprintf(stderr, "%s: no such recording, or one that has no form in bytes\n", name);
    } else {
        ludo_stub_answers answers = ludo_stub_answers_quiet;
        answers.storage_bytes = recording.bytes;
        answers.storage_length = recording.length;
        const play how = {.frames = FRAMES,
                          .answers = &answers,
                          .fault = fault,
                          .shows = &shows,
                          .show_count = 1};
        played = plays_the_same(program, &interpreter, second, &how);
    }
    ludo_arena_destroy(&recording.arena);
    return played;
}

static void check_recordings(const char *const *names, size_t count) {
    subject program;
    LUDO_CHECK(subject_open(&program, MYPONG "replay.ludo"));
    for (size_t i = 0; program.checked != NULL && i < count; i++) {
        char shows[128];
        (void)snprintf(shows, sizeof shows, "line='%s plays the same: ", names[i]);
        LUDO_CHECK(replays(&program, names[i], NULL, shows));
    }
    subject_close(&program);
}

/* What no recording shows asserts itself, in a program of its own, which says so at its end. */
static void check_assertions(const char *path, const char *says) {
    const char *const shows[] = {says};
    const engine *second = ludo_compiler_runs_here() ? &compiled : &interpreter;
    const play how = {.frames = 1, .shows = shows, .show_count = 1};
    subject program;
    LUDO_CHECK(subject_open(&program, path));
    LUDO_CHECK(program.checked != NULL && plays_the_same(&program, &interpreter, second, &how));
    subject_close(&program);
}

/* ---- What they show ------------------------------------------------------------------------ */

/* Every kind of Return and every event, as the recordings' text has them. */
static const char *const shown[] = {
    "!return kind=plain wound=0 ",
    "!return kind=smash wound=1 ",
    "!return kind=smash wound=2 ",
    "!return kind=smash wound=3 ",
    "!return kind=block wound=0 ",
    "!side_touch ",
    "!stagger ",
    "!twist ",
    "!wind_up ",
    "!swing ",
    "!wall ",
    "!end_wall ",
    "!served ",
    "!ace ",
    "!miss ",
    "!extra_serve",
    "!finished ",
    "!serves_in",
    "!paddles_in",
    "!ball_in",
};
enum { SHOWN = sizeof shown / sizeof shown[0] };

static void check_shown(void) {
    bool seen[SHOWN] = {false};
    for (size_t i = 0; i < sizeof recordings / sizeof recordings[0]; i++) {
        ludo_arena arena = {0};
        char path[256];
        size_t length = 0;
        (void)snprintf(path, sizeof path, MYPONG "recordings/%s.txt", recordings[i]);
        const char *text = read_file(&arena, path, &length);
        LUDO_CHECK(text != NULL);
        for (size_t what = 0; text != NULL && what < SHOWN; what++) {
            seen[what] = seen[what] || find(text, length, shown[what]) < length;
        }
        ludo_arena_destroy(&arena);
    }
    for (size_t what = 0; what < SHOWN; what++) {
        if (!seen[what]) {
            (void)fprintf(stderr, "no recording shows `%s`\n", shown[what]);
        }
        LUDO_CHECK(seen[what]);
    }
}

/* ---- A changed rule ---------------------------------------------------------------------------
 */

static void make_folder_of(const char *path) {
    char folder[512];
    for (size_t i = 1; path[i] != '\0' && i < sizeof folder; i++) {
        if (path[i] == '/') {
            memcpy(folder, path, i);
            folder[i] = '\0';
            (void)mkdir(folder, 0777); /* there already, unless the build is new */
        }
    }
}

static bool write_part(FILE *file, const char *text, size_t length) {
    return fwrite(text, 1, length, file) == length;
}

/* Writes a file of the program, with `to` in the first place that says `from`. */
static bool write_module(const char *path, const ludo_parsed_file *module, const char *from,
                         const char *to, size_t *changes) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    const size_t place = find(module->source, module->length, from);
    bool written = write_part(file, module->source, place);
    if (place < module->length) {
        const size_t rest = place + strlen(from);
        written = written && write_part(file, to, strlen(to)) &&
                  write_part(file, module->source + rest, module->length - rest);
        (*changes)++;
    }
    return fclose(file) == 0 && written;
}

/* Writes the program's files under `folder`, one of them changed. */
static bool write_changed(const subject *program, const char *folder, const char *from,
                          const char *to) {
    size_t changes = 0;
    bool written = true;
    for (size_t i = 0; written && i < program->checked->module_count; i++) {
        const ludo_parsed_file *module = program->checked->modules[i].file;
        const char *inside = strstr(module->name, MYPONG);
        char path[512];
        if (inside == NULL) {
            return false;
        }
        (void)snprintf(path, sizeof path, "%s/%s", folder, inside + strlen(MYPONG));
        make_folder_of(path);
        written = write_module(path, module, from, to, &changes);
    }
    return written && changes == 1;
}

/* A rule with one line changed, and what the fault must say of where that shows first. */
typedef struct changed_rule {
    const char *recording;
    const char *from;
    const char *to;
    const char *shows;
} changed_rule;

static const changed_rule changed_rules[] = {
    /* How things stand. */
    {"plain_returns", "SPEED:     f64 = 15.0", "SPEED: f64 = 15.5",
     "\"text\":\"plain_returns, step 374: cyan.vz: expected -15.0, got -15.5\""},
    /* A field of an event. */
    {"plain_returns", "ACE_BONUS:             u32 = 50", "ACE_BONUS: u32 = 60",
     "\"text\":\"plain_returns, step 632: ace's orange.earned: expected 50.0, got 60.0\""},
    /* An event that did not come, and one that came too early. */
    {"plain_returns", "SERVE_POP:   f64 = 0.22", "SERVE_POP: f64 = 0.3",
     "\"text\":\"plain_returns, step 122: event 1: expected serves_in, got none\""},
    {"plain_returns", "SERVE_POP:   f64 = 0.22", "SERVE_POP: f64 = 0.2",
     "\"text\":\"plain_returns, step 119: event 1: expected none, got serves_in\""},
    /* The Rally's top speed, and the one set by hand in the Playground: lower and higher. */
    {"playground_top_speed", "MAX_DX:               f64 = 120.0", "MAX_DX: f64 = 119.5",
     "\"text\":\"playground_top_speed, step 1669: ball.vx: expected 120.0, got 119.5\""},
    {"playground_top_speed", "MAX_DX:               f64 = 120.0", "MAX_DX: f64 = 120.5",
     "\"text\":\"playground_top_speed, step 1669: ball.vx: expected 120.0, got 120.5\""},
    {"playground_top_speed", "MAX_STEPS: f64 = 20.0", "MAX_STEPS: f64 = 19.5",
     "\"text\":\"playground_top_speed, step 470: ball.vx: expected 82.5, got 80.625\""},
    {"playground_top_speed", "MAX_STEPS: f64 = 20.0", "MAX_STEPS: f64 = 20.5",
     "\"text\":\"playground_top_speed, step 470: ball.vx: expected 82.5, got 84.375\""},
    /* What a CPU opponent decides, before it leads to anything; and one asked in a hitstop. */
    {"cpu_rookie", "hustle = 0.55", "hustle = 0.5",
     "\"text\":\"cpu_rookie, step 576: in2.hustle: expected 0.55, got 0.5\""},
    {"playground_by_hand", "return all if s.hitstop > 0.0", "",
     "\"text\":\"playground_by_hand, step 971: in2.dir: expected 0.0, got -1.0\""},
    /* What Adaptive learns: its steps, its counts, and what it does with them. */
    {"cpu_adaptive", "ACE_WEIGHT: f64 = 1.5", "ACE_WEIGHT: f64 = 1.0",
     "\"text\":\"cpu_adaptive, step 632: cpu.skill: expected 1.025, got 1.15\""},
    {"cpu_adaptive", "count(a!.learnt, last, 0, 1) unless lost or ace",
     "count(a!.learnt, last, 0, 1) unless ace",
     "\"text\":\"cpu_adaptive, step 1832: cpu.down.misses: expected 2.0, got 3.0\""},
    {"cpu_adaptive", "return -more_down * 0.6 if side < 0.0", "",
     "\"text\":\"cpu_adaptive, step 6296: in2.dir: expected 0.0, got -1.0\""},
    {"cpu_adaptive", "/ (sum / 4.0), 0.5, 2.0)", "/ (sum / 4.0), 1.0, 1.0)",
     "\"text\":\"cpu_adaptive, step 4352: in2.dir: expected 0.0, got 1.0\""},
    {"attract_mode", "cpus = { cyan, orange }", "cpus = { orange, cyan }",
     "\"text\":\"attract_mode, step 0: cyan.skill: expected 0.1851975687313825, got "
     "1.0289740241132677\""},
};

static void check_changed_rules(const char *folder) {
    char entry[512];
    subject program;
    (void)snprintf(entry, sizeof entry, "%s/replay.ludo", folder);
    LUDO_CHECK(subject_open(&program, MYPONG "replay.ludo"));
    const size_t count =
        program.checked != NULL ? sizeof changed_rules / sizeof changed_rules[0] : 0;
    for (size_t i = 0; i < count; i++) {
        const changed_rule *it = &changed_rules[i];
        subject changed;
        LUDO_CHECK(write_changed(&program, folder, it->from, it->to));
        LUDO_CHECK(subject_open(&changed, entry));
        if (changed.checked != NULL) {
            LUDO_CHECK(replays(&changed, it->recording, "panic", it->shows));
        }
        subject_close(&changed);
    }
    subject_close(&program);
}

int main(int argc, char **argv) {
    if (argc > 1) {
        check_recordings((const char *const *)argv + 1, (size_t)argc - 1);
    } else {
        char folder[256];
        (void)snprintf(folder, sizeof folder, "%s.files",
                       argc > 0 ? argv[0] : "build/test_recordings");
        check_recordings(recordings, sizeof recordings / sizeof recordings[0]);
        check_assertions(MYPONG "unrecorded.ludo", "line='the unrecorded rules hold'");
        check_assertions(MYPONG "heard.ludo", "line='every event is heard as it should be'");
        check_assertions(MYPONG "heard_music.ludo", "line='the Music plays as it should'");
        check_shown();
        check_changed_rules(folder);
    }
    if (ludo_test_failures != 0) {
        (void)fprintf(stderr, "%d check(s) failed\n", ludo_test_failures);
        return 1;
    }
    (void)puts("ok");
    return 0;
}
