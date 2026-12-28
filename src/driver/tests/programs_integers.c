/* Integers beyond what programs_numbers.c has: division, bits and shifts, each at the type's own
   width (ch2 8.3), and what they fault on. */
#include "compiled.h"

/* a op b, both read where nothing can work the result out ahead. */
#define WORK(type, a, operation, b, body)                                                          \
    "persist a: !" type " = " a "\npersist b: !" type " = " b "\n"                                 \
    "fn work(x: " type ", y: " type ") -> " type "\n  x " operation " y\nend\n" FRAME(body)

/* The assert is for a mistake that both engines make. */
#define GIVES(type, a, operation, b, result)                                                       \
    {.name = type " " a " " operation " " b,                                                       \
     .source = WORK(type, a, operation, b, IS("work(a, b)", result)),                              \
     .frames = 1}
#define DIVIDES(type, a, operation, b, result)                                                     \
    {.name = type " " a " " operation " " b,                                                       \
     .source = WORK(type, a, operation, b,                                                         \
                    IS("work(a, b)", result) "  a! " operation "= b\n" IS("a", result)),           \
     .frames = 1}

#define FAULTS(kind, type, a, operation, b)                                                        \
    {.name = type " " a " " operation " " b,                                                       \
     .source = WORK(type, a, operation, b, "  _ = work(a, b)\n"),                                  \
     .frames = 1,                                                                                  \
     .fault = kind}

/* Division at a type's ends. */
#define UNSIGNED(type, high, half)                                                                 \
    DIVIDES(type, high, "/", "2", half), DIVIDES(type, high, "%", "10", "5"),                      \
        DIVIDES(type, high, "/", high, "1"), DIVIDES(type, "7", "%", high, "7"),                   \
        FAULTS("divide-by-zero", type, high, "/", "0"),                                            \
        FAULTS("divide-by-zero", type, "0", "%", "0")
#define SIGNED(type, low, high)                                                                    \
    DIVIDES(type, "-7", "/", "2", "-3"), DIVIDES(type, "-7", "%", "2", "-1"),                      \
        DIVIDES(type, "7", "%", "-2", "1"), DIVIDES(type, high, "/", "-1", "-" high),              \
        DIVIDES(type, low, "/", "1", low), DIVIDES(type, low, "%", "-1", "0"),                     \
        FAULTS("divide-by-zero", type, low, "/", "0"),                                             \
        FAULTS("divide-by-zero", type, "1", "%", "0"), FAULTS("overflow", type, low, "/", "-1")

/* Bits, and shifts by the least count, the greatest and the first that is too much. top is 1 at
   the greatest. */
#define UNSIGNED_BITS(type, high, last, width, top)                                                \
    GIVES(type, "12", "&", "10", "8"), GIVES(type, "12", "|", "10", "14"),                         \
        GIVES(type, "12", "~", "10", "6"), GIVES(type, high, "~", "0", high),                      \
        GIVES(type, high, "<<", "0", high), GIVES(type, "1", "<<", last, top),                     \
        GIVES(type, high, ">>", last, "1"), GIVES(type, high, ">>", "0", high),                    \
        FAULTS("overflow", type, "0", "<<", width), FAULTS("overflow", type, "0", ">>", width),    \
        FAULTS("overflow", type, "0", ">>", high), {                                               \
        .name = type " ~x", .source = COMPLEMENTS(type, "0", high), .frames = 1                    \
    }
#define SIGNED_BITS(type, low, high, last, width)                                                  \
    GIVES(type, "-12", "&", "6", "4"), GIVES(type, "-12", "|", "6", "-10"),                        \
        GIVES(type, "-12", "~", "6", "-14"), GIVES(type, low, "|", high, "-1"),                    \
        GIVES(type, "-1", "<<", last, low), GIVES(type, "3", "<<", "4", "48"),                     \
        GIVES(type, low, ">>", last, "-1"), GIVES(type, high, ">>", last, "0"),                    \
        GIVES(type, "-7", ">>", "1", "-4"), FAULTS("overflow", type, "0", "<<", width),            \
        FAULTS("overflow", type, "0", ">>", width), FAULTS("overflow", type, "0", "<<", "-1"),     \
        FAULTS("overflow", type, "0", ">>", low), {                                                \
        .name = type " ~x", .source = COMPLEMENTS(type, low, high), .frames = 1                    \
    }
#define COMPLEMENTS(type, low, high)                                                               \
    "fn turned(x: " type ") -> " type "\n  ~x\nend\n" FRAME(                                       \
        IS("turned(" low ")", high) IS("turned(" high ")", low) IS("turned(turned(5))", "5"))

static const compiled_program items[] = {
    SIGNED("i8", "-128", "127"),
    SIGNED("i16", "-32768", "32767"),
    SIGNED("i32", "-2147483648", "2147483647"),
    SIGNED("i64", "-9223372036854775808", "9223372036854775807"),
    UNSIGNED("u8", "255", "127"),
    UNSIGNED("u16", "65535", "32767"),
    UNSIGNED("u32", "4294967295", "2147483647"),
    UNSIGNED("u64", "18446744073709551615", "9223372036854775807"),
    UNSIGNED("usize", "18446744073709551615", "9223372036854775807"),

    SIGNED_BITS("i8", "-128", "127", "7", "8"),
    SIGNED_BITS("i16", "-32768", "32767", "15", "16"),
    SIGNED_BITS("i32", "-2147483648", "2147483647", "31", "32"),
    SIGNED_BITS("i64", "-9223372036854775808", "9223372036854775807", "63", "64"),
    UNSIGNED_BITS("u8", "255", "7", "8", "128"),
    UNSIGNED_BITS("u16", "65535", "15", "16", "32768"),
    UNSIGNED_BITS("u32", "4294967295", "31", "32", "2147483648"),
    UNSIGNED_BITS("u64", "18446744073709551615", "63", "64", "9223372036854775808"),
    UNSIGNED_BITS("usize", "18446744073709551615", "63", "64", "9223372036854775808"),
    /* The bits that do not fit are dropped, at every width (ch2 8.3.1). */
    GIVES("i8", "64", "<<", "1", "-128"),
    GIVES("i8", "127", "<<", "2", "-4"),
    GIVES("i16", "-32768", "<<", "1", "0"),
    GIVES("i16", "20000", "<<", "3", "28928"),
    GIVES("i32", "1", "<<", "31", "-2147483648"),
    GIVES("i32", "2147483647", "<<", "1", "-2"),
    GIVES("i64", "9223372036854775807", "<<", "1", "-2"),
    GIVES("i64", "1", "<<", "63", "-9223372036854775808"),
    GIVES("u8", "200", "<<", "1", "144"),
    GIVES("u16", "2", "<<", "15", "0"),
    GIVES("u32", "4294967295", "<<", "31", "2147483648"),
    GIVES("u64", "18446744073709551615", "<<", "1", "18446744073709551614"),
    GIVES("usize", "3", "<<", "63", "9223372036854775808"),

    {.name = "xorshift32",
     .source = "persist x: !u32 = 2463534242\n" FRAME(
         "  x! = x ~ (x << 13)\n  x! = x ~ (x >> 17)\n"
         "  x! = x ~ (x << 5)\n  $.assert(x == 723471715, \"Marsaglia's first\")\n"
         "  $.print(\"right\")\n"),
     .frames = 1},
};

const compiled_programs programs_integers = {items, sizeof items / sizeof items[0]};
