/* The host's calls (ch6), from values as compiled code has them. */
#include "run.h"
#include "support.h"

bool ludo_support_screen(ludo_compiled *run, uint64_t *cells) {
    cells[0] = run->constants->screen;
    return true;
}

bool ludo_support_canvas_size(ludo_compiled *run, uint64_t *cells) {
    *(ludo_vec2 *)ludo_cell_address(cells[0]) = run->constants->canvas_size;
    return true;
}

bool ludo_support_print(ludo_compiled *run, uint64_t *cells) {
    const support_view *text = ludo_cell_address(cells[0]);
    run->host->print(run->host->context, text->items, (size_t)text->count);
    return true;
}

static ludo_paint host_paint(support_paint paint) {
    if (paint.kind == LUDO_PAINT_TEXTURE) {
        return (ludo_paint){.kind = LUDO_PAINT_TEXTURE,
                            .texture = {.image = paint.value, .mapping = LUDO_MAPPING_STRETCH}};
    }
    return (ludo_paint){.kind = LUDO_PAINT_COLOR,
                        .color = {.r = (uint8_t)(paint.value & 0xFFu),
                                  .g = (uint8_t)((paint.value >> 8u) & 0xFFu),
                                  .b = (uint8_t)((paint.value >> 16u) & 0xFFu),
                                  .a = (uint8_t)((paint.value >> 24u) & 0xFFu)}};
}

bool ludo_support_fill_rect(ludo_compiled *run, uint64_t *cells) {
    const support_rect_desc *of = ludo_cell_address(cells[1]);
    const ludo_rect_desc desc = {.position = of->position,
                                 .size = of->size,
                                 .paint = host_paint(of->paint),
                                 .blend = (ludo_blend)of->blend};
    run->host->fill_rect(run->host->context, (ludo_target_id)cells[0], &desc);
    return true;
}
