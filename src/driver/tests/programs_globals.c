/* What outlives a call: constants, top-level bindings and `persist`. */
#include "compiled.h"

static const compiled_program items[] = {
    {.name = "a persist of each kind",
     .source = "persist x: !f32 = 1.5\n"
               "persist at: !$.vec2 = $.vec2(x, -x)\n"
               "persist count: !u64 = 0\n"
               "persist small: !i8 = -100\n"
               "persist on: !bool = false\n"
               "persist tint: !$.Color = $.rgb8(9, 8, 7)\n" FRAME(
                   "  x! += 0.1\n  at! += $.vec2(x, 0.25)\n  at!.y = at.y * 0.5\n"
                   "  count! += 1\n  small! += 1\n  on! = not on\n" SHOW("x", "0.0")
                       SHOW("at.x", "at.y") SAY("count == 50", "fifty") SAY("small == -3", "small")
                           SAY("on", "on") "  tint! = $.rgb8(1, 2, 3) if count == 3\n"
                                           "  screen!.fill_rect({ position = at, size = at,\n"
                                           "                      paint = tint })\n"),
     .frames = 100},
    {.name = "constants that name others",
     .source = "const A: f32 = B * 2.0 + C\nconst B: f32 = 3.0\nconst C: f32 = -B\n"
               "const LIMIT: usize = 4\nconst OFF: bool = false\nconst WIDE: f64 = 0.1\n"
               "fn scaled(x: f32) -> f32\n  x * A\nend\n" FRAME(SHOW("scaled(2.0)", "C") SAY(
                   "LIMIT == 4 and not OFF", "limit") SAY("WIDE * 3.0 != 0.3", "inexact")),
     .frames = 2},
    {.name = "constants of variants, none and rounded casts",
     .source =
         "type Shot = enum\n  smash\n  place\n  plain(f32)\nend\n"
         "type Input = struct\n  dir: f64\n  aim: ?f64 = none\n  shot: Shot = Shot.place\nend\n"
         "const PICKED: [2]Shot = { Shot.smash, Shot.place }\nconst DOWN: Input = { dir = 1.0 }\n"
         "const AIMS: [2]?Input = { none, { dir = 2.0, aim = 3.0, shot = Shot.smash } }\n"
         "const KEYS: [2]$.input.Source = { $.input.Source.mouse, $.input.Source.gamepad }\n"
         "fn number(s: Shot) -> f32\n  match s do\n    smash then return 1.0 end\n"
         "    place then return 2.0 end\n    plain(x) then return x end\n  end\nend\n"
         "fn aimed(it: ?Input) -> f64\n  return -1.0 unless input := it\n"
         "  input.dir + (input.aim or 0.5)\nend\n" FRAME(
             "  for s in PICKED do\n" SHOW(
                 "number(s)",
                 "number(DOWN.shot)") "  end\n"
                                      "  for it in AIMS do\n" SHOW(
                                          "aimed(it) as f32",
                                          "aimed(DOWN) as f32") "  end\n" SAY("KEYS[1] == "
                                                                              "$.input.Source."
                                                                              "gamepad",
                                                                              "gamepad")
                                          SAY("KEYS[0] == $.input.Source.gamepad", "mouse")),
     .frames = 1},
    /* ch4 12.10. The other side of each is cast while the program runs. */
    {.name = "a constant cast rounds as the same cast does",
     .source = "const TENTH: f64 = 0.1\nconst HUGE: f64 = 1.0e300\nconst TINY: f64 = 1.0e-300\n"
               "const HALFWAY: f64 = 16777217.0\nconst R: [5]f32 = { TENTH as f32, HUGE as f32,\n"
               "  -HUGE as f32, TINY as f32, HALFWAY as f32 }\n"
               "persist from: ![5]f64 = { 0.1, 1.0e300, -1.0e300, 1.0e-300, 16777217.0 }\n" FRAME(
                   "  for i in 0..<R.len do\n" SHOW("R[i]", "from[i] as f32")
                       SAY("R[i] == from[i] as f32", "the same") "  end\n" SAY("R[1] == 1.0 / 0.0",
                                                                               "an infinity")),
     .frames = 1},
    /* The bool decides whether the constant is read, and not whether it has a value. */
    {.name = "a constant first named where it may not be read",
     .source = "const LATER: f32 = 7.0\npersist n: !u32 = 0\n" FRAME(
         "  if n > 0 and LATER > 1.0 then\n" SHOW("LATER", "1.0") "  end\n  n! += 1\n"),
     .frames = 3},
    {.name = "top level runs once, in order",
     .source = "$.print(\"first\")\n"
               "persist n: !i32 = 5\n"
               "doubled := n * 2\n"
               "corner := $.vec2(1.0, 2.0)\n"
               "$.print(\"ten\") if doubled == 10\n"
               "greeting := \"hello\"\n"
               "if doubled > 3 then\n  inner := greeting\n  $.print(inner)\nend\n" FRAME(
                   "  n! += 1\n  $.print(greeting) if doubled == 10\n" SHOW("corner.x", "corner.y")
                       SAY("n == 7", "seven")),
     .frames = 3},
    {.name = "only top level", .source = "$.print(\"\")\n$.print(\"caf\\u{e9}\\n\\\"\")\n"},
    {.name = "a canvas style",
     .source = "$.graphics.set_canvas($.graphics.Style.smooth)\n" FRAME(
         SHOW("$.graphics.canvas_size.x", "$.graphics.canvas_size.y")),
     .frames = 1},
};

const compiled_programs programs_globals = {items, sizeof items / sizeof items[0]};
