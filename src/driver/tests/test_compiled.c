/* Programs played interpreted and compiled, which must do the same, and what the compiler
   refuses. compiled.h says how to add one. */
#include "compare.h"
#include "compiled.h"
#include "compiler/support.h"
#include "ludo_compiler.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef __linux__
#include <sys/resource.h>
#endif

typedef struct made_up {
    ludo_stub_state state;
    ludo_host host;
    ludo_host_constants constants;
} made_up;

static void make_up(made_up *out) {
    ludo_stub_host(&out->state, &out->host, &ludo_stub_answers_quiet);
    ludo_stub_constants(&out->constants);
}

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
                              .fault = stops ? "allocation-failure" : it->fault,
                              .shows = &it->says,
                              .show_count = it->says != NULL && !stops ? 1 : 0};
            LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
        }
        subject_close(&program);
    }
}

/* Again for each other table of what the host answers (ludo_stub_tables). */
static void check_under_every_host(const compiled_programs *programs) {
    for (size_t i = 0; i < programs->count; i++) {
        const compiled_program *it = &programs->items[i];
        subject program;
        LUDO_CHECK(subject_from_source(&program, it->name, it->source));
        for (size_t t = 0; program.checked != NULL && t < LUDO_STUB_TABLE_COUNT; t++) {
            const play how = {.frames = it->frames,
                              .answers = ludo_stub_tables[t],
                              .fault = it->fault,
                              .shows = &it->says,
                              .show_count = it->says != NULL ? 1 : 0};
            LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
        }
        subject_close(&program);
    }
}

/* Every read of the latch (ch6 6), of four players and of slots that are none. */
static void check_input(void) {
    static const char source[] =
        "fn told(what: string, n: i32, player: i32)\n"
        "  text: ![32]u8 = { [_] = 0 }\n"
        "  $.print(format(text!, \"{} {} of {}\", what, n, player))\nend\n" PUT_AT FRAME(
            "  buttons: [12]$.input.Button = { $.input.Button.one, $.input.Button.two,\n"
            "    $.input.Button.three, $.input.Button.four, $.input.Button.five,\n"
            "    $.input.Button.six, $.input.Button.seven, $.input.Button.eight,\n"
            "    $.input.Button.nine, $.input.Button.ten, $.input.Button.eleven,\n"
            "    $.input.Button.twelve }\n"
            "  for p in -1..<(5 as i32) do\n"
            "    n: i32 = 1\n"
            "    for b in buttons do\n"
            "      told(\"down\", n, p) if $.input.button_down(b, p)\n"
            "      told(\"pressed\", n, p) if $.input.button_pressed(b, p)\n"
            "      told(\"released\", n, p) if $.input.button_released(b, p)\n"
            "      n += 1\n"
            "    end\n"
            "    told(\"connected\", 0, p) if $.input.connected(p)\n"
            "    told(\"gamepad\", 0, p) if $.input.gamepad_present(p)\n"
            "    l := $.input.direction($.input.Side.left, p)\n"
            "    r := $.input.direction($.input.Side.right, p)\n"
            "    put_at(screen!, l.x, l.y)\n    put_at(screen!, r.x, r.y)\n"
            "  end\n"
            "  put_at(screen!, $.input.direction().x, $.input.direction($.input.Side.right).y)\n"
            "  told(\"here\", 0, 0) if $.input.connected() and not $.input.gamepad_present()\n"
            "  told(\"one\", 0, 0) if $.input.button_down($.input.Button.one)\n"
            "  told(\"one now\", 0, 0) if $.input.button_pressed($.input.Button.one)\n"
            "  told(\"one no more\", 0, 0) if $.input.button_released($.input.Button.one)\n"
            "  keys: [4]$.input.Key = { $.input.Key.a, $.input.Key.space, $.input.Key.end_key,\n"
            "    $.input.Key.intl_yen }\n"
            "  k: i32 = 0\n"
            "  for key in keys do\n"
            "    told(\"key down\", k, 0) if $.input.key_down(key)\n"
            "    told(\"key pressed\", k, 0) if $.input.key_pressed(key)\n"
            "    told(\"key released\", k, 0) if $.input.key_released(key)\n"
            "    k += 1\n"
            "  end\n");
    static const ludo_key first[] = {LUDO_KEY_A, LUDO_KEY_INTL_YEN};
    static const ludo_key second[] = {LUDO_KEY_INTL_YEN};
    static const held hands[] = {
        {.frames = 2, .buttons = 0x0FFF, .direction = {0.5f, -1.0f}, .right = {-0.0f, 0.25f}},
        {.frames = 1, .buttons = 0x0A05, .player = 3, .direction = {1.0f, 0.0f}},
        {.frames = 1, .player = 1, .gone = 1, .right = {0.0f, 1.0f}, .keys = first, .key_count = 2},
        {.frames = 2, .buttons = 1, .keys = second, .key_count = 1}};
    static const char *const shows[] = {"line='released 12 of 0'",
                                        "line='pressed 10 of 3'",
                                        "line='key released 0 of 0'",
                                        "line='one no more 0 of 0'",
                                        "frame 3, print\tline='gamepad 0 of 0'",
                                        "frame 4, print\tline='connected 0 of 0'",
                                        "frame 4, print\tline='gamepad 0 of 3'",
                                        "frame 4, print\tline='here 0 of 0'",
                                        "frame 5, print\tline='gamepad 0 of 0'"};
    subject program;
    LUDO_CHECK(subject_from_source(&program, "input.ludo", source));
    if (program.checked != NULL) {
        const play how = {
            .frames = 8, .script = hands, .script_count = 4, .shows = shows, .show_count = 9};
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
        for (size_t t = 0; t < LUDO_STUB_TABLE_COUNT; t++) {
            const play table = {.frames = 2, .answers = ludo_stub_tables[t]};
            LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &table));
        }
    }
    subject_close(&program);
}

/* Every read of the pointer, and of what was used last (ch6 6.6.1). */
static void check_the_pointer(void) {
    static const char source[] =
        PUT_AT "fn told(what: string, n: i32)\n"
               "  text: ![32]u8 = { [_] = 0 }\n"
               "  $.print(format(text!, \"{} {}\", what, n))\nend\n"
               "persist was: !$.input.Source = $.input.Source.keyboard\n" FRAME(
                   "  at := $.input.pointer_position()\n  put_at(screen!, at.x, at.y)\n"
                   "  turned := $.input.scroll()\n  put_at(screen!, turned.x, turned.y)\n"
                   "  $.print(\"over\") if $.input.pointer_over()\n"
                   "  buttons: [3]$.input.PointerButton = { $.input.PointerButton.left,\n"
                   "    $.input.PointerButton.middle, $.input.PointerButton.right }\n"
                   "  n: i32 = 0\n"
                   "  for b in buttons do\n"
                   "    told(\"down\", n) if $.input.pointer_down(b)\n"
                   "    told(\"pressed\", n) if $.input.pointer_pressed(b)\n"
                   "    told(\"released\", n) if $.input.pointer_released(b)\n"
                   "    n += 1\n"
                   "  end\n"
                   "  now := $.input.last_source()\n"
                   "  $.print(\"keyboard\") if now == $.input.Source.keyboard\n"
                   "  $.print(\"mouse\") if now == $.input.Source.mouse\n"
                   "  $.print(\"gamepad\") if now == $.input.Source.gamepad\n"
                   "  $.print(\"another\") if now != was\n"
                   "  was! = now\n"
                   "  $.print(\"any\") if $.input.any_pressed()\n");
    enum { LEFT = 1u << LUDO_POINTER_LEFT, RIGHT = 1u << LUDO_POINTER_RIGHT };
    static const held hands[] = {
        {.frames = 1, .pointer = {.position = {12.5f, 700.25f}, .over = true}},
        {.frames = 2,
         .pointer = {.position = {-40.0f, 1.0f}, .scroll = {0.5f, -3.0f}, .down = LEFT | RIGHT},
         .source = LUDO_SOURCE_MOUSE},
        {.frames = 1,
         .pointer = {.down = 1u << LUDO_POINTER_MIDDLE},
         .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 2, .player = 3, .buttons = 1u << LUDO_BUTTON_EIGHT}};
    static const char *const shows[] = {"position.x=-40 ",
                                        "position.y=700.25 ",
                                        "position.x=0.5 ",
                                        "line='over'",
                                        "line='pressed 2'",
                                        "line='released 0'",
                                        "line='released 1'",
                                        "line='keyboard'",
                                        "line='mouse'",
                                        "line='gamepad'",
                                        "line='another'",
                                        "frame 2, print\tline='any'",
                                        "frame 4, print\tline='any'",
                                        "frame 5, print\tline='any'"};
    subject program;
    LUDO_CHECK(subject_from_source(&program, "pointer.ludo", source));
    if (program.checked != NULL) {
        const play how = {
            .frames = 6, .script = hands, .script_count = 4, .shows = shows, .show_count = 14};
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
        for (size_t t = 0; t < LUDO_STUB_TABLE_COUNT; t++) {
            const play table = {.frames = 2, .answers = ludo_stub_tables[t]};
            LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &table));
        }
    }
    subject_close(&program);
}

/* ch6 6.5.6: a view of what was typed, handed on and added to a name; and + by its own key. */
static void check_typed_text(void) {
    static const char source[] =
        "persist name: !$.input.Key = $.input.Key.plus\n"
        "persist all: ![8]u8 = { [_] = 0 }\npersist used: !usize = 0\n"
        "fn show(typed: []u8)\n  $.print(typed)\nend\n" FRAME(
            "  now := $.input.text()\n"
            "  for b in now do\n    all![used] = b\n    used! += 1\n  end\n"
            "  show(now)\n  $.print(all[0..<used])\n"
            "  $.print(\"none\") if now.len == 0\n"
            "  $.print(\"plus\") if $.input.key_pressed(name)\n"
            "  $.print(\"plus is up\") if $.input.key_released($.input.Key.plus)\n");
    static const ludo_key plus[] = {LUDO_KEY_PLUS};
    static const held hands[] = {{.frames = 1, .text = "+", .keys = plus, .key_count = 1},
                                 {.frames = 1},
                                 {.frames = 1, .text = "\xC3\xA9t"}};
    static const char *const shows[] = {
        "frame 1, print\tline='+'",           "frame 1, print\tline='plus'",
        "frame 2, print\tline='none'",        "frame 2, print\tline='plus is up'",
        "frame 3, print\tline='\\xc3\\xa9t'", "frame 3, print\tline='+\\xc3\\xa9t'",
        "frame 4, print\tline='none'"};
    subject program;
    LUDO_CHECK(subject_from_source(&program, "text.ludo", source));
    if (program.checked != NULL) {
        const play how = {
            .frames = 4, .script = hands, .script_count = 3, .shows = shows, .show_count = 7};
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
        for (size_t t = 0; t < LUDO_STUB_TABLE_COUNT; t++) {
            const play table = {.frames = 2, .answers = ludo_stub_tables[t]};
            LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &table));
        }
    }
    subject_close(&program);
}

/* What one engine saved, the other loads (#248). The count goes on from what was stored. */
static void check_saves_cross(void) {
    static const char source[] =
        "extern storage save\npersist n: !u8 = loaded()\n"
        "fn loaded() -> u8\n  if was := $.storage.read(save) then\n    return was[0]\n  end\n"
        "  64\nend\n" FRAME("  n! += 1\n  bytes: [2]u8 = { n, 0 }\n"
                            "  _ = save.write(bytes)\n  $.print(bytes)\n");
    static const char *const shows[] = {"line='F\\x00'"}; /* 64 and six turns */
    static const engine *const engines[] = {&interpreter, &compiled};
    subject program;
    LUDO_CHECK(subject_from_source(&program, "saves.ludo", source));
    for (size_t i = 0; program.checked != NULL && i < 2; i++) {
        const play how = {.frames = 3, .stored_by = engines[i], .shows = shows, .show_count = 1};
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
    }
    subject_close(&program);
}

/* A tool's folder, which another program changes meanwhile (ch6 8.19 to 8.24). */
static void check_a_tools_folder(void) {
    static const char source[] =
        "extern folder project\n"
        "type Job = struct\n  from: $.storage.Folder\n  path: string\nend\n"
        "count := $.storage.list_files(project) rescue 99\n"
        "at_first := first_of(project, count)\n"
        "persist turn: !i32 = 0\n"
        "persist kept: !usize = count\n"
        "fn first_of(folder: $.storage.Folder, count: usize) -> []u8\n"
        "  return \"nothing\" if count == 0\n  folder.listed_file(0)\nend\n"
        "fn why(err: $.storage.FileError)\n"
        "  match err do\n"
        "    missing then\n      $.print(\"missing\")\n    end\n"
        "    outside then\n      $.print(\"outside\")\n    end\n"
        "    failed then\n      $.print(\"failed\")\n    end\n"
        "    OutOfMemory then\n      $.print(\"no memory\")\n    end\n"
        "  end\nend\n"
        "fn whole(job: Job) -> []u8 rescue $.storage.FileError\n"
        "  bytes := job.from.read_file(job.path) rescue return\n  bytes\nend\n"
        "fn list_or(otherwise: usize) -> usize\n"
        "  found := project.list_files() rescue err then\n"
        "    why(err)\n    return otherwise\n  end\n"
        "  found\nend\n"
        "fn show(path: string)\n"
        "  job: Job = { from = project, path = path }\n"
        "  bytes := whole(job) rescue err then\n"
        "    why(err)\n    return\n  end\n"
        "  $.print(bytes)\nend\n" FRAME(
            "  turn! += 1\n"
            "  $.print(at_first)\n"
            /* The listing of the frame before, until this one takes its own. */
            "  for i in 0..<kept do\n    $.print(project.listed_file(i))\n  end\n"
            "  old := first_of(project, kept)\n"
            "  found := list_or(kept)\n"
            "  $.print(old)\n"
            "  kept! = found\n"
            "  text: ![32]u8 = { [_] = 0 }\n"
            "  $.print(format(text!, \"turn {}: {}\", turn, found))\n"
            "  show(\"a.txt\")\n  show(\"art/b.txt\")\n  show(\"../a.txt\")\n  show(\"/a.txt\")\n"
            "  if turn == 4 then\n    $.print(project.listed_file(found + 5))\n  end\n");
    static const file_change changes[] = {
        {.path = "a.txt", .text = "one"},
        {.path = "art/b.txt", .text = ""},
        {.path = "art/.secret", .text = "x"},
        {.frame = 2, .path = "a.txt", .text = NULL},
        {.frame = 2, .path = "art/b.txt", .text = "two"},
        {.frame = 2, .path = "art/c.txt", .text = "three"},
        {.frame = 3, .failing = LUDO_FILE_FAILED},
        {.frame = 4, .failing = LUDO_FILE_NO_MEMORY},
    };
    static const char *const shows[] = {
        "list_files\tfolder=1",
        "listed_file\tfolder=1\tindex=1",
        "read_file\tfolder=1\tpath='art/b.txt'",
        "line='one'",
        "line='turn 1: 2'",
        "line='outside'",
        "line='missing'",
        "line='turn 2: 2'",
        "line='two'",
        "line='art/c.txt'",
        "line='failed'",
        "line='turn 3: 2'",
        "line='no memory'",
        "\"index\":7",
        "\"length\":2}",
    };
    subject program;
    LUDO_CHECK(subject_from_source(&program, "tool.ludo", source));
    const play how = {.frames = 4,
                      .changes = changes,
                      .change_count = sizeof changes / sizeof changes[0],
                      .fault = "out-of-bounds",
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    if (program.checked != NULL) {
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
    }
    subject_close(&program);
}

/* It writes, another program writes too, and a version tells (ch6 8.26, 8.27). */
static void check_a_tool_writes(void) {
    static const char source[] =
        "extern folder project\n"
        "type Job = struct\n  to: $.storage.Folder\n  path: string\nend\n"
        "persist turn: !i32 = 0\n"
        "persist seen: !u64 = 0\n"
        "$.storage.write_file(project, \"made/log.txt\", \"top\") rescue err then\n"
        "  why(err)\n  $.panic(\"not at top\")\nend\n"
        "fn why(err: $.storage.FileError)\n"
        "  match err do\n"
        "    missing then\n      $.print(\"missing\")\n    end\n"
        "    outside then\n      $.print(\"outside\")\n    end\n"
        "    failed then\n      $.print(\"failed\")\n    end\n"
        "    OutOfMemory then\n      $.print(\"no memory\")\n    end\n"
        "  end\nend\n"
        "fn keep(job: Job, bytes: []u8) -> usize rescue $.storage.FileError\n"
        "  job.to.write_file(job.path, bytes) rescue return\n  0\nend\n"
        "fn save(path: string, bytes: []u8)\n"
        "  job: Job = { to = project, path = path }\n"
        "  _ = keep(job, bytes) rescue err then\n    why(err)\n    return\n  end\n"
        "  $.print(\"saved\")\nend\n"
        "fn text_of(from: $.storage.Folder, path: string) -> []u8\n"
        "  from.read_file(path) rescue err then\n    _ = err\n    return \"none\"\n  end\nend\n"
        "fn show(path: string)\n"
        "  bytes := project.read_file(path) rescue err then\n    why(err)\n    return\n  end\n"
        "  $.print(bytes)\nend\n" FRAME(
            "  turn! += 1\n"
            "  text: ![32]u8 = { [_] = 0 }\n"
            "  version := project.file_version(\"made/log.txt\") rescue 0\n"
            "  $.print(\"as before\") if version == seen\n"
            "  $.print(\"changed\") if version != seen\n"
            "  show(\"made/log.txt\")\n"
            "  old := text_of(project, \"made/log.txt\")\n"
            "  save(\"made/log.txt\", format(text!, \"turn {}\", turn)) if turn != 2\n"
            "  $.print(old)\n" /* no write shows in what was read (8.24) */
            "  show(\"made/log.txt\")\n"
            "  save(\"../out.txt\", \"x\")\n"
            "  save(\"made\", \"x\")\n"
            "  save(\"\", \"x\")\n"
            "  save(\"empty\", \"\")\n"
            "  seen! = project.file_version(\"made/log.txt\") rescue 0\n");
    static const file_change changes[] = {
        {.frame = 3, .path = "made/log.txt", .text = "outside"},
        {.frame = 4, .failing_writes = LUDO_FILE_FAILED},
        {.frame = 5, .failing_writes = LUDO_FILE_NO_MEMORY},
        {.frame = 6, .path = "made/log.txt", .text = NULL},
    };
    static const char *const shows[] = {
        "write_file\tfolder=1\tpath='made/log.txt'\tbytes='top'",
        "line='changed'",
        "line='top'",
        "bytes='turn 1'",
        "line='saved'",
        "line='top'",
        "line='turn 1'",
        "line='outside'",
        "line='failed'",
        "line='missing'",
        "path='empty'\tbytes=''",
        "file_version\tfolder=1\tpath='made/log.txt'",
        "line='as before'",
        "line='turn 1'",
        "line='changed'",
        "line='outside'",
        "bytes='turn 3'",
        "line='turn 3'",
        "line='as before'",
        "bytes='turn 4'",
        "line='failed'",
        "line='turn 3'",
        "line='no memory'",
        "line='turn 3'",
        "line='changed'",
        "line='missing'",
        "line='none'",
    };
    subject program;
    LUDO_CHECK(subject_from_source(&program, "tool.ludo", source));
    const play how = {.frames = 6,
                      .changes = changes,
                      .change_count = sizeof changes / sizeof changes[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    if (program.checked != NULL) {
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
    }
    subject_close(&program);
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

/* Whose the keyboard is (ch6 6.4.7.2), from top level too, and by each kind of argument. */
static void check_the_keyboards_player(void) {
    static const char source[] =
        "persist n: !i32 = 0\n$.input.set_keyboard_player(none)\n"
        "fn after(n: i32) -> ?i32\n  return n if n < 3\n  none\nend\n" FRAME(
            "  $.input.set_keyboard_player(after(n + 1))\n"
            "  $.input.set_keyboard_player(n + 1) if n == 2\n"
            "  slot: ?i32 = n\n"
            "  $.input.set_keyboard_player(slot) if n > 2\n"
            "  n! += 1\n");
    static const char *const shows[] = {
        "set_keyboard_player\tnobody=1",          "frame 1, set_keyboard_player\tplayer=1",
        "frame 2, set_keyboard_player\tplayer=2", "frame 3, set_keyboard_player\tnobody=1",
        "frame 3, set_keyboard_player\tplayer=3", "frame 4, set_keyboard_player\tplayer=3",
        "the keyboard's player must be 0 to 3"};
    subject program;
    LUDO_CHECK(subject_from_source(&program, "keyboard.ludo", source));
    if (program.checked != NULL) {
        const play how = {
            .frames = 5, .fault = "assert", .shows = shows, .show_count = 7}; /* player 5 is none */
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
    }
    subject_close(&program);
}

/* The cursor and the lock (ch6 6.4.11 to 6.4.11.3), over a host that grants each lock and one that
   refuses it. The top level asks too. */
static void check_the_lock(void) {
    static const char source[] =
        PUT_AT "fn told(what: string, on: bool)\n"
               "  text: ![32]u8 = { [_] = 0 }\n"
               "  $.print(format(text!, \"{} {}\", what, on))\nend\n"
               "persist n: !i32 = 0\n"
               "$.input.set_cursor_visible(false)\n" FRAME(
                   "  far := $.input.pointer_motion()\n  put_at(screen!, far.x, far.y)\n"
                   "  told(\"visible\", $.input.cursor_visible())\n"
                   "  told(\"locked\", $.input.pointer_locked())\n"
                   "  $.input.request_pointer_lock() if n == 0\n"
                   "  $.input.set_cursor_visible(true) if n == 1\n"
                   "  $.input.release_pointer_lock() if n == 2\n"
                   "  n! += 1\n");
    static const char *const granted[] = {
        "request_pointer_lock", "release_pointer_lock", "line='locked true'",
        "line='locked false'",  "line='visible true'",  "line='visible false'",
        "position.x=3.25 ",     "position.y=-4 ",       "set_cursor_visible"};
    static const char *const refused[] = {"request_pointer_lock", "line='locked false'",
                                          "line='visible true'", "line='visible false'",
                                          "position.x=0 "};
    /* What the browser says goes, whatever the program asked for: Esc, in the third frame. */
    static const held hands[] = {{.frames = 1, .pointer = {.motion = {-2.5f, 1.0f}}},
                                 {.frames = 1, .pointer = {.motion = {7.0f, 0.0f}, .locked = true}},
                                 {.frames = 2}};
    static const char *const scripted[] = {"position.x=-2.5 ", "position.x=7 ",
                                           "line='locked true'", "line='visible true'"};
    subject program;
    LUDO_CHECK(subject_from_source(&program, "lock.ludo", source));
    if (program.checked != NULL) {
        const play ways[] = {
            {.frames = 5, .answers = &ludo_stub_answers_active, .shows = granted, .show_count = 9},
            {.frames = 5, .answers = &ludo_stub_answers_quiet, .shows = refused, .show_count = 5},
            {.frames = 5, .script = hands, .script_count = 3, .shows = scripted, .show_count = 4}};
        for (size_t i = 0; i < sizeof ways / sizeof ways[0]; i++) {
            LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &ways[i]));
        }
    }
    subject_close(&program);
}

/* Its mark is where the pointer is, in each button's colour, and larger by the wheel. */
static void check_the_pointer_example(void) {
    static const held moves[] = {
        {.frames = 2, .pointer = {.position = {100.0f, 200.0f}, .over = true}},
        {.frames = 1,
         .pointer = {.position = {300.0f, 200.0f},
                     .scroll = {0.0f, -2.0f},
                     .over = true,
                     .down = 1u << LUDO_POINTER_LEFT},
         .source = LUDO_SOURCE_MOUSE},
        {.frames = 2,
         .pointer = {.position = {300.0f, 200.0f}, .over = true, .down = 1u << LUDO_POINTER_RIGHT},
         .source = LUDO_SOURCE_MOUSE},
        {.frames = 40, .pointer = {.position = {-9.0f, 200.0f}}, .source = LUDO_SOURCE_GAMEPAD}};
    static const char *const shows[] = {"position.x=76 ",  "position.x=268 ", "size.x=64 ",
                                        "paint.r=230",     "paint.b=240",     "stroke_rect",
                                        "text='keyboard'", "text='mouse'",    "text='gamepad'"};
    subject pointer;
    LUDO_CHECK(subject_open(&pointer, "examples/pointer/pointer.ludo"));
    if (pointer.checked != NULL) {
        const play how = {
            .frames = 45, .script = moves, .script_count = 4, .shows = shows, .show_count = 9};
        LUDO_CHECK(plays_the_same(&pointer, &interpreter, &compiled, &how));
    }
    subject_close(&pointer);
}

/* The mark goes where the hand does while the lock lasts, and stops at the canvas's edge. */
static void check_the_lock_example(void) {
    static const held moves[] = {
        {.frames = 2, .pointer = {.motion = {50.0f, 50.0f}}},
        {.frames = 1, .pointer = {.down = 1u << LUDO_POINTER_LEFT}},
        {.frames = 1, .pointer = {.motion = {-100.0f, 20.0f}, .locked = true}},
        {.frames = 1, .pointer = {.motion = {0.0f, 9000.0f}, .locked = true}},
        {.frames = 1, .pointer = {.locked = true, .down = 1u << LUDO_POINTER_RIGHT}}};
    static const char *const shows[] = {
        "position.x=616 ", "position.y=336 ",      "position.x=516 ",      "position.y=356 ",
        "position.y=696 ", "request_pointer_lock", "release_pointer_lock", "text='click to steer'"};
    subject lock;
    LUDO_CHECK(subject_open(&lock, "examples/lock/lock.ludo"));
    if (lock.checked != NULL) {
        const play how = {
            .frames = 8, .script = moves, .script_count = 5, .shows = shows, .show_count = 8};
        LUDO_CHECK(plays_the_same(&lock, &interpreter, &compiled, &how));
    }
    subject_close(&lock);
}

#define REFERENCE "docs/spec/reference/reference.ludo"

/* A game: the first shot meets the first rock, more shots are spent, and the ship is steered into
   the rocks. */
static const held hands[] = {{.frames = 5},
                             {.frames = 2, .buttons = 1u << LUDO_BUTTON_ONE},
                             {.frames = 120},
                             {.frames = 1, .buttons = 1u << LUDO_BUTTON_ONE},
                             {.frames = 1},
                             {.frames = 1, .buttons = 1u << LUDO_BUTTON_ONE},
                             {.frames = 150, .direction = {0.8f, -0.6f}},
                             {.frames = 100, .direction = {-0.25f, 1.0f}}};

/* Two seconds and one frame under each table, as `ludo coverage` has. Then the game. */
static void check_the_reference_program(void) {
    static const char *const shows[] = {
        "text='score 1'", "play\twaveform=1", "set_voice\tvoice=1\tfrequency=660", "stop\tvoice=1",
        "storage_write\tslot=1\tbytes='reach ",
        /* The flash of the ship that was hit, and no other sprite, is a colour. */
        "flip_vertical=0\tpaint.r=255\tpaint.g=255\tpaint.b=255"};
    subject reference;
    LUDO_CHECK(subject_open(&reference, REFERENCE));
    for (size_t t = 0; reference.checked != NULL && t < LUDO_STUB_TABLE_COUNT; t++) {
        const play how = {.frames = 121, .answers = ludo_stub_tables[t]};
        LUDO_CHECK(plays_the_same(&reference, &interpreter, &compiled, &how));
        play game = {.frames = 600,
                     .answers = ludo_stub_tables[t],
                     .script = hands,
                     .script_count = sizeof hands / sizeof hands[0],
                     .shows = shows,
                     .show_count = sizeof shows / sizeof shows[0]};
        LUDO_CHECK(plays_the_same(&reference, &interpreter, &compiled, &game));
        game.stored_by = &compiled;
        LUDO_CHECK(plays_the_same(&reference, &interpreter, &compiled, &game));
        const play missing = {.missing_image = "rock",
                              .answers = ludo_stub_tables[t],
                              .fault = "asset-resolution-failure"};
        LUDO_CHECK(plays_the_same(&reference, &interpreter, &compiled, &missing));
    }
    subject_close(&reference);
}

/* What the reference program's frame leaves out, each with what it has to come to. */
static const char calls[] =
    "\n  few: [3]Rock = {\n"
    "    { pos = $.vec2(1.0, 2.0), vel = $.vec2(0.5, 0.25), radius = 6.0 },\n"
    "    { pos = $.vec2(3.0, 4.0), vel = $.vec2(0.5, 0.25), radius = 12.0 },\n"
    "    { pos = $.vec2(5.0, 6.0), vel = $.vec2(0.5, 0.25), radius = 9.0 },\n"
    "  }\n"
    "  many: [65]Rock = { [_] = few[1] }\n"
    "  told: ![96]u8 = { [_] = 0 }\n"
    "  big := best(few[0..<3])\n"
    "  best_radius: f32 = 0.0\n"
    "  if r := big then\n    best_radius = r.radius\n  end\n"
    "  $.print(format(told!, \"extent {} {} {}\", extent(Shape.point), extent(Shape.circle(2.5)),\n"
    "    extent(Shape.box($.vec2(1.0, 1.0), $.vec2(8.0, 2.0)))))\n"
    "  $.print(format(told!, \"first {} {} {} {}\", radius_of(few[0..<3]), radius_of(few[0..<0]),\n"
    "    lead_radius(few[1..<3]), lead_radius(few[0..<0])))\n"
    "  $.print(format(told!, \"big {} best {}\", count_where(few[0..<3], is_big), best_radius))\n"
    "  $.print(format(told!, \"report {} {} {}\", report(few[0..<3]), report(few[0..<0]),\n"
    "    report(many[0..<65])))\n"
    "  $.print(format(told!, \"total {} {}\", total(few[0..<2]) rescue 7,\n"
    "    total(many[0..<65]) rescue 7))\n";

static void make_folders(const char *folder, const char *const *names, size_t count) {
    char path[512];
    for (size_t i = 0; i < count; i++) {
        (void)snprintf(path, sizeof path, "%s%s", folder, names[i]);
        (void)mkdir(path, 0777); /* there already, unless the build is new */
    }
}

/* Copies a file, with more text after the first place that says `after`, or as it is for NULL. */
static bool copy_file(const char *from, const char *to, const char *after, const char *more) {
    ludo_arena arena = {0};
    size_t length = 0;
    size_t head = 0;
    const char *text = read_file(&arena, from, &length);
    FILE *file = text != NULL ? fopen(to, "wb") : NULL;
    bool written = file != NULL;
    if (written && after != NULL) {
        const size_t size = strlen(after);
        while (head + size <= length && memcmp(text + head, after, size) != 0) {
            head++;
        }
        written = head + size <= length;
        head += written ? size : 0;
        written = written && fwrite(text, 1, head, file) == head && fputs(more, file) >= 0;
    }
    if (file != NULL) {
        written = written && fwrite(text + head, 1, length - head, file) == length - head;
        written = fclose(file) == 0 && written;
    }
    ludo_arena_destroy(&arena);
    return written;
}

/* The program's own text but for those calls, in files of the test's. */
static bool with_the_calls(const char *folder, char *entry, size_t capacity) {
    static const char *const files[] = {
        "reference.ludo", "hud.ludo", "libs/vec-utils/vec-utils.ludo", "libs/vec-utils/scale.ludo"};
    static const char *const folders[] = {"", "/libs", "/libs/vec-utils"};
    char from[512];
    char to[512];
    bool written = true;
    make_folders(folder, folders, sizeof folders / sizeof folders[0]);
    for (size_t i = 0; written && i < sizeof files / sizeof files[0]; i++) {
        (void)snprintf(from, sizeof from, "docs/spec/reference/%s", files[i]);
        (void)snprintf(to, sizeof to, "%s/%s", folder, files[i]);
        written = copy_file(from, to, i == 0 ? "  tick! += 1\n" : NULL, calls);
    }
    (void)snprintf(entry, capacity, "%s/%s", folder, files[0]);
    return written;
}

/* How many functions a program has, a failed check for each that never ran. A game calls only a
   part of a library, so own_only leaves out what is under `libs/`. */
static size_t functions_that_ran(const subject *program, const bool *executed, bool own_only) {
    const ludo_ast *ast = &program->checked->ast;
    size_t functions = 0;
    for (ludo_node_id i = 1; i < ast->count; i++) {
        const ludo_node_id body = ast->nodes[i].last_child;
        if (ast->nodes[i].kind != LUDO_AST_FN || ast->nodes[body].kind != LUDO_AST_BLOCK) {
            continue; /* no function, or an interface's */
        }
        const ludo_module *module = ludo_program_module(program->checked, i);
        if (own_only && strstr(module->file->name, "libs/") != NULL) {
            continue;
        }
        functions++;
        if (!executed[ast->nodes[body].first_child]) {
            size_t length = 0;
            const char *name = ludo_node_text(module->file, i - module->base, &length);
            (void)fprintf(stderr, "never ran: %.*s\n", (int)length, name);
            LUDO_CHECK(false);
        }
    }
    return functions;
}

/* The interpreter's marks say what ran, and the comparison that the compiled run did the same. */
static void check_every_function_of_the_reference_program(const char *folder) {
    static const char *const shows[] = {"extent 0.0 2.5 7.0", "first 6.0 0.0 12.0 0.0",
                                        "big 2 best 12.0", "report 6 0 65", "total 2 7"};
    char entry[512];
    subject program;
    LUDO_CHECK(with_the_calls(folder, entry, sizeof entry));
    LUDO_CHECK(subject_open(&program, entry));
    const ludo_ast *ast = program.checked != NULL ? &program.checked->ast : NULL;
    bool *executed =
        ast != NULL ? calloc(ast->count, sizeof *executed) : NULL; /* ludo-allow-malloc */
    LUDO_CHECK(executed != NULL);
    for (size_t t = 0; executed != NULL && t < LUDO_STUB_TABLE_COUNT; t++) {
        const play how = {.frames = 600,
                          .answers = ludo_stub_tables[t],
                          .script = hands,
                          .script_count = sizeof hands / sizeof hands[0],
                          .shows = shows,
                          .show_count = sizeof shows / sizeof shows[0],
                          .executed = executed};
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
    }
    LUDO_CHECK(executed == NULL || functions_that_ran(&program, executed, false) == 37);
    free(executed); /* ludo-allow-malloc */
    subject_close(&program);
}

static bool write_file(const char *path, const char *text) {
    FILE *file = fopen(path, "wb");
    return file != NULL && (fputs(text, file) != EOF) + (fclose(file) == 0) == 2;
}

/* ch4 12.2.4: a constant of the entry file and one of a module hold it, a component of it and what
   is computed from either. A length is what the checker folded, and the rest what each run made. */
static void check_the_canvas_size_in_constants(const char *folder) {
    static const char module[] = "pub const CANVAS: $.vec2 = $.graphics.canvas_size\n"
                                 "pub const HEIGHT: f32 = $.graphics.canvas_size.y\n"
                                 "pub const MIDDLE: $.vec2 = -(CANVAS * 0.5 - CANVAS)\n"
                                 "pub const ROWS: usize = HEIGHT as usize / 16\n";
    static const char source[] =
        "use \"./sizes.ludo\"\n"
        "const CANVAS: $.vec2 = $.graphics.canvas_size\n"
        "const RIGHT: f32 = CANVAS.x - 40.0\n"
        "const LOW: f32 = sizes.MIDDLE.y / 2.0\n"
        "const SPOTS: [2]$.vec2 = { sizes.MIDDLE, $.graphics.canvas_size }\n"
        "rows: [sizes.ROWS]u8 = { [_] = 0 }\n"
        "wide: [SPOTS[0].x as usize + 1]u8 = { [_] = 0 }\n" FRAME(
            SHOW("CANVAS.x", "sizes.CANVAS.y") SHOW("RIGHT", "LOW")
                SAY("rows.len == 45 and wide.len == 641", "lengths")
                    SAY("CANVAS.x == 1280.0 and CANVAS.y == 720.0", "canvas")
                        SAY("sizes.HEIGHT == 720.0 and RIGHT == 1240.0", "fields")
                            SAY("sizes.MIDDLE.x == 640.0 and LOW == 180.0", "computed")
                                SAY("SPOTS[0].y == 360.0 and SPOTS[1].x == 1280.0", "held"));
    static const char *const shows[] = {"line='lengths'", "line='canvas'", "line='fields'",
                                        "line='computed'", "line='held'"};
    const play how = {.frames = 1, .shows = shows, .show_count = sizeof shows / sizeof shows[0]};
    char path[512];
    make_folders(folder, (const char *const[]){""}, 1);
    (void)snprintf(path, sizeof path, "%s/sizes.ludo", folder);
    LUDO_CHECK(write_file(path, module));
    (void)snprintf(path, sizeof path, "%s/canvas.ludo", folder);
    LUDO_CHECK(write_file(path, source));
    subject program;
    LUDO_CHECK(subject_open(&program, path));
    LUDO_CHECK(program.checked != NULL && plays_the_same(&program, &interpreter, &compiled, &how));
    subject_close(&program);
}

#define INVADERS "examples/invaders/invaders.ludo"

/* Two games, on the quiet table: button one is held and the cannon goes from side to side. That
   ends the first wave, hits a saucer and meets three bombs. After the end, a press starts again. */
static void check_the_invaders(void) {
    enum { SWEEPS = 31, FIXED = 5 };
    static const char *const shows[] = {"text='SCORE 1170'", "text='WAVE 2'", "text='GAME OVER'",
                                        "frequency=1292",               /* the bonus */
                                        "play\twaveform=2",             /* the saucer is heard */
                                        "stop\tvoice=",                 /* and no more */
                                        "bytes='\\x92\\x04\\x00\\x00'", /* 1170 */
                                        /* The second game. The best score is of the first. */
                                        "frame 3933, fill_text\ttarget=3\ttext='SCORE 0'",
                                        "frame 3933, fill_text\ttarget=3\ttext='BEST 1170'"};
    held script[SWEEPS + FIXED] = {
        {.frames = 35}, {.frames = 25, .buttons = 1u << LUDO_BUTTON_ONE, .direction = {0.625f, 0}}};
    size_t count = 2;
    for (int i = 0; i < SWEEPS; i++) {
        script[count++] = (held){.frames = 122,
                                 .buttons = 1u << LUDO_BUTTON_ONE,
                                 .direction = {i % 2 == 0 ? -0.625f : 0.625f, 0}};
    }
    script[count++] = (held){.frames = 30};
    script[count++] = (held){.frames = 1, .buttons = 1u << LUDO_BUTTON_ONE};
    script[count++] = (held){.frames = 60};
    subject invaders;
    LUDO_CHECK(subject_open(&invaders, INVADERS));
    const ludo_ast *ast = invaders.checked != NULL ? &invaders.checked->ast : NULL;
    bool *executed =
        ast != NULL ? calloc(ast->count, sizeof *executed) : NULL; /* ludo-allow-malloc */
    LUDO_CHECK(executed != NULL);
    if (executed != NULL) {
        const play how = {.frames = 3933,
                          .script = script,
                          .script_count = count,
                          .shows = shows,
                          .show_count = sizeof shows / sizeof shows[0],
                          .executed = executed};
        LUDO_CHECK(plays_the_same(&invaders, &interpreter, &compiled, &how));
        LUDO_CHECK(functions_that_ran(&invaders, executed, true) == 55);
    }
    free(executed); /* ludo-allow-malloc */
    subject_close(&invaders);
}

/* The best score that either engine saved is the title's in the next run. A slot that is not this
   game's, and one that refuses the score, are the other two tables'. */
static void check_the_best_score_of_the_invaders(void) {
    static const held script[] = {{.frames = 1}, {.frames = 200, .buttons = 1u << LUDO_BUTTON_ONE}};
    static const char *const kept[] = {"frame 1, fill_text\ttarget=3\ttext='BEST 80'"};
    static const char *const theirs[] = {"frame 1, fill_text\ttarget=3\ttext='BEST 67305985'"};
    static const engine *const engines[] = {&interpreter, &compiled};
    subject invaders;
    LUDO_CHECK(subject_open(&invaders, INVADERS));
    for (size_t i = 0; invaders.checked != NULL && i < 2; i++) {
        const play how = {.frames = 201,
                          .script = script,
                          .script_count = 2,
                          .stored_by = engines[i],
                          .shows = kept,
                          .show_count = 1};
        LUDO_CHECK(plays_the_same(&invaders, &interpreter, &compiled, &how));
    }
    for (size_t t = 1; invaders.checked != NULL && t < LUDO_STUB_TABLE_COUNT; t++) {
        const play how = {.frames = 201,
                          .answers = ludo_stub_tables[t],
                          .script = script,
                          .script_count = 2,
                          .shows = theirs,
                          .show_count = 1};
        LUDO_CHECK(plays_the_same(&invaders, &interpreter, &compiled, &how));
    }
    subject_close(&invaders);
}

#define MYPONG "examples/mypong/"

/* What it shows is in canvas units, whatever a game draws in. */
static void check_plays(const char *path, const play *how) {
    play placed = *how;
    placed.on_canvas = true;
    subject program;
    LUDO_CHECK(subject_open(&program, path));
    if (program.checked != NULL) {
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &placed));
    }
    subject_close(&program);
}

/* mypong takes slices of the picture that has its Backdrop's tiles. */
static ludo_stub_answers answers_for_mypong(void) {
    ludo_stub_answers answers = ludo_stub_answers_quiet;
    answers.image_size = (ludo_vec2){512.0f, 128.0f};
    return answers;
}

/* mypong (#275), with a keyboard: 2 on the title starts a Match, whose Paddles can move from frame
   97 of it. Cyan goes to the top Wall and orange to the bottom one, and each taps Fire for a frame.
 */
static void check_the_keys_of_mypong(void) {
    static const ludo_key two[] = {LUDO_KEY_DIGIT_2};
    static const ludo_key apart[] = {LUDO_KEY_W, LUDO_KEY_DOWN};
    static const ludo_key tapped[] = {LUDO_KEY_W, LUDO_KEY_DOWN, LUDO_KEY_SPACE,
                                      LUDO_KEY_RIGHT_SHIFT};
    static const held moves[] = {{.frames = 1, .keys = two, .key_count = 1},
                                 {.frames = 100},
                                 {.frames = 60, .keys = apart, .key_count = 2},
                                 {.frames = 1, .keys = tapped, .key_count = 4}};
    static const char *const shows[] = {
        /* The original's pixels times 8/3: a Paddle's middle is at 72 or 408 across, and at 45 or
           225 down, where the Walls stop it. Its line goes 20.4 up and down from there. */
        "frame 161, stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=65.59",
        "frame 161, stroke_line\ttarget=3\tpoint_a.x=1088 (0x44880000)\tpoint_a.y=545.6",
        "\tsize.x=20.2666", /* the lit half of a turned Paddle, one step of a Twist, less its rim */
        "frame 1, storage_write", /* the seed of the Match */
        "frame 98, fill_text\ttarget=3\ttext='P1'",
        /* Its sounds (#279): the Paddles arrive, and each one's Twist comes from its place. */
        "frame 98, play\twaveform=1\tfrequency=523.2",
        "frame 162, play\twaveform=2\tfrequency=233.0",
        "amplitude=0.400000006 (0x3ecccccd)\tpan=-0.875",
        "amplitude=0.400000006 (0x3ecccccd)\tpan=0.875",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 170,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* Cyan's by the mouse, which 0 on the title gives them: to the place its motion comes to, then a
   flick each way, after which the Paddle goes on from where it stood, and the lock asked for and
   lost, which pauses (#283). Then Enter plays on, with the lock asked for until it is there, and
   the pointer steers from where it is. */
static void check_the_mouse_of_mypong(void) {
    enum { LEFT = 1u << LUDO_POINTER_LEFT };
    static const ludo_key mouse[] = {LUDO_KEY_DIGIT_0};
    static const ludo_key two[] = {LUDO_KEY_DIGIT_2};
    static const ludo_key enter[] = {LUDO_KEY_ENTER};
    static const held moves[] = {
        {.frames = 1, .keys = mouse, .key_count = 1},
        {.frames = 1, .keys = two, .key_count = 1},
        {.frames = 100, .pointer = {.position = {640.0f, 360.0f}, .over = true}},
        {.frames = 10, .pointer = {.motion = {5.0f, -6.4f}, .locked = true}},
        {.frames = 2, .pointer = {.locked = true, .down = LEFT}},
        {.frames = 1, .pointer = {.motion = {0.0f, -40.0f}, .locked = true, .down = LEFT}},
        {.frames = 1, .pointer = {.motion = {0.0f, -90.0f}, .locked = true, .down = LEFT}},
        {.frames = 39, .pointer = {.locked = true}},
        {.frames = 1, .pointer = {.motion = {0.0f, -32.0f}, .locked = true}},
        {.frames = 2, .pointer = {.locked = true, .down = LEFT}},
        {.frames = 1, .pointer = {.motion = {0.0f, 40.0f}, .locked = true, .down = LEFT}},
        {.frames = 1, .pointer = {.motion = {0.0f, 90.0f}, .locked = true, .down = LEFT}},
        {.frames = 40, .pointer = {.locked = true}},
        {.frames = 9, .pointer = {.position = {640.0f, 360.0f}, .over = true}},
        {.frames = 1,
         .keys = enter,
         .key_count = 1,
         .pointer = {.position = {640.0f, 360.0f}, .over = true}},
        {.frames = 1, .pointer = {.position = {640.0f, 360.0f}, .over = true}},
        {.frames = 1, .pointer = {.locked = true, .down = LEFT}},
        {.frames = 1, .pointer = {.motion = {0.0f, 30.0f}, .locked = true, .down = LEFT}}};
    static const char *const shows[] = {
        "frame 2, request_pointer_lock",
        "frame 102, request_pointer_lock",
        /* 64 up from the middle; a Paddle's line goes 54.4 up and down from its own. */
        "frame 112, stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=241.6",
        "frame 115, fill_sprite",
        /* It stands in its Twist and its Swing, and so does the mouse's place. */
        "frame 155, stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=241.6",
        "frame 156, stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=209.6",
        "frame 159, play\twaveform=2\tfrequency=233.0",
        "frame 200, stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=209.6",
        "frame 201, release_pointer_lock",
        "frame 201, fill_text\ttarget=3\ttext='PAUSED'",
        "frame 210, stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=209.6",
        "frame 210, request_pointer_lock",
        "frame 211, request_pointer_lock",
        "frame 213, fill_sprite",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 217,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* The title by its keys (#281), then a lone player with the whole keyboard (#276): the up arrow,
   Left Shift. The engine before this one had left the CPU level at Champion and the mouse with
   player 1. */
static void check_the_title_and_a_lone_player(void) {
    static const ludo_key down[] = {LUDO_KEY_S};
    static const ludo_key right[] = {LUDO_KEY_RIGHT};
    static const ludo_key mouse[] = {LUDO_KEY_DIGIT_0};
    static const ludo_key up[] = {LUDO_KEY_UP};
    static const ludo_key space[] = {LUDO_KEY_SPACE};
    static const ludo_key one[] = {LUDO_KEY_DIGIT_1};
    static const ludo_key tapped[] = {LUDO_KEY_UP, LUDO_KEY_LEFT_SHIFT};
    static const held moves[] = {{.frames = 1, .keys = down, .key_count = 1},
                                 {.frames = 1},
                                 {.frames = 1, .keys = down, .key_count = 1},
                                 {.frames = 1},
                                 {.frames = 1, .keys = down, .key_count = 1},
                                 {.frames = 1, .keys = right, .key_count = 1},
                                 {.frames = 1, .keys = mouse, .key_count = 1},
                                 {.frames = 1, .keys = up, .key_count = 1},
                                 {.frames = 1, .keys = space, .key_count = 1},
                                 {.frames = 1, .keys = one, .key_count = 1},
                                 {.frames = 100},
                                 {.frames = 60, .keys = up, .key_count = 1},
                                 {.frames = 1, .keys = tapped, .key_count = 2}};
    static const char *const shows[] = {
        "frame 1, fill_text\ttarget=3\ttext='CHAMPION'",
        "frame 1, fill_text\ttarget=3\ttext='Player 1'",
        "frame 1, play\twaveform=1\tfrequency=587.",  /* the menu moves */
        "frame 1, play\twaveform=2\tfrequency=493.8", /* the title theme's first note, B4 */
        "frame 10, play\twaveform=0\tfrequency=52.0", /* the first kick of the Match's song */
        "frame 6, fill_text\ttarget=3\ttext='ADAPTIVE'",
        "frame 7, fill_text\ttarget=3\ttext='Player 2'",
        "frame 9, fill_text\ttarget=3\ttext='ROOKIE'",
        "frame 10, storage_write",
        "frame 11, fill_text\ttarget=3\ttext='CPU ROOKIE'",
        "frame 111, fill_text\ttarget=3\ttext='CPU'",
        "frame 170, stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=65.59",
        "frame 171, fill_sprite",
    };
    static const engine *const engines[] = {&interpreter, &compiled};
    const ludo_stub_answers answers = answers_for_mypong();
    for (size_t i = 0; i < 2; i++) {
        const play how = {.frames = 171,
                          .answers = &answers,
                          .script = moves,
                          .script_count = sizeof moves / sizeof moves[0],
                          .stored_by = engines[i],
                          .shows = shows,
                          .show_count = sizeof shows / sizeof shows[0]};
        check_plays(MYPONG "mypong.ludo", &how);
    }
}

/* The title with a gamepad alone (#281): down to the CPU level, right for the next one, then
   to the mouse, and up to Two players. B, the way back, is in who_plays.ludo's test. */
static void check_the_title_with_a_gamepad(void) {
    enum { A = 1u << LUDO_BUTTON_ONE };
    static const held moves[] = {
        {.frames = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 5, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD}, /* once, however long */
        {.frames = 1, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {1, 0}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD}};
    static const char *const shows[] = {
        "frame 1, fill_text\ttarget=3\ttext='A'",
        "frame 9, fill_text\ttarget=3\ttext='CLUB'",
        "frame 10, fill_text\ttarget=3\ttext='PRO'",
        "frame 11, fill_text\ttarget=3\ttext='No one'",
        "frame 12, fill_text\ttarget=3\ttext='Player 1'",
        "frame 115, fill_text\ttarget=3\ttext='P2'",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 116,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* The Playground by its keys (#285), which are the title's too: 3 starts it, and 101 frames later
   it is in play. + has three keys more, and X goes back. */
static void check_the_playground_of_mypong(void) {
    static const ludo_key three[] = {LUDO_KEY_DIGIT_3};
    static const ludo_key one[] = {LUDO_KEY_DIGIT_1};
    static const ludo_key two[] = {LUDO_KEY_DIGIT_2};
    static const ludo_key again[] = {LUDO_KEY_R};
    static const ludo_key plus[] = {LUDO_KEY_EQUALS};
    static const ludo_key own_plus[] = {LUDO_KEY_PLUS};
    static const ludo_key pad_plus[] = {LUDO_KEY_KEYPAD_ADD};
    static const ludo_key right[] = {LUDO_KEY_RIGHT};
    static const ludo_key minus[] = {LUDO_KEY_MINUS};
    static const ludo_key level[] = {LUDO_KEY_D};
    static const ludo_key shapes[] = {LUDO_KEY_H};
    static const ludo_key back[] = {LUDO_KEY_X};
    static const held moves[] = {{.frames = 1, .keys = three, .key_count = 1},
                                 {.frames = 100},
                                 {.frames = 1, .keys = one, .key_count = 1},
                                 {.frames = 1, .keys = two, .key_count = 1},
                                 {.frames = 1, .keys = plus, .key_count = 1},
                                 {.frames = 1, .keys = pad_plus, .key_count = 1},
                                 {.frames = 1, .keys = right, .key_count = 1},
                                 {.frames = 1, .keys = minus, .key_count = 1},
                                 {.frames = 1, .keys = own_plus, .key_count = 1},
                                 {.frames = 1, .keys = level, .key_count = 1},
                                 {.frames = 1, .keys = again, .key_count = 1},
                                 {.frames = 1, .keys = shapes, .key_count = 1},
                                 {.frames = 1, .keys = back, .key_count = 1}};
    static const char *const shows[] = {
        "frame 2, fill_text\ttarget=3\ttext='BALL'",
        "frame 2, fill_text\ttarget=3\ttext='serve again '",
        "frame 101, fill_text\ttarget=3\ttext='BALL 7.5'",
        "frame 102, fill_text\ttarget=3\ttext='CYAN: CPU'",
        "frame 103, fill_text\ttarget=3\ttext='ORANGE: EMPTY'",
        "frame 104, fill_text\ttarget=3\ttext='SPEED 1'",
        "frame 105, fill_text\ttarget=3\ttext='SPEED 2'",
        "frame 106, fill_text\ttarget=3\ttext='SPEED 3: SMASHES STAGGER'",
        "frame 106, fill_text\ttarget=3\ttext='BALL 18.8'",
        "frame 107, fill_text\ttarget=3\ttext='SPEED 2'",
        "frame 108, fill_text\ttarget=3\ttext='SPEED 3: SMASHES STAGGER'",
        "frame 109, fill_text\ttarget=3\ttext='CPU: PRO'",
        "frame 110, fill_text\ttarget=3\ttext='BALL'",
        "frame 111, fill_text\ttarget=3\ttext='HITBOXES ON'",
        "frame 112, fill_text\ttarget=3\ttext='Playground'",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 112,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* The pause by its keys (#283), in a Match: P, the Music one softer, Esc, which goes on, then
   Enter, Shift and M, and the title. */
static void check_the_pause_of_mypong(void) {
    static const ludo_key two[] = {LUDO_KEY_DIGIT_2};
    static const ludo_key p[] = {LUDO_KEY_P};
    static const ludo_key down[] = {LUDO_KEY_DOWN};
    static const ludo_key up[] = {LUDO_KEY_UP};
    static const ludo_key left[] = {LUDO_KEY_LEFT};
    static const ludo_key escape[] = {LUDO_KEY_ESCAPE};
    static const ludo_key enter[] = {LUDO_KEY_ENTER};
    static const ludo_key shift_m[] = {LUDO_KEY_LEFT_SHIFT, LUDO_KEY_M};
    static const held moves[] = {{.frames = 1, .keys = two, .key_count = 1},
                                 {.frames = 100},
                                 {.frames = 1, .keys = p, .key_count = 1},
                                 {.frames = 1, .keys = down, .key_count = 1},
                                 {.frames = 1, .keys = left, .key_count = 1},
                                 {.frames = 1, .keys = escape, .key_count = 1},
                                 {.frames = 5},
                                 {.frames = 1, .keys = shift_m, .key_count = 2},
                                 {.frames = 1},
                                 {.frames = 1, .keys = enter, .key_count = 1},
                                 {.frames = 1, .keys = up, .key_count = 1},
                                 {.frames = 1},
                                 {.frames = 1, .keys = up, .key_count = 1},
                                 {.frames = 1, .keys = enter, .key_count = 1}};
    static const char *const shows[] = {
        "frame 102, stop_all", /* what sounds */
        "frame 102, fill_text\ttarget=3\ttext='PAUSED'",
        "frame 102, fill_text\ttarget=3\ttext='Esc'",
        "frame 103, play\twaveform=1\tfrequency=587.", /* the menu moves */
        "frame 104, storage_write",
        "frame 106, play\twaveform=1\tfrequency=", /* and chooses */
        "frame 111, fill_text\ttarget=3\ttext='SOUND OFF'",
        "frame 111, storage_write",
        "frame 113, fill_text\ttarget=3\ttext='Off'",
        "frame 117, fill_text\ttarget=3\ttext='Two players'",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 117,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* And with a gamepad alone, on the title: Start, up to the last row, A, B out of the question, and
   Start again. */
static void check_the_pause_with_a_gamepad(void) {
    enum { A = 1u << LUDO_BUTTON_ONE, B = 1u << LUDO_BUTTON_TWO, START = 1u << LUDO_BUTTON_NINE };
    static const held moves[] = {{.frames = 1, .buttons = START, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .buttons = B, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .buttons = START, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .source = LUDO_SOURCE_GAMEPAD}};
    static const char *const shows[] = {
        "frame 1, fill_text\ttarget=3\ttext='PAUSED'",
        "frame 1, fill_text\ttarget=3\ttext='B'",
        "frame 3, fill_text\ttarget=3\ttext='CLEAR SAVED DATA?'",
        "frame 4, fill_text\ttarget=3\ttext='PAUSED'",
        "frame 6, play\twaveform=1\t",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 6,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* The help by its keys (#284): H, a page on, two back, and Space to the title. */
static void check_the_help_of_mypong(void) {
    static const ludo_key help[] = {LUDO_KEY_H};
    static const ludo_key right[] = {LUDO_KEY_RIGHT};
    static const ludo_key left[] = {LUDO_KEY_LEFT};
    static const ludo_key space[] = {LUDO_KEY_SPACE};
    static const held moves[] = {
        {.frames = 1, .keys = help, .key_count = 1}, {.frames = 1, .keys = right, .key_count = 1},
        {.frames = 1, .keys = left, .key_count = 1}, {.frames = 1},
        {.frames = 1, .keys = left, .key_count = 1}, {.frames = 1, .keys = space, .key_count = 1}};
    static const char *const shows[] = {
        "frame 1, fill_text\ttarget=3\ttext='CONTROLS'",
        "frame 2, play\twaveform=1\tfrequency=587.", /* the menu moves */
        "frame 2, fill_text\ttarget=3\ttext='MOUSE'",
        "frame 3, fill_text\ttarget=3\ttext='CONTROLS'",
        "frame 5, fill_text\ttarget=3\ttext='DURING PLAY'",
        "frame 5, fill_text\ttarget=3\ttext='Esc'",
        "frame 6, fill_text\ttarget=3\ttext='Two players'",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 6,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* And with a gamepad alone: up from the first row to Help, A, a page back, and B to the title. */
static void check_the_help_with_a_gamepad(void) {
    enum { A = 1u << LUDO_BUTTON_ONE, B = 1u << LUDO_BUTTON_TWO };
    static const held moves[] = {{.frames = 1, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .direction = {-1, 0}, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .direction = {1, 0}, .source = LUDO_SOURCE_GAMEPAD},
                                 {.frames = 1, .buttons = B, .source = LUDO_SOURCE_GAMEPAD}};
    static const char *const shows[] = {
        "frame 2, fill_text\ttarget=3\ttext='CONTROLS'",
        "frame 3, fill_text\ttarget=3\ttext='DURING PLAY'",
        "frame 3, fill_text\ttarget=3\ttext='Start'",
        "frame 4, fill_text\ttarget=3\ttext='CONTROLS'",
        "frame 5, fill_text\ttarget=3\ttext='Two players'",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 5,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* Whatever is pressed or moved, on any device, is someone who is there (#286): each key by itself,
   and then the rest. who_plays.ludo says so in the frame it happens, and says nothing in between.
 */
static void check_anyone_there_in_mypong(void) {
    enum { OTHERS = 9, TOUCHES = LUDO_KEY_COUNT + OTHERS };
    static const held others[OTHERS] = {
        {.pointer = {.over = true, .motion = {1.0f, 0.0f}}},
        {.pointer = {.over = true, .motion = {0.0f, -1.0f}}},
        {.pointer = {.over = true, .scroll = {0.0f, 1.0f}}},
        {.pointer = {.over = true, .down = 1u << LUDO_POINTER_LEFT}},
        {.pointer = {.over = true, .down = 1u << LUDO_POINTER_RIGHT}},
        {.pointer = {.over = true, .down = 1u << LUDO_POINTER_MIDDLE}},
        {.source = LUDO_SOURCE_GAMEPAD, .direction = {0, 1}},
        {.source = LUDO_SOURCE_GAMEPAD, .player = 2, .buttons = 1u << LUDO_BUTTON_NINE},
        {.source = LUDO_SOURCE_GAMEPAD, .player = 3, .buttons = 1u << LUDO_BUTTON_FOUR}};
    ludo_key keys[LUDO_KEY_COUNT];
    held moves[2 * TOUCHES];
    char says[TOUCHES][48];
    const char *shows[TOUCHES + 1];
    for (size_t i = 0; i < TOUCHES; i++) {
        held touch = {0};
        if (i < LUDO_KEY_COUNT) {
            keys[i] = (ludo_key)i;
            touch.keys = &keys[i];
            touch.key_count = 1;
        } else {
            touch = others[i - LUDO_KEY_COUNT];
        }
        touch.frames = 1;
        moves[2 * i] = (held){.frames = 1};
        moves[2 * i + 1] = touch;
        (void)snprintf(says[i], sizeof says[i], "frame %zu, print\tline='someone, %zu'", 2 * i + 2,
                       i + 1);
        shows[i] = says[i];
    }
    shows[TOUCHES] = "line='each side has its device'";
    const play how = {.frames = 2 * TOUCHES,
                      .script = moves,
                      .script_count = 2 * TOUCHES,
                      .shows = shows,
                      .show_count = TOUCHES + 1};
    check_plays(MYPONG "who_plays.ludo", &how);
}

/* The title left alone (#286): Attract mode, silent, and the title at the mouse's first move. */
static void check_the_attract_mode_of_mypong(void) {
    static const held moves[] = {{.frames = 700},
                                 {.frames = 1, .pointer = {.over = true, .motion = {1.0f, 0.0f}}}};
    static const char *const shows[] = {
        "frame 598, fill_text\ttarget=3\ttext='One player'",
        "frame 602, fill_text\ttarget=3\ttext='any other key for the title'",
        "frame 700, fill_text\ttarget=3\ttext='CPU'",
        "frame 701, fill_text\ttarget=3\ttext='One player'",
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 701,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* What is kept between visits, the title and the end screen assert themselves. */
static void check_the_visits_of_mypong(void) {
    static const char *const shows[] = {"line='the visits hold'"};
    const play how = {.frames = 1, .shows = shows, .show_count = 1};
    check_plays(MYPONG "visits.ludo", &how);
}

/* Every Sound effect of mypong (#279), by the soundboard's keys: every ten frames the next one,
   then the first again, and back to the last. */
static void check_the_soundboard_of_mypong(void) {
    enum { EFFECTS = 27 };
    static const ludo_key down[] = {LUDO_KEY_DOWN};
    static const ludo_key up[] = {LUDO_KEY_UP};
    static const char *const shows[] = {
        "frame 1, fill_text\ttarget=3\ttext='SOUND EFFECTS'",
        "frame 1, play\twaveform=2\tfrequency=165 ",
        "frame 260, play\twaveform=1\tfrequency=587.", /* back in a menu */
        "frame 260, play\twaveform=1\tfrequency=392 ", /* and a fifth down, */
        "delay=0.0500000007",                          /* 50 ms later */
        "frame 270, play\twaveform=2\tfrequency=165 ",
        "frame 280, play\twaveform=1\tfrequency=587.",
    };
    held keys[2 * (EFFECTS + 1)];
    for (size_t i = 0; i <= EFFECTS; i++) {
        keys[2 * i] = (held){.frames = 9};
        keys[2 * i + 1] = (held){.frames = 1, .keys = i < EFFECTS ? down : up, .key_count = 1};
    }
    const play how = {.frames = 290,
                      .script = keys,
                      .script_count = sizeof keys / sizeof keys[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "soundboard.ludo", &how);
}

/* The Music (#282) by the jukebox's keys: the title theme, the Match's song, and its fifth bar. */
static void check_the_jukebox_of_mypong(void) {
    static const ludo_key down[] = {LUDO_KEY_DOWN};
    static const ludo_key right[] = {LUDO_KEY_RIGHT};
    static const held keys[] = {{.frames = 100},
                                {.frames = 1, .keys = down, .key_count = 1},
                                {.frames = 100},
                                {.frames = 1, .keys = right, .key_count = 1}};
    static const char *const shows[] = {
        "frame 1, play\twaveform=2\tfrequency=493.8",
        "frame 101, stop\tvoice=", /* what the title theme holds fades */
        "frame 101, play\twaveform=0\tfrequency=52.0",
        "frame 202, fill_text\ttarget=3\ttext='BAR 5 OF 56'",
        "frame 202, play\twaveform=2\tfrequency=493.8",
    };
    const play how = {.frames = 250,
                      .script = keys,
                      .script_count = sizeof keys / sizeof keys[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "jukebox.ludo", &how);
}

/* Where a Paddle's line begins as the Walls stop it, as above. */
#define CYAN_AT_THE_TOP "stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=65.59"
#define ORANGE_AT_THE_BOTTOM "stroke_line\ttarget=3\tpoint_a.x=1088 (0x44880000)\tpoint_a.y=545.6"

/* Two gamepads (#277), which go down to Two players and choose it: the first one pressed has
 * orange, whatever its slot, and the other cyan. */
static void check_two_gamepads_in_mypong(void) {
    static const held up = {.player = 0, .direction = {0, -1}};
    static const held moves[] = {
        {.frames = 1, .player = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = 1u << LUDO_BUTTON_ONE, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 100, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 60,
         .player = 1,
         .direction = {0, 1},
         .source = LUDO_SOURCE_GAMEPAD,
         .beside = &up}};
    static const char *const shows[] = {"frame 162, " CYAN_AT_THE_TOP,
                                        "frame 162, " ORANGE_AT_THE_BOTTOM};
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 162,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* The keyboard, which is no player's (#291), and the gamepad in slot 0. The gamepad has orange and
   the keys cyan, and each moves its own Paddle, also at the same time. Then the stick takes
   orange's up for 10 frames and the gamepad is unplugged (#298): the Paddle stays there for 30, and
   then its own keys move it. */
static void check_a_gamepad_and_the_keyboard_in_mypong(void) {
    static const ludo_key w[] = {LUDO_KEY_W};
    static const ludo_key s[] = {LUDO_KEY_S};
    static const ludo_key two[] = {LUDO_KEY_DIGIT_2};
    static const ludo_key down[] = {LUDO_KEY_DOWN};
    static const held moves[] = {
        {.frames = 1, .keys = two, .key_count = 1},
        {.frames = 1, .buttons = 1u << LUDO_BUTTON_ONE, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 99, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 60, .keys = w, .key_count = 1, .direction = {0, 1}},
        {.frames = 100, .keys = s, .key_count = 1},
        {.frames = 100, .keys = w, .key_count = 1},
        {.frames = 10, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 30, .gone = 1, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 60, .gone = 1, .keys = down, .key_count = 1}};
    static const char *const shows[] = {
        "set_keyboard_player\tnobody=1",
        "frame 161, " CYAN_AT_THE_TOP,
        "frame 161, " ORANGE_AT_THE_BOTTOM,
        "frame 261, stroke_line\ttarget=3\tpoint_a.x=192 (0x43400000)\tpoint_a.y=545.6",
        "frame 361, " CYAN_AT_THE_TOP,
        "frame 361, " ORANGE_AT_THE_BOTTOM,
        "frame 372, stroke_line\ttarget=3\tpoint_a.x=1088 (0x44880000)\tpoint_a.y=482.6",
        "frame 401, stroke_line\ttarget=3\tpoint_a.x=1088 (0x44880000)\tpoint_a.y=482.6",
        "frame 461, " ORANGE_AT_THE_BOTTOM,
    };
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 461,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "mypong.ludo", &how);
}

/* Which device plays which side, by the program's own assertions, and a prompt that names another
   button in the very frame another device is used. B is the way back to the title, and so is X. */
static void check_who_plays_mypong(void) {
    static const ludo_key any[] = {LUDO_KEY_M};
    static const ludo_key x[] = {LUDO_KEY_X};
    static const held moves[] = {
        {.frames = 2},
        {.frames = 1, .buttons = 1u << LUDO_BUTTON_ONE, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 5, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .keys = any, .key_count = 1},
        {.frames = 1, .buttons = 1u << LUDO_BUTTON_TWO, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .keys = x, .key_count = 1}};
    static const char *const shows[] = {"line='each side has its device'",
                                        "frame 2, fill_text\ttarget=3\ttext='Space'",
                                        "frame 3, fill_text\ttarget=3\ttext='A'",
                                        "frame 8, fill_text\ttarget=3\ttext='A'",
                                        "frame 9, fill_text\ttarget=3\ttext='Space'",
                                        "frame 10, print\tline='back to the title'",
                                        "frame 11, print\tline='back to the title'"};
    const play how = {
        .frames = 11, .script = moves, .script_count = 6, .shows = shows, .show_count = 7};
    check_plays(MYPONG "who_plays.ludo", &how);
}

/* A gamepad keeps its side from the other side's keys, however long it was still: first orange's,
   and then cyan's, once the second gamepad is unplugged and orange is its own keys' again. */
static void check_a_still_gamepad_in_mypong(void) {
    enum { A = 1u << LUDO_BUTTON_ONE, LONG = 200, SECOND = 1u << 1 };
    static const ludo_key w[] = {LUDO_KEY_W};
    static const ludo_key up[] = {LUDO_KEY_UP};
    static const held of_orange[] = {
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = LONG, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 2, .keys = w, .key_count = 1},
        {.frames = 1, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD}};
    static const held of_cyan[] = {
        {.frames = 1, .player = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = LONG, .gone = SECOND, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .gone = SECOND, .keys = up, .key_count = 1},
        {.frames = 1, .gone = SECOND, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .gone = SECOND, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD}};
    static const char *const orange_shows[] = {"frame 202, print\tline='P1 goes up'",
                                               "frame 203, print\tline='P1 goes up'",
                                               "frame 204, print\tline='P2 goes up'"};
    static const char *const cyan_shows[] = {"frame 203, print\tline='P2 goes up'",
                                             "frame 205, print\tline='P1 goes up'"};
    const play orange = {.frames = 204,
                         .script = of_orange,
                         .script_count = sizeof of_orange / sizeof of_orange[0],
                         .shows = orange_shows,
                         .show_count = sizeof orange_shows / sizeof orange_shows[0]};
    const play cyan = {.frames = 205,
                       .script = of_cyan,
                       .script_count = sizeof of_cyan / sizeof of_cyan[0],
                       .shows = cyan_shows,
                       .show_count = sizeof cyan_shows / sizeof cyan_shows[0]};
    check_plays(MYPONG "who_plays.ludo", &orange);
    check_plays(MYPONG "who_plays.ludo", &cyan);
}

/* The first gamepad joins at its first press, though the mouse moved after it in the same frame
   (#277). A key does not make one join. */
static void check_a_press_as_the_mouse_moves_in_mypong(void) {
    enum { A = 1u << LUDO_BUTTON_ONE };
    static const ludo_key w[] = {LUDO_KEY_W};
    static const held moves[] = {
        {.frames = 1},
        {.frames = 1,
         .keys = w,
         .key_count = 1,
         .pointer = {.over = true, .motion = {1.0f, 0.0f}},
         .source = LUDO_SOURCE_MOUSE},
        {.frames = 1},
        {.frames = 1,
         .buttons = A,
         .pointer = {.over = true, .motion = {1.0f, 0.0f}},
         .source = LUDO_SOURCE_MOUSE},
        {.frames = 1, .direction = {0, -1}, .source = LUDO_SOURCE_GAMEPAD}};
    static const char *const shows[] = {"frame 2, fill_text\ttarget=3\ttext='Space'",
                                        "frame 4, fill_text\ttarget=3\ttext='A'",
                                        "frame 5, print\tline='P2 goes up'"};
    const play how = {.frames = 5,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "who_plays.ludo", &how);
}

/* The title, a whole Match, the title again, one against the CPU twice, the title once more, the
   help, the Playground, the pause menu and Attract mode, by its own scripted players. */
static void check_mypong_from_start_to_end(void) {
    static const char *const shows[] = {"line='an Extra Serve: 175 to 175, 0 Serves left'",
                                        "line='ORANGE WINS, 175 to 180'",
                                        "line='CPU WINS, 25 to 50'",
                                        "line='Highscore 25, the CPU at 0.25'",
                                        "line='CYAN WINS, 260 to 125'",
                                        "line='PLAYED THROUGH'",
                                        "text='EXTRA SERVE'"};
    const ludo_stub_answers answers = answers_for_mypong();
    const play how = {.frames = 660,
                      .answers = &answers,
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(MYPONG "play_through.ludo", &how);
}

/* What mypong's looks promise (#280), as assertions of a program of their own. */
static void check_the_looks_of_mypong(void) {
    static const char *const shows[] = {"line='the looks keep their promises'"};
    const play how = {.frames = 1, .shows = shows, .show_count = 1};
    check_plays(MYPONG "unseen.ludo", &how);
}

#define ROOFTOPS "examples/rooftops/"

/* The picture that a game of even pixels draws into, and the screen that it is then put on, all
   over it (#346). */
#define ON_PAGE "target=1073741824\t"
#define ON_SCREEN "target=3\t"
#define PAGE_ON_THE_SCREEN                                                                         \
    "fill_sprite\t" ON_SCREEN "image=1073741824\tposition.x=640 (0x44200000)\tposition.y=360 "     \
    "(0x43b40000)\tsize.x=1280 (0x44a00000)\tsize.y=720 (0x44340000)"

/* Where the cat is, across the canvas and down, as a sprite of 16 by 16 in the game's pixels. Its
   image is the first slice that the game takes. */
#define THE_CAT_AT                                                                                 \
    "fill_sprite\t" ON_PAGE "image=2147483648\tposition.x=320 (0x43a00000)\tposition.y="

/* A box over the whole canvas, up to how red it is. */
#define OVER_THE_CANVAS(on)                                                                        \
    "fill_rect\t" on "position.x=0 (0x00000000)\tposition.y=0 (0x00000000)\tsize.x=1280 "          \
    "(0x44a00000)\tsize.y=720 (0x44340000)\tpaint.r="

/* The fall's colour, which fades. */
#define RED_OVER_THE_CANVAS(on) OVER_THE_CANVAS(on) "255\tpaint.g=0\tpaint.b=77\tpaint.a="

/* A text of 6 pixels on a canvas four times as large, by its place there. */
#define WRITE(text, x, y)                                                                          \
    "text='" text "'\tfont=1\tfont_size=24 (0x41c00000)\tposition.x=" x "\tposition.y=" y

/* As large as its art/sprites.png, which its sheet asks for (ch6 4.9.12). */
static ludo_stub_answers answers_for_rooftops(void) {
    ludo_stub_answers answers = ludo_stub_answers_quiet;
    answers.image_size = (ludo_vec2){32.0f, 16.0f};
    return answers;
}

/* Rooftops (#320) plays itself until J is pressed. Then four jumps are taken where they are
   planned, one with each device, and the fifth is not. A gamepad starts the next run, which falls
   off the first roof. Then the pause menu, by the gamepad: the Sound effects a step down, the sound
   off, and the saved data cleared, after which a jump is as loud as at first and the best score is
   still there. The fall shakes the picture: four frames on, by 2 of its pixels across and 3 down of
   the 4 at most, as the shake's own random numbers have it. Ten frames into a jump the cat is 27.28
   of its pixels up, and each is four units. */
static void check_a_play_of_rooftops(void) {
    enum {
        LEFT = 1u << LUDO_POINTER_LEFT,
        A = 1u << LUDO_BUTTON_ONE,
        START = 1u << LUDO_BUTTON_NINE
    };
    static const ludo_key j[] = {LUDO_KEY_J};
    static const ludo_key space[] = {LUDO_KEY_SPACE};
    static const held moves[] = {
        {.frames = 59},
        {.frames = 1, .keys = j, .key_count = 1},
        {.frames = 68},
        {.frames = 45, .keys = space, .key_count = 1},
        {.frames = 13},
        {.frames = 45, .pointer = {.down = LEFT}, .source = LUDO_SOURCE_MOUSE},
        {.frames = 13},
        {.frames = 45, .player = 2, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 24},
        {.frames = 45, .keys = j, .key_count = 1},
        {.frames = 121},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 160, .source = LUDO_SOURCE_GAMEPAD}, /* up to 640, and then the pause */
        {.frames = 1, .buttons = START, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {-1, 0}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD}, /* 645: the sound off */
        {.frames = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD}, /* 647: it asks */
        {.frames = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD}, /* 649: yes */
        {.frames = 1, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 9, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = A, .source = LUDO_SOURCE_GAMEPAD}}; /* 661: a jump */
    static const char *const shows[] = {
        "before the first frame, create_target_image\twidth=320\theight=180",
        "frame 1, slice_image\timage=1\tposition.x=0 (0x00000000)\tposition.y=0 (0x00000000)\t"
        "size.x=16 (0x41800000)\tsize.y=16 (0x41800000)",
        "frame 1, " PAGE_ON_THE_SCREEN,
        "frame 59, fill_text\t" ON_PAGE "text='click or press'",
        "frame 59, fill_text\t" ON_PAGE "text='J'",
        "frame 60, fill_text\t" ON_PAGE "text='0'",
        "frame 60, " THE_CAT_AT "488 ",
        "frame 138, " THE_CAT_AT "378.88",
        "frame 196, " THE_CAT_AT "382.88",
        "frame 254, " THE_CAT_AT "382.88",
        "frame 323, " THE_CAT_AT "426.88",
        "frame 196, fill_text\t" ON_PAGE "text='1'",
        "frame 445, fill_text\t" ON_PAGE "text='9'",
        "frame 446, fill_text\t" ON_PAGE "text='9 lanterns, best 9'",
        "frame 450, fill_text\t" ON_PAGE WRITE("jump to try again", "444 (0x43de0000)",
                                               "406 (0x43cb0000)"),
        "frame 479, fill_text\t" ON_PAGE WRITE("jump to try again", "436 (0x43da0000)",
                                               "394 (0x43c50000)"),
        "frame 480, fill_text\t" ON_PAGE "text='0'",
        "fill_text\t" ON_PAGE "text='0 lanterns, best 9'",
        /* A jump, the two notes of a lantern, 70 ms apart, and the fall, which flashes. */
        "frame 129, play\twaveform=1\tfrequency=660 ",
        "frame 196, play\twaveform=2\tfrequency=880 ",
        "frame 196, play\twaveform=2\tfrequency=1318.5 ",
        "delay=0.0700000003",
        "frame 446, play\twaveform=1\tfrequency=75 ",
        "frame 446, " RED_OVER_THE_CANVAS(ON_PAGE) "255",
        "frame 451, " RED_OVER_THE_CANVAS(ON_PAGE) "43",
        "frame 641, fill_text\t" ON_PAGE "text='PAUSED'",
        "frame 641, fill_text\t" ON_PAGE "text='A'",
        "frame 643, storage_write",
        "frame 645, fill_text\t" ON_PAGE "text='Off'",
        "frame 647, fill_text\t" ON_PAGE "text='The volume is full again'",
        "frame 649, storage_write",
        "frame 650, fill_text\t" ON_PAGE "text='0 lanterns, best 9'",
        "frame 651, fill_text\t" ON_PAGE "text='0'",
        "frame 661, play\twaveform=1\tfrequency=660 (0x44250000)\tamplitude=0.2",
    };
    const ludo_stub_answers answers = answers_for_rooftops();
    subject program;
    LUDO_CHECK(subject_open(&program, ROOFTOPS "rooftops.ludo"));
    const ludo_ast *ast = program.checked != NULL ? &program.checked->ast : NULL;
    bool *executed =
        ast != NULL ? calloc(ast->count, sizeof *executed) : NULL; /* ludo-allow-malloc */
    LUDO_CHECK(executed != NULL);
    if (executed != NULL) {
        const play how = {.frames = 661,
                          .answers = &answers,
                          .script = moves,
                          .script_count = sizeof moves / sizeof moves[0],
                          .shows = shows,
                          .show_count = sizeof shows / sizeof shows[0],
                          .on_canvas = true,
                          .executed = executed};
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
        LUDO_CHECK(functions_that_ran(&program, executed, true) > 0);
    }
    free(executed); /* ludo-allow-malloc */
    subject_close(&program);
}

/* A click makes the prompts name the keys again (#314), though a gamepad was used last: a stick on
   the opening screen, then Start for the pause, in whose menu a click does nothing else. */
static void check_the_prompts_of_rooftops(void) {
    enum { LEFT = 1u << LUDO_POINTER_LEFT, START = 1u << LUDO_BUTTON_NINE };
    static const held moves[] = {
        {.frames = 1},
        {.frames = 1, .direction = {0, 1}, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .buttons = START, .source = LUDO_SOURCE_GAMEPAD}, /* 3 */
        {.frames = 1, .source = LUDO_SOURCE_GAMEPAD},
        {.frames = 1, .pointer = {.down = LEFT}, .source = LUDO_SOURCE_MOUSE}, /* 5 */
        {.frames = 1, .source = LUDO_SOURCE_MOUSE}};
    static const char *const shows[] = {
        "frame 1, fill_text\t" ON_PAGE "text='J'",
        "frame 2, fill_text\t" ON_PAGE "text='A'",
        "frame 4, fill_text\t" ON_PAGE "text='B'",
        "frame 5, fill_text\t" ON_PAGE "text='Esc'",
        "frame 6, fill_text\t" ON_PAGE "text='PAUSED'",
        "frame 6, fill_text\t" ON_PAGE "text='Space'",
    };
    const ludo_stub_answers answers = answers_for_rooftops();
    const play how = {.frames = 6,
                      .answers = &answers,
                      .script = moves,
                      .script_count = sizeof moves / sizeof moves[0],
                      .shows = shows,
                      .show_count = sizeof shows / sizeof shows[0]};
    check_plays(ROOFTOPS "rooftops.ludo", &how);
}

/* Rooftops paused twice in the air (#322), by the keys. A tap of J jumps from the first roof, and
   three frames up Esc pauses; Space goes on and stays down, which does not lift a jump that was let
   go. The next one is held, also through a pause in which the Sound effects go three steps down.
   The cat is where a jump without a pause has it: 215 pixels a second up and 560 back in each,
   or 2.2 times that while it rises and nothing is held. The run before this one was the first
   visit, so this one begins at 7 steps of 10, which is 0.49 of a jump's 0.2, and leaves 4. */
static void check_the_pause_of_rooftops(void) {
    static const ludo_key j[] = {LUDO_KEY_J};
    static const ludo_key space[] = {LUDO_KEY_SPACE};
    static const ludo_key escape[] = {LUDO_KEY_ESCAPE};
    static const ludo_key pauses[] = {LUDO_KEY_J, LUDO_KEY_ESCAPE};
    static const ludo_key down[] = {LUDO_KEY_J, LUDO_KEY_DOWN};
    static const ludo_key left[] = {LUDO_KEY_J, LUDO_KEY_LEFT};
    static const held moves[] = {
        {.frames = 1, .keys = j, .key_count = 1},
        {.frames = 9},
        {.frames = 1, .keys = j, .key_count = 1}, /* 11: it jumps */
        {.frames = 2},
        {.frames = 1, .keys = escape, .key_count = 1}, /* 14: a pause */
        {.frames = 20},
        {.frames = 1, .keys = space, .key_count = 1}, /* 35: goes on, but plays no frame */
        {.frames = 10, .keys = space, .key_count = 1},
        {.frames = 14},
        {.frames = 10, .keys = j, .key_count = 1}, /* 60: it jumps again */
        {.frames = 1, .keys = pauses, .key_count = 2},
        {.frames = 1, .keys = down, .key_count = 2},
        {.frames = 1, .keys = left, .key_count = 2}, /* 72 */
        {.frames = 1, .keys = j, .key_count = 1},
        {.frames = 1, .keys = left, .key_count = 2},
        {.frames = 1, .keys = j, .key_count = 1},
        {.frames = 1, .keys = left, .key_count = 2}, /* 76 */
        {.frames = 1, .keys = pauses, .key_count = 2},
        {.frames = 12, .keys = j, .key_count = 1}};
    static const char *const shows[] = {
        "frame 11, play\twaveform=1\tfrequency=660 (0x44250000)\tamplitude=0.0979999",
        "frame 13, " THE_CAT_AT "450.97",
        "frame 14, " THE_CAT_AT "450.97",
        "frame 14, fill_text\t" ON_PAGE "text='PAUSED'",
        "frame 14, fill_text\t" ON_PAGE "text='Esc'",
        "frame 35, " THE_CAT_AT "450.97",
        "frame 36, " THE_CAT_AT "441.36",
        "frame 45, " THE_CAT_AT "415.78",
        "frame 60, play\twaveform=1\tfrequency=660 (0x44250000)\tamplitude=0.0979999",
        "frame 69, " THE_CAT_AT "378.88",
        "frame 72, storage_write",
        "frame 76, storage_write",
        "frame 77, " THE_CAT_AT "378.88",
        "frame 78, " THE_CAT_AT "371.39",
        "frame 89, " THE_CAT_AT "330.08",
    };
    const ludo_stub_answers answers = answers_for_rooftops();
    static const engine *const engines[] = {&interpreter, &compiled};
    for (size_t i = 0; i < 2; i++) {
        const play how = {.frames = 89,
                          .answers = &answers,
                          .script = moves,
                          .script_count = sizeof moves / sizeof moves[0],
                          .stored_by = engines[i],
                          .shows = shows,
                          .show_count = sizeof shows / sizeof shows[0]};
        check_plays(ROOFTOPS "rooftops.ludo", &how);
    }
}

/* The rules of Rooftops, by the assertions of programs of its own: no device, no picture. */
static void check_the_rules_of_rooftops(void) {
    static const struct {
        const char *path;
        const char *shows;
    } programs[] = {
        {ROOFTOPS "jumps.ludo", "line='the jumps keep their promises'"},
        {ROOFTOPS "runs.ludo", "line='the runs keep their promises'"},
        {ROOFTOPS "itself.ludo", "line='it plays itself and takes every lantern'"},
        {ROOFTOPS "visits.ludo", "line='the settings keep their promises'"},
    };
    for (size_t i = 0; i < sizeof programs / sizeof programs[0]; i++) {
        const play how = {.shows = &programs[i].shows, .show_count = 1};
        check_plays(programs[i].path, &how);
    }
}

/* A rectangle by its place and size on the canvas. */
#define PUT(x, y, w, h) "position.x=" x "\tposition.y=" y "\tsize.x=" w "\tsize.y=" h

/* Each project library's own test program asserts what it promises: the numbers of a seed are
   Python's. A game's own copies are the same files, which tools/check-play.py checks. */
static void check_the_project_libraries(const char *folder) {
    static const struct {
        const char *name;
        const char *files[12]; /* all it has: without one, the `use` of it does not check */
        uint64_t frames;
        const char *shows[60]; /* the rest is NULL */
    } libraries[] = {
        {.name = "math", .files = {"math.ludo"}},
        {.name = "precise", .files = {"precise.ludo"}},
        {.name = "random", .files = {"random.ludo"}},
        {.name = "text", .files = {"text.ludo"}},
        {.name = "nekomata",
         .files = {"nekomata.ludo", "picture.ludo", "players.ludo", "saves.ludo", "sheets.ludo",
                   "letters.ludo", "palettes.ludo", "prompts.ludo", "pause.ludo",
                   "pause_look.ludo"},
         .frames = 1,
         .shows = {"frame 1, print\tline='the library keeps its promises'",
                   /* The first and the last sprite of a sheet of 16 by 16, in cells of 8 by 4. */
                   "position.x=0 (0x00000000)\tposition.y=0 (0x00000000)\tsize.x=8 (0x41000000)\t"
                   "size.y=4 (0x40800000)",
                   "position.x=8 (0x41000000)\tposition.y=12 (0x41400000)\tsize.x=8 (0x41000000)\t"
                   "size.y=4 (0x40800000)",
                   /* A key: its side, its top and its shine. */
                   PUT("40 (0x42200000)", "172 (0x432c0000)", "44 (0x42300000)",
                       "44 (0x42300000)") "\tpaint.r=51\tpaint.g=0\tpaint.b=0",
                   PUT("40 (0x42200000)", "168 (0x43280000)", "44 (0x42300000)",
                       "40 (0x42200000)") "\tpaint.r=0\tpaint.g=51\tpaint.b=0",
                   PUT("44 (0x42300000)", "164 (0x43240000)", "36 (0x42100000)",
                       "4 (0x40800000)") "\tpaint.r=0\tpaint.g=0\tpaint.b=51",
                   /* The heads of the arrows: up, down, left and right. */
                   PUT("56 (0x42600000)", "260 (0x43820000)", "12 (0x41400000)", "4 (0x40800000)"),
                   PUT("52 (0x42500000)", "264 (0x43840000)", "20 (0x41a00000)", "4 (0x40800000)"),
                   PUT("108 (0x42d80000)", "268 (0x43860000)", "12 (0x41400000)", "4 (0x40800000)"),
                   PUT("104 (0x42d00000)", "264 (0x43840000)", "20 (0x41a00000)", "4 (0x40800000)"),
                   PUT("56 (0x42600000)", "340 (0x43aa0000)", "4 (0x40800000)", "12 (0x41400000)"),
                   PUT("60 (0x42700000)", "336 (0x43a80000)", "4 (0x40800000)", "20 (0x41a00000)"),
                   PUT("116 (0x42e80000)", "340 (0x43aa0000)", "4 (0x40800000)", "12 (0x41400000)"),
                   PUT("112 (0x42e00000)", "336 (0x43a80000)", "4 (0x40800000)", "20 (0x41a00000)"),
                   /* Words alone, the button and the key of two controls, and words after a key. */
                   WRITE("words", "40 (0x42200000)", "106 (0x42d40000)"),
                   WRITE("A", "52 (0x42500000)", "186 (0x433a0000)"),
                   WRITE("C", "52 (0x42500000)", "426 (0x43d50000)"),
                   WRITE("cheat", "104 (0x42d00000)", "426 (0x43d50000)"),
                   /* A flash as it begins, halfway, and there in another colour. */
                   RED_OVER_THE_CANVAS(ON_SCREEN) "255", RED_OVER_THE_CANVAS(ON_SCREEN) "128",
                   OVER_THE_CANVAS(ON_SCREEN) "255\tpaint.g=255\tpaint.b=255\tpaint.a=128",
                   OVER_THE_CANVAS(ON_SCREEN) "255\tpaint.g=255\tpaint.b=255\tpaint.a=50",
                   /* The pause menu: its veil and its box, its head, the light and the words of the
                      row it is at, and a volume of 3, the third step of it and the fourth. */
                   OVER_THE_CANVAS(ON_SCREEN) "0\tpaint.g=0\tpaint.b=0\tpaint.a=140",
                   PUT("136 (0x43080000)", "96 (0x42c00000)", "1008 (0x447c0000)",
                       "528 (0x44040000)") "\tpaint.r=0\tpaint.g=51\tpaint.b=51",
                   "text='PAUSED'\tfont=1\tfont_size=48 (0x42400000)\tposition.x=496 "
                   "(0x43f80000)\tposition.y=180 (0x43340000)",
                   PUT("160 (0x43200000)", "320 (0x43a00000)", "960 (0x44700000)",
                       "60 (0x42700000)"),
                   WRITE("Sound effects", "224 (0x43600000)", "350 (0x43af0000)"),
                   PUT("800 (0x44480000)", "336 (0x43a80000)", "20 (0x41a00000)",
                       "28 (0x41e00000)") "\tpaint.r=51\tpaint.g=0\tpaint.b=51",
                   PUT("824 (0x444e0000)", "356 (0x43b20000)", "20 (0x41a00000)", "8 (0x41000000)"),
                   /* Its question. */
                   "text='CLEAR SAVED DATA?'\tfont=1\tfont_size=48 (0x42400000)\tposition.x=232 "
                   "(0x43680000)\tposition.y=152 (0x43180000)",
                   WRITE("The best run is lost.", "388 (0x43c20000)", "238 (0x436e0000)"),
                   WRITE("No, keep it", "224 (0x43600000)", "438 (0x43db0000)"),
                   /* With seven rows: the last of its own, and a button. */
                   WRITE("Quit", "224 (0x43600000)", "498 (0x43f90000)"),
                   WRITE("B", "850 (0x44548000)", "662 (0x44258000)"),
                   /* A game of even pixels: the flash and the menu are in its picture, once each,
                      and that is put on the screen last. */
                   RED_OVER_THE_CANVAS(ON_PAGE) "255",
                   OVER_THE_CANVAS(ON_PAGE) "0\tpaint.g=0\tpaint.b=0\tpaint.a=140",
                   "fill_text\t" ON_PAGE "text='PAUSED'", "frame 1, " PAGE_ON_THE_SCREEN}},
    };
    make_folders(folder, (const char *const[]){"", "/libs"}, 2);
    for (size_t i = 0; i < sizeof libraries / sizeof libraries[0]; i++) {
        const char *const name = libraries[i].name;
        const size_t most = sizeof libraries[i].files / sizeof libraries[i].files[0];
        char from[512];
        char to[512];
        (void)snprintf(to, sizeof to, "/libs/%s", name);
        make_folders(folder, (const char *const[]){to}, 1);
        for (size_t k = 0; k < most && libraries[i].files[k] != NULL; k++) {
            (void)snprintf(from, sizeof from, "libs/%s/%s", name, libraries[i].files[k]);
            (void)snprintf(to, sizeof to, "%s/%s", folder, from);
            LUDO_CHECK(copy_file(from, to, NULL, NULL));
        }
        (void)snprintf(from, sizeof from, "src/interp/tests/libraries/%s.ludo", name);
        (void)snprintf(to, sizeof to, "%s/plays_%s.ludo", folder, name);
        LUDO_CHECK(copy_file(from, to, NULL, NULL));
        size_t shown = 0;
        while (shown < sizeof libraries[i].shows / sizeof libraries[i].shows[0] &&
               libraries[i].shows[shown] != NULL) {
            shown++;
        }
        const play how = {
            .frames = libraries[i].frames, .shows = libraries[i].shows, .show_count = shown};
        check_plays(to, &how);
    }
}

/* The number that an entry of a save may not have is in the message. The library is where the check
   above put it. */
static void check_a_full_save_names_the_entry(const char *folder) {
    static const char *const shows[] = {
        "nekomata.put_entry: there is no entry 13, as the save has room for 13 from 0"};
    static const play how = {.shows = shows, .show_count = 1, .fault = "assert"};
    char to[512];
    (void)snprintf(to, sizeof to, "%s/full_save.ludo", folder);
    LUDO_CHECK(copy_file("src/interp/tests/libraries/nekomata_full_save.ludo", to, NULL, NULL));
    check_plays(to, &how);
}

/* A save that mypong itself wrote before nekomata had its entries (#316): a player's must be found
   again, so the file is never made anew. */
static void check_a_save_from_before_nekomata(void) {
    static const char *const shows[] = {"line='the old save is found again'"};
    ludo_arena arena = {0};
    ludo_stub_answers answers = ludo_stub_answers_quiet;
    const char *kept = read_file(&arena, "src/driver/tests/saves/mypong_before_nekomata.slot",
                                 &answers.storage_length);
    LUDO_CHECK(kept != NULL && answers.storage_length == 117);
    answers.storage_bytes = (const uint8_t *)kept;
    const play how = {.answers = &answers, .shows = shows, .show_count = 1};
    check_plays(MYPONG "old_save.ludo", &how);
    ludo_arena_destroy(&arena);
}

/* ch5 8.4: whether or not anything draws it, and before top level says a word. */
static void check_a_missing_image(void) {
    static const char source[] =
        "extern storage save\nextern image rock = \"art/rock.png\"\n"
        "extern image ship = \"art/ship.png\"\npersist n: !i32 = 0\n$.print(\"up\")\n" FRAME(
            "  n! += 1\n");
    subject program;
    LUDO_CHECK(subject_from_source(&program, "missing.ludo", source));
    static const char *const names[] = {"rock", "ship"};
    for (size_t i = 0; program.checked != NULL && i < 2; i++) {
        const play how = {
            .frames = 2, .missing_image = names[i], .fault = "asset-resolution-failure"};
        LUDO_CHECK(plays_the_same(&program, &interpreter, &compiled, &how));
    }
    subject_close(&program);
}

/* ---- What is not built yet -------------------------------------------------------------- */

typedef struct refusal {
    const char *source;
    const char *message; /* between "compiled code cannot do this yet: " and "; " */
    const char *at;      /* what the place says in the source */
    const char *entity;
} refusal;

static const refusal refusals[] = {
    /* Its instances have no end, though the program's run does. */
    {"fn deeper[T](x: T, n: i32) -> i32\n  return n if n > 9\n  y: ?T = x\n"
     "  deeper(y, n + 1)\nend\n" FRAME("  n: i32 = 0\n  _ = deeper(n, n)\n"),
     "a generic function that calls itself with ever new types", "deeper(y", "deeper"},
    {"fn far(xs: [268435457]f32) -> f32\n  xs[0]\nend\n" FRAME("  _ = far({ [_] = 0.0 })\n"),
     "a value as large as a `[268435457]f32`", "{ [_]", "frame"},
    {"a: [200000000]f32 = { [_] = 0.0 }\nb: [200000000]f32 = { [_] = 0.0 }\n" FRAME(""),
     "more than 1 GiB of constants and top-level bindings", "b:", "refused.ludo"},
    /* Whether or not anything names it: the runner has to find it all the same (ch5 8.3). */
    {"extern font title = \"title.ttf\"\n" FRAME(""), "a declared font", "extern font title",
     "title"},
    {"extern shader glow = \"glow.shader\"\n" FRAME(""), "a declared shader", "extern shader glow",
     "glow"},
    /* What the checker leaves pending too. */
    {"fn tidy()\n  defer $.print(\"bye\")\nend\n" FRAME("  tidy()\n"), "`defer`", "defer", "tidy"},
    /* Every construct that no band reads yet, by a name that the program's author would use. */
    {FRAME("  m: Map[i32, i32] = {}\n"), "`Map`", "Map[", "frame"},
    {"type Pair[T] = struct\n  a: T\nend\n" FRAME("  p: Pair[i32] = { a = 1 }\n"),
     "the generic type `Pair`", "type Pair", "Pair"},
    {"type Speed = f32\n" FRAME("  s: Speed = 1.0\n"), "the type alias `Speed`", "type Speed",
     "Speed"},
    {"fn twice(n: i32) -> i32\n  n * 2\nend\ntype Door = struct\n  opens: fn(i32) -> "
     "i32\nend\n" FRAME("  d: Door = { opens = twice }\n  _ = d.opens(1)\n"),
     "a call of the function in the field `opens`", "d.opens(1)", "frame"},
    {FRAME("  now := $.time.now()\n"), "`$.time.now`", "$.time.now", "frame"},
    {FRAME("  b := $.graphics.no_such_value\n"), "`$.graphics.no_such_value`",
     "$.graphics.no_such_value", "frame"},
    {FRAME("  t: $.graphics.Texture = {}\n"), "`$.graphics.Texture`", "$.graphics.Texture",
     "frame"},
    {"type Bad = enum\n  worse\nend\nfn risky(n: i32) -> i32 rescue Bad\n"
     "  return Bad.worse if n > 1\n  n\nend\n" FRAME(
         "  match risky(1) do\n    success(n) then end\n    _ then end\n  end\n"),
     "a `match` on a value of type `i32 rescue Bad`", "match risky", "frame"},
    {FRAME("  n: i32 = 1\n  match n do\n    1 then end\n    _ then end\n  end\n"),
     "a `match` on a value of type `i32`", "match n", "frame"},
    {"fn add(a: i32, b: i32 = 1) -> i32\n  a + b\nend\n" FRAME("  _ = add(1)\n"),
     "a call that leaves out a parameter with a default", "add(1)", "frame"},
    {"extern \"C\" fn sound(n: i32) -> i32\n" FRAME("  _ = sound(1)\n"), "an `extern fn`",
     "extern \"C\"", "sound"},
    {FRAME("  a: $.ivec2 = $.ivec2(1, 2)\n  b := a + a\n"), "arithmetic on `$.ivec2`", "a + a",
     "frame"},
    {"type Rock = struct\n  r: f32\nend\n" FRAME(
         "  a: Rock = { r = 1.0 }\n  b := a\n  same := a == b\n"),
     "a comparison of two values of type `Rock`", "a == b", "frame"},
    {FRAME("  unsafe do\n    $.print(\"no\")\n  end\n"), "an `unsafe` block", "unsafe", "frame"},
    {"fn read(p: ^i32) -> i32\n  1\nend\nfn run() -> i32\n  f := read\n  1\nend\n" FRAME(
         "  _ = run()\n"),
     "a raw pointer", "^i32", "read"},
    {"fn first[T](x: T) -> T\n  x\nend\n" FRAME("  _ = first[i32](1)\n"),
     "a call with its types written out", "first[i32]", "frame"},
    {FRAME("  fs: [1]fn(i32) -> i32 = { [_] = twice }\n  _ = fs[0](1)\n") "fn twice(n: i32) -> "
                                                                          "i32\n  n\nend\n",
     "a call of a function that an expression gives", "fs[0](1)", "frame"},
    {FRAME("  xs: [2]i32 = { 1, 2 }\n  ps := xs.pairs()\n"),
     "`pairs()` anywhere but straight after a loop's `in`", "xs.pairs", "frame"},
    {FRAME("  xs: [2]i32 = { 1, 2 }\n  xs.sort()\n"), "the method `sort`", "xs.sort", "frame"},
    {FRAME("  v: $.audio.VoiceDesc = { waveform = $.audio.Waveform.sine, frequency = 1.0, "
           "amplitude = 1.0, pan = 0.0, seed = 1.0 }\n"),
     "the field `seed`", "seed", "frame"},
    {FRAME("  n: i32 = 1\n  p := &n\n"), "an address taken with `&`", "&n", "frame"},
    {FRAME("  n: i32 = 1\n  m := n^\n"), "a dereference with `^`", "n^", "frame"},
    {"type Rock = struct\n  r: f32\nend\n" FRAME("  r := Rock.make()\n"),
     "the associated function `Rock.make`", "Rock.make", "frame"},
    {"type Rock = struct\n  r: f32\nend\nfn grow(r: Rock) -> f32\n  r.r\nend\n" FRAME(
         "  r: ?Rock = none\n  g := r?.grow()\n"),
     "a call after `?.`", "r?.grow()", "frame"},
    {"fn two() -> i32, i32\n  return 1, 2\nend\n" FRAME("  n := (two)()\n"),
     "a call of a function that an expression gives", "(two)()", "frame"},
    {"type Hue = enum\n  red\n  tint(i32)\nend\ntype Shape = enum\n  dot\n  ring(Hue)\nend\n" FRAME(
         "  s := Shape.dot\n  match s do\n    ring(Hue.red) then end\n    ring(tint(n)) then end\n"
         "    dot then end\n  end\n"),
     "two arms for one variant", "ring(tint", "frame"},
    {"type Shape = enum\n  dot\n  ring(?i32)\nend\n" FRAME(
         "  s := Shape.dot\n  match s do\n    ring(some(n)) then end\n    dot then end\n  end\n"),
     "a `match` without `_` after patterns inside patterns", "match s", "frame"},
    {"type Shape = enum\n  dot\n  ring(i32)\nend\n" FRAME(
         "  s := Shape.dot\n  match s do\n    ring(1) then end\n    _ then end\n  end\n"),
     "a literal in a pattern", "1)", "frame"},
    {"type Rock = struct\n  r: i32\nend\ntype Shape = enum\n  dot\n  ring(Rock)\nend\n" FRAME(
         "  s := Shape.dot\n  match s do\n    ring({ r = n }) then end\n    _ then end\n  end\n"),
     "a pattern in braces", "{ r = n }", "frame"},
    {FRAME("  v: $.vec2 = { x = 1.0, y = 2.0 }\n"), "a literal of the type `$.vec2`", "{ x = 1.0",
     "frame"},
    {FRAME("  p: $.graphics.Paint = { image = $.graphics.debug_image }\n"),
     "a literal of a `Texture`", "{ image", "frame"},
    {FRAME("  xs: ?List[i32] = none\n  ys := List.from(scratch!, { 1 }) rescue return\n"),
     "`List.from` where no `List` type is written", "List.from", "frame"},
    {"fn put(xs: !List[i32])\n  xs!.insert(0, 1)\nend\npersist xs: !List[i32] = List.from(heap, "
     "{})\n" FRAME("  put(xs!)\n"),
     "the method `insert`", "xs!.insert", "put"},
    {"persist xs: List[List[i32]] = List.from(heap, {})\n" FRAME("  for x in xs do\n  end\n"),
     "a `for` over values that cannot be copied", "for x", "frame"},
    {"persist xs: List[i32] = List.from(heap, {})\npersist m: Map[i32, i32] = {}\n" FRAME(""),
     "`Map`", "Map[", "m"},
    {FRAME("  n := Range\n"), "`Range`", "Range", "frame"},
    {FRAME("  $.no_such_call(1)\n"), "`$.no_such_call`", "$.no_such_call", "frame"},
    {FRAME("  p := $.graphics.debug_image\n  w := p.width\n"), "the member `width`", "p.width",
     "frame"},
    {"type Cell = struct\n  p: $.audio.Voice\nend\n" FRAME("  xs: [2]i32 = { 1, 2 }\n"
                                                           "  n: i32 = 1.abs()\n"),
     "a method of a number literal", "1.abs()", "frame"},
    {"const SPEEDS: Map[i32, i32] = {}\nconst COUNT: usize = SPEEDS.len\n" FRAME(
         "  xs: [COUNT]i32 = { [_] = 0 }\n"),
     "`Map`", "Map[", "SPEEDS"},
    {"extern \"C\" fn sound(n: i32) -> i32\nfn use_it() -> i32\n  sound(1)\nend\n"
     "fn again() -> i32\n  use_it()\nend\n" FRAME("  _ = again()\n"),
     "an `extern fn`", "extern \"C\"", "sound"},
    /* What waits for another declaration is told where that one waits. */
    {"const SPEEDS: Map[i32, i32] = {}\nfn fast() -> i32\n  SPEEDS.len\nend\n" FRAME(
         "  _ = fast()\n"),
     "`Map`", "Map[", "SPEEDS"},
    {"type Held = struct\n  m: Map[i32, i32]\nend\nfn keep(h: Held) -> i32\n  1\nend\n"
     "fn run()\n  f := keep\nend\n" FRAME("  run()\n"),
     "`Map`", "Map[", "Held"},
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
        (void)snprintf(expected, sizeof expected, "compiled code cannot do this yet: %s; ",
                       it->message);
        if (told) {
            const char *place = it->source + found.primary.offset;
            const bool right = strncmp(found.message, expected, strlen(expected)) == 0 &&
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

/* What the author can do about it (#255): the interpreter stops only at what a run comes to, but
   not even starts when that is in the frame itself. */
static void check_a_refusal_names_the_other_engine(void) {
    static const struct {
        const char *source;
        const char *message;
    } cases[] = {{"fn tidy()\n  defer $.print(\"bye\")\nend\n" FRAME("  tidy()\n"),
                  "compiled code cannot do this yet: `defer`; `--interpreted` may run it"},
                 {FRAME("  defer $.print(\"bye\")\n"),
                  "compiled code cannot do this yet: `defer`; nor can `--interpreted`"},
                 {"extern font title = \"title.ttf\"\n" FRAME(""),
                  "compiled code cannot do this yet: a declared font; nor can `--interpreted`"}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        subject program;
        void *run = NULL;
        ludo_diagnostic found = {0};
        LUDO_CHECK(subject_from_source(&program, "refused.ludo", cases[i].source));
        LUDO_CHECK(program.checked != NULL &&
                   compiled.open(program.checked, &run) == LUDO_INTERP_UNCHECKED);
        LUDO_CHECK(compiled.report(run, &found) && strcmp(found.message, cases[i].message) == 0);
        compiled.stop(run);
        subject_close(&program);
    }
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
        "fn round() -> Shape\n  Shape.circle(1.0)\nend\n"
        "fn tiled() -> Shape\n  Shape.tile(21, 22, true)\nend\n"
        "fn one() -> Small\n  Small.one(5)\nend\n"
        "mixed := mix()\nnested: Nested = { on = true, inner = { [_] = mix() }, tail = { 1, 2, 3 } "
        "}\n"
        "kind := Kind.b\nshape := Shape.tile(21, 22, true)\nsmall := Small.two(true, 5)\n"
        "_ = round()\n_ = tiled()\n_ = one()\n"
        "wide: [3]Wide = { [_] = Wide.a }\n"
        "aligned: Aligned = { x = 1.0 }\nholder: Holder = { n = 1, it = aligned }\n"
        "small_one: ?bool = true\nabsent: ?Mixed = none\nfunction := mix\n"
        "fn may_fail() -> u16 rescue Shape\n  5\nend\nfn hold[T](x: T) -> ??T\n  some(x)\nend\n"
        "tried := may_fail()\nheld := hold(kind)\n"
        "text := \"text\"\ncell := $.ivec2(1, 2)\nshapes: [5]Shape = { [_] = Shape.point }\n"
        "persist numbers: !List[u8] = List.from(heap, {})\npersist name: !TextBuf[5] = {}\n"
        "name!.append(\"ab\")\n"
        "zero := $.vec2(0.0, 0.0)\n"
        "rect: $.graphics.RectDesc = { position = zero, size = zero, paint = $.rgb8(0, 0, 0) }\n"
        "stroke: $.graphics.RectStrokeDesc = { position = zero, size = zero, thickness = 1.0,\n"
        "  paint = $.rgb8(0, 0, 0) }\n"
        "line: $.graphics.LineDesc = { point_a = zero, point_b = zero, thickness = 1.0,\n"
        "  paint = $.rgb8(0, 0, 0) }\n"
        "sprite: $.graphics.SpriteDesc = { position = zero, size = zero,\n"
        "  image = $.graphics.debug_image }\n"
        "ring: $.graphics.EllipseStrokeDesc = { position = zero, size = zero, thickness = 1.0,\n"
        "  paint = $.rgb8(0, 0, 0) }\n"
        "corners: $.graphics.TriangleDesc = { point_a = zero, point_b = zero, point_c = zero,\n"
        "  paint = $.rgb8(0, 0, 0) }\n"
        "sides: $.graphics.TriangleStrokeDesc = { point_a = zero, point_b = zero,\n"
        "  point_c = zero, thickness = 1.0, paint = $.rgb8(0, 0, 0) }\n"
        "edge: $.graphics.SpriteStrokeDesc = { position = zero, size = zero, thickness = 1.0,\n"
        "  image = $.graphics.debug_image }\n"
        "words: $.graphics.TextDesc = { text = \"\", font = $.graphics.default_font,\n"
        "  font_size = 1.0, position = zero, anchor = zero, paint = $.rgb8(0, 0, 0) }\n"
        "metrics := $.graphics.measure_text(words)\n"
        "camera: $.graphics.CameraDesc = {}\n"
        "voice: $.audio.VoiceDesc = { waveform = $.audio.Waveform.sine, frequency = 1.0,\n"
        "  amplitude = 1.0, pan = 0.0 }\n"
        "patch: $.audio.VoicePatch = {}\n";
    const laid_out expected[] = {
        {"mixed: Mixed", sizeof(mixed), _Alignof(mixed)},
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
        {"name: TextBuf[5]", sizeof(buffer), _Alignof(buffer)},
        /* What the support code reads (support.h). */
        {"rect: $.graphics.RectDesc", sizeof(support_rect_desc), _Alignof(support_rect_desc)},
        {"stroke: $.graphics.RectStrokeDesc", sizeof(support_rect_stroke_desc),
         _Alignof(support_rect_stroke_desc)},
        {"line: $.graphics.LineDesc", sizeof(support_line_desc), _Alignof(support_line_desc)},
        {"sprite: $.graphics.SpriteDesc", sizeof(support_sprite_desc),
         _Alignof(support_sprite_desc)},
        {"ring: $.graphics.EllipseStrokeDesc", sizeof(support_rect_stroke_desc),
         _Alignof(support_rect_stroke_desc)},
        {"corners: $.graphics.TriangleDesc", sizeof(support_triangle_desc),
         _Alignof(support_triangle_desc)},
        {"sides: $.graphics.TriangleStrokeDesc", sizeof(support_triangle_stroke_desc),
         _Alignof(support_triangle_stroke_desc)},
        {"edge: $.graphics.SpriteStrokeDesc", sizeof(support_sprite_stroke_desc),
         _Alignof(support_sprite_stroke_desc)},
        {"words: $.graphics.TextDesc", sizeof(support_text_desc), _Alignof(support_text_desc)},
        {"metrics: $.graphics.TextMetrics", sizeof(support_text_metrics),
         _Alignof(support_text_metrics)},
        {"camera: $.graphics.CameraDesc", sizeof(ludo_camera), _Alignof(ludo_camera)},
        {"voice: $.audio.VoiceDesc", sizeof(support_voice_desc), _Alignof(support_voice_desc)},
        {"patch: $.audio.VoicePatch", sizeof(support_voice_patch), _Alignof(support_voice_patch)}};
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
        /* ch3 8.5.3: where the payloads of an enum begin is one place, whatever a payload needs. */
        static const char *const begins[][2] = {{"\nfn round\n", "store f32 [%1 + 8] ="},
                                                {"\nfn tiled\n", "store u8 [%1 + 8] ="},
                                                {"\nfn one\n", "store u8 [%1 + 1] ="}};
        for (size_t i = 0; i < sizeof begins / sizeof begins[0]; i++) {
            const char *body = strstr(text, begins[i][0]);
            const char *write = body != NULL ? strstr(body, begins[i][1]) : NULL;
            const char *after = body != NULL ? strstr(body + 1, "\nfn ") : NULL;
            LUDO_CHECK(write != NULL && (after == NULL || write < after));
        }
    }
    ludo_arena_destroy(&arena);
    subject_close(&program);
}

/* ---- The memory it runs in -------------------------------------------------------------- */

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
#ifndef LUDO_UNDER_VALGRIND /* which keeps its own translated code in such memory */
        LUDO_CHECK(strstr(line, " rwx") == NULL);
#endif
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

static ludo_fault_report turn_that_faults(const engine *with, void *run, const made_up *on) {
    ludo_diagnostic found = {0};
    LUDO_CHECK(with->frame(run, ludo_stub_frame(&on->state)) == LUDO_INTERP_FAULT);
    const bool told = with->report(run, &found) && found.fault != NULL;
    LUDO_CHECK(told);
    return told ? *found.fault : (ludo_fault_report){.kind = ""};
}

/* ch5 6.1.9, on one engine: programs_faults.c compares the two. Nothing is written over, and the
   second turn finds the memory of the first given back. */
static void check_endless_recursion(const engine *with, const char *source) {
    subject program;
    void *run = NULL;
    made_up on;
    make_up(&on);
    LUDO_CHECK(subject_from_source(&program, "endless.ludo", source));
    LUDO_CHECK(with->open(program.checked, &run) == LUDO_INTERP_OK);
    LUDO_CHECK(with->start(run, &on.host, &on.constants) == LUDO_INTERP_OK);
    for (int i = 0; i < 2; i++) {
        const ludo_fault_report found = turn_that_faults(with, run, &on);
        LUDO_CHECK(strcmp(found.kind, "call-depth") == 0 && strcmp(found.callee, "on") == 0);
        LUDO_CHECK(found.call_count > 1 && found.call_count <= 16);
    }
    with->stop(run);
    subject_close(&program);
}

#define ON_AND_ON "fn on(n: u64) -> u64\n  on(n) + 1\nend\n" FRAME("  _ = on(0)\n")

/* However little stack the system gives. What the stack once grew to stays, so this comes before
   anything that goes deeper. */
static void check_endless_recursion_on_a_small_stack(void) {
#ifdef __linux__ /* where compiled code runs */
    struct rlimit whole;
    LUDO_CHECK(getrlimit(RLIMIT_STACK, &whole) == 0);
    static const rlim_t sizes[] = {512 * 1024, 4 * 1024 * 1024};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        struct rlimit small = whole;
        small.rlim_cur = sizes[i] < whole.rlim_max ? sizes[i] : whole.rlim_max;
        LUDO_CHECK(setrlimit(RLIMIT_STACK, &small) == 0);
        check_endless_recursion(&compiled, ON_AND_ON);
        check_endless_recursion(&interpreter, ON_AND_ON);
        LUDO_CHECK(setrlimit(RLIMIT_STACK, &whole) == 0);
    }
#endif
}

/* As deep a tree as the parser gives: whatever walks it has the stack for it. */
static void check_a_long_chain(const engine *with) {
    static char source[8192];
    size_t length = strlen(strcpy(source, "persist n: !i64 = 1\n" FRAME("  n! = n")));
    length -= strlen("end\n");
    for (int i = 1; i < 950; i++) {
        memcpy(source + length, " + n", 4);
        length += 4;
    }
    (void)strcpy(source + length, "\n  $.assert(n == 950, \"wrong\")\nend\n");
    subject program;
    void *run = NULL;
    made_up on;
    make_up(&on);
    LUDO_CHECK(subject_from_source(&program, "chain.ludo", source));
    LUDO_CHECK(with->open(program.checked, &run) == LUDO_INTERP_OK);
    LUDO_CHECK(with->start(run, &on.host, &on.constants) == LUDO_INTERP_OK);
    LUDO_CHECK(with->frame(run, ludo_stub_frame(&on.state)) == LUDO_INTERP_OK);
    with->stop(run);
    subject_close(&program);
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

static void check_what_plays(const char *folder) {
    if (!ludo_compiler_runs_here()) {
        (void)puts("skipped: compiled code runs on Linux on x86-64 only");
        return;
    }
    check_programs(&programs_numbers);
    check_programs(&programs_integers);
    check_programs(&programs_casts);
    check_programs(&programs_quantities);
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
    check_programs(&programs_host);
    check_under_every_host(&programs_host);
    check_saves_cross();
    check_a_tools_folder();
    check_a_tool_writes();
    check_input();
    check_the_pointer();
    check_typed_text();
    check_the_rectangle();
    check_the_keyboards_player();
    check_the_lock();
    check_the_pointer_example();
    check_the_lock_example();
    check_the_reference_program();
    check_every_function_of_the_reference_program(folder);
    check_the_canvas_size_in_constants(folder);
    check_the_invaders();
    check_the_best_score_of_the_invaders();
    check_the_keys_of_mypong();
    check_the_title_and_a_lone_player();
    check_the_title_with_a_gamepad();
    check_the_help_of_mypong();
    check_the_help_with_a_gamepad();
    check_the_playground_of_mypong();
    check_anyone_there_in_mypong();
    check_the_attract_mode_of_mypong();
    check_the_pause_of_mypong();
    check_the_pause_with_a_gamepad();
    check_the_visits_of_mypong();
    check_the_soundboard_of_mypong();
    check_the_jukebox_of_mypong();
    check_two_gamepads_in_mypong();
    check_a_gamepad_and_the_keyboard_in_mypong();
    check_who_plays_mypong();
    check_a_still_gamepad_in_mypong();
    check_a_press_as_the_mouse_moves_in_mypong();
    check_the_mouse_of_mypong();
    check_mypong_from_start_to_end();
    check_the_looks_of_mypong();
    check_the_rules_of_rooftops();
    check_the_prompts_of_rooftops();
    check_a_play_of_rooftops();
    check_the_pause_of_rooftops();
    check_the_project_libraries(folder);
    check_a_full_save_names_the_entry(folder);
    check_a_save_from_before_nekomata();
    check_a_missing_image();
    check_no_memory_is_open_to_both();
    check_endless_recursion(&compiled, "fn on(xs: [10000000]u64) -> u64\n  on(xs) + 1\nend\n" FRAME(
                                           "  _ = on({ [_] = 0 })\n"));
    check_persist_after_a_fault(&interpreter);
    check_a_long_chain(&compiled);
    check_a_long_chain(&interpreter);
    check_persist_after_a_fault(&compiled);
    check_a_long_run_does_not_grow();
}

int main(int argc, char **argv) {
    check_endless_recursion_on_a_small_stack();
    for (size_t i = 0; i < sizeof refusals / sizeof refusals[0]; i++) {
        check_refusal(&refusals[i]);
    }
    check_a_refusal_names_the_other_engine();
    check_the_list();
    check_the_instances();
    check_layouts();
    char folder[256];
    (void)snprintf(folder, sizeof folder, "%s.files", argc > 0 ? argv[0] : "test_compiled");
    check_what_plays(folder);
    if (ludo_test_failures != 0) {
        (void)fprintf(stderr, "%d check(s) failed\n", ludo_test_failures);
        return 1;
    }
    (void)puts("ok");
    return 0;
}
