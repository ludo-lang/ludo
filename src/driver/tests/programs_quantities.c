/* A program's own `distinct numeric` types (ch2 3.2): sums, differences and products with a plain
   number, folded and at run time. */
#include "compiled.h"

#define TYPES                                                                                      \
    "type Metres = distinct numeric f32\n"                                                         \
    "type Depth = distinct numeric i32\n"                                                          \
    "type Ticks = distinct numeric u8\n"

static const compiled_program items[] = {
    {.name = "a quantity adds, subtracts and scales",
     .source = TYPES "const STEP: Metres = 1.5 as Metres\n"
                     "const FAR: Metres = STEP + STEP * 2.0\n"
                     "persist far: !Metres = 2.0 as Metres\n"
                     "persist depth: !Depth = -5 as Depth\n"
                     "fn both(a: Metres, b: Metres) -> Metres\n"
                     "  a + b\n"
                     "end\n"
                     "frame(screen: !Target, scratch: !Scratch)\n"
                     "  far! += STEP\n"
                     "  far! *= 2.0\n"
                     "  far! -= FAR\n"
                     "  $.assert((both(far, STEP) as f32) == 4.0, \"metres\")\n"
                     "  $.assert(both(far, STEP) > far, \"their order\")\n"
                     "  depth! = -depth - depth * 3\n"
                     "  $.assert((depth as i32) == 20, \"depth\")\n"
                     "  $.print(\"right\")\n"
                     "end\n",
     .frames = 1},
    {.name = "a quantity overflows as its base does",
     .source = TYPES "persist ticks: !Ticks = 200 as Ticks\n" FRAME("  ticks! += 56 as Ticks\n"),
     .frames = 1,
     .fault = "overflow"},
    {.name = "a quantity times too much",
     .source = TYPES "persist ticks: !Ticks = 200 as Ticks\n" FRAME("  ticks! = ticks * 2\n"),
     .frames = 1,
     .fault = "overflow"},
};

const compiled_programs programs_quantities = {items, sizeof items / sizeof items[0]};
