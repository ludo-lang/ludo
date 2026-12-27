/* Several return values, `ivec2`, and the types that rename another (ch2 3, ch3 14, ch6 3.7,
   12.3). */
#include "compiled.h"

#define ENDS_IN(what, kind, text) {.name = what, .source = text, .frames = 9, .fault = kind}

static const compiled_program items[] = {
    {.name = "two values from one call, as the reference program takes them",
     .source =
         "#align(16)\ntype Bounds = struct\n  lo: $.vec2\n  hi: $.vec2\nend\n"
         "type Field = struct\n  pos: [4]$.vec2 = { [_] = $.vec2(0.0, 0.0) }\n  live: usize = "
         "0\nend\n"
         "persist field: !Field = {}\n"
         "fn unit_bounds() -> Bounds\n  { lo = $.vec2(0.0, 0.0), hi = $.vec2(1.0, 1.0) }\nend\n"
         "fn extremes(f: Field) -> $.vec2, $.vec2\n  b := unit_bounds()\n"
         "  return b.lo, b.hi if f.live == 0\n  return b.hi, f.pos[0]\nend\n" FRAME(
             "  lo, hi := extremes(field)\n" SHOW("lo.x", "lo.y")
                 SHOW("hi.x", "hi.y") "  field!.live += 1\n  field!.pos[0] = hi + lo + hi\n"),
     .frames = 3},
    {.name = "values of different kinds, one left out, and a group handed on",
     .source = "fn split(n: i32, by: i32) -> i32, bool, [2]u8, f64\n  whole := n / by\n"
               "  return whole, n % by == 0, { 7, 8 }, n as f64 / by as f64\nend\n"
               "fn half(n: i32) -> i32, bool, [2]u8, f64\n  return split(n, 2)\nend\n" FRAME(
                   "  whole, even, bytes, exact := half(9)\n" IS("whole", "4")
                       SAY("not even", "odd") SAY("bytes[0] == 7 and bytes[1] == 8", "bytes")
                           SAY("exact == 4.5", "exact") "  _, also, _, _ := half(8)\n" SAY(
                               "also", "even") SHOW("exact as f32", "0.0")),
     .frames = 1},
    {.name = "a group with a view in it lends its first argument",
     .source = "fn cut(xs: [4]i32, at: usize) -> []i32, []i32\n"
               "  return xs[0..<at], xs[at..<xs.len]\nend\n" FRAME(
                   "  xs: ![4]i32 = { 1, 2, 3, 4 }\n  a, b := cut(xs, 1)\n" IS("a.len", "1")
                       IS("b.len", "3") IS("b[2]", "4") SHOW("a[0] as f32", "b[0] as f32")),
     .frames = 1},
    ENDS_IN("a fault in the second of several values", "divide-by-zero",
            "persist n: !i32 = 1\nfn two(n: i32) -> i32, i32\n  return n, 4 / n\nend\n" FRAME(
                "  a, b := two(n)\n" SHOW("a as f32", "b as f32") "  n! -= 1\n")),
    {.name = "an ivec2",
     .source = "fn cell_of(p: $.vec2, cell: f32) -> $.ivec2\n"
               "  $.ivec2((p.x / cell) as i32, (p.y / cell) as i32)\nend\n"
               "persist at: !$.ivec2 = $.ivec2(-1, 2147483647)\n" FRAME(
                   "  c := cell_of($.vec2(100.0, -50.0), 16.0)\n" IS("c.x", "6")
                       IS("c.y", "-3") "  at!.x += c.y\n  at!.y = at.x\n  cells: [2]$.ivec2 = { "
                                       "at, c }\n" SHOW("cells[0].x as f32", "cells[0].y as f32")
                                           IS("cells[1].x", "6")),
     .frames = 2},
    {.name = "distinct types, bare and of the root",
     .source = "type RockId = distinct u32\ntype Place = distinct $.vec2\n"
               "type Rock = struct\n  id: RockId\n  turned: $.Radians\n  at: Place\nend\n"
               "fn next(id: RockId) -> RockId\n  (id as u32 + 1) as RockId\nend\n"
               "fn turn(r: !Rock, by: $.Radians)\n  r!.turned = (r.turned as f32 + by as f32) as "
               "$.Radians\n"
               "  r!.id = next(r.id)\nend\n"
               "persist rock: !Rock = { id = 4294967290 as RockId, turned = 0.5 as $.Radians, "
               "at = $.vec2(1.0, 2.0) as Place }\n" FRAME(
                   "  turn(rock!, 0.25 as $.Radians)\n  at := rock.at as $.vec2\n" SHOW(
                       "rock.turned as f32", "at.y") SHOW("(rock.id as u32 % 100) as f32", "0.0")
                       SAY("rock.id == next(4294967290 as RockId)", "one on")),
     .frames = 9,
     .fault = "overflow"},
    {.name = "colours and pictures as parameters, fields and results",
     .source =
         "type Burst = struct\n  paint: $.Color\n  at: $.vec2 = $.vec2(1.0, 2.0)\n  style: "
         "$.graphics.Blend = $.graphics.Blend.additive\nend\n"
         "fn tint(n: u8) -> $.Color\n  return $.rgb8(n, 0, 0) if n > 1\n  $.rgb8(9, 9, 9)\nend\n"
         "persist last: !Burst = { paint = tint(1) }\n" FRAME(
             "  bs: ![2]Burst = { { paint = tint(200) }, last }\n"
             "  for b in bs do\n    screen!.fill_rect({ position = b.at, size = b.at, paint = "
             "b.paint, "
             "blend = b.style })\n  end\n  bs![0].paint = tint(3)\n  last! = bs[0]\n"),
     .frames = 3},
};

const compiled_programs programs_values = {items, sizeof items / sizeof items[0]};
