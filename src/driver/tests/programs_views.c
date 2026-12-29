/* Views (ch3 6): what they lend, slices, and a slice or an index out of their bounds. */
#include "compiled.h"

/* As the reference program has them. */
#define FIELD                                                                                      \
    "type Field = struct\n  pos: [8]$.vec2 = { [_] = $.vec2(1.0, 2.0) }\n"                         \
    "  vel: [8]$.vec2 = { [_] = $.vec2(3.0, 0.5) }\n  live: usize = 0\nend\n"                      \
    "fn integrate(pos: ![]$.vec2, vel: []$.vec2, dt: f32)\n  for i in 0..<pos.len do\n"            \
    "    pos![i] = pos[i] + vel[i] * dt\n  end\nend\n"                                             \
    "fn integrate_live(pos: ![]$.vec2, vel: []$.vec2, live: usize, dt: f32)\n"                     \
    "  integrate(pos![0..<live], vel[0..<live], dt)\nend\n"                                        \
    "fn positions(f: Field) -> []$.vec2\n  f.pos[0..<f.live]\nend\n"

static const compiled_program items[] = {
    {.name = "an array is lent as a view, and read through it",
     .source = "fn sum(xs: []f32) -> f32\n  s: f32 = 0.0\n  for x in xs do\n    s += x\n  end\n"
               "  s + xs[0] * 100.0 + xs.len as f32 * 1000.0\nend\n"
               "const TABLE: [3]f32 = { 0.5, 0.25, 0.125 }\n" FRAME(
                   "  xs: ![4]f32 = { 1.0, 2.0, 3.0, 4.0 }\n  v := xs[1..<4]\n" SHOW(
                       "sum(xs)", "sum(v)") SHOW("sum(TABLE)", "sum({ 7.0, 8.0 })")
                       SHOW("sum(xs[2..<3])", "v[2]") SHOW("v[1..<3][0]", "v[1..<3].len as f32")),
     .frames = 1},
    {.name = "a write through a view reaches the caller's array",
     .source =
         "fn double(xs: ![]i32)\n  for x in xs! do\n    x! *= 2\n  end\n  xs![0] += 1\nend\n"
         "fn both(xs: ![]i32)\n  double(xs!)\n  double(xs![1..<xs.len])\nend\n"
         "persist kept: ![4]i32 = { 1, 2, 3, 4 }\n" FRAME(
             "  xs: ![3]i32 = { 10, 20, 30 }\n  both(xs!)\n  both(kept![1..<3])\n  kept![0] -= "
             "1\n" SHOW("xs[0] as f32", "xs[1] as f32") SHOW("xs[2] as f32", "kept[0] as f32")
                 SHOW("kept[1] as f32", "kept[2] as f32") SHOW("kept[3] as f32", "0.0")),
     .frames = 3},
    {.name = "the columns of the reference program",
     .source = FIELD "persist field: !Field = { live = 3 }\n" FRAME(
         "  integrate_live(field!.pos, field.vel, field.live, 1.0 / 60.0)\n"
         "  v := positions(field)\n  for p in v do\n" SHOW("p.x", "p.y") "  end\n" SHOW(
             "field.pos[3].x", "positions(field).len as f32") "  field!.live += 1\n  again := "
                                                              "positions(field)\n" SHOW(
                                                                  "again[again.len - 1].x", "0.0")),
     .frames = 4},
    {.name = "an empty slice, and one at the end",
     .source = "fn count(xs: []u8) -> usize\n  n: usize = 0\n  for _ in xs do\n    n += 1\n  end\n"
               "  n + xs.len\nend\n" FRAME(
                   "  xs: [3]u8 = { 1, 2, 3 }\n  three: usize = 3\n" IS("count(xs[three..<3])", "0")
                       IS("count(xs[0..<0])", "0") IS("count(xs[0..<three])", "6")
                           IS("count(xs[1..<2][1..<1])", "0") IS("count({})", "0")),
     .frames = 1},
    {.name = "views of structs, of arrays and of views' own items",
     .source =
         "type Rock = struct\n  pos: $.vec2\n  n: [2]i32 = { 3, 4 }\nend\n"
         "fn shift(rs: ![]Rock, by: f32)\n  for r in rs! do\n    r!.pos.x += by\n    r!.n[1] += 1\n"
         "  end\n  rs![rs.len - 1] = rs[0]\nend\n"
         "fn total(rows: [][2]i32) -> i32\n  sum: i32 = 0\n  for row in rows do\n"
         "    sum = sum * 10 + row[0]\n    for n in row do\n      sum += n\n    end\n  end\n  sum\n"
         "end\n" FRAME("  rs: ![3]Rock = { { pos = $.vec2(1.0, 2.0) }, { pos = $.vec2(3.0, 4.0) }, "
                       "{ pos = $.vec2(5.0, 6.0) } }\n  shift(rs![0..<2], 10.0)\n" SHOW(
                           "rs[0].pos.x", "rs[1].pos.x") SHOW("rs[2].pos.x", "rs[1].n[1] as f32")
                           SHOW("total({ rs[0].n, { 7, 8 } }) as f32", "0.0")),
     .frames = 1},
    {.name = "a string as a view of its bytes",
     .source =
         "fn vowels(text: []u8) -> u32\n  n: u32 = 0\n  for c in text do\n"
         "    n += 1 if c == 97 or c == 101 or c == 105 or c == 111 or c == 117\n  end\n  n\nend\n"
         "fn tail(text: []u8, from: usize) -> []u8\n  text[from..<text.len]\nend\n" FRAME(
             "  word: string = \"a view of bytes\"\n" IS("vowels(word)", "5")
                 IS("vowels(\"\")",
                    "0") "  $.print(tail(word, 2))\n  $.print(tail(\"caf\\u{e9}\", 3))\n"
                         "  buf: [4]u8 = { 111, 107, 33, 33 }\n"
                         "  $.print(buf[0..<3])\n  $.print(buf)\n"),
     .frames = 1},
    {.name = "a view of a view's lender is taken once, and an argument before a mark is a copy",
     .source = "fn set(xs: ![]f32, x: f32) -> f32\n  xs![0] = x\n  x\nend\n"
               "fn first(xs: [2]f32, y: f32) -> f32\n  xs[0] * 100.0 + y\nend\n" FRAME(
                   "  xs: ![2]f32 = { 1.0, 2.0 }\n" SHOW("first(xs, set(xs!, 5.0))", "xs[0]")),
     .frames = 1},
    ENDS_IN("an index past the end of a view", "out-of-bounds",
            "persist n: !usize = 0\nfn at(xs: []f32, i: usize) -> f32\n  xs[i]\nend\n" FRAME(
                "  xs: [4]f32 = { 1.0, 2.0, 3.0, 4.0 }\n" SHOW("at(xs[1..<3], n)",
                                                               "0.0") "  n! += 1\n")),
    ENDS_IN(
        "a slice past the end of an array", "out-of-bounds",
        "persist n: !usize = 2\n" FRAME("  xs: [4]u32 = { 1, 2, 3, 4 }\n  v := xs[1..<n]\n" SHOW(
            "v.len as f32", "0.0") "  n! += 1\n")),
    ENDS_IN("a slice past the end of a view, deep in calls", "out-of-bounds",
            "persist n: !usize = 2\nfn cut(xs: []u32, to: usize) -> []u32\n  xs[0..<to]\nend\n"
            "fn sum(xs: []u32, to: usize) -> u32\n  s: u32 = 0\n  for x in cut(xs, to) do\n"
            "    s += x\n  end\n  s\nend\n" FRAME("  xs: [9]u32 = { [_] = 3 }\n" SHOW(
                "sum(xs[5..<8], n) as f32", "0.0") "  n! += 1\n")),
    ENDS_IN("a slice whose ends are the wrong way about", "out-of-bounds",
            "persist n: !usize = 3\n" FRAME(
                "  xs: [4]u32 = { 1, 2, 3, 4 }\n  v := xs[n..<2]\n" SHOW("v.len as f32", "0.0"))),
    {.name = "a loop over a marked view writes the items themselves",
     .source = "fn bump(xs: ![]i32)\n  for x in xs! do\n    x! += 1\n  end\nend\n"
               "fn number(xs: ![]i32)\n  for i, x in xs!.pairs() do\n    x! = i as i32\n  end\n"
               "end\n" FRAME("  xs: ![3]i32 = { 1, 2, 3 }\n  bump(xs!)\n" IS("xs[0]", "2")
                                 IS("xs[2]", "4") "  number(xs![1..<3])\n" IS("xs[0]", "2")
                                     IS("xs[1]", "0") IS("xs[2]", "1")),
     .frames = 1},
};

const compiled_programs programs_views = {items, sizeof items / sizeof items[0]};
