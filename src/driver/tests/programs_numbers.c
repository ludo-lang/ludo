/* Numbers, bools and vec2. */
#include "compiled.h"

/* Shows what two values make with each operator and in each comparison, for a type of float. */
#define FLOATS(type, a, b, show)                                                                   \
    "fn a() -> " type "\n  " a "\nend\nfn b() -> " type "\n  " b                                   \
    "\nend\n" FRAME(show SAY("a() < b()", "<") SAY("a() <= b()", "<=") SAY("a() > b()", ">")       \
                        SAY("a() >= b()", ">=") SAY("a() == b()", "==") SAY("a() != b()", "!="))
#define F32(a, b)                                                                                  \
    FLOATS("f32", a, b,                                                                            \
           SHOW("a() + b()", "a() - b()") SHOW("a() * b()", "a() / b()")                           \
               SHOW("a() % b()", "-a()"))

/* An integer type at its two ends. */
#define ENDS(type, low, high)                                                                      \
    "persist lo: !" type " = " low "\npersist hi: !" type " = " high "\n"                          \
    "persist one: !" type                                                                          \
    " = 1\n" FRAME("  lo! += one\n  lo! -= one\n  hi! -= one\n  hi! += one\n  hi! *= one\n" SAY(   \
        "lo == " low, "low") SAY("hi == " high, "high") SAY("lo < hi", "<") SAY("hi <= lo", "<=")  \
                       SAY("hi > one", ">") SAY("lo >= one", ">=") SAY("lo != hi", "!=")           \
                           SAY("one + one * one == 2", "two"))

#define OVERFLOWS(type, a, operation, b)                                                           \
    "fn work(x: " type ") -> " type "\n  x " operation " " b "\nend\n" FRAME("  _ = work(" a ")"   \
                                                                             "\n")
#define FAILS(type, a, operation, b)                                                               \
    {.name = type " " a operation b,                                                               \
     .source = OVERFLOWS(type, a, operation, b),                                                   \
     .frames = 2,                                                                                  \
     .fault = "overflow"}

/* A float literal of any length (#307), as a constant and in a function. */
#define X10(text) text text text text text text text text text text
#define ZEROS_130 X10("0000000000000")
#define THREES_4000 X10(X10(X10("3333")))
#define LONG_FLOAT(literal, value)                                                                 \
    "const LONG: f64 = " literal "\nconst SHORT: f64 = " value "\n"                                \
    "$.assert(LONG == SHORT, \"folded\")\n"                                                        \
    "fn long() -> f64\n  " literal "\nend\nfn short() -> f64\n  " value                            \
    "\nend\n" FRAME(IS("long()", "short()") IS("long()", "SHORT")                                  \
                        IS("LONG", "short()") "  $.print(\"right\")\n")

static const compiled_program items[] = {
    {.name = "f32", .source = F32("1.1", "0.3"), .frames = 1},
    {.name = "f32 equal", .source = F32("0.1", "0.1"), .frames = 1},
    {.name = "f32 zeros", .source = F32("0.0", "-0.0"), .frames = 1},
    {.name = "f32 infinity", .source = F32("1.0 / 0.0", "-2.5"), .frames = 1},
    {.name = "f32 NaN left", .source = F32("0.0 / 0.0", "1.0"), .frames = 1},
    {.name = "f32 NaN right", .source = F32("1.0", "0.0 / 0.0"), .frames = 1},
    /* Which of two NaNs comes out shows in its sign. */
    {.name = "f32 two NaNs", .source = F32("0.0 / 0.0", "-(0.0 / 0.0)"), .frames = 1},
    {.name = "f32 two NaNs, swapped", .source = F32("-(0.0 / 0.0)", "0.0 / 0.0"), .frames = 1},
    {.name = "f32 rounds at its own width",
     .source = F32("16777216.0", "1.00000011920928955078125"),
     .frames = 1},
    {.name = "f64",
     .source = FLOATS("f64", "0.1", "0.2",
                      SAY("a() + b() == 0.30000000000000004", "+") SAY("a() - b() == -0.1", "-")
                          SAY("a() * b() == 0.020000000000000004", "*") SAY("a() / b() == 0.5", "/")
                              SAY("5.5 % (a() + 1.9) == 1.5", "%") SAY("-a() == -0.1", "neg")),
     .frames = 1},
    {.name = "a long small literal",
     .source = LONG_FLOAT("0." ZEROS_130 "1", "1.0e-131"),
     .frames = 1},
    {.name = "a long large literal",
     .source = LONG_FLOAT("1" ZEROS_130 ".0", "1.0e130"),
     .frames = 1},
    {.name = "a literal of thousands of digits",
     .source = LONG_FLOAT("0." THREES_4000, "0.3333333333333333"),
     .frames = 1},
    {.name = "a long literal with underscores and an exponent",
     .source = LONG_FLOAT("0." ZEROS_130 "_2_5e132", "25.0"),
     .frames = 1},
    {.name = "a long f32 literal rounds once",
     .source = "const LONG: f32 = 1.000000059604644775390625" ZEROS_130 "1\n"
               "$.assert(LONG == 1.00000011920928955078125, \"folded\")\n"
               "fn long() -> f32\n  1.000000059604644775390625" ZEROS_130
               "1\nend\n" FRAME(IS("long()", "1.00000011920928955078125") SHOW("long()", "LONG")),
     .frames = 1},
    {.name = "f64 NaN", .source = FLOATS("f64", "0.0 / 0.0", "1.0", ""), .frames = 1},

    {.name = "i8", .source = ENDS("i8", "-128", "127"), .frames = 2},
    {.name = "i16", .source = ENDS("i16", "-32768", "32767"), .frames = 2},
    {.name = "i32", .source = ENDS("i32", "-2147483648", "2147483647"), .frames = 2},
    {.name = "i64",
     .source = ENDS("i64", "-9223372036854775808", "9223372036854775807"),
     .frames = 2},
    {.name = "u8", .source = ENDS("u8", "0", "255"), .frames = 2},
    {.name = "u16", .source = ENDS("u16", "0", "65535"), .frames = 2},
    {.name = "u32", .source = ENDS("u32", "0", "4294967295"), .frames = 2},
    {.name = "u64", .source = ENDS("u64", "0", "18446744073709551615"), .frames = 2},
    {.name = "usize", .source = ENDS("usize", "0", "18446744073709551615"), .frames = 2},

    FAILS("i8", "127", "+", "1"),
    FAILS("i8", "-128", "*", "-1"),
    FAILS("i16", "-32768", "-", "1"),
    FAILS("i32", "2147483647", "+", "1"),
    FAILS("i32", "65536", "*", "65536"),
    FAILS("i64", "9223372036854775807", "+", "1"),
    FAILS("i64", "-9223372036854775808", "-", "1"),
    FAILS("i64", "4294967296", "*", "4294967296"),
    FAILS("u8", "0", "-", "1"),
    FAILS("u8", "16", "*", "16"),
    FAILS("u16", "65535", "+", "1"),
    FAILS("u32", "4294967295", "*", "4294967295"),
    FAILS("u64", "18446744073709551615", "+", "1"),
    FAILS("u64", "0", "-", "1"),
    FAILS("u64", "4294967296", "*", "4294967296"),
    FAILS("usize", "3", "-", "4"),
    {.name = "a compound assignment overflows",
     .source = "persist n: !i32 = 2147483640\n" FRAME(SHOW("1.0", "2.0") "  n! += 3\n"),
     .frames = 10,
     .fault = "overflow"},
    {.name = "a minus overflows",
     .source = "fn opposite(n: i32) -> i32\n  -n\nend\n" FRAME(
         SAY("opposite(5) == -5", "minus five") "  _ = opposite(-2147483648)\n"),
     .frames = 1,
     .fault = "overflow"},

    {.name = "and, or, not",
     .source = "fn said(it: bool) -> bool\n  $.print(\"asked\")\n  it\nend\n" FRAME(
         SAY("said(false) and said(true)", "1") SAY("said(true) and said(true)", "2")
             SAY("said(true) or said(false)", "3") SAY("said(false) or said(false)",
                                                       "4") SAY("not said(false)", "5")
                 SAY("said(true) == said(true)",
                     "6") "  both := said(true) and not (said(false) or said(false))\n" SAY("both",
                                                                                            "7")),
     .frames = 1},
    {.name = "vec2",
     .source =
         "fn a() -> $.vec2\n  $.print(\"a\")\n  $.vec2(1.1, -0.0)\nend\n"
         "fn b() -> $.vec2\n  $.print(\"b\")\n  $.vec2(0.3, 1.0 / 0.0)\nend\n" FRAME(
             "  sum := a() + b()\n  gap := a() - b()\n  far := b() * 1.7\n  back := -a()\n"
             "  turned: !$.vec2 = sum\n  turned! = $.vec2(turned.y, turned.x)\n"
             "  twice: !$.vec2 = gap\n  twice! += twice\n  twice! -= a()\n  twice! *= 0.3\n" SHOW(
                 "sum.x", "sum.y") SHOW("gap.x", "gap.y") SHOW("far.x", "far.y")
                 SHOW("back.x", "back.y") SHOW("turned.x", "turned.y") SHOW("twice.x", "twice.y")
                     SHOW("(a() + b()).x", "b().y")),
     .frames = 1},
    {.name = "colours",
     .source = "persist r: !u8 = 250\n" FRAME(
         "  r! += 1\n  dark := $.rgb8(r, 0, 128)\n"
         "  screen!.fill_rect({ paint = dark, blend = $.graphics.Blend.additive,\n"
         "                      size = $.vec2(1.0, 2.0), position = $.vec2(3.0, 4.0) })\n"),
     .frames = 5},
    {.name = "colours that are see-through",
     .source = "type Look = struct\n  colour: $.Color\n  size: f32\nend\n"
               "fn faint(r: u8, alpha: u8) -> $.Color\n  $.rgba8(r, 7, 250, alpha)\nend\n"
               "persist a: !u8 = 252\npersist kept: !$.Color = $.rgba8(1, 2, 3, 4)\n" FRAME(
                   "  look: Look = { colour = faint(9, a), size = 8.0 }\n"
                   "  screen!.fill_rect({ position = $.vec2(3.0, 4.0), size = $.vec2(1.0, 2.0),\n"
                   "    paint = look.colour })\n"
                   "  screen!.fill_text({ text = \"see\", font = $.graphics.default_font,\n"
                   "    font_size = look.size, position = $.vec2(3.0, 4.0),\n"
                   "    anchor = $.vec2(0.0, 0.0), paint = kept })\n"
                   "  screen!.fill_sprite({ image = $.graphics.debug_image,\n"
                   "    position = $.vec2(3.0, 4.0), size = $.vec2(1.0, 2.0),\n"
                   "    paint = $.rgba8(a, 0, 1, 0), blend = $.graphics.Blend.additive })\n"
                   "  kept! = look.colour\n  a! += 1\n"),
     .frames = 3},
    {.name = "the channels of a colour, wherever it is",
     .source =
         "type Look = struct\n"
         "  size: f32\n"
         "  colour: $.Color\n"
         "end\n"
         "fn made(n: u8) -> $.Color\n"
         "  $.rgba8(n, 200, 255, 7)\n"
         "end\n"
         "fn faint(c: $.Color, alpha: u8) -> $.Color\n"
         "  $.rgba8(c.r, c.g, c.b, alpha)\n"
         "end\n"
         "fn perhaps(yes: bool) -> ?$.Color\n"
         "  return none if not yes\n"
         "  some(made(3))\n"
         "end\n"
         "fn is(c: $.Color, r: u8, g: u8, b: u8, a: u8)\n"
         "  $.assert(c.r == r and c.g == g and c.b == b and c.a == a, \"wrong\")\n"
         "end\n"
         "persist kept: !$.Color = $.rgb8(1, 128, 254)\n"
         "persist n: !u8 = 250\n"
         "frame(screen: !Target, scratch: !Scratch)\n"
         "  is(kept, 1, 128, 254, 255)\n"
         "  is(made(n), n, 200, 255, 7)\n"
         "  is(faint(kept, n), 1, 128, 254, n)\n"
         "  $.assert(made(n).r == n and kept.g == 128, \"of a call and a persist\")\n"
         "  $.assert((perhaps(true)?.b or 0) == 255, \"through ?.\")\n"
         "  $.assert((perhaps(false)?.b or 0) == 0, \"of none\")\n"
         "  looks: [2]Look = { { size = 1.0, colour = made(9) }, { size = 2.0, colour = kept } }\n"
         "  sum: usize = 0\n"
         "  for look in looks do\n"
         "    sum += look.colour.r as usize\n"
         "  end\n"
         "  $.assert(sum == 10 and looks[1].colour.b == 254, \"of a field\")\n"
         "  screen!.fill_rect({ position = $.vec2(3.0, 4.0), size = $.vec2(1.0, 2.0),\n"
         "    paint = $.rgba8(kept.b / 2, looks[0].colour.g, n, kept.a) })\n"
         "  n! += 1\n"
         "end\n",
     .frames = 3},
    {.name = "a channel overflows as any u8 does",
     .source =
         "persist c: !$.Color = $.rgb8(1, 2, 250)\n" FRAME("  c! = $.rgb8(c.r, c.g, c.b + 5)\n"),
     .frames = 2,
     .fault = "overflow"},
};

const compiled_programs programs_numbers = {items, sizeof items / sizeof items[0]};
