/* Whole programs that are played interpreted and compiled, and must do the same (compare.h).
   Each subject has a programs_*.c with a list; test_compiled.c plays them all. */
#ifndef LUDO_COMPILED_TESTS_H
#define LUDO_COMPILED_TESTS_H

#include <stddef.h>
#include <stdint.h>

typedef struct compiled_program {
    const char *name;
    const char *source;
    uint64_t frames;   /* 0 for one that is only top level */
    const char *fault; /* the kind it must end in, or NULL */
    const char *says;  /* a part of the record that both runs must have, as the fault's message; or
                          NULL */

    /* How many calls allocate in those frames. The program is played once more for each of them,
       with that one failing. Those of `persist` initialisers come first, and each is a fault. */
    size_t allocations;
    size_t persist_allocations;
} compiled_program;

typedef struct compiled_programs {
    const compiled_program *items;
    size_t count;
} compiled_programs;

extern const compiled_programs programs_numbers;
extern const compiled_programs programs_integers;
extern const compiled_programs programs_casts;
extern const compiled_programs programs_quantities;
extern const compiled_programs programs_faults;
extern const compiled_programs programs_functions;
extern const compiled_programs programs_globals;
extern const compiled_programs programs_loops;
extern const compiled_programs programs_structs;
extern const compiled_programs programs_enums;
extern const compiled_programs programs_arrays;
extern const compiled_programs programs_views;
extern const compiled_programs programs_values;
extern const compiled_programs programs_large;
extern const compiled_programs programs_optionals;
extern const compiled_programs programs_generics;
extern const compiled_programs programs_failures;
extern const compiled_programs programs_lists;
extern const compiled_programs programs_text;
extern const compiled_programs programs_host;

/* A program that must end in a fault of this kind, in one of its first frames. */
#define ENDS_IN(what, kind, text) {.name = what, .source = text, .frames = 9, .fault = kind}

/* A frame around some statements. */
#define FRAME(body) "frame(screen: !Target, scratch: !Scratch)\n" body "end\n"

/* Shows two f32 values to the bit: only what reaches the host is compared. */
#define SHOW(x, y)                                                                                 \
    "  screen!.fill_rect({ position = $.vec2(" x ", " y "), size = $.vec2(1.0, 1.0),\n"            \
    "                      paint = $.rgb8(1, 2, 3) })\n"

/* The same as a function, for a program that is written out: `put_at(screen!, x, y)`. */
#define PUT_AT                                                                                     \
    "fn put_at(screen: !Target, x: f32, y: f32)\n"                                                 \
    "  screen!.fill_rect({ position = $.vec2(x, y), size = $.vec2(1.0, 1.0),\n"                    \
    "                      paint = $.rgb8(1, 2, 3) })\n"                                           \
    "end\n"

/* Prints a word for a condition, which is how an integer or a bool is seen. */
#define SAY(condition, word) "  $.print(\"" word "\") if " condition "\n"

/* The same as said here: comparing two engines finds no mistake that both make. */
#define IS(value, expected) "  $.assert((" value ") == " expected ", \"wrong\")\n"

#endif
