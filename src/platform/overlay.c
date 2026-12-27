/* What the runner says over the picture (#244). It is laid out in device pixels, so that it can
   be read at any size of window and any render scale, and it is opaque, so that it can be read
   over any game. */
#include "platform.h"

/* In font pixels. */
enum {
    GLYPH = 8,
    ROW = 11,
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

/* How large a pixel of the font is in device pixels: 80 characters across the canvas from a
   width of 640, and never less than a pixel, or than the desktop asks of text. */
static int font_pixel(const ludo_platform *p, const platform_view *view) {
    const int fitted = (int)SDL_roundf(view->scale.x * 2.0f);
    const int desktop = (int)SDL_roundf(SDL_GetWindowDisplayScale(p->window));
    return SDL_max(SDL_max(fitted, desktop), 1);
}

/* A line as it is shown: `text` from a character on, with the mark before it or behind it. */
typedef struct shown_line {
    const char *text;
    size_t length; /* bytes */
    int characters;
    bool cut_before;
    bool cut_behind;
} shown_line;

static shown_line cut(const ludo_overlay_line *line, int columns) {
    const int all = (int)SDL_utf8strlen(line->text);
    shown_line out = {.text = line->text, .length = SDL_strlen(line->text), .characters = all};
    if (all <= columns) {
        return out;
    }
    const int kept = SDL_max(columns - CUT_LENGTH, 0);
    const char *at = line->text;
    size_t left = out.length;
    for (int i = 0; i < (line->keep_end ? all - kept : kept); i++) {
        (void)SDL_StepUTF8(&at, &left);
    }
    out.characters = kept;
    out.cut_before = line->keep_end;
    out.cut_behind = !line->keep_end;
    if (line->keep_end) {
        out.text = at;
        out.length = left;
    } else {
        out.length -= left;
    }
    return out;
}

static int columns_of(const shown_line *line) {
    return line->characters + (line->cut_before || line->cut_behind ? CUT_LENGTH : 0);
}

static void draw_line(ludo_platform *p, const shown_line *line, SDL_Point at, int size,
                      SDL_Color color) {
    const SDL_FPoint glyph = {(float)size, (float)size};
    const int text = at.x + (line->cut_before ? CUT_LENGTH * size : 0);
    const int mark = line->cut_before ? at.x : text + line->characters * size;
    ludo_draw_glyphs(p, line->text, line->length, (SDL_FPoint){(float)text, (float)at.y}, glyph,
                     color, SDL_BLENDMODE_BLEND);
    if (line->cut_before || line->cut_behind) {
        ludo_draw_glyphs(p, CUT, CUT_LENGTH, (SDL_FPoint){(float)mark, (float)at.y}, glyph, color,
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
    const int row = ROW * pixel;
    const int size = GLYPH * pixel;
    const int around = 2 * (MARGIN + EDGE + PADDING) * pixel;
    const int columns = (view->right - view->left - around) / size;
    const int rows = (view->bottom - view->top - around + row - size) / row;
    const int count = (int)SDL_min(overlay->count, (size_t)SDL_max(rows, 0));
    if (columns <= CUT_LENGTH || count == 0) {
        return; /* no room for a letter */
    }
    int widest = 0;
    for (int i = 0; i < count; i++) {
        const shown_line line = cut(&overlay->lines[i], columns);
        widest = SDL_max(widest, columns_of(&line));
    }
    const int edge = EDGE * pixel;
    const int padding = PADDING * pixel;
    const SDL_Rect outside = {view->left + MARGIN * pixel, view->top + MARGIN * pixel,
                              widest * size + 2 * (padding + edge),
                              count * row - (row - size) + 2 * (padding + edge)};
    const SDL_Rect inside = {outside.x + edge, outside.y + edge, outside.w - 2 * edge,
                             outside.h - 2 * edge};
    fill(p->renderer, outside, EDGE_COLOR);
    fill(p->renderer, inside, PANEL_COLOR);
    for (int i = 0; i < count; i++) {
        const shown_line line = cut(&overlay->lines[i], columns);
        draw_line(p, &line, (SDL_Point){inside.x + padding, inside.y + padding + i * row}, size,
                  i == 0 ? HEADING_COLOR : TEXT_COLOR);
    }
}
