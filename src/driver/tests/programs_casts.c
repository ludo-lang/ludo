/* Casts (ch2 2.9). None of them faults. */
#include "compiled.h"

/* x as to, where x is read from memory. */
#define CAST(from, to, value)                                                                      \
    "persist x: !" from " = " value "\nfn turned(x: " from ") -> " to "\n  x as " to "\nend\n"
#define GIVES(from, to, value, result)                                                             \
    {.name = from " " value " as " to,                                                             \
     .source = CAST(from, to, value) FRAME(IS("turned(x)", result)),                               \
     .frames = 1}
/* A float is shown to the bit, a NaN too. */
#define SHOWS(from, value)                                                                         \
    {.name = from " " value " as f32, f64 and back",                                               \
     .source = CAST(from, "f32", value) "fn wide(x: " from ") -> f64\n  x as f64\nend\n" FRAME(    \
         SHOW("turned(x)", "wide(x) as f32")                                                       \
             SHOW("(wide(x) * 3.0) as f32", "(wide(x) - turned(x) as f64) as f32")),               \
     .frames = 1}

/* A float to each type of integer. */
#define TO_INTEGERS(from, value, i8, i16, i32, i64, u8, u16, u32, u64)                             \
    {.name = from " " value " to integers",                                                        \
     .source = "persist x: !" from " = " value                                                     \
               "\n" FRAME(IS("x as i8", i8) IS("x as i16", i16) IS("x as i32", i32)                \
                              IS("x as i64", i64) IS("x as u8", u8) IS("x as u16", u16)            \
                                  IS("x as u32", u32) IS("x as u64", u64) IS("x as usize", u64)),  \
     .frames = 1}
#define LOW_64 "-9223372036854775808"
#define HIGH_64 "9223372036854775807"
#define HIGH_U64 "18446744073709551615"
#define TO_LARGEST(from, value)                                                                    \
    TO_INTEGERS(from, value, "127", "32767", "2147483647", HIGH_64, "255", "65535", "4294967295",  \
                HIGH_U64)
#define TO_LEAST(from, value)                                                                      \
    TO_INTEGERS(from, value, "-128", "-32768", "-2147483648", LOW_64, "0", "0", "0", "0")
#define TO_ZERO(from, value) TO_INTEGERS(from, value, "0", "0", "0", "0", "0", "0", "0", "0")

static const compiled_program items[] = {
    /* 2.9.1: cut or extended to the width, under the source's sign and then the target's. */
    GIVES("u32", "u8", "300", "44"),
    GIVES("i32", "u8", "-1", "255"),
    GIVES("u8", "i8", "200", "-56"),
    GIVES("u32", "i32", "4294967295", "-1"),
    GIVES("i8", "i64", "-5", "-5"),
    GIVES("i8", "u64", "-1", HIGH_U64),
    GIVES("i8", "u16", "-1", "65535"),
    GIVES("i16", "u32", "-2", "4294967294"),
    GIVES("u8", "i64", "255", "255"),
    GIVES("u32", "u64", "4294967295", "4294967295"),
    GIVES("u32", "i64", "4294967295", "4294967295"),
    GIVES("i64", "i32", "4294967297", "1"),
    GIVES("i64", "i16", "98304", "-32768"),
    GIVES("u64", "i64", HIGH_U64, "-1"),
    GIVES("i64", "usize", LOW_64, "9223372036854775808"),
    GIVES("usize", "u64", "7", "7"),
    GIVES("u64", "u16", "65537", "1"),
    GIVES("i32", "i32", "-9", "-9"),

    /* 2.9.2: toward zero, held to the target's range, and a NaN is 0. */
    TO_INTEGERS("f32", "2.75", "2", "2", "2", "2", "2", "2", "2", "2"),
    TO_INTEGERS("f64", "-2.75", "-2", "-2", "-2", "-2", "0", "0", "0", "0"),
    TO_INTEGERS("f32", "128.0", "127", "128", "128", "128", "128", "128", "128", "128"),
    TO_INTEGERS("f64", "-129.0", "-128", "-129", "-129", "-129", "0", "0", "0", "0"),
    TO_INTEGERS("f64", "4294967295.5", "127", "32767", "2147483647", "4294967295", "255", "65535",
                "4294967295", "4294967295"),
    TO_INTEGERS("f64", "9223372036854775808.0", "127", "32767", "2147483647", HIGH_64, "255",
                "65535", "4294967295", "9223372036854775808"),
    TO_INTEGERS("f32", "-2147483648.0", "-128", "-32768", "-2147483648", "-2147483648", "0", "0",
                "0", "0"),
    TO_LARGEST("f32", "1e30"),
    TO_LARGEST("f64", "1.0 / 0.0"),
    TO_LEAST("f64", "-1e300"),
    TO_LEAST("f32", "-1.0 / 0.0"),
    TO_ZERO("f32", "0.0 / 0.0"),
    TO_ZERO("f64", "-(0.0 / 0.0)"),
    TO_ZERO("f32", "-0.0"),
    TO_ZERO("f64", "-0.99"),

    /* 2.9.3: rounded once, ties to even. The f64 between would round these twice. */
    SHOWS("i8", "-128"),
    SHOWS("i16", "-32768"),
    SHOWS("i32", "16777217"),
    SHOWS("i32", "-2147483648"),
    SHOWS("i64", "9007199254740993"),
    SHOWS("i64", "4611686293305294849"),
    SHOWS("i64", LOW_64),
    SHOWS("u8", "255"),
    SHOWS("u16", "65535"),
    SHOWS("u32", "4294967295"),
    SHOWS("u64", "9223372586610589697"),
    SHOWS("u64", HIGH_U64),
    SHOWS("usize", "9223372036854775809"),
    GIVES("i64", "f64", "9007199254740993", "9007199254740992.0"),
#ifndef LUDO_UNDER_VALGRIND /* which does round them twice: its cvtsi2ss goes through an f64 */
    GIVES("u64", "f32", "9223372586610589697", "9223373136366403584.0"),
#endif
    GIVES("u64", "f64", HIGH_U64, "18446744073709551616.0"),

    /* 2.9.4 */
    SHOWS("f32", "0.1"),
    SHOWS("f64", "0.1"),
    SHOWS("f64", "1e300"),
    SHOWS("f64", "-1e-300"),
    SHOWS("f64", "0.0 / 0.0"),
    SHOWS("f32", "-(0.0 / 0.0)"),
    SHOWS("f64", "-1.0 / 0.0"),

    /* 2.9.5, and ch1 3.2.2: a literal under a cast has the target's type. */
    {.name = "distinct types",
     .source = "type Metres = distinct f32\ntype Id = distinct u16\ntype At = distinct $.vec2\n"
               "persist far: !Metres = 1.5 as Metres\npersist id: !Id = 7 as Id\n" FRAME(
                   "  far! = (far as f32 + 2.0) as Metres\n  at := $.vec2(3.0, 4.0) as At\n  back "
                   ":= at as $.vec2\n"
                   "  n := id as u16\n  $.assert(n == 7, \"the base's bits\")\n" SHOW("far as f32",
                                                                                      "back.y")),
     .frames = 2},
    {.name = "in a generic function",
     .source = "fn kept[T](x: T) -> T\n  x as T\nend\n" FRAME(
         "  a: f32 = 1.5\n  b: i8 = -3\n" IS("kept(a)", "1.5") IS("kept(b)", "-3")),
     .frames = 1},
};

const compiled_programs programs_casts = {items, sizeof items / sizeof items[0]};
