/* `while`, `for`, `break` and `continue` (ch1 6.9 to 6.11, ch3 12). */
#include "compiled.h"

static const compiled_program items[] = {
    {.name = "a while loop, broken and continued",
     .source = "fn odd_sum(until: u32) -> u32\n  n: u32 = 0\n  sum: u32 = 0\n"
               "  while true do\n    n += 1\n    break if n > until\n    continue if n % 2 == 0\n"
               "    sum += n\n  end\n  sum\nend\n" FRAME(
                   IS("odd_sum(9)", "25") IS("odd_sum(0)", "0")
                       SHOW("odd_sum(100) as f32", "0.0") "  n: i32 = 3\n"
                                                          "  while n > 0 do\n    n -= 1\n"
                                                          "    $.print(\"turn\")\n  end\n"
                                                          "  while n > 0 do\n"
                                                          "    $.print(\"never\")\n  end\n"),
     .frames = 2},
    {.name = "a while loop's condition is asked before each turn",
     .source = "fn more(n: !u32) -> bool\n  n! += 1\n  $.print(\"asked\")\n"
               "  n % 4 != 0\nend\n" FRAME(
                   "  n: !u32 = 0\n  while more(n!) do\n    $.print(\"turn\")\n  end\n"),
     .frames = 2},
    {.name = "a loop in a loop: each break and continue is its own",
     .source =
         FRAME("  n: f32 = 0.0\n  last: i32 = 5\n  for i in 0..<last do\n    continue if i == 1\n"
               "    k: i32 = 0\n    while true do\n      k += 1\n      continue if k == 2\n"
               "      break if k > i\n      n += (i * 10 + k) as f32\n    end\n"
               "    break if i == 3\n" SHOW("i as f32", "n") "  end\n" SHOW("n", "0.0")),
     .frames = 1},
    {.name = "a loop that returns",
     .source = "fn first_over(n: i32, of: i32) -> i32\n  for i in 0..<of * 100 do\n"
               "    return i if i * i > n and i % of == 0\n  end\n  -1\nend\n" FRAME(
                   IS("first_over(50, 3)", "9") IS("first_over(0, 1)", "1")
                       IS("first_over(100000, 1)", "-1") SHOW("first_over(7, 5) as f32", "0.0")),
     .frames = 1},
    {.name = "a range up and one down, at the ends of a type",
     .source = "fn up(lo: u8, hi: u8) -> u32\n  sum: u32 = 0\n  for i in lo..<hi do\n"
               "    sum = sum * 3 % 1000003 + i as u32\n  end\n  sum\nend\n"
               "fn down(hi: i8, lo: i8) -> i32\n  sum: i32 = 0\n  for i in hi>..lo do\n"
               "    sum = sum * 3 % 1000003 + i as i32\n  end\n  sum\nend\n" FRAME(
                   IS("up(253, 255)", "253 * 3 + 254") IS("up(5, 5)", "0") IS("up(6, 5)", "0")
                       IS("down(-126, -128)", "-127 * 3 - 128") IS("down(-128, 127)", "0")
                           SHOW("up(0, 255) as f32", "down(127, -128) as f32")),
     .frames = 1},
    {.name = "a range's bounds are evaluated once, the first one first",
     .source = "fn said(n: usize, word: string) -> usize\n  $.print(word)\n  n\nend\n" FRAME(
         "  last: usize = 3\n  for i in said(0, \"from\")..<said(last, \"to\") do\n"
         "    last = 9\n" SHOW(
             "i as f32",
             "last as f32") "  end\n"
                            "  for i in said(last, \"from\")>..said(6, \"to\") do\n" SHOW(
                                "i as f32", "0.0") "  end\n  for _ in 0..<last - 7 do\n    "
                                                   "$.print(\"turn\")\n  end\n"),
     .frames = 1},
    {.name = "a range in a binding",
     .source =
         FRAME("  n: u64 = 18446744073709551615\n  few := n - 3..<n\n"
               "  for i in few do\n" SAY("i == n - 1", "last") "    $.print(\"turn\")\n  end\n"),
     .frames = 1},
    {.name = "pairs: each item with its index",
     .source = PUT_AT
     "type Rock = struct\n  pos: $.vec2\n  hits: i32 = 0\nend\n"
     "const TABLE: [3]f32 = { 0.5, 0.25, 0.125 }\n"
     "persist rocks: !List[Rock] = List.from(heap, { { pos = $.vec2(1.0, 2.0) },\n"
     "  { pos = $.vec2(3.0, 4.0) }, { pos = $.vec2(5.0, 6.0) } })\n"
     "fn weigh(xs: []i32) -> i32\n"
     "  sum: i32 = 0\n"
     "  for i, x in xs.pairs() do\n"
     "    sum = sum * 10 + x * (i as i32 + 1)\n"
     "  end\n"
     "  sum\n"
     "end\n"
     "fn place_of[T: Same[T]](xs: []T, wanted: T) -> usize\n"
     "  for i, x in xs.pairs() do\n"
     "    return i if same(x, wanted)\n"
     "  end\n"
     "  xs.len\n"
     "end\n"
     "type Same[T] = interface\n  fn same(a: T, b: T) -> bool\nend\n"
     "type Kind = enum\n  low\n  high\nend\n"
     "fn same(a: Kind, b: Kind) -> bool\n  a == b\nend\n"
     "impl Kind: Same[Kind]\n"
     "fn made() -> [2]i32\n  $.print(\"made\")\n  { 7, 8 }\nend\n"
     "frame(screen: !Target, scratch: !Scratch)\n"
     "  xs: ![4]i32 = { 1, 2, 3, 4 }\n"
     "  $.assert(weigh(xs) == 1506, \"an array\")\n"
     "  $.assert(weigh(xs[1..<3]) == 26, \"a slice begins at 0\")\n"
     "  $.assert(weigh(xs[2..<2]) == 0, \"nothing\")\n"
     "  for i, x in xs.pairs() do\n"
     "    continue if i == 1\n"
     "    break if i == 3\n"
     "    xs![i] = x * 10\n"
     "    xs![i + 1] = 9\n"
     "    $.assert(x == i as i32 + 1 or x == 9, \"it reads what is there\")\n"
     "  end\n"
     "  $.assert(xs[0] == 10 and xs[1] == 9 and xs[2] == 30 and xs[3] == 9, \"written\")\n"
     "  for i, rock in rocks!.pairs() do\n"
     "    rock!.hits += i as i32\n"
     "    rock!.pos.x += 1.0\n"
     "  end\n"
     "  for i, rock in rocks.pairs() do\n"
     "    put_at(screen!, rock.pos.x + i as f32, rock.hits as f32)\n"
     "  end\n"
     "  $.assert(rocks[2].hits == 2 or rocks[2].hits == 4, \"the rocks themselves\")\n"
     "  for i, _ in made().pairs() do\n"
     "    $.print(\"turn\") if i == 1\n"
     "  end\n"
     "  for _, x in TABLE.pairs() do\n"
     "    put_at(screen!, x, 0.0)\n"
     "  end\n"
     "  kinds: [2]Kind = { Kind.low, Kind.high }\n"
     "  $.assert(place_of(kinds, Kind.high) == 1, \"found\")\n"
     "end\n",
     .frames = 2,
     .allocations = 1,
     .persist_allocations = 1},
};

const compiled_programs programs_loops = {items, sizeof items / sizeof items[0]};
