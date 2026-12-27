/* Arithmetic that x86-64 has no instruction for, by the function the interpreter uses. */
#include "support.h"

bool ludo_support_fmod_32(ludo_compiled *run, uint64_t *cells) {
    (void)run;
    cells[0] = ludo_f32_cell((float)ludo_float_op(
        LUDO_TYPE_F32, LUDO_TOK_PERCENT, ludo_cell_f32(cells[0]), ludo_cell_f32(cells[1])));
    return true;
}

bool ludo_support_fmod_64(ludo_compiled *run, uint64_t *cells) {
    (void)run;
    cells[0] = ludo_f64_cell(ludo_float_op(LUDO_TYPE_F64, LUDO_TOK_PERCENT, ludo_cell_f64(cells[0]),
                                           ludo_cell_f64(cells[1])));
    return true;
}

bool ludo_support_cast(ludo_compiled *run, uint64_t *cells) {
    const ludo_type_kind from = (ludo_type_kind)cells[0];
    const ludo_type_kind to = (ludo_type_kind)cells[1];
    const double number = from == LUDO_TYPE_F32   ? (double)ludo_cell_f32(cells[2])
                          : from == LUDO_TYPE_F64 ? ludo_cell_f64(cells[2])
                                                  : 0.0;
    uint64_t bits = 0;
    double converted = 0.0;
    (void)run;
    /* Whether it lost something matters to a constant only (ch2 2.9.8). */
    (void)ludo_number_cast(from, to, cells[2], number, &bits, &converted);
    cells[0] = to == LUDO_TYPE_F32   ? ludo_f32_cell((float)converted)
               : to == LUDO_TYPE_F64 ? ludo_f64_cell(converted)
                                     : bits;
    return true;
}
