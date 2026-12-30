/* Faults of each kind that a program without containers can end in, and their reports
   (ch5 6.5.1): deep in calls, at top level, and with a message worked out first. */
#include "compiled.h"

/* outer calls middle, which calls inner(n), for one turn that plays and one that faults. */
#define DEEP(inner)                                                                                \
    "persist n: !i32 = 2\npersist at: !$.vec2 = $.vec2(1.0, 2.0)\n"                                \
    "fn inner(n: i32) -> i32\n" inner "end\n"                                                      \
    "fn middle(n: i32) -> i32\n  before := inner(n + 1)\n  before + inner(n)\nend\n"               \
    "fn outer(n: i32)\n  _ = middle(n)\nend\n" FRAME(SHOW("at.x", "at.y") "  n! -= 1\n"            \
                                                                          "  outer(n)\n")

static const compiled_program items[] = {
    ENDS_IN("an assert a few calls deep", "assert",
            DEEP("  $.assert(n * 2 > 0 and true, \"n is more than nothing\")\n  n\n")),
    ENDS_IN("a panic a few calls deep", "panic",
            DEEP("  $.panic(\"nothing is left\") if n == 0\n  n\n")),
    ENDS_IN("a division by zero a few calls deep", "divide-by-zero", DEEP("  100 / n\n")),
    ENDS_IN("an overflow a few calls deep", "overflow", DEEP("  -2147483647 - 2 + n\n")),
    ENDS_IN("an assert at top level", "assert",
            "persist n: !i32 = 5\n$.print(\"up\")\n$.assert(n == 5, \"holds\")\n"
            "$.assert(n == 6, \"does not\")\n" FRAME("")),
    ENDS_IN("a panic at top level", "panic",
            "fn give_up()\n  $.panic(\"no\")\nend\ngive_up()\npersist n: !i32 = 5\n" FRAME("")),
    ENDS_IN("a division by zero in a persist's initialiser", "divide-by-zero",
            "fn half(n: i32, by: i32) -> i32\n  n / by\nend\n"
            "persist n: !i32 = half(4, 0)\n" FRAME("")),
    ENDS_IN("a compound division by zero", "divide-by-zero",
            "persist n: !u8 = 7\npersist by: !u8 = 1\n" FRAME("  n! %= by\n  by! -= 1\n")),
    ENDS_IN("an overflow at top level", "overflow", "persist n: !u32 = 0\nn! -= 1\n" FRAME("")),
    {.name = "an assert that holds",
     .source = "fn said(it: bool) -> bool\n  $.print(\"asked\")\n  it\nend\n"
               "fn word() -> string\n  $.print(\"word\")\n  \"why\"\nend\n" FRAME(
                   "  $.assert(said(true), word())\n  $.assert(said(true), \"why\")\n"),
     .frames = 2},
    ENDS_IN(
        "a message is worked out before the condition is looked at", "assert",
        "fn word() -> string\n  $.print(\"word\")\n  \"caf\\u{e9}\\n\\\"quoted\\\"\"\nend\n" FRAME(
            "  $.assert(false, word())\n")),
    ENDS_IN("a message from a parameter", "panic",
            "const WHY: string = \"handed on\"\n"
            "fn stop(why: string)\n  $.panic(why)\nend\n" FRAME("  stop(WHY)\n")),
    ENDS_IN("an empty message", "panic", FRAME("  $.panic(\"\")\n")),
    ENDS_IN("a message with a zero in it", "panic",
            "fn why() -> string\n  \"a\\u{0}b\"\nend\n" FRAME("  $.panic(why())\n")),
    ENDS_IN("a message built in a buffer of the function that faults", "assert",
            "persist n: !i32 = 2\n"
            "fn check(n: i32)\n  room: ![40]u8 = { [_] = 0 }\n"
            "  $.assert(n > 0, format(room!, \"expected more than {}, got {}\", 0 as i32, n))\n"
            "end\n" FRAME("  n! -= 1\n  check(n)\n")),
    ENDS_IN("a message built at top level", "panic",
            "room: ![40]u8 = { [_] = 0 }\n$.panic(format(room!, \"{}\", 1.5 as f32))\n" FRAME("")),
    {.name = "a built message is evaluated also when the assert holds",
     .source = "fn said(room: ![]u8) -> []u8\n  $.print(\"said\")\n  format(room!, \"no\")\nend\n"
               "frame(screen: !Target, scratch: !Scratch)\n  room: ![4]u8 = { [_] = 0 }\n"
               "  $.assert(true, said(room!))\n  $.print(room![0..<2])\nend\n",
     .frames = 2},
    ENDS_IN("a message as long as a report keeps", "panic",
            FRAME("  room: [512]u8 = { [_] = 97 }\n  $.panic(room)\n")),
    ENDS_IN("a message whose cut falls inside a character", "panic",
            FRAME("  room: ![513]u8 = { [_] = 97 }\n  room![511] = 195\n  room![512] = 169\n"
                  "  $.panic(room)\n")),
    ENDS_IN("a message in a List, with bytes that are no text", "panic",
            FRAME("  bytes: !List[u8] = List.from(scratch!, { 97, 255, 226, 130, 98, 195 }) "
                  "rescue return\n  $.panic(bytes)\n")),
    ENDS_IN("an empty view as a message", "panic",
            FRAME("  room: [4]u8 = { [_] = 97 }\n  $.panic(room[0..<0])\n")),
    ENDS_IN("a fault in an assert's condition is its own", "divide-by-zero",
            "persist n: !i32 = 0\n" FRAME("  $.assert(4 / n == 0, \"never\")\n")),
    ENDS_IN("a panic is where a function ends", "panic",
            "fn pick(n: i32) -> i32\n  if n == 1 then\n    return 5\n  else\n"
            "    $.panic(\"not one\")\n  end\nend\n"
            "fn none(n: i32) -> $.vec2\n  $.print(\"none\")\n  $.panic(\"none\")\nend\n" FRAME(
                "  _ = pick(1)\n  _ = none(pick(1))\n")),
    ENDS_IN("generic calls in the chain", "panic",
            "fn stop[T](x: T, n: i32) -> T\n  $.panic(\"at the end\") if n == 0\n"
            "  stop(x, n - 1)\nend\n" FRAME("  v := $.vec2(1.0, 2.0)\n  n: i64 = 7\n"
                                            "  _ = stop(n, 0) if v.x > 1.5\n"
                                            "  _ = stop(v, 3)\n")),
    ENDS_IN("a function that calls itself without an end", "call-depth",
            "persist n: !i32 = 2\nfn on(n: i32) -> i32\n  on(n) + 1\nend\n" FRAME(
                "  n! -= 1\n  $.print(\"turn\")\n  _ = on(n) if n == 0\n")),
    ENDS_IN("two functions that call each other without an end", "call-depth",
            "fn ping(n: i32) -> i32\n  pong(n)\nend\nfn pong(n: i32) -> i32\n  if n > 0 then\n"
            "    return ping(n)\n  end\n  0\nend\n"
            "fn begin(n: i32) -> i32\n  ping(n)\nend\n" FRAME("  _ = begin(1)\n")),
    ENDS_IN("calls of a function value without an end", "call-depth",
            "fn again(of: fn(i32) -> i32, n: i32) -> i32\n  of(n)\nend\n"
            "fn on(n: i32) -> i32\n  again(on, n)\nend\n" FRAME("  _ = on(1)\n")),
    ENDS_IN("generic calls without an end", "call-depth",
            "fn on[T](x: T) -> T\n  on(x)\nend\n" FRAME("  _ = on($.vec2(1.0, 2.0))\n")),
    ENDS_IN("calls without an end in a persist's initialiser", "call-depth",
            "fn on(n: i32) -> i32\n  on(n) + 1\nend\npersist n: !i32 = on(1)\n" FRAME("")),
    {.name = "a recursion that is deep, and ends",
     .source = "fn sum(n: i32) -> i32\n  if n == 0 then\n    return 0\n  end\n"
               "  sum(n - 1) + n\nend\n" FRAME("  $.assert(sum(500) == 125250, \"wrong\")\n"),
     .frames = 2},
};

const compiled_programs programs_faults = {items, sizeof items / sizeof items[0]};
