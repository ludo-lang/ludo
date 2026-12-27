/* Text (ch2 17): `format`, a TextBuf's methods and `chars()`, by the functions that the
   interpreter uses. */
#include "interp/text.h"
#include "run.h"

/* A `format` in a hole of another begins after what the outer one has so far, and ends before the
   outer one goes on. */
bool ludo_support_text_begin(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->text.count;
    return true;
}

static bool added(ludo_compiled *run, bool fits) {
    if (!fits) {
        run->status = LUDO_INTERP_OUT_OF_MEMORY;
    }
    return fits;
}

bool ludo_support_text_add(ludo_compiled *run, uint64_t *cells) {
    return added(run, ludo_text_add(&run->text, ludo_cell_address(cells[0]), (size_t)cells[1]));
}

bool ludo_support_text_add_text(ludo_compiled *run, uint64_t *cells) {
    const support_view *text = ludo_cell_address(cells[0]);
    return added(run, ludo_text_add_text(&run->text, text->items, (size_t)text->count));
}

bool ludo_support_text_add_value(ludo_compiled *run, uint64_t *cells) {
    const ludo_type_kind kind = (ludo_type_kind)cells[0];
    const double number = kind == LUDO_TYPE_F32   ? (double)ludo_cell_f32(cells[1])
                          : kind == LUDO_TYPE_F64 ? ludo_cell_f64(cells[1])
                                                  : 0.0;
    return added(run, ludo_text_add_value(&run->text, kind, cells[1], number));
}

/* Whole characters or nothing (ch2 17.5, 17.6.1). How many bytes that were. */
static uint64_t write_text(uint8_t *to, uint64_t room, const uint8_t *text, size_t count) {
    const size_t fits = ludo_text_fit(text, count, (size_t)room);
    if (fits != 0) {
        memmove(to, text, fits);
    }
    return fits;
}

bool ludo_support_text_end(ludo_compiled *run, uint64_t *cells) {
    const size_t begin = (size_t)cells[0];
    const support_view *to = ludo_cell_address(cells[1]);
    support_view *out = ludo_cell_address(cells[2]);
    const uint8_t *text = run->text.bytes != NULL ? run->text.bytes + begin : NULL;
    uint8_t *items = ludo_cell_address((uint64_t)(uintptr_t)to->items);
    const uint64_t count = write_text(items, to->count, text, run->text.count - begin);
    *out = (support_view){.items = items, .count = count};
    run->text.count = begin;
    return true;
}

bool ludo_support_text_append(ludo_compiled *run, uint64_t *cells) {
    uint64_t *length = ludo_cell_address(cells[2]);
    const support_view *text = ludo_cell_address(cells[3]);
    uint8_t *bytes = ludo_cell_address(cells[0]);
    (void)run;
    *length += write_text(bytes + *length, cells[1] - *length, text->items, (size_t)text->count);
    return true;
}

bool ludo_support_next_char(ludo_compiled *run, uint64_t *cells) {
    const support_view *text = ludo_cell_address(cells[0]);
    uint64_t *cursor = ludo_cell_address(cells[1]);
    size_t at = (size_t)*cursor;
    (void)run;
    cells[0] = ludo_utf8_decode(text->items, (size_t)text->count, &at);
    *cursor = at;
    return true;
}

bool ludo_support_zero_bytes(ludo_compiled *run, uint64_t *cells) {
    (void)run;
    memset(ludo_cell_address(cells[0]), 0, (size_t)cells[1]);
    return true;
}
