/* Structs, several return values, and the types that rename one (ch2 3, ch3 5, 8, 14). */
#include "compiled.h"

#define ROCK                                                                                       \
    "type Rock = struct\n  pos: $.vec2\n  vel: $.vec2\n  radius: f32 = 4.0\nend\n"                 \
    "type Pair = struct\n  tag: u8\n  a: Rock\n  n: i64 = -5\n  b: Rock\n  on: bool = true\nend\n" \
    "fn rock(x: f32) -> Rock\n  { vel = $.vec2(x, x + 1.0), pos = $.vec2(x + 2.0, x + 3.0) }\n"    \
    "end\n"

#define SHOW_ROCK(r)                                                                               \
    SHOW(r ".pos.x", r ".pos.y") SHOW(r ".vel.x", r ".vel.y") SHOW(r ".radius", "0.0")

static const compiled_program items[] = {
    {.name = "a struct's fields, written and left out",
     .source = ROCK FRAME("  r := rock(1.0)\n" SHOW_ROCK(
         "r") "  q: Rock = { pos = r.vel, radius = 9.0, vel = r.pos }\n" SHOW_ROCK("q")
                              SHOW("rock(5.0).vel.y", "rock(6.0).radius")),
     .frames = 1},
    {.name = "a field is written where it is, and a copy is a copy",
     .source = ROCK FRAME(
         "  a: !Rock = rock(1.0)\n  b := a\n  a!.pos.x = 100.0\n  a!.radius += 1.0\n"
         "  a!.vel = a.vel + a.pos\n" SHOW_ROCK("a") SHOW_ROCK(
             "b") "  c: !Pair = { tag = 7, b = a, a = b }\n  a!.pos.y = 50.0\n  c!.a.pos.x = -1.0\n"
                  "  c!.n += 1\n  d := c\n  c!.b = c.a\n" SHOW_ROCK("a") SHOW_ROCK("b")
                      SHOW_ROCK("c.a") SHOW_ROCK("c.b") SHOW_ROCK("d.a") SHOW_ROCK("d.b")
                          IS("c.n", "-4") IS("d.tag", "7") SAY("d.on", "on")),
     .frames = 1},
    {.name = "an assignment reads all of the right side before it writes",
     .source = ROCK "type Two = struct\n  a: $.vec2\n  b: $.vec2\nend\n" FRAME(
         "  t: !Two = { a = $.vec2(1.0, 2.0), b = $.vec2(3.0, 4.0) }\n"
         "  t! = { a = t.b, b = t.a }\n" SHOW("t.a.x", "t.a.y") SHOW("t.b.x", "t.b.y")),
     .frames = 1},
    {.name = "items run as they are written, and then the defaults by field",
     .source = "fn said(n: i32, word: string) -> i32\n  $.print(word)\n  n\nend\n"
               "type All = struct\n  a: i32 = said(1, \"a\")\n  b: i32\n"
               "  c: i32 = said(3, \"c\")\n  d: i32\nend\n" FRAME(
                   "  it: All = { d = said(4, \"d\"), b = said(2, \"b\") }\n"
                   "  $.print(\"made\") if it.a == 1 and it.b == 2 and it.c == 3 and it.d == 4\n"),
     .frames = 1},
    {.name = "a struct parameter is a copy, and a ! one the caller's",
     .source =
         ROCK "fn moved(r: Rock, by: f32) -> Rock\n  it: !Rock = r\n  it!.pos.x += by\n  it\nend\n"
              "fn advance(r: !Rock)\n  r!.pos = r.pos + r.vel\nend\n"
              "fn swap(p: !Pair)\n  was := p.a\n  p!.a = p.b\n  p!.b = was\n  advance(p!.a)\nend\n"
              "persist kept: !Pair = { tag = 1, a = rock(1.0), b = rock(10.0) }\n" FRAME(
                  "  r: !Rock = rock(0.5)\n  far := moved(r, 8.0)\n  advance(r!)\n  swap(kept!)\n"
                  "  advance(kept!.b)\n  r!.advance()\n" SHOW_ROCK("r") SHOW_ROCK("far")
                      SHOW_ROCK("kept.a") SHOW_ROCK("kept.b")),
     .frames = 3},
    {.name = "the overlap and the advance of the reference program",
     .source =
         "type Rock = struct\n  pos: $.vec2\n  vel: $.vec2\n  radius: f32 = 4.0\nend\n"
         "fn overlaps(a: Rock, b: Rock) -> bool\n  dx := a.pos.x - b.pos.x\n"
         "  dy := a.pos.y - b.pos.y\n  r  := a.radius + b.radius\n"
         "  dx * dx + dy * dy < r * r\nend\n"
         "persist rock: !Rock = { pos = $.vec2(20.0, 1.0), vel = $.vec2(-1.5, 0.25) }\n" FRAME(
             "  rock!.pos = rock.pos + rock.vel\n"
             "  still: Rock = { pos = $.vec2(0.0, 0.0), vel = $.vec2(0.0, 0.0), radius = 2.0 }\n"
             "  $.print(\"hit\") if overlaps(rock, still)\n" SHOW("rock.pos.x", "rock.pos.y")),
     .frames = 20},
    {.name = "constants, top-level bindings and persists of structs",
     .source = ROCK "type Speed = struct\n  by: f32\n  also: f32 = 0.5\nend\n"
                    "const FAST: Speed = { by = 30.0 }\n"
                    "start := rock(4.0)\npersist now: !Rock = start\n" FRAME(
                        SHOW("FAST.by", "FAST.also")
                            SHOW_ROCK("start") "  now!.pos.x += FAST.by\n" SHOW_ROCK("now")),
     .frames = 2},
    {.name = "the ship and the rocks of the reference program",
     .source =
         "const SHIP_RADIUS: f32 = 16.0\nconst SHIP_SPEED: f32 = 6.0\n"
         "type Rock = struct\n  pos: $.vec2\n  vel: $.vec2\n  radius: f32 = 4.0\nend\n"
         "fn overlaps(a: Rock, b: Rock) -> bool\n  dx := a.pos.x - b.pos.x\n"
         "  dy := a.pos.y - b.pos.y\n  r  := a.radius + b.radius\n"
         "  dx * dx + dy * dy < r * r\nend\n"
         "fn clamp(v: f32, lo: f32, hi: f32) -> f32\n  return lo if v < lo\n  return hi if v > hi\n"
         "  v\nend\n"
         "fn steer(ship: $.vec2, move: $.vec2) -> $.vec2\n  to   := ship + move * SHIP_SPEED\n"
         "  edge := $.graphics.canvas_size\n"
         "  $.vec2(clamp(to.x, SHIP_RADIUS, edge.x - SHIP_RADIUS),\n"
         "         clamp(to.y, SHIP_RADIUS, edge.y - SHIP_RADIUS))\nend\n"
         "fn nth_rock(n: u64) -> Rock\n  radius: f32 = 16.0\n  radius = 32.0 if n % 4 == 3\n"
         "  row   := (n * 211 % 656 + 32) as f32\n  speed := (n % 3 + 2) as f32\n  {\n"
         "    pos    = $.vec2($.graphics.canvas_size.x + radius, row),\n"
         "    vel    = $.vec2(-speed, 0.0),\n    radius = radius,\n  }\nend\n"
         "fn crashed(ship: $.vec2, rocks: []Rock) -> bool\n"
         "  body: Rock = { pos = ship, vel = $.vec2(0.0, 0.0), radius = SHIP_RADIUS }\n"
         "  for r in rocks do\n    return true if overlaps(r, body)\n  end\n  false\nend\n"
         "persist rocks: ![4]Rock = { [_] = nth_rock(3) }\npersist ship: !$.vec2 = $.vec2(160.0, "
         "360.0)\n"
         "persist n: !u64 = 0\n" FRAME(
             "  ship! = steer(ship, $.vec2(7.0, -0.5))\n  n! += 1\n"
             "  rocks![(n % 4) as usize] = nth_rock(n)\n  for r in rocks! do\n"
             "    r!.pos = r.pos + r.vel * 20.0\n" SHOW(
                 "r.pos.x", "r.pos.y") "  end\n"
                                       "  $.print(\"crashed\") if crashed(ship, rocks)\n" SHOW(
                                           "ship.x", "ship.y")),
     .frames = 60},
};

const compiled_programs programs_structs = {items, sizeof items / sizeof items[0]};
