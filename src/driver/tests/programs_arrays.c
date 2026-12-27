/* Fixed arrays (ch3 4, 5.10), and an index out of their bounds (ch3 6.11). */
#include "compiled.h"

#define FIELD                                                                                      \
    "const MAX: usize = 6\n"                                                                       \
    "type Field = struct\n  pos: [MAX]$.vec2 = { [_] = $.vec2(0.5, 0.25) }\n"                      \
    "  vel: [MAX]$.vec2 = { $.vec2(1.0, 2.0), [_] = $.vec2(0.0, 0.0) }\n  live: usize = 0\nend\n"  \
    "fn spawn(f: !Field, at: $.vec2) -> usize\n"                                                   \
    "  $.panic(\"spawn into a full field\") if f.live >= MAX\n  f!.pos[f.live] = at\n"             \
    "  f!.vel[f.live] = $.vec2(0.0, 0.0)\n  f!.live += 1\n  f.live\nend\n"                         \
    "fn despawn(f: !Field, i: usize)\n  $.assert(i < f.live, \"despawn index is not live\")\n"     \
    "  last := f.live - 1\n  f!.pos[i] = f.pos[last]\n  f!.vel[i] = f.vel[last]\n"                 \
    "  f!.live -= 1\nend\n"

#define ENDS_IN(what, kind, text) {.name = what, .source = text, .frames = 9, .fault = kind}

static const compiled_program items[] = {
    {.name = "an array's items, read and written",
     .source = FRAME(
         "  xs: ![4]f32 = { 1.0, 2.5, -3.0, 4.0 }\n  ys := xs\n  i: usize = 2\n"
         "  xs![i] = xs[0] + xs[3]\n  xs![i - 1] *= 2.0\n  xs![0] += xs[i]\n" SHOW("xs[0]", "xs[1]")
             SHOW("xs[2]", "xs[3]") SHOW("ys[0]", "ys[1]") SHOW("ys[2]", "xs.len as f32")),
     .frames = 1},
    {.name = "arrays of each kind of number",
     .source = FRAME(
         "  a: ![3]u8 = { 250, 2, 3 }\n  a![0] += 5\n  b: [2]i64 = { -9223372036854775808, 5 }\n"
         "  c: ![3]bool = { true, false, true }\n  c![1] = not c[1]\n  c![2] = c[0] and a[0] == 1\n"
         "  d: ![2]i16 = { -300, 300 }\n  d![0] -= 1\n  e: [2]f64 = { 0.1, 0.2 }\n" IS(
             "a[0]", "255") IS("a[1]", "2") IS("b[0]", "-9223372036854775808") IS("b[1]", "5")
             IS("d[0]", "-301") IS("d[1]", "300") SAY("c[1] and not c[2]", "bools")
                 SAY("e[0] + e[1] != 0.3", "f64")),
     .frames = 1},
    {.name = "a fill is evaluated once, after the items, even for nothing",
     .source = "fn said(x: f32, word: string) -> f32\n  $.print(word)\n  x\nend\n" FRAME(
         "  xs: [5]f32 = { said(1.0, \"one\"), said(2.0, \"two\"), [_] = said(9.0, \"rest\") }\n"
         "  ys: [1]f32 = { said(3.0, \"three\"), [_] = said(8.0, \"none\") }\n"
         "  zs: [3]f32 = { [_] = said(4.0, \"all\") }\n" SHOW("xs[0]", "xs[1]")
             SHOW("xs[2]", "xs[4]") SHOW("ys[0]", "zs[0] + zs[1] + zs[2]")),
     .frames = 1},
    {.name = "an array in an array",
     .source = "type Grid = struct\n  at: [3][4]u16 = { [_] = { 1, 2, [_] = 7 } }\n  n: u8 = "
               "1\nend\n" FRAME(
                   "  g: !Grid = {}\n  row: usize = 1\n  g!.at[row][3] = 500\n  line := g.at[row]\n"
                   "  g!.at[2] = line\n  g!.at[row][0] = 9\n  three: usize = 3\n  four: usize = 4\n"
                   "  for r in 0..<three do\n    for c in 0..<four do\n" SHOW(
                       "g.at[r][c] as f32", "line[c] as f32") "    end\n  end\n" IS("g.n", "1")
                       IS("g.at[0].len", "4") IS("g.at.len", "3")),
     .frames = 1},
    {.name = "arrays as parameters, results, constants and persists",
     .source = "const TONE: [2]f32 = { 440.0, 660.0 }\nconst PRIMES: [5]u32 = { 2, 3, 5, 7, 11 }\n"
               "fn turned(xs: [3]i32) -> [3]i32\n  it: ![3]i32 = xs\n  it![0] = xs[2]\n"
               "  it![2] = xs[0]\n  it\nend\n"
               "fn bump(xs: ![3]i32, i: usize)\n  xs![i] += 10\nend\n"
               "persist kept: ![3]i32 = { 1, 2, 3 }\npersist n: !usize = 0\n" FRAME(
                   "  kept! = turned(kept)\n  bump(kept!, n % 3)\n  n! += 1\n" SHOW(
                       "kept[0] as f32", "kept[1] as f32") SHOW("kept[2] as f32", "TONE[n % 2]")
                       SHOW("PRIMES[n % PRIMES.len] as f32", "turned(kept)[0] as f32")),
     .frames = 7},
    {.name = "arrays of structs and of enums",
     .source =
         "type Shape = enum\n  point\n  circle(f32)\nend\n"
         "type Rock = struct\n  pos: $.vec2\n  shape: Shape = Shape.point\n  hits: [2]u8 = { 0, 1 "
         "}\n"
         "end\nfn area(s: Shape) -> f32\n  match s do\n    point then\n      return 0.0\n    end\n"
         "    circle(r) then\n      return r * r * 3.0\n    end\n  end\nend\n" FRAME(
             "  rocks: ![3]Rock = { { pos = $.vec2(1.0, 2.0) }, [_] = { pos = $.vec2(3.0, 4.0), "
             "shape = Shape.circle(2.0) } }\n  i: usize = 2\n  rocks![i].pos.x = 30.0\n"
             "  rocks![0].hits[1] = 7\n  rocks![1] = rocks[0]\n  rocks![0].shape = "
             "Shape.circle(1.0)\n"
             "  for r in rocks do\n" SHOW("r.pos.x", "r.pos.y")
                 SHOW("area(r.shape)", "r.hits[1] as f32") "  end\n"),
     .frames = 1},
    {.name = "a loop over an array binds copies, and one over its places the items",
     .source =
         "type Rock = struct\n  pos: $.vec2\n  n: u32\nend\n"
         "fn push(r: !Rock)\n  r!.pos.x += 1.0\nend\n" FRAME(
             "  xs: ![3]f32 = { 1.0, 2.0, 3.0 }\n  sum: f32 = 0.0\n  for x in xs do\n"
             "    xs![2] = 10.0\n    sum += x\n  end\n" SHOW(
                 "sum",
                 "xs[2]") "  for x in xs! do\n    x! *= 2.0\n    continue if x > 3.0\n    x! += "
                          "0.5\n  end\n" SHOW("xs[0] + xs[1]",
                                              "xs[2]") "  rocks: ![2]Rock = { [_] = { pos = "
                                                       "$.vec2(5.0, 6.0), n = 1 } }\n"
                                                       "  for r in rocks! do\n    push(r!)\n    "
                                                       "r!.n += 1\n    r! = { pos = r.pos, n = r.n "
                                                       "* 2 }\n"
                                                       "  end\n  for r in rocks do\n" SHOW(
                                                           "r.pos.x",
                                                           "r.n as f32") "  end\n"
                                                                         "  for x in xs do\n    "
                                                                         "break if x > 100.0\n    "
                                                                         "$.print(\"item\")\n  "
                                                                         "end\n"),
     .frames = 1},
    {.name = "spent shots leave the field",
     .source =
         FIELD "fn spend(shots: !Field)\n  for i in shots.live>..0 do\n"
               "    despawn(shots!, i) if shots.pos[i].x > 3.0\n  end\nend\n"
               "persist field: !Field = {}\n" FRAME(
                   "  for i in field.live>..0 do\n    field!.pos[i].x += 1.0\n  end\n"
                   "  spend(field!)\n  if field.live < 5 then\n"
                   "    _ = spawn(field!, $.vec2(field.live as f32, 1.0))\n  end\n"
                   "  for i in 0..<field.live do\n" SHOW("field.pos[i].x", "i as f32") "  end\n"),
     .frames = 20},
    {.name = "an array of nothing",
     .source = "type Bare = struct\n  xs: [0]f32 = { [_] = 1.0 }\n  n: u8 = 4\nend\n"
               "fn same(xs: [0]f32) -> [0]f32\n  xs\nend\n" FRAME(
                   "  b: Bare = {}\n  none := same(b.xs)\n  for x in none do\n" SHOW(
                       "x", "x") "  end\n" IS("none.len", "0") SHOW("b.n as f32", "0.0")),
     .frames = 1},
    ENDS_IN(
        "a field that fills, and one that empties", "panic",
        FIELD "persist field: !Field = {}\n" FRAME(
            "  n := spawn(field!, $.vec2(1.0, 2.0))\n  field!.vel[n - 1] = $.vec2(3.0, 4.0)\n" SHOW(
                "field.pos[0].x", "field.vel[n - 1].y")
                SHOW("field.pos[5].y",
                     "field.live as f32") "  _ = spawn(field!, $.vec2(n as f32, 2.0))\n  "
                                          "despawn(field!, 0)\n" SHOW("field.pos[0].x",
                                                                      "field.vel[0].y"))),
    ENDS_IN("an index past the end of an array", "out-of-bounds",
            "persist n: !usize = 0\nfn at(xs: [3]f32, i: usize) -> f32\n  xs[i]\nend\n" FRAME(
                "  xs: [3]f32 = { 1.0, 2.0, 3.0 }\n" SHOW("at(xs, n)", "0.0") "  n! += 1\n")),
    ENDS_IN("a write past the end of an array writes nothing", "out-of-bounds",
            "persist n: !usize = 2\npersist xs: ![3]f32 = { 1.0, 2.0, 3.0 }\n" FRAME(
                SHOW("xs[0]", "xs[2]") "  xs![n] = 5.0\n  n! *= 2147483648\n")),
    ENDS_IN("an index past the end of an inner array", "out-of-bounds",
            "persist n: !usize = 0\nconst AT: [2][3]i8 = { { 1, 2, 3 }, { 4, 5, 6 } }\n" FRAME(
                SHOW("AT[1][n] as f32", "AT[n % 2][0] as f32") "  n! += 1\n")),
    ENDS_IN("the right side of an assignment faults before the index does", "divide-by-zero",
            "persist n: !usize = 0\n" FRAME("  xs: ![2]usize = { 1, 2 }\n  xs![n + 9] = 4 / n\n")),
    ENDS_IN("a compound assignment out of bounds", "out-of-bounds",
            "persist n: !usize = 3\n" FRAME("  xs: ![2]usize = { 1, 2 }\n  xs![n] += 4 / n\n")),
};

const compiled_programs programs_arrays = {items, sizeof items / sizeof items[0]};
