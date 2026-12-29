/* Enums and `match` (ch2 4). */
#include "compiled.h"

#define SHAPE                                                                                      \
    "type Shape = enum\n  point\n  circle(f32)\n  box($.vec2, $.vec2)\n  tile(u8, i64, "           \
    "bool)\nend\n"
#define KIND "type Kind = enum\n  squid\n  crab\n  octopus\nend\n"

/* As the reference program has it, and the other payload beside it. */
#define EXTENT                                                                                     \
    "fn extent(s: Shape) -> f32\n  match s do\n    point then\n      return 0.0\n    end\n"        \
    "    circle(radius) then\n      return radius\n    end\n"                                      \
    "    box(lo, hi) then\n      return hi.x - lo.x\n    end\n"                                    \
    "    tile(n, at, _) then\n      return n as f32 + at as f32\n    end\n  end\nend\n"

static const compiled_program items[] = {
    {.name = "every variant of an enum, and what it holds",
     .source = SHAPE EXTENT FRAME("  a := Shape.point\n  b := Shape.circle(2.5)\n"
                                  "  c := Shape.box($.vec2(1.0, 2.0), $.vec2(11.0, 22.0))\n  d := "
                                  "Shape.tile(200, -1000, true)\n" SHOW("extent(a)", "extent(b)")
                                      SHOW("extent(c)", "extent(d)")
                                          SHOW("extent(Shape.circle(0.1))", "extent(Shape.point)")),
     .frames = 1},
    {.name = "an enum without payloads: compared, passed, returned, matched",
     .source = KIND
     "fn kind_at(i: usize) -> Kind\n  return Kind.squid if i == 0\n"
     "  return Kind.crab if i < 3\n  Kind.octopus\nend\n"
     "fn points(k: Kind) -> u32\n  match k do\n    squid then\n      return 30\n    end\n"
     "    crab then\n      return 20\n    end\n    octopus then\n      return 10\n    end\n"
     "  end\nend\npersist last: !Kind = Kind.crab\n" FRAME(
         "  n: usize = 5\n  for i in 0..<n do\n" SHOW("points(kind_at(i)) as f32", "i as f32")
             SAY("kind_at(i) == Kind.crab", "crab")
                 SAY("kind_at(i) != last", "another") "    last! = kind_at(i)\n  end\n"),
     .frames = 2},
    {.name = "an arm for the rest, and one that does nothing",
     .source =
         KIND SHAPE "fn word(k: Kind, s: Shape)\n  match k do\n    crab then\n"
                    "      $.print(\"crab\")\n    end\n    _ then\n    end\n  end\n"
                    "  match s do\n    circle(_) then\n      $.print(\"round\")\n    end\n"
                    "    _ then\n      $.print(\"not round\")\n    end\n  end\nend\n" FRAME(
                        "  word(Kind.crab, Shape.point)\n  word(Kind.squid, Shape.circle(1.0))\n"),
     .frames = 1},
    {.name = "what an arm binds is a copy",
     .source = SHAPE FRAME(
         "  s: !Shape = Shape.box($.vec2(1.0, 2.0), $.vec2(3.0, 4.0))\n"
         "  match s do\n    box(lo, hi) then\n      s! = Shape.circle(9.0)\n" SHOW("lo.x", "lo.y")
             SHOW("hi.x", "hi.y") "    end\n    _ then\n    end\n  end\n"
                                  "  match s do\n    circle(r) then\n" SHOW(
                                      "r", "0.0") "    end\n    _ then\n      $.print(\"never\")\n "
                                                  "   end\n  end\n"),
     .frames = 1},
    {.name = "an enum in an enum, in a struct and in a persist",
     .source = KIND SHAPE EXTENT
     "type Phase = enum\n  title\n  dying(u32, Shape)\n  won(Kind)\nend\n"
     "type Game = struct\n  phase: Phase = Phase.title\n  kind: Kind = Kind.octopus\n"
     "  lives: u16 = 3\nend\npersist game: !Game = {}\n"
     "fn advance(g: !Game)\n  match g.phase do\n    title then\n"
     "      g!.phase = Phase.dying(2, Shape.circle(7.0))\n    end\n"
     "    dying(left, shape) then\n      g!.phase = Phase.dying(left - 1, shape)\n"
     "      g!.phase = Phase.won(g.kind) if left == 0 or extent(shape) != 7.0\n    end\n"
     "    won(kind) then\n      g!.lives -= 1\n      $.print(\"won\") if kind == Kind.octopus\n"
     "      g! = { lives = g.lives }\n    end\n  end\nend\n" FRAME(
         "  advance(game!)\n" SHOW("game.lives as f32", "0.0")),
     .frames = 9,
     .fault = "overflow"},
    {.name = "a pattern in a pattern",
     .source = KIND
     "type Event = enum\n  none_at_all\n  hit(Kind, i32)\n  moved($.vec2)\nend\n"
     "fn worth(e: Event) -> i32\n  match e do\n    hit(Kind.crab, n) then\n"
     "      return n * 2\n    end\n"
     "    _ then\n      return -1\n    end\n  end\nend\n" FRAME(
         IS("worth(Event.hit(Kind.crab, 5))", "10") IS("worth(Event.hit(Kind.squid, 5))", "-1")
             IS("worth(Event.none_at_all)", "-1")
                 SHOW("worth(Event.moved($.vec2(1.0, 1.0))) as f32", "0.0")),
     .frames = 1},
    {.name = "a match in a loop breaks and continues it",
     .source = KIND "fn next(k: Kind) -> Kind\n  return Kind.crab if k == Kind.squid\n"
                    "  return Kind.octopus if k == Kind.crab\n  Kind.squid\nend\n" FRAME(
                        "  k: Kind = Kind.squid\n  turns: u32 = 0\n  while true do\n"
                        "    k = next(k)\n    turns += 1\n    match k do\n      squid then\n"
                        "        continue\n      end\n      crab then\n"
                        "        $.print(\"crab\")\n      end\n      octopus then\n"
                        "        break if turns > 6\n      end\n    end\n    $.print(\"turn\")\n"
                        "  end\n" IS("turns", "8")),
     .frames = 1},
    {.name = "a match on enums under `$.`",
     .source = "fn name_of(s: $.input.Source) -> string\n  match s do\n"
               "    keyboard then\n      return \"keyboard\"\n    end\n"
               "    mouse then\n      return \"mouse\"\n    end\n"
               "    gamepad then\n      return \"gamepad\"\n    end\n  end\nend\n"
               "fn worth(k: $.input.Key) -> i32\n  match k do\n"
               "    a then\n      return 1\n    end\n    intl_yen then\n      return 2\n    end\n"
               "    _ then\n      return 3\n    end\n  end\nend\n"
               "type Event = enum\n  quiet\n  used($.input.Source, i32)\nend\n"
               "fn moused(e: Event) -> i32\n  match e do\n"
               "    used($.input.Source.mouse, n) then\n      return n\n    end\n"
               "    _ then\n      return 0\n    end\n  end\nend\n"
               "fn mixes(b: $.graphics.Blend) -> bool\n  match b do\n"
               "    alpha then\n      return false\n    end\n"
               "    additive then\n      return true\n    end\n"
               "    multiply then\n      return true\n    end\n  end\nend\n" FRAME(
                   "  $.print(name_of($.input.last_source()))\n"
                   "  $.print(name_of($.input.Source.mouse))\n"
                   "  $.print(name_of($.input.Source.gamepad))\n" IS("worth($.input.Key.a)", "1")
                       IS("worth($.input.Key.intl_yen)", "2") IS("worth($.input.Key.b)", "3")
                           IS("moused(Event.used($.input.Source.mouse, 5))", "5")
                               IS("moused(Event.used($.input.Source.gamepad, 5))", "0")
                                   IS("moused(Event.quiet)", "0")
                                       IS("mixes($.graphics.Blend.multiply)", "true")
                                           IS("mixes($.graphics.Blend.alpha)", "false")),
     .frames = 1},
};

const compiled_programs programs_enums = {items, sizeof items / sizeof items[0]};
