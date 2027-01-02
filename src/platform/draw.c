/* $.graphics and the render scale (ch6 4, 7), on SDL's 2D API.
 *
 * Shapes are turned into whole device pixels here: a pixel belongs to a shape
 * when its centre does. crisp asks for exactly that (ch6 4.2.2), and every SDL
 * renderer then agrees on it. Sprites and glyphs are textured quads, which the
 * renderer covers by the same rule. */
#include "platform.h"

#include <math.h>

/* ---- The view -------------------------------------------------------------------- */

/* The first pixel whose centre is not before `edge`, within [low, high]. A span
   between two edges is then half-open. NaN is `low`. */
static int pixel(float edge, int low, int high) {
    if (!(edge > (float)low)) {
        return low;
    }
    if (edge >= (float)high) {
        return high;
    }
    return (int)ceilf(edge - 0.5f);
}

/* One k, centred. */
platform_view ludo_draw_window_view(const ludo_platform *p) {
    float width = (float)p->output_width;
    float height = (float)p->output_height;
    float k = SDL_min(width / LUDO_CANVAS_WIDTH, height / LUDO_CANVAS_HEIGHT);
    platform_view view = {.size = {LUDO_CANVAS_WIDTH, LUDO_CANVAS_HEIGHT},
                          .scale = {k, k},
                          .origin = {roundf((width - k * LUDO_CANVAS_WIDTH) / 2.0f),
                                     roundf((height - k * LUDO_CANVAS_HEIGHT) / 2.0f)}};
    view.left = pixel(view.origin.x, 0, p->output_width);
    view.top = pixel(view.origin.y, 0, p->output_height);
    view.right = pixel(view.origin.x + k * LUDO_CANVAS_WIDTH, 0, p->output_width);
    view.bottom = pixel(view.origin.y + k * LUDO_CANVAS_HEIGHT, 0, p->output_height);
    return view;
}

/* A target's pixels are whole, so its two scales can differ by a fraction of
   one. The stretch back onto the canvas rect takes that out again. */
static platform_view raster_view(const platform_view *window, float render_scale) {
    float width = roundf(window->scale.x * render_scale * LUDO_CANVAS_WIDTH);
    float height = roundf(window->scale.y * render_scale * LUDO_CANVAS_HEIGHT);
    width = SDL_max(width, 1.0f);
    height = SDL_max(height, 1.0f);
    return (platform_view){.size = window->size,
                           .scale = {width / LUDO_CANVAS_WIDTH, height / LUDO_CANVAS_HEIGHT},
                           .right = (int)width,
                           .bottom = (int)height};
}

static void clip_to(SDL_Renderer *renderer, const platform_view *view) {
    SDL_Rect clip = {view->left, view->top, view->right - view->left, view->bottom - view->top};
    (void)SDL_SetRenderClipRect(renderer, &clip);
}

static void clear(SDL_Renderer *renderer, uint8_t alpha) {
    (void)SDL_SetRenderDrawColor(renderer, 0, 0, 0, alpha);
    (void)SDL_RenderClear(renderer);
}

/* Makes it as large as the view needs, and the target. At a scale of 1 the pixels are the
   window's own, with the bars, so that it is copied and not scaled. */
static bool raster_ready(ludo_platform *p, bool scaled) {
    platform_picture *raster = &p->raster;
    const platform_view *view = &p->view;
    const int width = scaled ? view->right : p->output_width;
    const int height = scaled ? view->bottom : p->output_height;
    if (raster->pixels != NULL && (raster->pixels->w != width || raster->pixels->h != height)) {
        SDL_DestroyTexture(raster->pixels);
        raster->pixels = NULL;
    }
    if (raster->pixels == NULL) {
        raster->pixels = SDL_CreateTexture(p->renderer, SDL_PIXELFORMAT_RGBA32,
                                           SDL_TEXTUREACCESS_TARGET, width, height);
    }
    raster->canvas = (SDL_FRect){view->origin.x, view->origin.y, view->scale.x * LUDO_CANVAS_WIDTH,
                                 view->scale.y * LUDO_CANVAS_HEIGHT};
    return raster->pixels != NULL && SDL_SetTextureBlendMode(raster->pixels, SDL_BLENDMODE_NONE) &&
           SDL_SetTextureScaleMode(raster->pixels, scaled ? SDL_SCALEMODE_LINEAR /* ch6 7.14 */
                                                          : SDL_SCALEMODE_NEAREST) &&
           SDL_SetRenderTarget(p->renderer, raster->pixels);
}

static void drop(platform_picture *picture) {
    SDL_DestroyTexture(picture->pixels);
    *picture = (platform_picture){0};
}

/* ---- The camera ------------------------------------------------------------------- */

static void look(ludo_platform *p, const ludo_camera *camera) {
    const platform_view *view = &p->view;
    const double zoom = (double)camera->zoom;
    const double cosine = cos((double)camera->angle);
    const double sine = sin((double)camera->angle);
    const double x = (double)camera->position.x;
    const double y = (double)camera->position.y;
    /* Where ch6 4.2.9.1 has the world's (0, 0), in the target's units. */
    const double zero_x = (double)view->size.x / 2.0 - zoom * (x * cosine + y * sine);
    const double zero_y = (double)view->size.y / 2.0 - zoom * (y * cosine - x * sine);
    p->world = (platform_world){.scale_x = (double)view->scale.x * zoom,
                                .scale_y = (double)view->scale.y * zoom,
                                .origin_x = (double)view->origin.x + (double)view->scale.x * zero_x,
                                .origin_y = (double)view->origin.y + (double)view->scale.y * zero_y,
                                .cosine = cosine,
                                .sine = sine};
}

static void look_whole(ludo_platform *p) {
    const ludo_camera identity = ludo_camera_identity(p->view.size);
    look(p, &identity); /* ch5 3.8 */
}

/* ---- Which target drawing goes to ----------------------------------------------------- */

/* The image that is a target, or NULL. */
static platform_image *target_image(ludo_platform *p, ludo_image_id image) {
    const bool there = image != LUDO_HANDLE_NONE && image <= p->image_count;
    platform_image *it = there ? &p->images[image - 1] : NULL;
    return it != NULL && it->is_target && it->pixels != NULL ? it : NULL;
}

/* The screen has the first handle, and each image that is a target the one after its own. */
static ludo_target_id target_of(ludo_image_id image) { return image + LUDO_SCREEN; }

static platform_image *image_of(ludo_platform *p, ludo_target_id target) {
    return target > LUDO_SCREEN ? target_image(p, target - LUDO_SCREEN) : NULL;
}

/* Its colour's shape, which is of what it showed before. */
static void drop_shape(platform_image *image) {
    SDL_DestroyTexture(image->silhouette);
    SDL_DestroySurface(image->shape);
    image->silhouette = NULL;
    image->shape = NULL;
}

/* SDL draws into one texture at a time, so a program that goes back and forth switches here, and
   each target keeps its own camera. False for a target that is not this frame's. */
static bool aim(ludo_platform *p, ludo_target_id target) {
    if (target == p->aimed_at) {
        return true;
    }
    platform_image *to = image_of(p, target);
    if (target != LUDO_SCREEN && (to == NULL || !to->begun)) {
        return false;
    }
    platform_image *from = image_of(p, p->aimed_at);
    *(from != NULL ? &from->world : &p->screen_world) = p->world;
    p->aimed_at = target;
    if (to != NULL) {
        drop_shape(to);
        const int width = to->pixels->w;
        const int height = to->pixels->h;
        p->view = (platform_view){.size = {(float)width, (float)height},
                                  .scale = {1.0f, 1.0f},
                                  .right = width,
                                  .bottom = height};
        p->world = to->world;
    } else {
        p->view = p->screen_view;
        p->world = p->screen_world;
    }
    (void)SDL_SetRenderTarget(p->renderer, to != NULL ? to->pixels : p->raster.pixels);
    clip_to(p->renderer, &p->view);
    return true;
}

static void host_set_camera(void *context, ludo_target_id target, const ludo_camera *camera) {
    ludo_platform *p = context;
    if (p->drawing && aim(p, target)) {
        look(p, camera);
    }
}

typedef struct point {
    double x;
    double y;
} point;

/* A point of the world, upright in the picture, and still in the world's units. */
static point turned(const platform_world *world, double x, double y) {
    return (point){x * world->cosine + y * world->sine, y * world->cosine - x * world->sine};
}

/* Where that is in the picture. */
static SDL_FPoint placed(const platform_world *world, point at) {
    return (SDL_FPoint){(float)(world->origin_x + at.x * world->scale_x),
                        (float)(world->origin_y + at.y * world->scale_y)};
}

/* ---- A frame ---------------------------------------------------------------------- */

static void bury_retired(ludo_platform *p, bool all) {
    size_t kept = 0;
    for (size_t i = 0; i < p->retired_count; i++) {
        if (!all && p->retired[i].for_run) {
            p->retired[kept++] = p->retired[i];
        } else {
            SDL_DestroySurface(p->retired[i].pixels);
        }
    }
    p->retired_count = kept;
}

static void settle(ludo_platform *p, platform_image *image);
static bool differs(const platform_image *image);

void ludo_draw_begin(ludo_platform *p) {
    platform_view window = ludo_draw_window_view(p);
    (void)SDL_SetRenderTarget(p->renderer, NULL); /* a frame that faulted may have left another */
    p->aimed_at = LUDO_SCREEN;
    for (size_t i = 0; i < p->image_count; i++) {
        p->images[i].begun = false;
        p->images[i].settled = false;
    }
    bury_retired(p, false);
    p->view = window;
    p->render_scale = p->wanted_scale;
    const bool scaled = p->render_scale < LUDO_RENDER_SCALE_MAX;
    if (scaled) {
        p->view = raster_view(&window, p->render_scale);
    }
    if (!scaled && !p->config.keeps_picture) {
        drop(&p->raster); /* at most one, and only if it is needed (ch6 7.7) */
    } else if (!raster_ready(p, scaled)) {
        drop(&p->raster);
        (void)SDL_SetRenderTarget(p->renderer, NULL);
        p->render_scale = p->wanted_scale = LUDO_RENDER_SCALE_MAX;
        p->view = window;
    }
    clear(p->renderer, SDL_ALPHA_OPAQUE); /* the bars too (ch5 9.10) */
    clip_to(p->renderer, &p->view);
    look_whole(p);
    p->screen_view = p->view;
    p->drawing = true;
}

/* A picture, or black, and what is over it. With no picture given, the frame was drawn into the
   window itself. */
static bool show(ludo_platform *p, const platform_picture *picture, const ludo_overlay *overlay) {
    const platform_view window = ludo_draw_window_view(p);
    p->drawing = false;
    (void)SDL_SetRenderTarget(p->renderer, NULL); /* not a target image, nor the picture */
    if (picture != NULL) {
        const SDL_FRect canvas = {window.origin.x, window.origin.y,
                                  window.scale.x * LUDO_CANVAS_WIDTH,
                                  window.scale.y * LUDO_CANVAS_HEIGHT};
        clear(p->renderer, SDL_ALPHA_OPAQUE);
        clip_to(p->renderer, &window);
        if (picture->pixels != NULL) {
            (void)SDL_RenderTexture(p->renderer, picture->pixels, &picture->canvas, &canvas);
        }
    }
    if (overlay != NULL && overlay->count != 0) {
        ludo_overlay_draw(p, &window, overlay);
    }
    bool shown = SDL_RenderPresent(p->renderer);
    /* Read here, not when the next frame begins: the gpu renderer draws into a
       buffer it resizes as it presents, so this is the size the next frame gets. */
    (void)SDL_GetRenderOutputSize(p->renderer, &p->output_width, &p->output_height);
    return shown;
}

bool ludo_draw_present(ludo_platform *p, const ludo_overlay *overlay) {
    for (size_t i = 0; i < p->image_count; i++) {
        settle(p, &p->images[i]); /* what was written and not drawn */
        p->images[i].stale = p->images[i].stale && differs(&p->images[i]);
    }
    const bool shown = show(p, p->raster.pixels != NULL ? &p->raster : NULL, overlay);
    if (p->config.keeps_picture) { /* the next frame is drawn into the other one */
        const platform_picture other = p->last;
        p->last = p->raster;
        p->raster = other;
    }
    return shown;
}

bool ludo_draw_present_last(ludo_platform *p, const ludo_overlay *overlay) {
    return show(p, &p->last, overlay);
}

/* ---- Paint and blend ------------------------------------------------------------- */

void ludo_draw_refuse(ludo_platform *p, const char *what, const char *with) {
    if (p->unsupported[0] == '\0') {
        (void)SDL_snprintf(p->unsupported, sizeof p->unsupported, "%s with %s", what, with);
        if (p->config.refused != NULL) {
            p->config.refused(p->config.context);
        }
    }
}

/* False for a call to skip: outside a frame, or asking for a blend #171 put off. */
static bool may_draw(ludo_platform *p, ludo_target_id target, const char *call, ludo_blend blend) {
    if (blend == LUDO_BLEND_MULTIPLY) {
        ludo_draw_refuse(p, call, "the multiply blend");
        return false;
    }
    const platform_world *world = &p->world; /* a camera may be too far away, or too near */
    return p->drawing && aim(p, target) && isfinite(world->origin_x) && isfinite(world->origin_y);
}

/* The same for a call whose paint has to be a colour. */
static bool may_fill(ludo_platform *p, ludo_target_id target, const char *call,
                     const ludo_paint *paint, ludo_blend blend) {
    if (paint->kind != LUDO_PAINT_COLOR) {
        ludo_draw_refuse(p, call, "a textured paint");
        return false;
    }
    return may_draw(p, target, call, blend);
}

/* Straight alpha (ch6 4.1.4), which both of these are. */
static SDL_BlendMode blend_mode(ludo_blend blend) {
    return blend == LUDO_BLEND_ADDITIVE ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND;
}

static void set_color(SDL_Renderer *renderer, ludo_color color, ludo_blend blend) {
    (void)SDL_SetRenderDrawBlendMode(renderer, blend_mode(blend));
    (void)SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
}

/* ---- Shapes ---------------------------------------------------------------------- */

typedef struct span {
    int left;
    int top;
    int right;
    int bottom;
} span;

/* The first column, or row, of pixels not before a coordinate that is turned already. It is kept
   in the view first, so that it fits a float. */
static int column(const ludo_platform *p, double x) {
    const double at = p->world.origin_x + x * p->world.scale_x;
    return pixel((float)SDL_clamp(at, (double)p->view.left, (double)p->view.right), p->view.left,
                 p->view.right);
}

static int row_of(const ludo_platform *p, double y) {
    const double at = p->world.origin_y + y * p->world.scale_y;
    return pixel((float)SDL_clamp(at, (double)p->view.top, (double)p->view.bottom), p->view.top,
                 p->view.bottom);
}

/* The coordinate of a row of pixels' centre, turned. */
static double centre_of(const ludo_platform *p, int row) {
    return ((double)row + 0.5 - p->world.origin_y) / p->world.scale_y;
}

/* A rect of the world by its edges. */
typedef struct box {
    double left;
    double top;
    double right;
    double bottom;
} box;

static box box_of(ludo_vec2 position, ludo_vec2 size) {
    return (box){(double)position.x, (double)position.y, (double)(position.x + size.x),
                 (double)(position.y + size.y)};
}

static bool has_area(const box *it) { return it->right > it->left && it->bottom > it->top; }

/* The pixels of a box under a camera that is not turned. */
static span covered(const ludo_platform *p, const box *it) {
    return (span){column(p, it->left), row_of(p, it->top), column(p, it->right),
                  row_of(p, it->bottom)};
}

/* SDL_RenderFillRects in batches, so that a shape needs no allocation. */
typedef struct batch {
    SDL_Renderer *renderer;
    SDL_FRect rects[128];
    int count;
} batch;

static void flush(batch *b) {
    if (b->count != 0) {
        (void)SDL_RenderFillRects(b->renderer, b->rects, b->count);
        b->count = 0;
    }
}

static void add(batch *b, int left, int top, int right, int bottom) {
    if (left >= right || top >= bottom) {
        return;
    }
    if (b->count == (int)SDL_arraysize(b->rects)) {
        flush(b);
    }
    b->rects[b->count++] =
        (SDL_FRect){(float)left, (float)top, (float)(right - left), (float)(bottom - top)};
}

/* What of a row a shape covers. Empty while left is not before right. */
typedef struct run {
    double left;
    double right;
} run;

/* Keeps the part of the row where low <= slope * x + offset <= high. */
static void keep_between(run *row, double slope, double offset, double low, double high) {
    if (slope == 0.0) {
        if (offset < low || offset > high) {
            row->right = row->left;
        }
        return;
    }
    double one = (low - offset) / slope;
    double other = (high - offset) / slope;
    row->left = SDL_max(row->left, SDL_min(one, other));
    row->right = SDL_min(row->right, SDL_max(one, other));
}

static run box_row(const platform_world *world, double at, const box *it) {
    run row = {-INFINITY, INFINITY};
    keep_between(&row, world->cosine, -world->sine * at, it->left, it->right);
    keep_between(&row, world->sine, world->cosine * at, it->top, it->bottom);
    return row;
}

/* One row of a shape, less the row of the hole in it. */
static void add_row(batch *b, const ludo_platform *p, int y, run row, run hole) {
    if (!(row.left < row.right)) {
        return;
    }
    if (hole.left < hole.right) {
        add(b, column(p, row.left), y, column(p, hole.left), y + 1);
        add(b, column(p, hole.right), y, column(p, row.right), y + 1);
    } else {
        add(b, column(p, row.left), y, column(p, row.right), y + 1);
    }
}

/* A box under a turned camera, one row of pixels at a time, less the hole in it. hole may be NULL,
   and one with no area is none. */
static void add_turned(batch *b, const ludo_platform *p, const box *it, const box *hole) {
    const platform_world *world = &p->world;
    if (!has_area(it)) {
        return;
    }
    const bool holed = hole != NULL && has_area(hole);
    const double one = -world->sine * it->left;
    const double other = -world->sine * it->right;
    const double high = world->cosine * it->top;
    const double low = world->cosine * it->bottom;
    const int bottom = row_of(p, SDL_max(one, other) + SDL_max(high, low));
    for (int y = row_of(p, SDL_min(one, other) + SDL_min(high, low)); y < bottom; y++) {
        const double at = centre_of(p, y);
        add_row(b, p, y, box_row(world, at, it), holed ? box_row(world, at, hole) : (run){0});
    }
}

static void host_fill_rect(void *context, ludo_target_id target, const ludo_rect_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "fill_rect", &desc->paint, desc->blend)) {
        return;
    }
    batch b = {.renderer = p->renderer};
    const box it = box_of(desc->position, desc->size);
    set_color(p->renderer, desc->paint.color, desc->blend);
    if (p->world.sine != 0.0) {
        add_turned(&b, p, &it, NULL);
    } else {
        const span s = covered(p, &it);
        add(&b, s.left, s.top, s.right, s.bottom);
    }
    flush(&b);
}

/* Half a thickness, on an axis that has this many pixels to a unit. A stroke is a pixel thick at
   least, or it could lie between two rows of them and not be there (ch6 4.6.1.1). That bit more
   is what rounding may take from it. */
static double half_of(double thickness, double scale) {
    static const double LEAST = 0.5005;
    const double half = thickness / 2.0;
    return half * scale < 0.5 ? LEAST / scale : half;
}

/* Half a stroke's thickness in the world, for a shape that is not upright in the picture. */
static double half_any_way(const ludo_platform *p, float thickness) {
    return half_of((double)thickness, SDL_min(p->world.scale_x, p->world.scale_y));
}

/* Four bands that do not overlap, or a translucent corner would show twice. */
static void add_frame(batch *b, span outer, span inner) {
    if (inner.left >= inner.right || inner.top >= inner.bottom) { /* ch6 4.6.2 */
        add(b, outer.left, outer.top, outer.right, outer.bottom);
        return;
    }
    add(b, outer.left, outer.top, outer.right, inner.top);
    add(b, outer.left, inner.top, inner.left, inner.bottom);
    add(b, inner.right, inner.top, outer.right, inner.bottom);
    add(b, outer.left, inner.bottom, outer.right, outer.bottom);
}

/* The rect grown by half the thickness, less the rect shrunk by it (ch6 4.6.1). */
static void host_stroke_rect(void *context, ludo_target_id target,
                             const ludo_rect_stroke_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "stroke_rect", &desc->paint, desc->blend)) {
        return;
    }
    const platform_world *world = &p->world;
    const bool upright = world->sine == 0.0;
    const double either = half_any_way(p, desc->thickness);
    const double x = upright ? half_of((double)desc->thickness, world->scale_x) : either;
    const double y = upright ? half_of((double)desc->thickness, world->scale_y) : either;
    const box it = box_of(desc->position, desc->size);
    if (!(desc->thickness > 0.0f) || !(it.right >= it.left) || !(it.bottom >= it.top)) {
        return;
    }
    const box outer = {it.left - x, it.top - y, it.right + x, it.bottom + y};
    const box inner = {it.left + x, it.top + y, it.right - x, it.bottom - y};
    batch b = {.renderer = p->renderer};
    set_color(p->renderer, desc->paint.color, desc->blend);
    if (upright) {
        add_frame(&b, covered(p, &outer), covered(p, &inner));
    } else {
        add_turned(&b, p, &outer, &inner);
    }
    flush(&b);
}

/* The points within half a thickness of a segment, which has round caps then (ch6 4.6.1): a disc at
   each end and the band between them. In doubles, because a line may start far outside the
   canvas. */
typedef struct capsule {
    point a;
    point b;
    double half;
    double length;
    double along_x; /* one long, from a to b */
    double along_y;
    int top; /* rows of pixels */
    int bottom;
} capsule;

/* Between two points that are turned. No rows if any of it is not finite. */
static capsule capsule_of(const ludo_platform *p, point a, point b, double half) {
    capsule made = {.a = a, .b = b, .half = half, .length = hypot(b.x - a.x, b.y - a.y)};
    if (!isfinite(half) || !isfinite(made.length)) {
        return made;
    }
    /* A line with no length is a dot: which way it points makes no difference. */
    made.along_x = made.length > 0.0 ? (b.x - a.x) / made.length : 1.0;
    made.along_y = made.length > 0.0 ? (b.y - a.y) / made.length : 0.0;
    made.top = row_of(p, SDL_min(a.y, b.y) - half);
    made.bottom = row_of(p, SDL_max(a.y, b.y) + half);
    return made;
}

/* The row of a disc `down` below its centre. */
static run disc_row(double center_x, double down, double radius) {
    double across = sqrt(SDL_max(radius * radius - down * down, 0.0));
    return (run){center_x - across, center_x + across};
}

/* The three are one convex shape, so a row of it is one run and a translucent cap does not show
   twice. */
static run capsule_row(const capsule *it, double at) {
    const double down = at - it->a.y;
    run row = disc_row(it->a.x, down, it->half);
    run band = {-INFINITY, INFINITY};
    keep_between(&band, it->along_x, it->along_y * down - it->along_x * it->a.x, 0.0, it->length);
    /* A flat line's rows are top to bottom. Asked again here, a row whose centre
       is on the edge could get the other answer, and a thin line vanish. */
    if (it->along_y != 0.0) {
        keep_between(&band, -it->along_y, it->along_x * down + it->along_y * it->a.x, -it->half,
                     it->half);
    }
    const run others[] = {disc_row(it->b.x, at - it->b.y, it->half), band};
    for (size_t i = 0; i < SDL_arraysize(others); i++) {
        if (!(others[i].left < others[i].right)) {
            continue;
        }
        const bool empty = !(row.left < row.right);
        row.left = empty ? others[i].left : SDL_min(row.left, others[i].left);
        row.right = empty ? others[i].right : SDL_max(row.right, others[i].right);
    }
    return row;
}

static void host_stroke_line(void *context, ludo_target_id target, const ludo_line_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "stroke_line", &desc->paint, desc->blend) ||
        !(desc->thickness > 0.0f)) {
        return;
    }
    const platform_world *world = &p->world;
    const capsule it =
        capsule_of(p, turned(world, (double)desc->point_a.x, (double)desc->point_a.y),
                   turned(world, (double)desc->point_b.x, (double)desc->point_b.y),
                   half_any_way(p, desc->thickness));
    batch b = {.renderer = p->renderer};
    set_color(p->renderer, desc->paint.color, desc->blend);
    for (int y = it.top; y < it.bottom; y++) {
        add_row(&b, p, y, capsule_row(&it, centre_of(p, y)), (run){0});
    }
    flush(&b);
}

/* With u and v from the centre, turned, it is where a*u*u + 2*b*u*v + c*v*v <= 1. */
typedef struct ellipse {
    point center;
    double a;
    double b;
    double ac_less_bb;
    double reach; /* from the centre, down */
} ellipse;

/* Both radii are above zero. */
static ellipse ellipse_of(const platform_world *world, point center, double radius_x,
                          double radius_y) {
    const double across = 1.0 / (radius_x * radius_x);
    const double down = 1.0 / (radius_y * radius_y);
    return (ellipse){.center = center,
                     .a = world->cosine * world->cosine * across + world->sine * world->sine * down,
                     .b = world->cosine * world->sine * (down - across),
                     .ac_less_bb = across * down,
                     .reach = hypot(radius_x * world->sine, radius_y * world->cosine)};
}

static run ellipse_row(const ellipse *it, double at) {
    const double v = at - it->center.y;
    const double middle = it->center.x - it->b * v / it->a;
    const double half = sqrt(SDL_max(it->a - v * v * it->ac_less_bb, 0.0)) / it->a;
    return (run){middle - half, middle + half};
}

static void add_ellipse(ludo_platform *p, const ellipse *it) {
    batch b = {.renderer = p->renderer};
    const int bottom = row_of(p, it->center.y + it->reach);
    for (int y = row_of(p, it->center.y - it->reach); y < bottom; y++) {
        const double at = centre_of(p, y);
        add_row(&b, p, y, ellipse_row(it, at), (run){0});
    }
    flush(&b);
}

/* Inscribed in its box (ch6 4.6.6). */
static void host_fill_ellipse(void *context, ludo_target_id target, const ludo_ellipse_desc *desc) {
    ludo_platform *p = context;
    const double x = (double)desc->size.x / 2.0;
    const double y = (double)desc->size.y / 2.0;
    if (!may_fill(p, target, "fill_ellipse", &desc->paint, desc->blend) || !(x > 0.0) ||
        !(y > 0.0) || !isfinite(x) || !isfinite(y)) {
        return;
    }
    const point center =
        turned(&p->world, (double)desc->position.x + x, (double)desc->position.y + y);
    const ellipse it = ellipse_of(&p->world, center, x, y);
    set_color(p->renderer, desc->paint.color, desc->blend);
    add_ellipse(p, &it);
}

/* Some columns of pixels, from the first up to and without the last. */
typedef struct columns {
    int from;
    int to;
} columns;

/* Wide enough for one pixel at least, and to touch what the row above has of the same side, if that
   is not empty. */
static columns joined(columns part, columns above) {
    part.to = SDL_max(part.to, part.from + 1);
    if (above.from < above.to) {
        part.to = SDL_max(part.to, above.from);
        part.from = SDL_min(part.from, above.to);
    }
    return part;
}

/* As `column`, but what is outside the view stays outside it, by a pixel or two. */
static int column_near(const ludo_platform *p, double x) {
    const int low = p->view.left - 2;
    const int high = p->view.right + 2;
    const double at = p->world.origin_x + x * p->world.scale_x;
    return pixel((float)SDL_clamp(at, (double)low, (double)high), low, high);
}

/* A flat ellipse's band is thinner than its thickness for a part of the way, and could be under a
   pixel there: too thin to have a centre in it at each step. So each row's part of a side reaches
   the one above it (ch6 4.6.1.1). Where the band is a pixel thick, it does that already. */
static void add_ring(ludo_platform *p, const ellipse *outer, const ellipse *inner) {
    const platform_view *view = &p->view;
    batch b = {.renderer = p->renderer};
    columns left = {0};
    columns right = {0};
    const int bottom = row_of(p, outer->center.y + outer->reach);
    const int hole_top = row_of(p, inner->center.y - inner->reach);
    const int hole_bottom = row_of(p, inner->center.y + inner->reach);
    for (int y = row_of(p, outer->center.y - outer->reach); y < bottom; y++) {
        const double at = centre_of(p, y);
        const run row = ellipse_row(outer, at);
        const run hole = ellipse_row(inner, at);
        const int from = column_near(p, row.left);
        const int to = column_near(p, row.right);
        const bool holed = y >= hole_top && y < hole_bottom;
        if (!holed && from == to) {
            continue; /* the very tip */
        }
        left = joined((columns){from, holed ? column_near(p, hole.left) : to}, left);
        right = joined((columns){holed ? column_near(p, hole.right) : from, to}, right);
        const bool whole = left.to >= right.from;
        if (whole) {
            left = right = (columns){SDL_min(left.from, right.from), SDL_max(left.to, right.to)};
        }
        add(&b, SDL_max(left.from, view->left), y, SDL_min(left.to, view->right), y + 1);
        if (!whole) {
            add(&b, SDL_max(right.from, view->left), y, SDL_min(right.to, view->right), y + 1);
        }
    }
    flush(&b);
}

/* The ellipse whose radii are longer by half the thickness, less the one whose are shorter, which
   is not as thick all the way round (ch6 4.6.4). */
static void host_stroke_ellipse(void *context, ludo_target_id target,
                                const ludo_ellipse_stroke_desc *desc) {
    ludo_platform *p = context;
    const double x = (double)desc->size.x / 2.0;
    const double y = (double)desc->size.y / 2.0;
    if (!may_fill(p, target, "stroke_ellipse", &desc->paint, desc->blend) ||
        !(desc->thickness > 0.0f) || !(x >= 0.0) || !(y >= 0.0)) {
        return;
    }
    const double half = half_any_way(p, desc->thickness);
    if (!isfinite(x) || !isfinite(y) || !isfinite(half)) {
        return;
    }
    const point center =
        turned(&p->world, (double)desc->position.x + x, (double)desc->position.y + y);
    const ellipse outer = ellipse_of(&p->world, center, x + half, y + half);
    set_color(p->renderer, desc->paint.color, desc->blend);
    if (x > half && y > half) {
        const ellipse inner = ellipse_of(&p->world, center, x - half, y - half);
        add_ring(p, &outer, &inner);
    } else {
        add_ellipse(p, &outer); /* ch6 4.6.2 */
    }
}

/* Its points from the top down, and from the left where two are level, so that it is the same one
   whichever way they went round. Two triangles with a side in common then work out the same side,
   and a pixel on it is in one of them. */
typedef struct triangle {
    point at[3];
    int rows[3]; /* the first row of pixels not above each */
} triangle;

static triangle triangle_of(const ludo_platform *p, point a, point b, point c) {
    triangle made = {.at = {a, b, c}};
    static const int pairs[3][2] = {{0, 1}, {1, 2}, {0, 1}};
    for (size_t i = 0; i < SDL_arraysize(pairs); i++) {
        point *first = &made.at[pairs[i][0]];
        point *second = &made.at[pairs[i][1]];
        if (second->y < first->y || (second->y == first->y && second->x < first->x)) {
            const point other = *first;
            *first = *second;
            *second = other;
        }
    }
    for (size_t i = 0; i < SDL_arraysize(made.at); i++) {
        made.rows[i] = row_of(p, made.at[i].y);
    }
    return made;
}

/* Where a side is in a row. from is above to. */
static double side_at(point from, point to, double at) {
    const double x = from.x + (at - from.y) * ((to.x - from.x) / (to.y - from.y));
    return SDL_clamp(x, SDL_min(from.x, to.x), SDL_max(from.x, to.x));
}

static run triangle_row(const triangle *it, int y, double at) {
    if (y < it->rows[0] || y >= it->rows[2]) {
        return (run){0};
    }
    const double one = side_at(it->at[0], it->at[2], at);
    const double other =
        y < it->rows[1] ? side_at(it->at[0], it->at[1], at) : side_at(it->at[1], it->at[2], at);
    return (run){SDL_min(one, other), SDL_max(one, other)};
}

/* hole may be NULL. */
static void add_triangle(ludo_platform *p, const triangle *it, const triangle *hole) {
    batch b = {.renderer = p->renderer};
    for (int y = it->rows[0]; y < it->rows[2]; y++) {
        const double at = centre_of(p, y);
        add_row(&b, p, y, triangle_row(it, y, at),
                hole != NULL ? triangle_row(hole, y, at) : (run){0});
    }
    flush(&b);
}

/* Twice its area, or 0 for three points that are not all finite. */
static double doubled_area(const triangle *it) {
    const double area = fabs((it->at[1].x - it->at[0].x) * (it->at[2].y - it->at[0].y) -
                             (it->at[2].x - it->at[0].x) * (it->at[1].y - it->at[0].y));
    return isfinite(area) ? area : 0.0;
}

static triangle triangle_in_world(const ludo_platform *p, ludo_vec2 a, ludo_vec2 b, ludo_vec2 c) {
    return triangle_of(p, turned(&p->world, (double)a.x, (double)a.y),
                       turned(&p->world, (double)b.x, (double)b.y),
                       turned(&p->world, (double)c.x, (double)c.y));
}

static void host_fill_triangle(void *context, ludo_target_id target,
                               const ludo_triangle_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "fill_triangle", &desc->paint, desc->blend)) {
        return;
    }
    const triangle it = triangle_in_world(p, desc->point_a, desc->point_b, desc->point_c);
    if (doubled_area(&it) > 0.0) {
        set_color(p->renderer, desc->paint.color, desc->blend);
        add_triangle(p, &it, NULL);
    }
}

/* A triangle whose sides are all moved out by as much, and in by less than its inscribed circle's
   radius, is the same one, larger or smaller about that circle's centre. Its corners are then the
   mitres (ch6 4.6.3). */
static triangle resized(const ludo_platform *p, const triangle *it, point center, double by) {
    point at[3];
    for (size_t i = 0; i < SDL_arraysize(at); i++) {
        at[i] = (point){center.x + (it->at[i].x - center.x) * by,
                        center.y + (it->at[i].y - center.y) * by};
    }
    return triangle_of(p, at[0], at[1], at[2]);
}

/* One with no area has no inside to grow, and its mitres would have no end: it draws nothing. */
static void host_stroke_triangle(void *context, ludo_target_id target,
                                 const ludo_triangle_stroke_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "stroke_triangle", &desc->paint, desc->blend) ||
        !(desc->thickness > 0.0f)) {
        return;
    }
    const triangle it = triangle_in_world(p, desc->point_a, desc->point_b, desc->point_c);
    const double area = doubled_area(&it);
    const double half = half_any_way(p, desc->thickness);
    if (!(area > 0.0) || !isfinite(half)) {
        return;
    }
    double sides[3]; /* each is across from the point */
    for (size_t i = 0; i < SDL_arraysize(sides); i++) {
        const point from = it.at[(i + 1) % 3];
        const point to = it.at[(i + 2) % 3];
        sides[i] = hypot(to.x - from.x, to.y - from.y);
    }
    const double round = sides[0] + sides[1] + sides[2];
    const double radius = area / round;
    const point center = {
        (sides[0] * it.at[0].x + sides[1] * it.at[1].x + sides[2] * it.at[2].x) / round,
        (sides[0] * it.at[0].y + sides[1] * it.at[1].y + sides[2] * it.at[2].y) / round};
    const triangle outer = resized(p, &it, center, (radius + half) / radius);
    if (!(doubled_area(&outer) > 0.0)) {
        return;
    }
    const triangle inner = resized(p, &it, center, SDL_max(radius - half, 0.0) / radius);
    set_color(p->renderer, desc->paint.color, desc->blend);
    add_triangle(p, &outer, half < radius ? &inner : NULL); /* ch6 4.6.2 */
}

/* ---- Images ---------------------------------------------------------------------- */

/* A shape's: each pixel is the number that a program reads (ch6 4.9.13). */
#define SHAPE_FORMAT SDL_PIXELFORMAT_ARGB8888

static SDL_Texture *texture_of(ludo_platform *p, SDL_Surface *surface) {
    SDL_Texture *texture = SDL_CreateTextureFromSurface(p->renderer, surface);
    if (texture != NULL && !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST)) {
        SDL_DestroyTexture(texture);
        return NULL;
    }
    return texture;
}

/* A row of a surface that is SHAPE_FORMAT. */
static uint32_t *row_of_shape(const SDL_Surface *shape, int y) {
    return (uint32_t *)(void *)((uint8_t *)shape->pixels + (ptrdiff_t)y * shape->pitch);
}

/* Keeps the alpha and turns every pixel white, so a colour can tint it. */
static void whiten(SDL_Surface *rgba) {
    for (int y = 0; y < rgba->h; y++) {
        uint8_t *row = (uint8_t *)rgba->pixels + (ptrdiff_t)y * rgba->pitch;
        for (int x = 0; x < rgba->w; x++) {
            SDL_memset(row + (ptrdiff_t)x * 4, 0xFF, 3);
        }
    }
}

/* What a colour, an outline and a program that reads the pixels need of an image. It changes the
   surface, which is RGBA32. */
static bool keep_shape(ludo_platform *p, SDL_Surface *rgba, platform_image *out) {
    out->shape = SDL_ConvertSurface(rgba, SHAPE_FORMAT);
    if (out->shape == NULL) {
        return false;
    }
    whiten(rgba);
    out->silhouette = texture_of(p, rgba);
    if (out->silhouette == NULL) {
        SDL_DestroySurface(out->shape);
        out->shape = NULL;
        return false;
    }
    return true;
}

/* Takes an RGBA32 surface, which it changes. Both textures are made now: a
   program decides at a call which one it draws, and that is no time to upload. */
static bool make_image(ludo_platform *p, SDL_Surface *rgba, platform_image *out) {
    *out = (platform_image){.version = 1};
    out->pixels = texture_of(p, rgba);
    if (out->pixels == NULL) {
        return false;
    }
    if (!keep_shape(p, rgba, out)) {
        SDL_DestroyTexture(out->pixels);
        return false;
    }
    return true;
}

static void drop_image(platform_image *image) {
    SDL_DestroyTexture(image->pixels);
    SDL_DestroySurface(image->own);
    image->pixels = NULL;
    image->own = NULL;
    image->stale = false;
    drop_shape(image);
}

/* Room for one more, or NULL. */
static platform_image *next_image(ludo_platform *p) {
    platform_image *images =
        ludo_arena_grow(&p->arena, p->images, p->image_count, &p->image_capacity, sizeof *images);
    if (images == NULL) {
        (void)SDL_OutOfMemory();
        return NULL;
    }
    p->images = images;
    return &images[p->image_count];
}

static ludo_image_id add_image(ludo_platform *p, SDL_Surface *rgba) {
    platform_image *made = next_image(p);
    return made != NULL && make_image(p, rgba, made) ? (ludo_image_id)++p->image_count
                                                     : LUDO_HANDLE_NONE;
}

/* The picture in a PNG, or NULL, also for no stream. It closes the stream. */
static SDL_Surface *decode_from(SDL_IOStream *png) {
    SDL_Surface *decoded = png != NULL ? SDL_LoadPNG_IO(png, true) : NULL;
    SDL_Surface *rgba =
        decoded != NULL ? SDL_ConvertSurface(decoded, SDL_PIXELFORMAT_RGBA32) : NULL;
    SDL_DestroySurface(decoded);
    return rgba;
}

static SDL_Surface *decode(const char *path) { return decode_from(SDL_IOFromFile(path, "rb")); }

ludo_image_id ludo_platform_load_image(ludo_platform *platform, const char *path) {
    SDL_Surface *rgba = decode(path);
    ludo_image_id id = rgba != NULL ? add_image(platform, rgba) : LUDO_HANDLE_NONE;
    SDL_DestroySurface(rgba);
    return id;
}

bool ludo_platform_reload_image(ludo_platform *platform, ludo_image_id image, const char *path) {
    platform_image made;
    SDL_Surface *rgba = decode(path);
    const bool read = rgba != NULL && make_image(platform, rgba, &made);
    SDL_DestroySurface(rgba);
    if (read) {
        made.version = platform->images[image - 1].version + 1;
        drop_image(&platform->images[image - 1]);
        platform->images[image - 1] = made;
    }
    return read;
}

/* ch6 4.9.10: a checkerboard no artwork would be mistaken for. */
static bool make_debug_image(ludo_platform *p) {
    SDL_Surface *rgba = SDL_CreateSurface(16, 16, SDL_PIXELFORMAT_RGBA32);
    if (rgba == NULL) {
        return false;
    }
    Uint32 magenta = SDL_MapSurfaceRGBA(rgba, 255, 0, 255, 255);
    Uint32 black = SDL_MapSurfaceRGBA(rgba, 0, 0, 0, 255);
    const SDL_Rect checks[] = {{0, 0, 8, 8}, {8, 8, 8, 8}};
    bool made = SDL_FillSurfaceRect(rgba, NULL, black) &&
                SDL_FillSurfaceRects(rgba, checks, (int)SDL_arraysize(checks), magenta) &&
                add_image(p, rgba) == LUDO_DEBUG_IMAGE;
    SDL_DestroySurface(rgba);
    return made;
}

static ludo_image_id host_image_behind(void *context, ludo_image_id image) {
    const ludo_platform *p = context;
    const ludo_slice *part = ludo_slice_of(&p->slices, image);
    return part != NULL ? part->image : image;
}

/* The image itself, or the one it is a slice of. NULL if there is none. */
static platform_image *picture_behind(ludo_platform *p, ludo_image_id image,
                                      const ludo_slice **part) {
    *part = ludo_slice_of(&p->slices, image);
    const ludo_image_id behind = host_image_behind(p, image);
    return behind != LUDO_HANDLE_NONE && behind <= p->image_count &&
                   (p->images[behind - 1].pixels != NULL || p->images[behind - 1].own != NULL)
               ? &p->images[behind - 1]
               : NULL;
}

static ludo_vec2 host_image_size(void *context, ludo_image_id image) {
    const ludo_slice *part = NULL;
    const platform_image *behind = picture_behind(context, image, &part);
    if (part != NULL) {
        return (ludo_vec2){(float)part->width, (float)part->height};
    }
    if (behind == NULL) {
        return (ludo_vec2){0};
    }
    return behind->own != NULL ? (ludo_vec2){(float)behind->own->w, (float)behind->own->h}
                               : (ludo_vec2){(float)behind->pixels->w, (float)behind->pixels->h};
}

static ludo_image_id host_slice_image(void *context, ludo_image_id image, const ludo_rect *region) {
    ludo_platform *p = context;
    return ludo_slices_add(&p->slices, &p->arena, image, region);
}

/* A pixel image's as they are now. Every other but a target one has its shape from the start. */
static bool host_read_pixels(void *context, ludo_image_id image, uint32_t *out) {
    const ludo_slice *part = NULL;
    const platform_image *behind = picture_behind(context, image, &part);
    if (behind == NULL || behind->is_target) {
        return false;
    }
    const SDL_Surface *shape = behind->own != NULL ? behind->own : behind->shape;
    const ludo_slice region =
        part != NULL ? *part : (ludo_slice){.width = shape->w, .height = shape->h};
    for (int y = 0; y < region.height; y++) {
        for (int x = 0; x < region.width; x++) {
            const bool there = region.x + x < shape->w && region.y + y < shape->h;
            *out++ = there ? row_of_shape(shape, region.y + y)[region.x + x] : 0;
        }
    }
    return true;
}

static uint32_t host_image_version(void *context, ludo_image_id image) {
    const ludo_slice *part = NULL;
    const platform_image *behind = picture_behind(context, image, &part);
    return behind != NULL ? behind->version : 1;
}

/* ---- Pixel images (ch6 4.9.3) ---------------------------------------------------------- */

static platform_image *pixel_image(const ludo_platform *p, ludo_image_id image) {
    const bool there = image != LUDO_HANDLE_NONE && image <= p->image_count;
    platform_image *it = there ? &p->images[image - 1] : NULL;
    return it != NULL && it->own != NULL ? it : NULL;
}

/* The program sees one row right after the other, so NULL if SDL has gaps. */
static SDL_Surface *without_gaps(SDL_Surface *made) {
    if (made != NULL && made->pitch != made->w * (int)sizeof(uint32_t)) {
        SDL_DestroySurface(made);
        return NULL;
    }
    return made;
}

/* All see-through. */
static SDL_Surface *empty_surface(int width, int height) {
    return without_gaps(SDL_CreateSurface(width, height, SHAPE_FORMAT));
}

static ludo_image_id host_create_pixel_image(void *context, int32_t width, int32_t height) {
    ludo_platform *p = context;
    platform_image *made = next_image(p);
    SDL_Surface *own = made != NULL ? empty_surface(width, height) : NULL;
    if (own == NULL) {
        return LUDO_HANDLE_NONE;
    }
    *made = (platform_image){.own = own, .version = 1};
    return (ludo_image_id)++p->image_count;
}

static uint32_t *host_get_pixels(void *context, ludo_image_id image) {
    ludo_platform *p = context;
    platform_image *it = pixel_image(p, image);
    if (it == NULL) {
        return NULL;
    }
    it->stale = true;
    it->lent_at_top = it->lent_at_top || !p->drawing;
    return it->own->pixels;
}

/* Other pixels for a pixel image, which takes them. With no memory for that, or if there are none,
   they are gone and it is as it was. */
static bool replace_own(ludo_platform *p, platform_image *it, SDL_Surface *own) {
    platform_retired *retired = own != NULL
                                    ? ludo_arena_grow(&p->arena, p->retired, p->retired_count,
                                                      &p->retired_capacity, sizeof *retired)
                                    : NULL;
    if (retired == NULL) {
        SDL_DestroySurface(own);
        return false;
    }
    p->retired = retired;
    retired[p->retired_count++] = (platform_retired){.pixels = it->own, .for_run = it->lent_at_top};
    it->own = NULL;
    drop_image(it); /* nothing shows until it is written to */
    it->own = own;
    it->lent_at_top = false;
    return true;
}

static ludo_resized host_resize_image(void *context, ludo_image_id image, int32_t width,
                                      int32_t height) {
    ludo_platform *p = context;
    platform_image *it = pixel_image(p, image);
    if (it == NULL) {
        return LUDO_RESIZED_NO_PIXEL_IMAGE;
    }
    return replace_own(p, it, empty_surface(width, height)) ? LUDO_RESIZED : LUDO_RESIZED_NO_MEMORY;
}

/* Why SDL had no picture for a PNG whose chunks are in order. */
static ludo_decode_status undecoded(uint32_t width, uint32_t height) {
    enum { MOST_BYTES_A_PIXEL = 8 }; /* its decoder has no more than INT_MAX for them all */
    if ((uint64_t)width * height > INT32_MAX / MOST_BYTES_A_PIXEL) {
        return LUDO_DECODE_OVERSIZE;
    }
    return SDL_strcmp(SDL_GetError(), "Out of memory") == 0 ? LUDO_DECODE_NO_MEMORY
                                                            : LUDO_DECODE_MALFORMED;
}

/* Its colours come the way that a declared image's do. */
static ludo_decode_status host_decode_image(void *context, ludo_image_id image,
                                            const uint8_t *bytes, size_t len) {
    ludo_platform *p = context;
    platform_image *it = pixel_image(p, image);
    if (it == NULL) {
        return LUDO_DECODE_NO_PIXEL_IMAGE;
    }
    uint32_t width = 0;
    uint32_t height = 0;
    if (!ludo_png_chunks_are_good(bytes, len, &width, &height)) {
        return LUDO_DECODE_MALFORMED;
    }
    const uint32_t largest = (uint32_t)ludo_draw_largest_image(p);
    if (width > largest || height > largest) {
        return LUDO_DECODE_OVERSIZE;
    }
    SDL_Surface *rgba = decode_from(SDL_IOFromConstMem(bytes, len));
    if (rgba == NULL) {
        return undecoded(width, height);
    }
    SDL_Surface *own = without_gaps(SDL_ConvertSurface(rgba, SHAPE_FORMAT));
    SDL_DestroySurface(rgba);
    if (!replace_own(p, it, own)) {
        return LUDO_DECODE_NO_MEMORY;
    }
    it->stale = true;
    return LUDO_DECODE_OK;
}

/* Whether the program wrote what is not uploaded. */
static bool differs(const platform_image *image) {
    const SDL_Surface *own = image->own;
    return image->shape == NULL ||
           SDL_memcmp(image->shape->pixels, own->pixels, (size_t)own->pitch * (size_t)own->h) != 0;
}

/* With no memory for it the image shows nothing. */
static void upload(ludo_platform *p, platform_image *image) {
    const SDL_Surface *own = image->own;
    if (image->pixels == NULL) {
        image->shape = empty_surface(own->w, own->h);
        image->pixels =
            SDL_CreateTexture(p->renderer, SHAPE_FORMAT, SDL_TEXTUREACCESS_STATIC, own->w, own->h);
    }
    if (image->shape == NULL || image->pixels == NULL) {
        SDL_DestroyTexture(image->pixels);
        image->pixels = NULL;
        drop_shape(image);
        return;
    }
    SDL_memcpy(image->shape->pixels, own->pixels, (size_t)own->pitch * (size_t)own->h);
    (void)SDL_SetTextureScaleMode(image->pixels, SDL_SCALEMODE_NEAREST);
    (void)SDL_UpdateTexture(image->pixels, NULL, own->pixels, own->pitch);
    SDL_DestroyTexture(image->silhouette);
    image->silhouette = NULL;
    p->uploads++;
}

/* What a pixel image shows in this frame is what it has now (ch6 4.9.5.1). It stays stale: a view
   that the frame has may still be written to. */
static void settle(ludo_platform *p, platform_image *image) {
    if (image->stale && !image->settled) {
        upload(p, image);
    }
    image->settled = true;
}

/* White, with the alpha that the image has on the device already, so that no more is uploaded. A
   renderer that cannot blend so gets it from this side. */
static SDL_Texture *silhouette_of(ludo_platform *p, const platform_image *image) {
    const SDL_BlendMode alpha_only = SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD, SDL_BLENDFACTOR_ONE,
        SDL_BLENDFACTOR_ZERO, SDL_BLENDOPERATION_ADD);
    if (!SDL_SetTextureBlendMode(image->pixels, alpha_only)) {
        SDL_Surface *rgba = SDL_ConvertSurface(image->shape, SDL_PIXELFORMAT_RGBA32);
        if (rgba != NULL) {
            whiten(rgba);
        }
        SDL_Texture *made = rgba != NULL ? texture_of(p, rgba) : NULL;
        SDL_DestroySurface(rgba);
        return made;
    }
    SDL_Texture *made =
        SDL_CreateTexture(p->renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                          image->pixels->w, image->pixels->h);
    if (made != NULL) {
        SDL_Texture *before = SDL_GetRenderTarget(p->renderer);
        (void)SDL_SetTextureScaleMode(made, SDL_SCALEMODE_NEAREST);
        (void)SDL_SetRenderTarget(p->renderer, made);
        (void)SDL_SetRenderDrawColor(p->renderer, 255, 255, 255, SDL_ALPHA_TRANSPARENT);
        (void)SDL_RenderClear(p->renderer);
        (void)SDL_RenderTexture(p->renderer, image->pixels, NULL, NULL);
        (void)SDL_SetRenderTarget(p->renderer, before);
    }
    return made;
}

/* ---- Target images (ch6 4.12) ---------------------------------------------------------- */

int32_t ludo_draw_largest_image(const ludo_platform *p) {
    static const Sint64 UNTOLD = 16384;
    const Sint64 most = SDL_GetNumberProperty(SDL_GetRendererProperties(p->renderer),
                                              SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0);
    return (int32_t)(most > 0 && most < INT32_MAX ? most : UNTOLD);
}

/* Empty from the start, so that one that is never drawn into shows nothing. */
static ludo_image_id host_create_target_image(void *context, int32_t width, int32_t height) {
    ludo_platform *p = context;
    platform_image *made = next_image(p);
    SDL_Texture *pixels = made != NULL ? SDL_CreateTexture(p->renderer, SDL_PIXELFORMAT_RGBA32,
                                                           SDL_TEXTUREACCESS_TARGET, width, height)
                                       : NULL;
    if (pixels == NULL) {
        return LUDO_HANDLE_NONE;
    }
    SDL_Texture *before = SDL_GetRenderTarget(p->renderer);
    (void)SDL_SetTextureScaleMode(pixels, SDL_SCALEMODE_NEAREST);
    (void)SDL_SetRenderTarget(p->renderer, pixels);
    clear(p->renderer, SDL_ALPHA_TRANSPARENT);
    (void)SDL_SetRenderTarget(p->renderer, before);
    *made = (platform_image){.pixels = pixels, .version = 1, .is_target = true};
    return (ludo_image_id)++p->image_count;
}

static ludo_target_id host_draw_into(void *context, ludo_image_id image) {
    ludo_platform *p = context;
    platform_image *into = target_image(p, image);
    if (into == NULL) {
        return LUDO_HANDLE_NONE;
    }
    if (p->drawing && !into->begun) {
        into->begun = true;
        (void)aim(p, target_of(image));
        clear(p->renderer, SDL_ALPHA_TRANSPARENT);
        look_whole(p);
    }
    return target_of(image);
}

static bool host_draws_itself(void *context, ludo_target_id target, ludo_image_id image) {
    ludo_platform *p = context;
    const ludo_slice *part = NULL;
    const platform_image *behind = picture_behind(p, image, &part);
    return behind != NULL && behind == image_of(p, target);
}

/* A colour or an outline needs what only the renderer has, so this waits for it to be drawn. */
static bool shape_ready(ludo_platform *p, platform_image *image) {
    if (image->own != NULL && image->silhouette == NULL) {
        image->silhouette = silhouette_of(p, image);
        return image->silhouette != NULL;
    }
    if (image->shape != NULL) {
        return true;
    }
    SDL_Texture *before = SDL_GetRenderTarget(p->renderer);
    (void)SDL_SetRenderTarget(p->renderer, image->pixels);
    SDL_Surface *read = SDL_RenderReadPixels(p->renderer, NULL);
    (void)SDL_SetRenderTarget(p->renderer, before);
    SDL_Surface *rgba = read != NULL ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32) : NULL;
    SDL_DestroySurface(read);
    const bool kept = rgba != NULL && keep_shape(p, rgba, image);
    SDL_DestroySurface(rgba);
    return kept;
}

/* No run reads what the last one made, or drew. A handle of one is then no image. */
void ludo_draw_forget(ludo_platform *p) {
    drop(&p->last);
    for (size_t i = 0; i < p->image_count; i++) {
        if (p->images[i].is_target || p->images[i].own != NULL) {
            drop_image(&p->images[i]);
        }
    }
    bury_retired(p, true);
}

/* ---- Sprites ----------------------------------------------------------------------------- */

/* How far inside a part of an image its outermost texels are read, in texels. A pixel centre may
   lie on a sprite's edge, as a flipped or turned one's does, and the texel there is as well the
   neighbour's. No drawing is large enough for the difference to be seen inside the part. */
#define PART_INSET (1.0f / 512.0f)

/* From one end of what is drawn to the other, along one axis of the texture. */
typedef struct texels {
    float from;
    float to;
} texels;

static texels texels_of(int from, int count, int whole) {
    const float inset = count != whole ? PART_INSET : 0.0f;
    return (texels){((float)from + inset) / (float)whole,
                    ((float)(from + count) - inset) / (float)whole};
}

/* Where a sprite's picture comes from. */
typedef struct sprite_source {
    const platform_image *image;
    SDL_Texture *texture;
    ludo_slice region; /* of the image; the whole of it for one that is no slice */
    SDL_FColor tint;
    SDL_BlendMode blend;
} sprite_source;

/* A target image's colours are multiplied by their alpha already. */
static SDL_BlendMode multiplied_mode(ludo_blend blend) {
    return blend == LUDO_BLEND_ADDITIVE ? SDL_BLENDMODE_ADD_PREMULTIPLIED
                                        : SDL_BLENDMODE_BLEND_PREMULTIPLIED;
}

/* outlined: its shape is asked for too. A sprite's own image, stretched and not shifted, is its
   default paint and the ordinary sprite (ch6 4.7.3). A colour paints its silhouette (4.7.4). False:
   draw nothing. */
static bool may_draw_sprite(ludo_platform *p, ludo_target_id target, const char *call,
                            const ludo_sprite_desc *desc, bool outlined, sprite_source *out) {
    const ludo_slice *part = NULL;
    platform_image *image = picture_behind(p, desc->image, &part);
    if (image != NULL) {
        settle(p, image); /* first, whether or not anything of it shows */
    }
    const ludo_texture *paint = &desc->paint.texture;
    bool silhouette = desc->paint.kind == LUDO_PAINT_COLOR;
    if (!silhouette && paint->image != desc->image) {
        ludo_draw_refuse(p, call, "another image as its paint");
        return false;
    }
    if (!silhouette && (paint->mapping != LUDO_MAPPING_STRETCH || paint->offset.x != 0.0f ||
                        paint->offset.y != 0.0f)) {
        ludo_draw_refuse(p, call, "a tiled or shifted paint");
        return false;
    }
    if (!may_draw(p, target, call, desc->blend) || image == NULL || image->pixels == NULL ||
        !(desc->size.x > 0.0f) || !(desc->size.y > 0.0f)) {
        return false; /* a negative size is no flip (ch6 4.7.2) */
    }
    if ((silhouette || outlined) && !shape_ready(p, image)) {
        return false;
    }
    SDL_Texture *texture = silhouette ? image->silhouette : image->pixels;
    const ludo_slice all = {.width = texture->w, .height = texture->h};
    const ludo_slice region = part != NULL ? *part : all;
    if (region.width == 0 || region.height == 0 || region.x + region.width > all.width ||
        region.y + region.height > all.height) {
        return false; /* nothing of it, or the image was edited and is too small now (ch6 4.9.8.2)
                       */
    }
    const ludo_color color = silhouette ? desc->paint.color : (ludo_color){255, 255, 255, 255};
    *out = (sprite_source){.image = image,
                           .texture = texture,
                           .region = region,
                           .blend = image->is_target && !silhouette ? multiplied_mode(desc->blend)
                                                                    : blend_mode(desc->blend),
                           .tint = {(float)color.r / 255.0f, (float)color.g / 255.0f,
                                    (float)color.b / 255.0f, (float)color.a / 255.0f}};
    return true;
}

/* Where a sprite's box is, turned by its own angle and by the camera's. */
typedef struct sprite_place {
    const platform_world *world;
    const ludo_sprite_desc *desc;
    ludo_vec2 pivot;
    float cosine;
    float sine;
} sprite_place;

static sprite_place place_of(const ludo_platform *p, const ludo_sprite_desc *desc) {
    return (sprite_place){
        .world = &p->world,
        .desc = desc,
        .pivot = {desc->position.x + (desc->rotation_anchor.x - desc->anchor.x) * desc->size.x,
                  desc->position.y + (desc->rotation_anchor.y - desc->anchor.y) * desc->size.y},
        .cosine = cosf(desc->angle),
        .sine = sinf(desc->angle)};
}

/* The point of the box that is as far across it and down it, from 0 to 1. */
static point sprite_point(const sprite_place *it, float across, float down) {
    const float x = (across - it->desc->rotation_anchor.x) * it->desc->size.x;
    const float y = (down - it->desc->rotation_anchor.y) * it->desc->size.y;
    return turned(it->world, (double)(it->pivot.x + x * it->cosine - y * it->sine),
                  (double)(it->pivot.y + x * it->sine + y * it->cosine));
}

/* corners: from the top left, clockwise. */
static void draw_quad(ludo_platform *p, SDL_Texture *texture, const SDL_Vertex corners[4]) {
    static const int triangles[6] = {0, 1, 2, 0, 2, 3};
    (void)SDL_RenderGeometry(p->renderer, texture, corners, 4, triangles,
                             (int)SDL_arraysize(triangles));
}

static const SDL_FPoint quad_corners[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};

static void host_fill_sprite(void *context, ludo_target_id target, const ludo_sprite_desc *desc) {
    ludo_platform *p = context;
    sprite_source from;
    if (!may_draw_sprite(p, target, "fill_sprite", desc, false, &from)) {
        return;
    }
    const sprite_place place = place_of(p, desc);
    const texels columns = texels_of(from.region.x, from.region.width, from.texture->w);
    const texels rows = texels_of(from.region.y, from.region.height, from.texture->h);
    SDL_Vertex vertices[4];
    for (size_t i = 0; i < SDL_arraysize(vertices); i++) {
        const SDL_FPoint corner = quad_corners[i];
        const SDL_FPoint at = placed(&p->world, sprite_point(&place, corner.x, corner.y));
        if (!isfinite(at.x) || !isfinite(at.y)) {
            return;
        }
        const bool right = (corner.x > 0.0f) != desc->flip_horizontal;
        const bool bottom = (corner.y > 0.0f) != desc->flip_vertical;
        SDL_FPoint texel = {right ? columns.to : columns.from, bottom ? rows.to : rows.from};
        vertices[i] = (SDL_Vertex){at, from.tint, texel};
    }
    (void)SDL_SetTextureBlendMode(from.texture, from.blend);
    draw_quad(p, from.texture, vertices);
}

/* ---- A sprite's outline ------------------------------------------------------------ */

/* The outline is every point within half the thickness of the silhouette's edge (ch6 4.7.9.1). The
   edge is made of the sides that a solid pixel of the image shares with one that is not, so the
   outline is a capsule round each. They overlap, and a translucent one may show only once: each row
   of pixels has counters, up where a capsule's run begins and down where it ends. */
typedef struct outline {
    const ludo_platform *p;
    const sprite_source *from;
    const sprite_place *place;
    double half;
    span bounds;
    int32_t *counters; /* a row's are one more than its pixels */
} outline;

static size_t outline_columns(const outline *it) {
    return (size_t)(it->bounds.right - it->bounds.left) + 1;
}

/* ch6 4.7.8. What is outside the region is not solid. */
static bool is_solid(const sprite_source *from, int x, int y) {
    const ludo_slice *region = &from->region;
    if (x < 0 || y < 0 || x >= region->width || y >= region->height) {
        return false;
    }
    return row_of_shape(from->image->shape, region->y + y)[region->x + x] >> 24 >= 128;
}

/* A corner between the pixels of the region. */
static point texel_corner(const outline *it, int x, int y) {
    const ludo_sprite_desc *desc = it->place->desc;
    const float across = (float)x / (float)it->from->region.width;
    const float down = (float)y / (float)it->from->region.height;
    return sprite_point(it->place, desc->flip_horizontal ? 1.0f - across : across,
                        desc->flip_vertical ? 1.0f - down : down);
}

static void count_edge(const outline *it, SDL_Point one, SDL_Point other) {
    const capsule edge = capsule_of(it->p, texel_corner(it, one.x, one.y),
                                    texel_corner(it, other.x, other.y), it->half);
    for (int y = SDL_max(edge.top, it->bounds.top); y < SDL_min(edge.bottom, it->bounds.bottom);
         y++) {
        const run row = capsule_row(&edge, centre_of(it->p, y));
        const int left = SDL_max(column(it->p, row.left), it->bounds.left);
        const int right = SDL_min(column(it->p, row.right), it->bounds.right);
        if (left < right) {
            int32_t *counters = &it->counters[(size_t)(y - it->bounds.top) * outline_columns(it)];
            counters[left - it->bounds.left]++;
            counters[right - it->bounds.left]--;
        }
    }
}

/* The edges along one line between the region's pixels, each as long as it goes. */
static void count_edges_along(const outline *it, bool level, int line, int length) {
    int from = -1;
    for (int i = 0; i <= length; i++) {
        const bool edge =
            i < length && (level ? is_solid(it->from, i, line - 1) != is_solid(it->from, i, line)
                                 : is_solid(it->from, line - 1, i) != is_solid(it->from, line, i));
        if (edge && from < 0) {
            from = i;
        } else if (!edge && from >= 0) {
            count_edge(it, level ? (SDL_Point){from, line} : (SDL_Point){line, from},
                       level ? (SDL_Point){i, line} : (SDL_Point){line, i});
            from = -1;
        }
    }
}

/* The box round the sprite's own, grown by half the thickness, in pixels. */
static span outline_bounds(const ludo_platform *p, const sprite_place *place, double half) {
    double left = INFINITY;
    double top = INFINITY;
    double right = -INFINITY;
    double bottom = -INFINITY;
    for (size_t i = 0; i < SDL_arraysize(quad_corners); i++) {
        const point at = sprite_point(place, quad_corners[i].x, quad_corners[i].y);
        if (!isfinite(at.x) || !isfinite(at.y)) {
            return (span){0};
        }
        left = SDL_min(left, at.x);
        top = SDL_min(top, at.y);
        right = SDL_max(right, at.x);
        bottom = SDL_max(bottom, at.y);
    }
    return (span){column(p, left - half), row_of(p, top - half), column(p, right + half),
                  row_of(p, bottom + half)};
}

/* Some pixels of a row in the sprite's own image, which is stretched over its box grown by half the
   thickness (ch6 4.7.9.2). */
static void draw_textured_run(ludo_platform *p, const outline *it, int left, int right, int y) {
    const ludo_sprite_desc *desc = it->place->desc;
    const platform_world *world = &p->world;
    const texels columns =
        texels_of(it->from->region.x, it->from->region.width, it->from->texture->w);
    const texels rows =
        texels_of(it->from->region.y, it->from->region.height, it->from->texture->h);
    const point corner = sprite_point(it->place, 0.0f, 0.0f);
    const point along = sprite_point(it->place, 1.0f, 0.0f);
    const double width = (double)desc->size.x;
    const double height = (double)desc->size.y;
    const double way_x = (along.x - corner.x) / width; /* one long, across the sprite */
    const double way_y = (along.y - corner.y) / width;
    SDL_Vertex vertices[4];
    for (size_t i = 0; i < SDL_arraysize(vertices); i++) {
        const SDL_FPoint at = {quad_corners[i].x > 0.0f ? (float)right : (float)left,
                               (float)y + quad_corners[i].y};
        const double x = ((double)at.x - world->origin_x) / world->scale_x - corner.x;
        const double down = ((double)at.y - world->origin_y) / world->scale_y - corner.y;
        float u = (float)((x * way_x + down * way_y + it->half) / (width + 2.0 * it->half));
        float v = (float)((down * way_x - x * way_y + it->half) / (height + 2.0 * it->half));
        u = desc->flip_horizontal ? 1.0f - u : u;
        v = desc->flip_vertical ? 1.0f - v : v;
        vertices[i] = (SDL_Vertex){at,
                                   it->from->tint,
                                   {columns.from + u * (columns.to - columns.from),
                                    rows.from + v * (rows.to - rows.from)}};
    }
    draw_quad(p, it->from->texture, vertices);
}

static void draw_outline(ludo_platform *p, const outline *it) {
    const ludo_sprite_desc *desc = it->place->desc;
    const bool plain = desc->paint.kind == LUDO_PAINT_COLOR;
    batch b = {.renderer = p->renderer};
    if (plain) {
        set_color(p->renderer, desc->paint.color, desc->blend);
    } else {
        (void)SDL_SetTextureBlendMode(it->from->texture, it->from->blend);
    }
    const int32_t *counters = it->counters;
    for (int y = it->bounds.top; y < it->bounds.bottom; y++) {
        int32_t capsules = 0;
        int left = it->bounds.left;
        for (int x = it->bounds.left; x <= it->bounds.right; x++) {
            const int32_t before = capsules;
            capsules += *counters++;
            if (before == 0 && capsules != 0) {
                left = x;
            } else if (before != 0 && capsules == 0 && plain) {
                add(&b, left, y, x, y + 1);
            } else if (before != 0 && capsules == 0) {
                draw_textured_run(p, it, left, x, y);
            }
        }
    }
    flush(&b);
}

static void host_stroke_sprite(void *context, ludo_target_id target,
                               const ludo_sprite_stroke_desc *desc) {
    ludo_platform *p = context;
    sprite_source from;
    if (!may_draw_sprite(p, target, "stroke_sprite", &desc->sprite, true, &from) ||
        !(desc->thickness > 0.0f)) {
        return;
    }
    const sprite_place place = place_of(p, &desc->sprite);
    outline it = {.p = p, .from = &from, .place = &place, .half = half_any_way(p, desc->thickness)};
    if (!isfinite(it.half)) {
        return;
    }
    it.bounds = outline_bounds(p, &place, it.half);
    if (it.bounds.left >= it.bounds.right || it.bounds.top >= it.bounds.bottom) {
        return;
    }
    const size_t needed = outline_columns(&it) * (size_t)(it.bounds.bottom - it.bounds.top);
    if (needed > p->counter_capacity) { /* an arena keeps what it outgrew, so at least doubled */
        const size_t wider = SDL_max(needed, 2 * p->counter_capacity);
        int32_t *room = ludo_arena_alloc(&p->arena, wider * sizeof *room);
        if (room == NULL) {
            return;
        }
        p->counters = room;
        p->counter_capacity = wider;
    }
    it.counters = p->counters;
    SDL_memset(it.counters, 0, needed * sizeof *it.counters);
    for (int y = 0; y <= from.region.height; y++) {
        count_edges_along(&it, true, y, from.region.width);
    }
    for (int x = 0; x <= from.region.width; x++) {
        count_edges_along(&it, false, x, from.region.height);
    }
    draw_outline(p, &it);
}

/* ---- Text ------------------------------------------------------------------------ */

/* Glyphs sit in cells a pixel wider on each side, so an edge cannot reach the
   neighbour. */
enum { FONT_COLUMNS = 16, FONT_CELL_W = LUDO_FONT_COLUMNS + 2, FONT_CELL_H = LUDO_FONT_LINE + 2 };
enum { FONT_ROWS = (LUDO_FONT_GLYPH_COUNT + FONT_COLUMNS - 1) / FONT_COLUMNS };
#define FONT_PIXEL_MAX 1e6f  /* larger is no number of pixels */
enum { LETTER_COLUMNS = 5 }; /* of a character's six: the last is the space after it */

static SDL_Point glyph_at(int glyph) {
    return (SDL_Point){glyph % FONT_COLUMNS * FONT_CELL_W + 1,
                       glyph / FONT_COLUMNS * FONT_CELL_H + 1};
}

static bool make_font(ludo_platform *p) {
    SDL_Surface *rgba = SDL_CreateSurface(FONT_COLUMNS * FONT_CELL_W, FONT_ROWS * FONT_CELL_H,
                                          SDL_PIXELFORMAT_RGBA32);
    if (rgba == NULL) {
        return false;
    }
    for (int glyph = 0; glyph < LUDO_FONT_GLYPH_COUNT; glyph++) {
        const SDL_Point at = glyph_at(glyph);
        for (int i = 0; i < LUDO_FONT_LINE * LUDO_FONT_COLUMNS; i++) {
            const int column = i % LUDO_FONT_COLUMNS;
            const int row = i / LUDO_FONT_COLUMNS;
            if ((ludo_font_glyphs[glyph][row] >> column & 1) != 0) {
                (void)SDL_WriteSurfacePixel(rgba, at.x + column, at.y + row, 255, 255, 255, 255);
            }
        }
    }
    p->font = texture_of(p, rgba);
    SDL_DestroySurface(rgba);
    return p->font != NULL;
}

/* The next character, and past it. SDL's decoder gives U+FFFD, which has no
   glyph, for bytes that are not UTF-8, and would stop at a zero byte. */
static uint32_t next_character(const char **text, size_t *length) {
    if (**text == '\0') {
        (*text)++;
        (*length)--;
        return 0;
    }
    return SDL_StepUTF8(text, length);
}

/* What a character advances, for a line of this height (ch6 4.8.6.1). */
static float advance_of(float font_size) {
    return font_size * (float)LUDO_FONT_ADVANCE / (float)LUDO_FONT_LINE;
}

/* The bounds are the advance by one line, where fill_text puts them (ch6 4.8.3.1). */
static ludo_text_metrics host_measure_text(void *context, const ludo_text_desc *desc) {
    (void)context;
    const char *text = (const char *)desc->text;
    size_t left = desc->text_len;
    size_t characters = 0;
    while (left != 0) {
        (void)next_character(&text, &left);
        characters++;
    }
    float advance = (float)characters * advance_of(desc->font_size);
    return (ludo_text_metrics){
        .advance = advance,
        .bounds = {.position = {desc->position.x - desc->anchor.x * advance,
                                desc->position.y - desc->anchor.y * desc->font_size},
                   .size = {advance, desc->font_size}}};
}

static SDL_FPoint scaled(SDL_FPoint way, float by) { return (SDL_FPoint){way.x * by, way.y * by}; }

static SDL_FPoint along(SDL_FPoint from, SDL_FPoint way, float by) {
    return (SDL_FPoint){from.x + way.x * by, from.y + way.y * by};
}

/* Each pixel of the font is `pixel` by `pixel` of the target's, and each character is in the middle
   of its room, on a whole pixel (ch6 4.8.6.2). A turned one turns about that corner. */
void ludo_draw_glyphs(ludo_platform *p, const char *text, size_t length, SDL_FPoint at,
                      SDL_FPoint right, SDL_FPoint down, int pixel, SDL_Color color,
                      SDL_BlendMode blend) {
    const float width = hypotf(right.x, right.y);
    const float height = hypotf(down.x, down.y);
    const SDL_FPoint pixel_right = scaled(right, (float)pixel / width);
    const SDL_FPoint pixel_down = scaled(down, (float)pixel / height);
    /* Where there is no room for the space after a letter, the letter begins where its room does.
     */
    const float before = SDL_max(width - (float)(LUDO_FONT_ADVANCE * pixel), 0.0f) / 2.0f;
    const float above = (height - (float)(LUDO_FONT_LINE * pixel)) / 2.0f;
    const SDL_FPoint first =
        along(along(at, right, before / width), down, above / height); /* the first's corner */
    (void)SDL_SetTextureColorMod(p->font, color.r, color.g, color.b);
    (void)SDL_SetTextureAlphaMod(p->font, color.a);
    (void)SDL_SetTextureBlendMode(p->font, blend);
    for (size_t i = 0; length != 0; i++) {
        int glyph = ludo_font_glyph(next_character(&text, &length));
        if (glyph == LUDO_FONT_BLANK) {
            continue;
        }
        const SDL_Point place = glyph_at(glyph);
        const SDL_FRect from = {(float)place.x, (float)place.y, (float)LUDO_FONT_COLUMNS,
                                (float)LUDO_FONT_LINE};
        SDL_FPoint corner = along(first, right, (float)i);
        corner = (SDL_FPoint){roundf(corner.x), roundf(corner.y)};
        corner = along(corner, pixel_right, -(float)LUDO_FONT_BEFORE);
        if (right.y == 0.0f && right.x > 0.0f) {
            const SDL_FRect to = {corner.x, corner.y, from.w * (float)pixel, from.h * (float)pixel};
            (void)SDL_RenderTexture(p->renderer, p->font, &from, &to);
        } else {
            const SDL_FPoint across = along(corner, pixel_right, from.w);
            const SDL_FPoint below = along(corner, pixel_down, from.h);
            (void)SDL_RenderTextureAffine(p->renderer, p->font, &from, &corner, &across, &below);
        }
    }
}

/* How many of the target's pixels a pixel of the font is, each way: the whole number nearest to the
   size that was asked for, if a letter then still fits in its room (ch6 4.8.6.2). */
static int font_pixel(float width, float height) {
    const float nearly = 0.001f; /* what is a whole or a half is off by a rounding */
    const float asked = SDL_min(width / (float)LUDO_FONT_ADVANCE, height / (float)LUDO_FONT_LINE);
    const float fits = asked * (float)LUDO_FONT_ADVANCE / (float)LETTER_COLUMNS;
    const float nearest = SDL_ceilf(asked - 0.5f - nearly); /* a half goes down */
    const float pixel = SDL_min(SDL_floorf(fits + nearly), nearest);
    return (int)SDL_clamp(pixel, 1.0f, FONT_PIXEL_MAX);
}

static void host_fill_text(void *context, ludo_target_id target, const ludo_text_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "fill_text", &desc->paint, desc->blend)) {
        return;
    }
    ludo_rect bounds = host_measure_text(context, desc).bounds;
    if (!(desc->font_size > 0.0f) || !isfinite(bounds.position.x) || !isfinite(bounds.position.y) ||
        !isfinite(bounds.size.x)) {
        return;
    }
    const ludo_color color = desc->paint.color;
    const platform_world *world = &p->world;
    const SDL_FPoint at =
        placed(world, turned(world, (double)bounds.position.x, (double)bounds.position.y));
    /* A character's width and height, as the ways they go in the picture. */
    const point across = turned(world, (double)advance_of(desc->font_size), 0.0);
    const point below = turned(world, 0.0, (double)desc->font_size);
    SDL_FPoint right = {(float)(across.x * world->scale_x), (float)(across.y * world->scale_y)};
    SDL_FPoint down = {(float)(below.x * world->scale_x), (float)(below.y * world->scale_y)};
    const float width = hypotf(right.x, right.y);
    const float height = hypotf(down.x, down.y);
    if (!isfinite(at.x) || !isfinite(at.y) || !isfinite(width) || !isfinite(height) ||
        !(width > 0.0f) || !(height > 0.0f)) {
        return;
    }
    const float least_width = (float)LETTER_COLUMNS;
    const float least_height = least_width * (float)LUDO_FONT_LINE / (float)LUDO_FONT_ADVANCE;
    SDL_FPoint from = at;
    if (width < least_width || height < least_height) {
        /* ch6 4.8.6.3: no letter is whole in fewer pixels, so it is no smaller than that. It grows
           from its anchor. */
        const float characters = bounds.size.x / advance_of(desc->font_size);
        const SDL_FPoint larger_right = scaled(right, SDL_max(width, least_width) / width);
        const SDL_FPoint larger_down = scaled(down, SDL_max(height, least_height) / height);
        from = along(along(from, right, desc->anchor.x * characters), down, desc->anchor.y);
        from = along(along(from, larger_right, -desc->anchor.x * characters), larger_down,
                     -desc->anchor.y);
        right = larger_right;
        down = larger_down;
    }
    ludo_draw_glyphs(p, (const char *)desc->text, desc->text_len, from, right, down,
                     font_pixel(width, height), (SDL_Color){color.r, color.g, color.b, color.a},
                     blend_mode(desc->blend));
}

/* ---- The render scale, and wiring ------------------------------------------------ */

/* From the next frame on: this one's raster is already being drawn into. */
static void host_set_render_scale(void *context, float scale) {
    ludo_platform *p = context;
    p->wanted_scale = ludo_quantise_render_scale(scale);
}

bool ludo_draw_open(ludo_platform *p) { return make_font(p) && make_debug_image(p); }

void ludo_draw_close(ludo_platform *p) {
    for (size_t i = 0; i < p->image_count; i++) {
        drop_image(&p->images[i]);
    }
    p->image_count = 0;
    drop(&p->raster);
    drop(&p->last);
    SDL_DestroyTexture(p->font);
}

void ludo_draw_wire(ludo_host *host) {
    host->set_camera = host_set_camera;
    host->fill_rect = host_fill_rect;
    host->fill_ellipse = host_fill_ellipse;
    host->stroke_rect = host_stroke_rect;
    host->stroke_line = host_stroke_line;
    host->stroke_ellipse = host_stroke_ellipse;
    host->fill_triangle = host_fill_triangle;
    host->stroke_triangle = host_stroke_triangle;
    host->fill_text = host_fill_text;
    host->fill_sprite = host_fill_sprite;
    host->stroke_sprite = host_stroke_sprite;
    host->measure_text = host_measure_text;
    host->image_size = host_image_size;
    host->slice_image = host_slice_image;
    host->read_pixels = host_read_pixels;
    host->image_version = host_image_version;
    host->create_pixel_image = host_create_pixel_image;
    host->get_pixels = host_get_pixels;
    host->resize_image = host_resize_image;
    host->decode_image = host_decode_image;
    host->image_behind = host_image_behind;
    host->create_target_image = host_create_target_image;
    host->draw_into = host_draw_into;
    host->draws_itself = host_draws_itself;
    host->set_render_scale = host_set_render_scale;
}
