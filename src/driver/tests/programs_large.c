/* Values too large for the stack, which has 4 MiB for all of a program's calls. */
#include "compiled.h"

#define ENDS_IN(what, kind, text) {.name = what, .source = text, .frames = 3, .fault = kind}

static const compiled_program items[] = {
    {.name = "an array of 4.8 MB in a frame, copied, passed and returned",
     .source = "type Big = struct\n  at: [600000]f64\n  n: u8 = 7\nend\n"
               "fn made(x: f64) -> Big\n  { at = { 1.0, x, [_] = 3.0 } }\nend\n"
               "fn last(b: Big, i: usize) -> f64\n  b.at[i] + b.at[1]\nend\n"
               "fn mark(b: !Big, i: usize)\n  b!.at[i] = 9.0\nend\n" FRAME(
                   "  a: !Big = made(2.0)\n  b := a\n  end_at := a.at.len - 1\n  mark(a!, end_at)\n"
                   "  c: usize = 5\n" SHOW("last(a, end_at) as f32", "last(b, end_at) as f32")
                       SHOW("a.at[c] as f32", "b.n as f32")),
     .frames = 2},
    {.name = "a large array in each of many calls",
     .source = "fn down(n: u32, from: f32) -> f32\n  xs: ![50000]f32 = { from, [_] = 1.0 }\n"
               "  xs![40000] = from + 1.0\n  return xs[40000] if n == 0\n"
               "  below := down(n - 1, xs[40000])\n  below + xs[40000] - xs[0]\nend\n" FRAME(
                   SHOW("down(30, 0.5)", "down(2, 1.0)")),
     .frames = 2},
    {.name = "a large persist, a large constant and a view of them",
     .source =
         "const ONES: [70000]u16 = { [_] = 1 }\npersist kept: ![70000]u16 = ONES\n"
         "fn sum(xs: []u16) -> u32\n  s: u32 = 0\n  for x in xs do\n    s += x as u32\n  end\n  "
         "s\nend\n" FRAME("  for x in kept![69990..<70000] do\n    x! += 1\n  end\n" SHOW(
             "sum(kept[69000..<70000]) as f32", "sum(ONES[0..<1000]) as f32")),
     .frames = 2},
    ENDS_IN("a fault under large frames", "out-of-bounds",
            "persist n: !usize = 40000\n"
            "fn at(xs: [40000]f64, i: usize) -> f64\n  ys := xs\n  ys[i - 1]\nend\n"
            "fn over(i: usize) -> f64\n  zs: [40000]f64 = { [_] = 0.5 }\n  at(zs, i) + "
            "zs[0]\nend\n" FRAME(SHOW("over(n) as f32", "0.0") "  n! += 1\n")),
};

const compiled_programs programs_large = {items, sizeof items / sizeof items[0]};
