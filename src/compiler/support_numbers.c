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
