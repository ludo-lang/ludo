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
