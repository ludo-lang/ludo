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
    platform_view view = {.scale = {k, k},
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
    return (platform_view){.scale = {width / LUDO_CANVAS_WIDTH, height / LUDO_CANVAS_HEIGHT},
                           .right = (int)width,
                           .bottom = (int)height};
}

static void clip_to(SDL_Renderer *renderer, const platform_view *view) {
    SDL_Rect clip = {view->left, view->top, view->right - view->left, view->bottom - view->top};
    (void)SDL_SetRenderClipRect(renderer, &clip);
}

static void clear(SDL_Renderer *renderer) {
    (void)SDL_SetRenderDrawColor(renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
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

void ludo_draw_begin(ludo_platform *p) {
    platform_view window = ludo_draw_window_view(p);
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
    clear(p->renderer); /* the bars too (ch5 9.10) */
    clip_to(p->renderer, &p->view);
    p->drawing = true;
}

/* A picture, or black, and what is over it. With no picture given, the frame was drawn into the
   window itself. */
static bool show(ludo_platform *p, const platform_picture *picture, const ludo_overlay *overlay) {
    const platform_view window = ludo_draw_window_view(p);
    p->drawing = false;
    if (picture != NULL) {
        const SDL_FRect canvas = {window.origin.x, window.origin.y,
                                  window.scale.x * LUDO_CANVAS_WIDTH,
                                  window.scale.y * LUDO_CANVAS_HEIGHT};
        (void)SDL_SetRenderTarget(p->renderer, NULL);
        clear(p->renderer);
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

void ludo_draw_forget(ludo_platform *p) { drop(&p->last); }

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
    return p->drawing && target == LUDO_SCREEN;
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

/* The pixels of a logical rect. Empty when either size is not positive. */
static span covered(const platform_view *view, float left, float top, float right, float bottom) {
    return (span){pixel(view->origin.x + left * view->scale.x, view->left, view->right),
                  pixel(view->origin.y + top * view->scale.y, view->top, view->bottom),
                  pixel(view->origin.x + right * view->scale.x, view->left, view->right),
                  pixel(view->origin.y + bottom * view->scale.y, view->top, view->bottom)};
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

static void host_fill_rect(void *context, ludo_target_id target, const ludo_rect_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "fill_rect", &desc->paint, desc->blend)) {
        return;
    }
    batch b = {.renderer = p->renderer};
    span s = covered(&p->view, desc->position.x, desc->position.y, desc->position.x + desc->size.x,
                     desc->position.y + desc->size.y);
    set_color(p->renderer, desc->paint.color, desc->blend);
    add(&b, s.left, s.top, s.right, s.bottom);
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

/* The rect grown by half the thickness, less the rect shrunk by it (ch6 4.6.1).
   Four bands that do not overlap, or a translucent corner would show twice. */
static void host_stroke_rect(void *context, ludo_target_id target,
                             const ludo_rect_stroke_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "stroke_rect", &desc->paint, desc->blend)) {
        return;
    }
    const float x = (float)half_of((double)desc->thickness, (double)p->view.scale.x);
    const float y = (float)half_of((double)desc->thickness, (double)p->view.scale.y);
    float left = desc->position.x;
    float top = desc->position.y;
    float right = left + desc->size.x;
    float bottom = top + desc->size.y;
    if (!(desc->thickness > 0.0f) || !(right >= left) || !(bottom >= top)) {
        return;
    }
    batch b = {.renderer = p->renderer};
    span outer = covered(&p->view, left - x, top - y, right + x, bottom + y);
    span inner = covered(&p->view, left + x, top + y, right - x, bottom - y);
    set_color(p->renderer, desc->paint.color, desc->blend);
    if (inner.left >= inner.right || inner.top >= inner.bottom) { /* ch6 4.6.2 */
        add(&b, outer.left, outer.top, outer.right, outer.bottom);
    } else {
        add(&b, outer.left, outer.top, outer.right, inner.top);
        add(&b, outer.left, inner.top, inner.left, inner.bottom);
        add(&b, inner.right, inner.top, outer.right, inner.bottom);
        add(&b, outer.left, inner.bottom, outer.right, outer.bottom);
    }
    flush(&b);
}

/* What of a row a shape covers. Empty while left is not before right. */
typedef struct run {
    double left;
    double right;
} run;

/* The row of a disc `down` below its centre. */
static run disc_row(double center_x, double down, double radius) {
    double across = sqrt(SDL_max(radius * radius - down * down, 0.0));
    return (run){center_x - across, center_x + across};
}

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

/* The first column, or row, of pixels not before a logical coordinate. It is kept
   on the canvas first, so that it fits a float. */
static int column(const platform_view *view, double x) {
    float at = (float)SDL_clamp(x, 0.0, (double)LUDO_CANVAS_WIDTH);
    return pixel(view->origin.x + at * view->scale.x, view->left, view->right);
}

static int row_of(const platform_view *view, double y) {
    float at = (float)SDL_clamp(y, 0.0, (double)LUDO_CANVAS_HEIGHT);
    return pixel(view->origin.y + at * view->scale.y, view->top, view->bottom);
}

/* The points within half the thickness of the segment, which has round caps then
   (ch6 4.6.1), one row of pixels at a time: a disc at each end and the band
   between them. The three are one convex shape, so a row of it is one run and a
   translucent cap does not show twice. In doubles, because a line may start far
   outside the canvas. */
static void host_stroke_line(void *context, ludo_target_id target, const ludo_line_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "stroke_line", &desc->paint, desc->blend)) {
        return;
    }
    const platform_view *view = &p->view;
    double half = half_of((double)desc->thickness, (double)SDL_min(view->scale.x, view->scale.y));
    double a_x = (double)desc->point_a.x;
    double a_y = (double)desc->point_a.y;
    double b_x = (double)desc->point_b.x;
    double b_y = (double)desc->point_b.y;
    double length = hypot(b_x - a_x, b_y - a_y);
    if (!(desc->thickness > 0.0f) || !isfinite(half) || !isfinite(length)) {
        return;
    }
    /* A line with no length is a dot: which way it points makes no difference. */
    double along_x = length > 0.0 ? (b_x - a_x) / length : 1.0;
    double along_y = length > 0.0 ? (b_y - a_y) / length : 0.0;
    batch b = {.renderer = p->renderer};
    int top = row_of(view, SDL_min(a_y, b_y) - half);
    int bottom = row_of(view, SDL_max(a_y, b_y) + half);
    set_color(p->renderer, desc->paint.color, desc->blend);
    for (int y = top; y < bottom; y++) {
        double at = ((double)y + 0.5 - (double)view->origin.y) / (double)view->scale.y;
        double down = at - a_y;
        run row = disc_row(a_x, down, half);
        run cap = disc_row(b_x, at - b_y, half);
        run band = {-INFINITY, INFINITY};
        keep_between(&band, along_x, along_y * down - along_x * a_x, 0.0, length);
        /* A flat line's rows are top to bottom. Asked again here, a row whose centre
           is on the edge could get the other answer, and a thin line vanish. */
        if (along_y != 0.0) {
            keep_between(&band, -along_y, along_x * down + along_y * a_x, -half, half);
        }
        const run others[] = {cap, band};
        for (size_t i = 0; i < SDL_arraysize(others); i++) {
            if (!(others[i].left < others[i].right)) {
                continue;
            }
            bool empty = !(row.left < row.right);
            row.left = empty ? others[i].left : SDL_min(row.left, others[i].left);
            row.right = empty ? others[i].right : SDL_max(row.right, others[i].right);
        }
        add(&b, column(view, row.left), y, column(view, row.right), y + 1);
    }
    flush(&b);
}

/* Inscribed in its box (ch6 4.6.6), one row of pixels at a time. */
static void host_fill_ellipse(void *context, ludo_target_id target, const ludo_ellipse_desc *desc) {
    ludo_platform *p = context;
    if (!may_fill(p, target, "fill_ellipse", &desc->paint, desc->blend)) {
        return;
    }
    const platform_view *view = &p->view;
    float radius_x = desc->size.x * view->scale.x / 2.0f;
    float radius_y = desc->size.y * view->scale.y / 2.0f;
    float center_x = view->origin.x + desc->position.x * view->scale.x + radius_x;
    float center_y = view->origin.y + desc->position.y * view->scale.y + radius_y;
    if (!(radius_x > 0.0f) || !(radius_y > 0.0f)) {
        return;
    }
    batch b = {.renderer = p->renderer};
    int bottom = pixel(center_y + radius_y, view->top, view->bottom);
    set_color(p->renderer, desc->paint.color, desc->blend);
    for (int y = pixel(center_y - radius_y, view->top, view->bottom); y < bottom; y++) {
        float across = ((float)y + 0.5f - center_y) / radius_y;
        float reach = radius_x * sqrtf(SDL_max(1.0f - across * across, 0.0f));
        add(&b, pixel(center_x - reach, view->left, view->right), y,
            pixel(center_x + reach, view->left, view->right), y + 1);
    }
    flush(&b);
}

/* ---- Images ---------------------------------------------------------------------- */

static SDL_Texture *texture_of(ludo_platform *p, SDL_Surface *surface) {
    SDL_Texture *texture = SDL_CreateTextureFromSurface(p->renderer, surface);
    if (texture != NULL && !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST)) {
        SDL_DestroyTexture(texture);
        return NULL;
    }
    return texture;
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

/* Takes an RGBA32 surface, which it changes. Both textures are made now: a
   program decides at a call which one it draws, and that is no time to upload. */
static bool make_image(ludo_platform *p, SDL_Surface *rgba, platform_image *out) {
    out->pixels = texture_of(p, rgba);
    if (out->pixels == NULL) {
        return false;
    }
    whiten(rgba);
    out->silhouette = texture_of(p, rgba);
    if (out->silhouette == NULL) {
        SDL_DestroyTexture(out->pixels);
        return false;
    }
    return true;
}

static void drop_image(platform_image *image) {
    SDL_DestroyTexture(image->pixels);
    SDL_DestroyTexture(image->silhouette);
}

static ludo_image_id add_image(ludo_platform *p, SDL_Surface *rgba) {
    platform_image *images =
        ludo_arena_grow(&p->arena, p->images, p->image_count, &p->image_capacity, sizeof *images);
    if (images == NULL) {
        (void)SDL_OutOfMemory();
        return LUDO_HANDLE_NONE;
    }
    p->images = images;
    if (!make_image(p, rgba, &images[p->image_count])) {
        return LUDO_HANDLE_NONE;
    }
    return (ludo_image_id)++p->image_count;
}

/* The picture in a PNG file, or NULL. */
static SDL_Surface *decode(const char *path) {
    SDL_Surface *decoded = SDL_LoadPNG(path);
    SDL_Surface *rgba =
        decoded != NULL ? SDL_ConvertSurface(decoded, SDL_PIXELFORMAT_RGBA32) : NULL;
    SDL_DestroySurface(decoded);
    return rgba;
}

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

/* The image itself, or the one it is a slice of. NULL if there is none. */
static const platform_image *image_behind(const ludo_platform *p, ludo_image_id image,
                                          const ludo_slice **part) {
    *part = ludo_slice_of(&p->slices, image);
    const ludo_image_id behind = *part != NULL ? (*part)->image : image;
    return behind != LUDO_HANDLE_NONE && behind <= p->image_count ? &p->images[behind - 1] : NULL;
}

static ludo_vec2 host_image_size(void *context, ludo_image_id image) {
    const ludo_slice *part = NULL;
    const platform_image *behind = image_behind(context, image, &part);
    if (part != NULL) {
        return (ludo_vec2){(float)part->width, (float)part->height};
    }
    return behind != NULL ? (ludo_vec2){(float)behind->pixels->w, (float)behind->pixels->h}
                          : (ludo_vec2){0};
}

static ludo_image_id host_slice_image(void *context, ludo_image_id image, const ludo_rect *region) {
    ludo_platform *p = context;
    return ludo_slices_add(&p->slices, &p->arena, image, region);
}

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

/* A sprite's own image, stretched and not shifted, is its default paint and the
   ordinary sprite (ch6 4.7.3). A colour paints its silhouette (4.7.4). */
static void host_fill_sprite(void *context, ludo_target_id target, const ludo_sprite_desc *desc) {
    ludo_platform *p = context;
    const ludo_texture *paint = &desc->paint.texture;
    bool silhouette = desc->paint.kind == LUDO_PAINT_COLOR;
    if (!silhouette && paint->image != desc->image) {
        ludo_draw_refuse(p, "fill_sprite", "another image as its paint");
        return;
    }
    if (!silhouette && (paint->mapping != LUDO_MAPPING_STRETCH || paint->offset.x != 0.0f ||
                        paint->offset.y != 0.0f)) {
        ludo_draw_refuse(p, "fill_sprite", "a tiled or shifted paint");
        return;
    }
    const ludo_slice *part = NULL;
    const platform_image *image = image_behind(p, desc->image, &part);
    if (!may_draw(p, target, "fill_sprite", desc->blend) || image == NULL ||
        !(desc->size.x > 0.0f) || !(desc->size.y > 0.0f)) {
        return; /* a negative size is no flip (ch6 4.7.2) */
    }
    SDL_Texture *texture = silhouette ? image->silhouette : image->pixels;
    const ludo_slice all = {.width = texture->w, .height = texture->h};
    const ludo_slice region = part != NULL ? *part : all;
    if (region.width == 0 || region.height == 0 || region.x + region.width > all.width ||
        region.y + region.height > all.height) {
        return; /* nothing of it, or the image was edited and is too small now (ch6 4.9.8.2) */
    }
    ludo_color color = silhouette ? desc->paint.color : (ludo_color){255, 255, 255, 255};
    SDL_FColor tint = {(float)color.r / 255.0f, (float)color.g / 255.0f, (float)color.b / 255.0f,
                       (float)color.a / 255.0f};

    ludo_vec2 size = desc->size;
    ludo_vec2 pivot = {
        desc->position.x + (desc->rotation_anchor.x - desc->anchor.x) * size.x,
        desc->position.y + (desc->rotation_anchor.y - desc->anchor.y) * size.y,
    };
    float cosine = cosf(desc->angle);
    float sine = sinf(desc->angle);
    const texels columns = texels_of(region.x, region.width, all.width);
    const texels rows = texels_of(region.y, region.height, all.height);
    static const SDL_FPoint corners[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    static const int triangles[6] = {0, 1, 2, 0, 2, 3};
    SDL_Vertex vertices[4];
    for (size_t i = 0; i < SDL_arraysize(corners); i++) {
        float x = (corners[i].x - desc->rotation_anchor.x) * size.x;
        float y = (corners[i].y - desc->rotation_anchor.y) * size.y;
        SDL_FPoint at = {
            p->view.origin.x + (pivot.x + x * cosine - y * sine) * p->view.scale.x,
            p->view.origin.y + (pivot.y + x * sine + y * cosine) * p->view.scale.y,
        };
        if (!isfinite(at.x) || !isfinite(at.y)) {
            return;
        }
        const bool right = (corners[i].x > 0.0f) != desc->flip_horizontal;
        const bool bottom = (corners[i].y > 0.0f) != desc->flip_vertical;
        SDL_FPoint texel = {right ? columns.to : columns.from, bottom ? rows.to : rows.from};
        vertices[i] = (SDL_Vertex){at, tint, texel};
    }
    (void)SDL_SetTextureBlendMode(texture, blend_mode(desc->blend));
    (void)SDL_RenderGeometry(p->renderer, texture, vertices, (int)SDL_arraysize(vertices),
                             triangles, (int)SDL_arraysize(triangles));
}

/* ---- Text ------------------------------------------------------------------------ */

/* Glyphs sit in cells a pixel wider on each side, so an edge cannot reach the
   neighbour. */
enum { FONT_COLUMNS = 16, FONT_CELL = 10, GLYPH_SIDE = 8 };
enum { FONT_ROWS = (LUDO_FONT_GLYPH_COUNT + FONT_COLUMNS - 1) / FONT_COLUMNS };

/* The font is drawn three times, for letters of eight pixels and up, of six and of five. The
   texture has one below the other. */
typedef struct drawing {
    const uint8_t (*glyphs)[8];
    int side; /* what a character takes, with the space after it */
    int width;
    int height;
} drawing;

static const drawing drawings[] = {{ludo_font_glyphs, GLYPH_SIDE, GLYPH_SIDE, GLYPH_SIDE},
                                   {ludo_font_glyphs_6, 6, 5, 6},
                                   {ludo_font_glyphs_5, 5, 4, 5}};
enum { DRAWINGS = (int)SDL_arraysize(drawings) };

static SDL_Point glyph_at(int which, int glyph) {
    return (SDL_Point){glyph % FONT_COLUMNS * FONT_CELL + 1,
                       (which * FONT_ROWS + glyph / FONT_COLUMNS) * FONT_CELL + 1};
}

static bool make_font(ludo_platform *p) {
    SDL_Surface *rgba = SDL_CreateSurface(FONT_COLUMNS * FONT_CELL,
                                          DRAWINGS * FONT_ROWS * FONT_CELL, SDL_PIXELFORMAT_RGBA32);
    if (rgba == NULL) {
        return false;
    }
    for (int i = 0; i < DRAWINGS * LUDO_FONT_GLYPH_COUNT * 64; i++) {
        const int which = i / 64 / LUDO_FONT_GLYPH_COUNT;
        const int glyph = i / 64 % LUDO_FONT_GLYPH_COUNT;
        if ((drawings[which].glyphs[glyph][i % 64 / 8] >> (i % 8) & 1) != 0) {
            const SDL_Point at = glyph_at(which, glyph);
            (void)SDL_WriteSurfacePixel(rgba, at.x + i % 8, at.y + i % 64 / 8, 255, 255, 255, 255);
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

/* Every character is font_size square, so the bounds are the advance by one
   line, where fill_text puts them (ch6 4.8.3.1). */
static ludo_text_metrics host_measure_text(void *context, const ludo_text_desc *desc) {
    (void)context;
    const char *text = (const char *)desc->text;
    size_t left = desc->text_len;
    size_t characters = 0;
    while (left != 0) {
        (void)next_character(&text, &left);
        characters++;
    }
    float advance = (float)characters * desc->font_size;
    return (ludo_text_metrics){
        .advance = advance,
        .bounds = {.position = {desc->position.x - desc->anchor.x * advance,
                                desc->position.y - desc->anchor.y * desc->font_size},
                   .size = {advance, desc->font_size}}};
}

/* Eight pixels or more to a character: the font as it is, scaled. Fewer: the largest of its small
   drawings that fits, pixel for pixel, each character where it is measured to be (ch6 4.8.6.2). */
void ludo_draw_glyphs(ludo_platform *p, const char *text, size_t length, SDL_FPoint at,
                      SDL_FPoint size, SDL_Color color, SDL_BlendMode blend) {
    int which = 0;
    while (which < DRAWINGS - 1 && SDL_min(size.x, size.y) < (float)drawings[which].side) {
        which++;
    }
    const drawing *of = &drawings[which];
    (void)SDL_SetTextureColorMod(p->font, color.r, color.g, color.b);
    (void)SDL_SetTextureAlphaMod(p->font, color.a);
    (void)SDL_SetTextureBlendMode(p->font, blend);
    for (size_t i = 0; length != 0; i++) {
        int glyph = ludo_font_glyph(next_character(&text, &length));
        if (glyph == LUDO_FONT_BLANK) {
            continue;
        }
        const SDL_Point place = glyph_at(which, glyph);
        const SDL_FRect from = {(float)place.x, (float)place.y, (float)of->width,
                                (float)of->height};
        SDL_FRect to = {at.x + (float)i * size.x, at.y, size.x, size.y};
        if (which != 0) {
            to = (SDL_FRect){roundf(to.x), roundf(to.y + (size.y - from.h) / 2.0f), from.w, from.h};
        }
        (void)SDL_RenderTexture(p->renderer, p->font, &from, &to);
    }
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
    const platform_view *view = &p->view;
    SDL_FPoint size = {desc->font_size * view->scale.x, desc->font_size * view->scale.y};
    SDL_FPoint at = {view->origin.x + bounds.position.x * view->scale.x,
                     view->origin.y + bounds.position.y * view->scale.y};
    const float whole = (float)drawings[DRAWINGS - 1].side;
    if (size.x < whole || size.y < whole) {
        /* ch6 4.8.6.3: no letter is whole in fewer pixels, so it is no smaller than that. It grows
           from its anchor. */
        const float characters = bounds.size.x / desc->font_size;
        const SDL_FPoint larger = {SDL_max(size.x, whole), SDL_max(size.y, whole)};
        at.x = roundf(at.x - desc->anchor.x * characters * (larger.x - size.x));
        at.y = roundf(at.y - desc->anchor.y * (larger.y - size.y));
        size = larger;
    }
    ludo_draw_glyphs(p, (const char *)desc->text, desc->text_len, at, size,
                     (SDL_Color){color.r, color.g, color.b, color.a}, blend_mode(desc->blend));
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
    host->fill_rect = host_fill_rect;
    host->fill_ellipse = host_fill_ellipse;
    host->stroke_rect = host_stroke_rect;
    host->stroke_line = host_stroke_line;
    host->fill_text = host_fill_text;
    host->fill_sprite = host_fill_sprite;
    host->measure_text = host_measure_text;
    host->image_size = host_image_size;
    host->slice_image = host_slice_image;
    host->set_render_scale = host_set_render_scale;
}
