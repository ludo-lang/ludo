/* What the runner says over the picture (#244, #250). It is laid out in device pixels, so that it
   can be read at any size of window and any render scale, and it is opaque, so that it can be read
   over any game. */
#include "platform.h"

/* In font pixels. */
enum {
    MARGIN = 2, /* from the canvas's edges */
    EDGE = 1,   /* the frame around the panel, which a dark game needs */
    PADDING = 3
};

static const SDL_Color EDGE_COLOR = {224, 72, 64, 255};
static const SDL_Color PANEL_COLOR = {24, 24, 32, 255};
static const SDL_Color HEADING_COLOR = {255, 208, 128, 255};
static const SDL_Color TEXT_COLOR = {255, 255, 255, 255};

static const char CUT[] = "...";
enum { CUT_LENGTH = sizeof CUT - 1 };

/* How large a pixel of the font is in device pixels: 106 characters across the canvas from
   a width of 640, and never less than a pixel, or than the desktop asks of text. */
static int font_pixel(const ludo_platform *p, const platform_view *view) {
    const int fitted = (int)SDL_roundf(view->scale.x * 2.0f);
    const int desktop = (int)SDL_roundf(SDL_GetWindowDisplayScale(p->window));
    return SDL_max(SDL_max(fitted, desktop), 1);
}

/* A row as it is shown: a part of a line's text, with the mark before it or behind it. */
typedef struct shown_row {
    const char *text;
    size_t length; /* bytes */
    int characters;
    bool cut_before;
    bool cut_behind;
    bool heading;
} shown_row;

/* At 1.5 device pixels to a unit of the canvas, just before the letters grow, there is room for
   44. */
enum { ROWS_MAX = 64 };

/* So many characters on, or to the end. */
static const char *step(const char *text, int characters) {
    size_t left = SDL_strlen(text);
    for (int i = 0; i < characters && left != 0; i++) {
        (void)SDL_StepUTF8(&text, &left);
    }
    return text;
}

static shown_row cut(const char *text, bool keep_end, int columns) {
    const int all = (int)SDL_utf8strlen(text);
    if (all <= columns) {
        return (shown_row){.text = text, .length = SDL_strlen(text), .characters = all};
    }
    const int kept = SDL_max(columns - CUT_LENGTH, 0);
    const char *from = keep_end ? step(text, all - kept) : text;
    const char *to = keep_end ? from + SDL_strlen(from) : step(text, kept);
    return (shown_row){.text = from,
                       .length = (size_t)(to - from),
                       .characters = kept,
                       .cut_before = keep_end,
                       .cut_behind = !keep_end};
}

/* The first row of a text, and *rest is what goes under it, or NULL. A row ends at a newline, or
   at the last space it has room for; a word that is longer than a row is broken. */
static shown_row wrap(const char *text, int columns, const char **rest) {
    const char *end = text;
    const char *space = NULL;
    size_t left = SDL_strlen(text);
    for (int i = 0; i < columns && left != 0 && *end != '\n'; i++) {
        space = *end == ' ' && i != 0 ? end : space;
        (void)SDL_StepUTF8(&end, &left);
    }
    *rest = NULL;
    if (*end == '\n' || *end == ' ') {
        *rest = end + 1;
    } else if (*end != '\0') {
        end = space != NULL ? space : end;
        *rest = space != NULL ? space + 1 : end;
    }
    const size_t length = (size_t)(end - text);
    return (shown_row){
        .text = text, .length = length, .characters = (int)SDL_utf8strnlen(text, length)};
}

/* A row of a line, and *rest is what goes under it, or NULL. */
static shown_row row_of(const ludo_overlay_line *line, const char *text, int columns,
                        const char **rest) {
    *rest = NULL;
    if (line->fit == LUDO_OVERLAY_CUT_START) {
        return cut(text, true, columns);
    }
    const bool is_last = line->fit == LUDO_OVERLAY_TWO_ROWS && text != line->text;
    return is_last ? cut(text, false, columns) : wrap(text, columns, rest);
}

/* The rows there is room for. If that is not all of them, the last one says so. */
static int lay_out(const ludo_overlay *overlay, int columns, int room, shown_row *rows) {
    int count = 0;
    for (size_t i = 0; i < overlay->count; i++) {
        const ludo_overlay_line *line = &overlay->lines[i];
        for (const char *text = line->text; text != NULL;) {
            if (count == room) {
                rows[count - 1] = cut("... the rest is in the terminal", false, columns);
                return count;
            }
            const char *rest = NULL;
            rows[count] = row_of(line, text, columns, &rest);
            rows[count++].heading = line->heading;
            text = rest;
        }
    }
    return count;
}

static int columns_of(const shown_row *row) {
    return row->characters + (row->cut_before || row->cut_behind ? CUT_LENGTH : 0);
}

static void draw_row(ludo_platform *p, const shown_row *row, SDL_Point at, int pixel) {
    const int advance = LUDO_FONT_ADVANCE * pixel;
    const SDL_FPoint right = {(float)advance, 0.0f};
    const SDL_FPoint down = {0.0f, (float)(LUDO_FONT_LINE * pixel)};
    const SDL_Color color = row->heading ? HEADING_COLOR : TEXT_COLOR;
    const int text = at.x + (row->cut_before ? CUT_LENGTH * advance : 0);
    const int mark = row->cut_before ? at.x : text + row->characters * advance;
    ludo_draw_glyphs(p, (const uint8_t *)row->text, row->length,
                     (SDL_FPoint){(float)text, (float)at.y}, right, down, pixel, color,
                     SDL_BLENDMODE_BLEND);
    if (row->cut_before || row->cut_behind) {
        ludo_draw_glyphs(p, (const uint8_t *)CUT, CUT_LENGTH,
                         (SDL_FPoint){(float)mark, (float)at.y}, right, down, pixel, color,
                         SDL_BLENDMODE_BLEND);
    }
}

static void fill(SDL_Renderer *renderer, SDL_Rect rect, SDL_Color color) {
    SDL_FRect area;
    SDL_RectToFRect(&rect, &area);
    (void)SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    (void)SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    (void)SDL_RenderFillRect(renderer, &area);
}

void ludo_overlay_draw(ludo_platform *p, const platform_view *view, const ludo_overlay *overlay) {
    const int pixel = font_pixel(p, view);
    const int row = LUDO_FONT_LINE * pixel;
    const int advance = LUDO_FONT_ADVANCE * pixel;
    const int around = 2 * (MARGIN + EDGE + PADDING) * pixel;
    const int columns = (view->right - view->left - around) / advance;
    const int room = (view->bottom - view->top - around) / row;
    if (columns <= CUT_LENGTH || room <= 0 || overlay->count == 0) {
        return; /* no room for a letter */
    }
    shown_row rows[ROWS_MAX];
    const int count = lay_out(overlay, columns, SDL_min(room, ROWS_MAX), rows);
    int widest = 0;
    for (int i = 0; i < count; i++) {
        widest = SDL_max(widest, columns_of(&rows[i]));
    }
    const int edge = EDGE * pixel;
    const int padding = PADDING * pixel;
    const SDL_Rect outside = {view->left + MARGIN * pixel, view->top + MARGIN * pixel,
                              widest * advance + 2 * (padding + edge),
                              count * row + 2 * (padding + edge)};
    const SDL_Rect inside = {outside.x + edge, outside.y + edge, outside.w - 2 * edge,
                             outside.h - 2 * edge};
    fill(p->renderer, outside, EDGE_COLOR);
    fill(p->renderer, inside, PANEL_COLOR);
    for (int i = 0; i < count; i++) {
        draw_row(p, &rows[i], (SDL_Point){inside.x + padding, inside.y + padding + i * row}, pixel);
    }
}
