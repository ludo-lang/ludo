/* Functions, their parameters and results, and the statements that choose. */
#include "compiled.h"

static const compiled_program items[] = {
    {.name = "each kind of parameter",
     .source =
         "fn mix(a: i8, b: u64, c: f32, d: f64, e: bool, f: $.vec2, g: i32, h: f32) -> f32\n"
         "  return -1.0 if a != -7 or b != 18446744073709551615 or d != 0.1\n"
         "  return -2.0 if not e or g != -1\n"
         "  c * 100.0 + f.x * 10.0 + f.y + h\nend\n" FRAME(SHOW(
             "mix(-7, 18446744073709551615, 3.0, 0.1, true, $.vec2(4.0, 5.0), -1, 0.25)", "0.0")),
     .frames = 1},
    {.name = "calls in arguments",
     .source = "fn add(a: f32, b: f32) -> f32\n  a + b\nend\n" FRAME(
         SHOW("add(add(1.0, 2.0), add(add(3.0, 4.0), 5.0))", "add(-1.0, 2.0)")),
     .frames = 1},
    {.name = "a vec2 parameter is a copy, and a ! one the caller's",
     .source =
         "fn copied(v: $.vec2) -> $.vec2\n  w: !$.vec2 = v\n  w!.x = 9.0\n  w\nend\n"
         "fn moved(v: !$.vec2, by: f32)\n  v!.x += by\n  v! *= 2.0\nend\n"
         "fn bump(n: !f32)\n  n! += 1.0\nend\n"
         "persist kept: !$.vec2 = $.vec2(0.0, 1.0)\n" FRAME(
             "  v: !$.vec2 = $.vec2(1.0, 2.0)\n  w := copied(v)\n  moved(v!, 3.0)\n"
             "  moved(kept!, 1.0)\n  bump(kept!.y)\n  n: !f32 = 0.5\n  bump(n!)\n  bump(n!)\n" SHOW(
                 "v.x", "v.y") SHOW("w.x", "w.y") SHOW("kept.x", "kept.y") SHOW("n", "0.0")),
     .frames = 3},
    {.name = "text as a parameter and a result",
     .source = "fn word(big: bool) -> string\n  return \"big\" if big\n  \"small\"\nend\n"
               "fn say(line: string)\n  $.print(line)\nend\n" FRAME(
                   "  say(word(true))\n  say(word(false))\n  $.print(word(true))\n"),
     .frames = 1},
    {.name = "if, elseif, else, and the modifiers",
     .source =
         "persist n: !i32 = -2\n"
         "fn sign(n: i32) -> f32\n"
         "  if n < 0 then\n    return -1.0\n  elseif n == 0 then\n    return 0.0\n"
         "  else\n    return 1.0\n  end\nend\n" FRAME("  n! += 1\n" SHOW("sign(n)", "0.0") SAY(
             "n == 0",
             "zero") "  $.print(\"not one\") unless n == 1\n"
                     "  if n == 1 then\n    if n > 5 then\n      $.print(\"never\")\n    end\n"
                     "    $.print(\"one\")\n    return\n  end\n  $.print(\"end\")\n"),
     .frames = 5},
    {.name = "recursion",
     .source = "fn sum(n: u32) -> u32\n  return 0 if n == 0\n  n + sum(n - 1)\nend\n" FRAME(
         SAY("sum(1000) == 500500", "right")),
     .frames = 1},
    {.name = "an assignment evaluates the right side first",
     .source = "persist n: !f32 = 1.0\n"
               "fn grow(n: !f32) -> f32\n  n! *= 3.0\n  n\nend\n" FRAME(
                   "  n! += grow(n!)\n" SHOW("n", "n + grow(n!)") SHOW("grow(n!)", "n")),
     .frames = 3},
    {.name = "a generic function for two types",
     .source = "fn pick[T](first: bool, a: T, b: T) -> T\n  return a if first\n  b\nend\n"
               "fn other[T](first: bool, a: T, b: T) -> T\n  pick(not first, a, b)\nend\n" FRAME(
                   "  v := other(true, $.vec2(1.0, 2.0), $.vec2(3.0, 4.0))\n"
                   "  x: f32 = 5.0\n  y: f32 = 6.0\n  n: i64 = 7\n" SHOW("v.x", "v.y")
                       SHOW("pick(true, x, y)", "other(true, x, y)")
                           SAY("pick(false, 8, n) == n", "seven")),
     .frames = 1},
    {.name = "a fault a few calls deep",
     .source = "persist n: !u32 = 2\n"
               "fn inner(n: u32) -> u32\n  n - 1\nend\n"
               "fn middle(n: u32) -> u32\n  inner(n) + inner(n)\nend\n"
               "fn outer(n: u32)\n  _ = middle(n)\nend\n" FRAME(
                   SHOW("1.0", "2.0") "  outer(n)\n  n! -= 1\n"),
     .frames = 9,
     .fault = "overflow"},
    {.name = "a fault at top level",
     .source = "persist n: !u8 = 255\nfn more(n: u8) -> u8\n  n + 1\nend\n"
               "$.print(\"up\")\nx := more(n)\n" FRAME(SAY("x == 0", "never")),
     .frames = 1,
     .fault = "overflow"},
};

const compiled_programs programs_functions = {items, sizeof items / sizeof items[0]};
