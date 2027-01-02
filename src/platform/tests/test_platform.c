/* The SDL3 host through its vtable (#172): frames are read back from the renderer,
   input goes in as SDL events and a virtual gamepad, sound comes out of drivers that
   need no card, and storage survives a second host. Needs an X server and a Vulkan driver.

   The argument is a directory the tests may fill. */
#define _XOPEN_SOURCE 700 /* symlink and mkfifo, which C11 alone does not have */
#include "../platform.h"
#include "ludo_platform.h"
#include "test.h"

#include <SDL3/SDL.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

/* Long enough for a slow CI runner's X server; a local one answers at once. */
enum { EVENT_TIMEOUT_MS = 10000 };

static const ludo_color RED = {255, 0, 0, 255};
static const ludo_color GREEN = {0, 255, 0, 255};
static const ludo_color BLUE = {0, 0, 255, 255};
static const ludo_color WHITE = {255, 255, 255, 255};
static const ludo_color BLACK = {0, 0, 0, 255};

/* ---- A host under test ----------------------------------------------------------- */

typedef struct fixture {
    ludo_platform *platform;
    ludo_host host;
    ludo_host_constants constants;
    ludo_frame_input input;
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Surface *frame; /* what read_frame last read */
    FILE *output;
    FILE *log;
} fixture;

static const char *files = NULL; /* the directory */

static ludo_platform_config config_of(int width, int height, FILE *output, FILE *log) {
    return (ludo_platform_config){.title = "ludo",
                                  .windowed = true,
                                  .width = width,
                                  .height = height,
                                  .storage_directory = files,
                                  .output = output,
                                  .log = log};
}

static bool open_with(fixture *f, const ludo_platform_config *config) {
    bool opened = f->output != NULL && f->log != NULL && ludo_platform_open(config, &f->platform);
    LUDO_CHECK(opened);
    if (!opened) {
        (void)fprintf(stderr, "SDL: %s\n", ludo_platform_error());
        return false;
    }
    ludo_platform_wire(f->platform, &f->host, &f->constants);
    SDL_Window **windows = SDL_GetWindows(NULL);
    f->window = windows[0];
    f->renderer = SDL_GetRenderer(f->window);
    SDL_free(windows);
    return true;
}

static bool open_styled(fixture *f, int width, int height, ludo_style style) {
    *f = (fixture){.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(width, height, f->output, f->log);
    config.style = style;
    return open_with(f, &config);
}

static bool open_host(fixture *f, int width, int height) {
    return open_styled(f, width, height, LUDO_STYLE_CRISP);
}

static void close_host(fixture *f) {
    SDL_DestroySurface(f->frame);
    ludo_platform_close(f->platform);
    (void)fclose(f->output);
    (void)fclose(f->log);
}

static void begin(fixture *f) { (void)ludo_platform_begin_frame(f->platform, &f->input); }

static void present(fixture *f) { LUDO_CHECK(ludo_platform_present(f->platform, NULL)); }

static void read_frame(fixture *f) {
    SDL_DestroySurface(f->frame);
    f->frame = SDL_RenderReadPixels(f->renderer, NULL);
    LUDO_CHECK(f->frame != NULL);
}

/* The first bytes of what a stream was given. */
static const char *written_to(FILE *stream, char *room, size_t size) {
    rewind(stream);
    room[fread(room, 1, size - 1, stream)] = '\0';
    return room;
}

/* ---- Pixels ---------------------------------------------------------------------- */

static ludo_color pixel_at(const fixture *f, int x, int y) {
    ludo_color c = {0, 0, 0, 0};
    if (f->frame == NULL || !SDL_ReadSurfacePixel(f->frame, x, y, &c.r, &c.g, &c.b, &c.a)) {
        (void)fprintf(stderr, "no pixel (%d, %d)\n", x, y);
    }
    return c;
}

static bool near_to(ludo_color a, ludo_color b, int slack) {
    return SDL_abs(a.r - b.r) <= slack && SDL_abs(a.g - b.g) <= slack &&
           SDL_abs(a.b - b.b) <= slack;
}

static bool shows(const fixture *f, int x, int y, ludo_color want) {
    ludo_color got = pixel_at(f, x, y);
    if (near_to(got, want, 1)) {
        return true;
    }
    (void)fprintf(stderr, "pixel (%d, %d) is %d,%d,%d; want %d,%d,%d\n", x, y, got.r, got.g, got.b,
                  want.r, want.g, want.b);
    return false;
}

/* Every pixel of the frame: `inside` in the half-open rect, `outside` elsewhere. */
static bool shows_rect(const fixture *f, SDL_Rect rect, ludo_color inside, ludo_color outside) {
    for (int y = 0; f->frame != NULL && y < f->frame->h; y++) {
        for (int x = 0; x < f->frame->w; x++) {
            const SDL_Point at = {x, y};
            if (!shows(f, x, y, SDL_PointInRect(&at, &rect) ? inside : outside)) {
                return false;
            }
        }
    }
    return f->frame != NULL;
}

static bool shows_nothing(const fixture *f) {
    for (int y = 0; f->frame != NULL && y < f->frame->h; y++) {
        for (int x = 0; x < f->frame->w; x++) {
            if (!near_to(pixel_at(f, x, y), BLACK, 1)) {
                return false;
            }
        }
    }
    return f->frame != NULL;
}

/* The box on the canvas's colour, and the bars. */
static bool shows_box(const fixture *f, SDL_Rect canvas, SDL_Rect box, ludo_color inside,
                      ludo_color canvas_color) {
    for (int y = 0; f->frame != NULL && y < f->frame->h; y++) {
        for (int x = 0; x < f->frame->w; x++) {
            const SDL_Point at = {x, y};
            const ludo_color want = SDL_PointInRect(&at, &box)      ? inside
                                    : SDL_PointInRect(&at, &canvas) ? canvas_color
                                                                    : BLACK;
            if (!shows(f, x, y, want)) {
                return false;
            }
        }
    }
    return f->frame != NULL;
}

static bool black_outside(const fixture *f, SDL_Rect rect) {
    for (int y = 0; f->frame != NULL && y < f->frame->h; y++) {
        for (int x = 0; x < f->frame->w; x++) {
            const SDL_Point at = {x, y};
            if (!SDL_PointInRect(&at, &rect) && !shows(f, x, y, BLACK)) {
                return false;
            }
        }
    }
    return f->frame != NULL;
}

/* ---- Calls ----------------------------------------------------------------------- */

static ludo_paint solid(ludo_color color) {
    return (ludo_paint){.kind = LUDO_PAINT_COLOR, .color = color};
}

static ludo_paint textured(ludo_image_id image) {
    return (ludo_paint){.kind = LUDO_PAINT_TEXTURE, .texture = {.image = image}};
}

static void fill(fixture *f, float x, float y, float w, float h, ludo_color color) {
    ludo_rect_desc desc = {.position = {x, y}, .size = {w, h}, .paint = solid(color)};
    f->host.fill_rect(f->host.context, f->constants.screen, &desc);
}

static void line(fixture *f, ludo_vec2 a, ludo_vec2 b, float thickness, ludo_color color) {
    ludo_line_desc desc = {
        .point_a = a, .point_b = b, .thickness = thickness, .paint = solid(color)};
    f->host.stroke_line(f->host.context, f->constants.screen, &desc);
}

static ludo_text_desc text_of(const char *text, float size, float x, float y) {
    return (ludo_text_desc){.text = (const uint8_t *)text,
                            .text_len = strlen(text),
                            .font = LUDO_DEFAULT_FONT,
                            .font_size = size,
                            .position = {x, y},
                            .paint = solid(WHITE)};
}

/* The evaluator's defaults (ch6 4.5.8): centred, and painted with its own image. */
static ludo_sprite_desc sprite_of(ludo_image_id image, float x, float y, float w, float h) {
    return (ludo_sprite_desc){.image = image,
                              .position = {x, y},
                              .size = {w, h},
                              .anchor = {0.5f, 0.5f},
                              .rotation_anchor = {0.5f, 0.5f},
                              .paint = textured(image)};
}

/* In a half-clear white. */
static ludo_sprite_desc silhouette_of(ludo_image_id image, float x, float y, float w, float h) {
    ludo_sprite_desc desc = sprite_of(image, x, y, w, h);
    desc.paint = solid((ludo_color){255, 255, 255, 128});
    return desc;
}

static void sprite(fixture *f, ludo_sprite_desc desc) {
    f->host.fill_sprite(f->host.context, f->constants.screen, &desc);
}

static void outline(fixture *f, ludo_sprite_desc of, float thickness) {
    const ludo_sprite_stroke_desc desc = {.sprite = of, .thickness = thickness};
    f->host.stroke_sprite(f->host.context, f->constants.screen, &desc);
}

static void ring(fixture *f, SDL_FRect box, float thickness, ludo_color color) {
    const ludo_ellipse_stroke_desc desc = {.position = {box.x, box.y},
                                           .size = {box.w, box.h},
                                           .thickness = thickness,
                                           .paint = solid(color)};
    f->host.stroke_ellipse(f->host.context, f->constants.screen, &desc);
}

static void triangle(fixture *f, const ludo_vec2 at[3], ludo_color color) {
    const ludo_triangle_desc desc = {
        .point_a = at[0], .point_b = at[1], .point_c = at[2], .paint = solid(color)};
    f->host.fill_triangle(f->host.context, f->constants.screen, &desc);
}

static void triangle_stroke(fixture *f, const ludo_vec2 at[3], float thickness, ludo_color color) {
    const ludo_triangle_stroke_desc desc = {.point_a = at[0],
                                            .point_b = at[1],
                                            .point_c = at[2],
                                            .thickness = thickness,
                                            .paint = solid(color)};
    f->host.stroke_triangle(f->host.context, f->constants.screen, &desc);
}

/* 2x2: red, green, blue, and a half-transparent white. */
static ludo_image_id load_quarters(fixture *f) {
    char path[512];
    (void)snprintf(path, sizeof path, "%s/quarters.png", files);
    SDL_Surface *s = SDL_CreateSurface(2, 2, SDL_PIXELFORMAT_RGBA32);
    LUDO_CHECK(s != NULL && SDL_WriteSurfacePixel(s, 0, 0, 255, 0, 0, 255) &&
               SDL_WriteSurfacePixel(s, 1, 0, 0, 255, 0, 255) &&
               SDL_WriteSurfacePixel(s, 0, 1, 0, 0, 255, 255) &&
               SDL_WriteSurfacePixel(s, 1, 1, 255, 255, 255, 128) && SDL_SavePNG(s, path));
    SDL_DestroySurface(s);
    ludo_image_id id = ludo_platform_load_image(f->platform, path);
    LUDO_CHECK(id != LUDO_HANDLE_NONE);
    return id;
}

/* ---- The window and the renderer ------------------------------------------------- */

/* The server asks for a window's contents only once it has mapped it, so an
   expose event is the server's word that the window is up, not SDL's. Presenting
   can also raise one, so this looks before any frame. */
static bool wait_until_exposed(void) {
    Uint64 deadline = SDL_GetTicks() + EVENT_TIMEOUT_MS;
    while (SDL_GetTicks() < deadline) {
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, 100) && event.type == SDL_EVENT_WINDOW_EXPOSED) {
            return true;
        }
    }
    return false;
}

static void the_window_is_real_and_gpu_draws_it(void) {
    fixture f;
    char log[256];
    if (!open_host(&f, 320, 180)) {
        return;
    }
    const char *driver = SDL_GetCurrentVideoDriver();
    LUDO_CHECK(driver != NULL && strcmp(driver, "x11") == 0);
    LUDO_CHECK(strcmp(ludo_platform_renderer(f.platform), "gpu") == 0);
    (void)printf("video driver: %s, renderer: %s\n", driver, ludo_platform_renderer(f.platform));
    LUDO_CHECK(wait_until_exposed());
    LUDO_CHECK(written_to(f.log, log, sizeof log)[0] == '\0');
    LUDO_CHECK(ludo_host_check(&f.host) == LUDO_HOST_OK);
    LUDO_CHECK(ludo_constants_check(&f.constants) == LUDO_HOST_OK);
    close_host(&f);
    LUDO_CHECK(SDL_GetCurrentVideoDriver() == NULL);
}

static void a_failed_open_leaves_nothing_open(void) {
    ludo_platform_config config = config_of(320, 180, stdout, stderr);
    ludo_platform *platform = NULL;
    LUDO_CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "none", SDL_HINT_OVERRIDE));
    LUDO_CHECK(!ludo_platform_open(&config, &platform));
    LUDO_CHECK(platform == NULL);
    LUDO_CHECK(ludo_platform_error()[0] != '\0');
    LUDO_CHECK(SDL_GetCurrentVideoDriver() == NULL);
    (void)SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
}

static void without_gpu_another_renderer_is_named_and_draws(void) {
    fixture f;
    char log[512];
    LUDO_CHECK(SDL_SetHintWithPriority(SDL_HINT_GPU_DRIVER, "none", SDL_HINT_OVERRIDE));
    if (open_host(&f, 640, 360)) {
        const char *name = ludo_platform_renderer(f.platform);
        LUDO_CHECK(strcmp(name, "gpu") != 0);
        (void)written_to(f.log, log, sizeof log);
        LUDO_CHECK(strstr(log, name) != NULL);
        LUDO_CHECK(strchr(log, '\n') == log + strlen(log) - 1);
        begin(&f);
        fill(&f, 100, 100, 200, 100, RED);
        read_frame(&f);
        LUDO_CHECK(shows_rect(&f, (SDL_Rect){50, 50, 100, 50}, RED, BLACK));
        /* A target image too, and what is see-through in it (ch6 4.12). */
        const ludo_target_id screen = f.constants.screen;
        const ludo_image_id small = f.host.create_target_image(f.host.context, 4, 4);
        f.constants.screen = f.host.draw_into(f.host.context, small);
        fill(&f, 1, 1, 2, 2, (ludo_color){255, 0, 0, 128});
        f.constants.screen = screen;
        fill(&f, 0, 0, 1280, 720, BLUE);
        sprite(&f, sprite_of(small, 200, 200, 80, 80));
        read_frame(&f);
        LUDO_CHECK(
            shows_rect(&f, (SDL_Rect){90, 90, 20, 20}, (ludo_color){128, 0, 127, 255}, BLUE));
        present(&f);
        close_host(&f);
    }
    (void)SDL_ResetHint(SDL_HINT_GPU_DRIVER);
}

/* ---- The canvas ------------------------------------------------------------------ */

/* ch8 P13: a centred 16:9 rect at k = min(w/W, h/H), black outside it, whatever
   the program draws. The rects are worked out by hand. */
static void the_canvas_is_fitted_and_the_bars_stay_black(void) {
    static const struct {
        int width;
        int height;
        SDL_Rect canvas;
    } windows[] = {
        {640, 360, {0, 0, 640, 360}},   {640, 480, {0, 60, 640, 360}}, /* narrower */
        {800, 360, {80, 0, 640, 360}},                                 /* wider */
        {500, 300, {0, 9, 500, 281}}, /* k = 0.390625, 281.25 high: round(9.375) is 9 */
        {1280, 720, {0, 0, 1280, 720}},
    };
    for (size_t i = 0; i < SDL_arraysize(windows); i++) {
        fixture f;
        if (!open_host(&f, windows[i].width, windows[i].height)) {
            return;
        }
        begin(&f);
        read_frame(&f);
        LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 0, 0}, RED, BLACK));
        fill(&f, -5000, -5000, 10000, 10000, RED);
        sprite(&f, sprite_of(f.constants.debug_image, 640, -40, 5000, 60));
        ludo_text_desc text = text_of("off the canvas", 90, -40, 680);
        f.host.fill_text(f.host.context, f.constants.screen, &text);
        read_frame(&f);
        LUDO_CHECK(black_outside(&f, windows[i].canvas));
        fill(&f, 0, 0, LUDO_CANVAS_WIDTH, LUDO_CANVAS_HEIGHT, GREEN);
        read_frame(&f);
        LUDO_CHECK(shows_rect(&f, windows[i].canvas, GREEN, BLACK));
        present(&f);
        close_host(&f);
    }
}

static void a_resized_window_is_fitted_again(void) {
    fixture f;
    if (!open_host(&f, 640, 360)) {
        return;
    }
    begin(&f);
    present(&f);
    LUDO_CHECK(SDL_SetWindowSize(f.window, 640, 480) && SDL_SyncWindow(f.window));
    Uint64 deadline = SDL_GetTicks() + EVENT_TIMEOUT_MS;
    do { /* the server resizes when it gets to it */
        begin(&f);
        fill(&f, 0, 0, LUDO_CANVAS_WIDTH, LUDO_CANVAS_HEIGHT, BLUE);
        read_frame(&f);
        present(&f);
    } while (f.frame != NULL && f.frame->h != 480 && SDL_GetTicks() < deadline);
    begin(&f);
    fill(&f, 0, 0, LUDO_CANVAS_WIDTH, LUDO_CANVAS_HEIGHT, BLUE);
    read_frame(&f);
    LUDO_CHECK(f.frame != NULL && f.frame->h == 480);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 60, 640, 360}, BLUE, BLACK));
    present(&f);
    close_host(&f);
}

/* ---- Shapes ---------------------------------------------------------------------- */

static void shapes_cover_the_pixels_they_should(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    begin(&f);
    fill(&f, 10, 20, 30, 40, RED);
    fill(&f, 100, 100, -50, 10, RED); /* no area */
    fill(&f, NAN, 0, 10, 10, RED);
    fill(&f, 0, 0, 10, INFINITY, BLACK);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){10, 20, 30, 40}, RED, BLACK));
    present(&f);

    /* A stroke of 4 on (100, 100)-(200, 150): 2 out and 2 in. */
    begin(&f);
    ludo_rect_stroke_desc stroke = {.position = {100, 100},
                                    .size = {100, 50},
                                    .thickness = 4,
                                    .paint = solid((ludo_color){255, 255, 255, 128})};
    f.host.stroke_rect(f.host.context, f.constants.screen, &stroke);
    stroke = (ludo_rect_stroke_desc){
        .position = {300, 100}, .size = {10, 10}, .thickness = 20, .paint = solid(RED)};
    f.host.stroke_rect(f.host.context, f.constants.screen, &stroke); /* ch6 4.6.2 */
    read_frame(&f);
    const ludo_color half = {128, 128, 128, 255}; /* once each, corners included */
    LUDO_CHECK(shows(&f, 98, 98, half) && shows(&f, 101, 101, half) && shows(&f, 201, 151, half));
    LUDO_CHECK(shows(&f, 150, 98, half) && shows(&f, 98, 125, half));
    LUDO_CHECK(shows(&f, 97, 97, BLACK) && shows(&f, 202, 152, BLACK));
    LUDO_CHECK(shows(&f, 102, 102, BLACK) && shows(&f, 197, 147, BLACK));
    LUDO_CHECK(shows(&f, 290, 90, RED) && shows(&f, 305, 105, RED) && shows(&f, 319, 119, RED));
    LUDO_CHECK(shows(&f, 320, 120, BLACK));
    present(&f);

    /* Inscribed in (400, 300)-(480, 340), so the axes end at the box. */
    begin(&f);
    ludo_ellipse_desc ellipse = {.position = {400, 300}, .size = {80, 40}, .paint = solid(GREEN)};
    f.host.fill_ellipse(f.host.context, f.constants.screen, &ellipse);
    read_frame(&f);
    int area = 0;
    bool right = true;
    for (int y = 290; y < 350; y++) {
        for (int x = 390; x < 490; x++) {
            float across = ((float)x + 0.5f - 440.0f) / 40.0f;
            float down = ((float)y + 0.5f - 320.0f) / 20.0f;
            bool inside = across * across + down * down <= 1.0f;
            area += inside ? 1 : 0;
            right = right && shows(&f, x, y, inside ? GREEN : BLACK);
        }
    }
    LUDO_CHECK(right);
    LUDO_CHECK(area > 2480 && area < 2550); /* pi * 40 * 20 is 2513 */
    present(&f);
    close_host(&f);
}

/* Every pixel near a line: those whose centre is within half the thickness of the
   segment, which is what round caps make it (ch6 4.6.1), and no others. */
static bool shows_line(const fixture *f, ludo_vec2 a, ludo_vec2 b, float thickness,
                       ludo_vec2 origin, ludo_vec2 scale, ludo_color color) {
    float half = thickness / 2.0f;
    ludo_vec2 along = {b.x - a.x, b.y - a.y};
    float squared = along.x * along.x + along.y * along.y;
    int count = 0;
    for (int y = 0; f->frame != NULL && y < f->frame->h; y++) {
        for (int x = 0; x < f->frame->w; x++) {
            ludo_vec2 from_a = {((float)x + 0.5f - origin.x) / scale.x - a.x,
                                ((float)y + 0.5f - origin.y) / scale.y - a.y};
            float t = squared > 0.0f ? (from_a.x * along.x + from_a.y * along.y) / squared : 0.0f;
            t = SDL_clamp(t, 0.0f, 1.0f);
            float away = hypotf(from_a.x - t * along.x, from_a.y - t * along.y);
            if (fabsf(away - half) < 0.001f) {
                continue; /* on the edge: either answer is right */
            }
            count += away < half ? 1 : 0;
            if (!shows(f, x, y, away < half ? color : BLACK)) {
                return false;
            }
        }
    }
    return count > 0;
}

static void a_line_is_a_capsule(void) {
    static const struct {
        ludo_vec2 a;
        ludo_vec2 b;
        float thickness;
    } lines[] = {
        {{100, 100}, {300, 100}, 20},   /* across */
        {{100, 100}, {100, 300}, 20},   /* down */
        {{100, 100}, {400, 250}, 11},   /* a slope */
        {{400, 100}, {100, 500}, 7.5f}, /* the other way, and steep */
        {{100, 100}, {900, 103}, 5},    /* nearly flat */
        {{300, 300}, {301, 301}, 60},   /* nearly all cap */
        {{300, 300}, {300, 300}, 40},   /* no length: a dot */
        {{-200, 50}, {1500, 700}, 30},  /* through both sides of the canvas */
    };
    static const struct {
        int width;
        int height;
        float render_scale;
        ludo_vec2 origin;
        ludo_vec2 scale;
    } windows[] = {
        {1280, 720, 1, {0, 0}, {1, 1}},
        {640, 360, 1, {0, 0}, {0.5f, 0.5f}},
        {500, 300, 1, {0, 9}, {0.390625f, 0.390625f}},                   /* bars */
        {500, 300, 0.3125f, {0, 0}, {156.0f / 1280.0f, 88.0f / 720.0f}}, /* whole pixels */
    };
    const ludo_color once = {128, 128, 128, 255}; /* a cap over the body shows no more */
    for (size_t w = 0; w < SDL_arraysize(windows); w++) {
        fixture f;
        if (!open_host(&f, windows[w].width, windows[w].height)) {
            return;
        }
        f.host.set_render_scale(f.host.context, windows[w].render_scale);
        for (size_t i = 0; i < SDL_arraysize(lines); i++) {
            for (int swapped = 0; swapped < 2; swapped++) { /* ADR-0063: the same line */
                ludo_vec2 a = swapped != 0 ? lines[i].b : lines[i].a;
                ludo_vec2 b = swapped != 0 ? lines[i].a : lines[i].b;
                begin(&f);
                line(&f, a, b, lines[i].thickness, (ludo_color){255, 255, 255, 128});
                read_frame(&f);
                /* ch6 4.6.1.1: a pixel thick at least */
                const float least = 1.001f / SDL_min(windows[w].scale.x, windows[w].scale.y);
                bool right = shows_line(&f, a, b, SDL_max(lines[i].thickness, least),
                                        windows[w].origin, windows[w].scale, once);
                if (!right) {
                    (void)fprintf(stderr, "window %zu, line %zu, swapped %d\n", w, i, swapped);
                }
                LUDO_CHECK(right);
                present(&f);
            }
        }
        close_host(&f);
    }
}

static void a_line_one_unit_thick_has_no_gap(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    begin(&f);
    line(&f, (ludo_vec2){100, 100}, (ludo_vec2){200, 100}, 1, RED);
    line(&f, (ludo_vec2){300, 100}, (ludo_vec2){300, 200}, 1, RED);
    line(&f, (ludo_vec2){400, 100}, (ludo_vec2){500, 200}, 1, RED);
    read_frame(&f);
    for (int i = 5; i < 95; i++) {
        LUDO_CHECK(near_to(pixel_at(&f, 100 + i, 99), RED, 1) !=
                   near_to(pixel_at(&f, 100 + i, 100), RED, 1));
        LUDO_CHECK(near_to(pixel_at(&f, 299, 100 + i), RED, 1) !=
                   near_to(pixel_at(&f, 300, 100 + i), RED, 1));
        LUDO_CHECK(shows(&f, 400 + i, 100 + i, RED));
    }
    present(&f);
    close_host(&f);
}

/* Both edges fall on pixel centres here, and the scale is no exact float, so two
   roundings of one edge could each leave the row to the other. */
static void a_flat_line_covers_the_rows_its_rect_does(void) {
    static const struct {
        int width;
        int height;
        float y;
        float thickness;
    } cases[] = {{854, 480, 100.5f, 1.5f}, {1024, 768, 20.0f, 1.25f}};
    for (size_t i = 0; i < SDL_arraysize(cases); i++) {
        fixture f;
        if (!open_host(&f, cases[i].width, cases[i].height)) {
            return;
        }
        begin(&f);
        line(&f, (ludo_vec2){100, cases[i].y}, (ludo_vec2){500, cases[i].y}, cases[i].thickness,
             RED);
        fill(&f, 700, cases[i].y - cases[i].thickness / 2.0f, 400, cases[i].thickness, RED);
        read_frame(&f);
        int rows = 0;
        for (int y = 0; y < cases[i].height; y++) {
            bool in_line = near_to(pixel_at(&f, cases[i].width / 4, y), RED, 1);
            LUDO_CHECK(in_line == near_to(pixel_at(&f, cases[i].width * 3 / 4, y), RED, 1));
            rows += in_line ? 1 : 0;
        }
        LUDO_CHECK(rows == 1);
        present(&f);
        close_host(&f);
    }
}

static void a_line_adds_when_it_is_asked_to(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    begin(&f);
    fill(&f, 0, 0, 1280, 720, (ludo_color){100, 100, 100, 255});
    ludo_line_desc desc = {.point_a = {100, 100},
                           .point_b = {300, 200},
                           .thickness = 20,
                           .paint = solid((ludo_color){50, 200, 0, 255}),
                           .blend = LUDO_BLEND_ADDITIVE};
    f.host.stroke_line(f.host.context, f.constants.screen, &desc);
    read_frame(&f);
    LUDO_CHECK(shows(&f, 200, 150, (ludo_color){150, 255, 100, 255}));
    present(&f);
    close_host(&f);
}

static void a_line_that_is_not_one_draws_nothing(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    const ludo_vec2 a = {100, 100};
    const ludo_vec2 b = {900, 500};
    begin(&f);
    line(&f, a, b, 0, RED);
    line(&f, a, b, -40, RED);
    line(&f, a, b, NAN, RED);
    line(&f, a, (ludo_vec2){NAN, 500}, 40, RED);
    line(&f, (ludo_vec2){100, INFINITY}, b, 40, RED);
    line(&f, (ludo_vec2){100, -900}, (ludo_vec2){900, -900}, 40, RED); /* off the canvas */
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 0, 0}, RED, BLACK));
    line(&f, (ludo_vec2){-3e38f, 300}, (ludo_vec2){3e38f, 300}, 3e38f, RED); /* past a float */
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 160, 90}, RED, BLACK));
    present(&f);
    close_host(&f);
}

static void alpha_mixes_and_additive_adds(void) {
    fixture f;
    if (!open_host(&f, 640, 360)) {
        return;
    }
    begin(&f);
    fill(&f, 0, 0, 1280, 720, (ludo_color){100, 100, 100, 255});
    fill(&f, 0, 0, 100, 100, (ludo_color){200, 0, 0, 128});
    ludo_rect_desc add = {.position = {200, 0},
                          .size = {100, 100},
                          .paint = solid((ludo_color){50, 200, 0, 255}),
                          .blend = LUDO_BLEND_ADDITIVE};
    f.host.fill_rect(f.host.context, f.constants.screen, &add);
    add.blend = LUDO_BLEND_ALPHA;
    f.host.fill_rect(f.host.context, f.constants.screen + 1, &add); /* no such target */
    read_frame(&f);
    LUDO_CHECK(shows(&f, 25, 25, (ludo_color){150, 50, 50, 255}));
    LUDO_CHECK(shows(&f, 125, 25, (ludo_color){150, 255, 100, 255}));
    present(&f);
    close_host(&f);
}

/* ch6 4.3.7.2: a see-through paint shows once on each pixel of a call, under both blends. */
static void every_paint_can_be_see_through(void) {
    static const ludo_color HALF = {200, 0, 0, 128};
    static const struct {
        ludo_blend blend;
        ludo_color shown;
    } cases[] = {{LUDO_BLEND_ALPHA, {150, 50, 50, 255}},
                 {LUDO_BLEND_ADDITIVE, {200, 100, 100, 255}}};
    static const ludo_color UNDER = {100, 100, 100, 255};
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const ludo_blend blend = cases[i].blend;
        const ludo_color shown = cases[i].shown;
        const ludo_target_id screen = f.constants.screen;
        begin(&f);
        fill(&f, 0, 0, 1280, 720, UNDER);
        const ludo_rect_desc rect = {
            .position = {0, 0}, .size = {50, 50}, .paint = solid(HALF), .blend = blend};
        f.host.fill_rect(f.host.context, screen, &rect);
        const ludo_rect_stroke_desc frame = {.position = {110, 10},
                                             .size = {80, 80},
                                             .thickness = 20,
                                             .paint = solid(HALF),
                                             .blend = blend};
        f.host.stroke_rect(f.host.context, screen, &frame);
        const ludo_ellipse_desc ellipse = {
            .position = {200, 0}, .size = {100, 100}, .paint = solid(HALF), .blend = blend};
        f.host.fill_ellipse(f.host.context, screen, &ellipse);
        const ludo_line_desc capsule = {.point_a = {350, 50},
                                        .point_b = {450, 50},
                                        .thickness = 60,
                                        .paint = solid(HALF),
                                        .blend = blend};
        f.host.stroke_line(f.host.context, screen, &capsule);
        ludo_text_desc text = text_of("E", 96, 500, 0);
        text.paint = solid(HALF);
        text.blend = blend;
        f.host.fill_text(f.host.context, screen, &text);
        ludo_sprite_desc tinted = sprite_of(f.constants.debug_image, 650, 50, 80, 80);
        tinted.paint = solid(HALF);
        tinted.blend = blend;
        sprite(&f, tinted);
        fill(&f, 700, 0, 50, 50, (ludo_color){200, 0, 0, 0});
        read_frame(&f);
        LUDO_CHECK(shows(&f, 25, 25, shown));
        LUDO_CHECK(shows(&f, 105, 5, shown) && shows(&f, 195, 95, shown)); /* its corners */
        LUDO_CHECK(shows(&f, 150, 5, shown) && shows(&f, 150, 50, UNDER));
        LUDO_CHECK(shows(&f, 250, 50, shown) && shows(&f, 250, 2, shown));
        for (int x = 325; x < 480; x += 5) { /* from cap to cap */
            LUDO_CHECK(shows(&f, x, 50, shown));
        }
        int letter = 0;
        for (int y = 0; y < 80; y++) {
            for (int x = 500; x < 580; x++) {
                letter += shows(&f, x, y, shown);
                LUDO_CHECK(shows(&f, x, y, shown) || shows(&f, x, y, UNDER));
            }
        }
        LUDO_CHECK(letter == 18 * 8 * 8); /* the font's pixels in it, 8 by 8 each */
        LUDO_CHECK(shows(&f, 615, 15, shown) && shows(&f, 685, 15, shown)); /* both its checks */
        LUDO_CHECK(shows(&f, 725, 25, UNDER));
        present(&f);
    }
    close_host(&f);
}

/* ---- Sprites --------------------------------------------------------------------- */

static void sprites_draw_both_ways(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    ludo_image_id quarters = load_quarters(&f);
    begin(&f);

    /* Centred on (100, 100), 40 across: its own colours. */
    sprite(&f, sprite_of(quarters, 100, 100, 40, 40));

    /* A silhouette: the paint's colour under the image's alpha (ch6 4.7.4). */
    ludo_sprite_desc it = sprite_of(quarters, 200, 100, 40, 40);
    it.paint = solid(GREEN);
    sprite(&f, it);

    /* Turned a quarter clockwise, Y being down: red goes from left to right. */
    it = sprite_of(quarters, 300, 100, 40, 40);
    it.angle = SDL_PI_F / 2.0f;
    sprite(&f, it);

    it = sprite_of(quarters, 400, 100, 40, 40);
    it.flip_horizontal = true;
    sprite(&f, it);
    it = sprite_of(quarters, 500, 100, 40, 40);
    it.flip_vertical = true;
    sprite(&f, it);

    /* Placed by its top-left corner, turned half round its bottom-right one. */
    it = sprite_of(quarters, 600, 80, 40, 40);
    it.anchor = (ludo_vec2){0, 0};
    it.rotation_anchor = (ludo_vec2){1, 1};
    it.angle = SDL_PI_F;
    sprite(&f, it);

    sprite(&f, sprite_of(quarters, 100, 300, -40, 40)); /* not a flip (ch6 4.7.2) */
    sprite(&f, sprite_of(f.constants.debug_image, 200, 300, 32, 32));

    read_frame(&f);
    const ludo_color half = {128, 128, 128, 255};
    LUDO_CHECK(shows(&f, 81, 81, RED) && shows(&f, 118, 81, GREEN));
    LUDO_CHECK(shows(&f, 81, 118, BLUE) && shows(&f, 118, 118, half));
    LUDO_CHECK(shows(&f, 99, 99, RED) && shows(&f, 100, 99, GREEN)); /* nearest */
    LUDO_CHECK(shows(&f, 79, 100, BLACK) && shows(&f, 120, 100, BLACK));
    LUDO_CHECK(shows(&f, 181, 81, GREEN) && shows(&f, 181, 118, GREEN));
    LUDO_CHECK(shows(&f, 218, 118, (ludo_color){0, 128, 0, 255}));
    LUDO_CHECK(shows(&f, 315, 85, RED) && shows(&f, 315, 115, GREEN));
    LUDO_CHECK(shows(&f, 285, 85, BLUE) && shows(&f, 285, 115, half));
    LUDO_CHECK(shows(&f, 415, 85, RED) && shows(&f, 385, 85, GREEN));
    LUDO_CHECK(shows(&f, 485, 115, RED) && shows(&f, 485, 85, BLUE));
    LUDO_CHECK(shows(&f, 670, 150, RED) && shows(&f, 650, 130, half));
    LUDO_CHECK(shows(&f, 620, 100, BLACK));
    LUDO_CHECK(shows(&f, 100, 300, BLACK));
    LUDO_CHECK(shows(&f, 190, 290, (ludo_color){255, 0, 255, 255}));
    LUDO_CHECK(shows(&f, 210, 290, BLACK) && shows(&f, 210, 310, (ludo_color){255, 0, 255, 255}));
    LUDO_CHECK(ludo_platform_unsupported(f.platform) == NULL);
    present(&f);
    close_host(&f);
}

/* A picture whose every pixel is another colour, by more than `near_to` forgives, and none black.
   Up to 128 by 128. */
static ludo_color numbered(int x, int y) {
    return (ludo_color){(uint8_t)(2 * x), (uint8_t)(2 * y), 200, 255};
}

static bool save_numbered(const char *path, int width, int height) {
    SDL_Surface *s = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    bool made = s != NULL;
    for (int i = 0; made && i < width * height; i++) {
        const ludo_color it = numbered(i % width, i / width);
        made = SDL_WriteSurfacePixel(s, i % width, i / width, it.r, it.g, it.b, 255);
    }
    made = made && SDL_SavePNG(s, path);
    SDL_DestroySurface(s);
    return made;
}

static ludo_image_id slice(fixture *f, ludo_image_id image, float x, float y, float w, float h) {
    const ludo_rect region = {{x, y}, {w, h}};
    return f->host.slice_image(f->host.context, image, &region);
}

/* The rule of ch6 4.11.4, and nothing else: each pixel of the frame has the texel that its centre
   is in, or is black where it is outside the box. Boxes that have a pixel centre on an edge of
   theirs, or of a texel, are no use here. */
static bool shows_part(const fixture *f, SDL_FRect box, SDL_Rect region, bool flipped) {
    for (int y = 0; f->frame != NULL && y < f->frame->h; y++) {
        for (int x = 0; x < f->frame->w; x++) {
            const float across = ((float)x + 0.5f - box.x) / box.w;
            const float down = ((float)y + 0.5f - box.y) / box.h;
            const bool inside = across > 0 && across < 1 && down > 0 && down < 1;
            const int column = (int)((flipped ? 1.0f - across : across) * (float)region.w);
            const int row = (int)(down * (float)region.h);
            if (!shows(f, x, y, inside ? numbered(region.x + column, region.y + row) : BLACK)) {
                return false;
            }
        }
    }
    return f->frame != NULL;
}

static ludo_image_id load_numbered(fixture *f, int width, int height) {
    char path[512];
    (void)snprintf(path, sizeof path, "%s/numbered.png", files);
    LUDO_CHECK(save_numbered(path, width, height));
    const ludo_image_id id = ludo_platform_load_image(f->platform, path);
    LUDO_CHECK(id != LUDO_HANDLE_NONE);
    return id;
}

/* ch6 4.9.8: exactly the region, larger, smaller, flipped, of one pixel, and of a slice. */
static void a_slice_draws_its_region_and_no_more(void) {
    static const struct {
        SDL_Rect region;
        SDL_FRect box;
    } cases[] = {
        {{16, 8, 16, 8}, {100, 100, 16, 8}},
        {{16, 8, 16, 8}, {100, 100, 160, 80}},
        {{16, 8, 16, 8}, {100, 100, 16 * 8 / 3.0f, 8 * 8 / 3.0f}},
        {{21, 0, 7, 11}, {40 / 3.0f, 80 / 3.0f, 7 * 8 / 3.0f, 11 * 8 / 3.0f}},
        {{5, 5, 1, 1}, {100, 100, 50, 30}},
        {{5, 5, 2, 3}, {100, 100, 50, 30}},
        {{0, 0, 15, 30}, {100, 100, 5, 10}}, /* a third of its size */
        {{63, 31, 1, 1}, {100, 100, 9, 9}},
        {{0, 0, 64, 32}, {100, 100, 64, 32}},
    };
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id sheet = load_numbered(&f, 64, 32);
    const ludo_vec2 size = f.host.image_size(f.host.context, sheet);
    LUDO_CHECK(size.x == 64.0f && size.y == 32.0f);
    for (size_t i = 0; i < SDL_arraysize(cases) * 2; i++) {
        const SDL_Rect region = cases[i / 2].region;
        const SDL_FRect box = cases[i / 2].box;
        /* Of a band of the sheet, which is a slice itself. */
        const ludo_image_id band = slice(&f, sheet, 0, (float)region.y, 64, (float)region.h);
        const ludo_image_id part =
            slice(&f, band, (float)region.x, 0, (float)region.w, (float)region.h);
        LUDO_CHECK(f.host.image_size(f.host.context, part).x == (float)region.w);
        begin(&f);
        ludo_sprite_desc it = sprite_of(part, box.x, box.y, box.w, box.h);
        it.anchor = (ludo_vec2){0, 0};
        it.flip_horizontal = i % 2 == 1;
        sprite(&f, it);
        read_frame(&f);
        const bool as = shows_part(&f, box, region, it.flip_horizontal);
        if (!as) {
            (void)fprintf(stderr, "case %zu\n", i);
        }
        LUDO_CHECK(as);
        present(&f);
    }
    close_host(&f);
}

/* Red in the middle and white all round it. Pixel centres lie on the edges, and the sprite is
   turned and flipped, so that one that reads past an edge shows white. */
static void a_slice_never_shows_what_is_beside_it(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    char path[512];
    (void)snprintf(path, sizeof path, "%s/island.png", files);
    SDL_Surface *s = SDL_CreateSurface(48, 48, SDL_PIXELFORMAT_RGBA32);
    const SDL_Rect island = {16, 16, 16, 16};
    LUDO_CHECK(s != NULL &&
               SDL_FillSurfaceRect(s, NULL, SDL_MapSurfaceRGBA(s, 255, 255, 255, 255)) &&
               SDL_FillSurfaceRect(s, &island, SDL_MapSurfaceRGBA(s, 255, 0, 0, 255)) &&
               SDL_SavePNG(s, path));
    SDL_DestroySurface(s);
    const ludo_image_id part =
        slice(&f, ludo_platform_load_image(f.platform, path), 16, 16, 16, 16);
    for (int painted = 0; painted < 2; painted++) {
        begin(&f);
        for (int i = 0; i < 24 * 13; i++) {
            const float step = (float)(i % 24);
            ludo_sprite_desc it =
                sprite_of(part, 30.5f + 50.0f * step, 30.5f + 50 * (float)(i / 24), 8.0f + step,
                          31.0f - step);
            it.angle = (float)(i / 24) * SDL_PI_F / 12.0f; /* 0 and 90 and 180 degrees too */
            it.flip_horizontal = i % 2 == 1;
            it.flip_vertical = i % 3 == 1;
            it.paint = painted != 0 ? solid(GREEN) : it.paint;
            sprite(&f, it);
        }
        read_frame(&f);
        size_t drawn = 0;
        bool only = f.frame != NULL;
        for (int y = 0; only && y < f.frame->h; y++) {
            for (int x = 0; only && x < f.frame->w; x++) {
                const bool black = near_to(pixel_at(&f, x, y), BLACK, 1);
                only = black || shows(&f, x, y, painted != 0 ? GREEN : RED);
                drawn += black ? 0 : 1;
            }
        }
        LUDO_CHECK(only && drawn > 24 * 13 * 200);
        present(&f);
    }
    close_host(&f);
}

/* How mypong lays its backdrop out (#280): tiles of 64 by 32 at 8/3 of their size, from the middle
   of a box, cut off at its edges by a smaller slice. Seen whole, no tile has a seam. */
static void tiles_fill_a_box_and_are_cut_at_its_edges(void) {
    enum { WIDE = 64, HIGH = 32, FRAME_AT = 64, PATTERN_AT = 32 };
    static const SDL_Rect court = {27, 30, 426, 219}; /* of 480 by 270 */
    static const SDL_Point middle = {240, 139};
    const float scale = 8 / 3.0f;
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id sheet = load_numbered(&f, 2 * WIDE, 2 * HIGH);
    begin(&f);
    for (int y = middle.y - 4 * HIGH; y < court.y + court.h; y += HIGH) {
        for (int x = middle.x - 4 * WIDE; x < court.x + court.w; x += WIDE) {
            const SDL_Rect tile = {x, y, WIDE, HIGH};
            SDL_Rect seen;
            if (!SDL_GetRectIntersection(&tile, &court, &seen)) {
                continue;
            }
            const ludo_image_id part =
                slice(&f, sheet, (float)(FRAME_AT + seen.x - x), (float)(PATTERN_AT + seen.y - y),
                      (float)seen.w, (float)seen.h);
            ludo_sprite_desc it = sprite_of(part, (float)seen.x * scale, (float)seen.y * scale,
                                            (float)seen.w * scale, (float)seen.h * scale);
            it.anchor = (ludo_vec2){0, 0};
            sprite(&f, it);
        }
    }
    read_frame(&f);
    bool as = f.frame != NULL;
    for (int y = 0; as && y < 720; y++) {
        for (int x = 0; as && x < 1280; x++) {
            const SDL_Point at = {(2 * x + 1) * 3 / 16, (2 * y + 1) * 3 / 16};
            const int column = (at.x - middle.x + 4 * WIDE) % WIDE;
            const int row = (at.y - middle.y + 4 * HIGH) % HIGH;
            as = shows(&f, x, y,
                       SDL_PointInRect(&at, &court) ? numbered(FRAME_AT + column, PATTERN_AT + row)
                                                    : BLACK);
        }
    }
    LUDO_CHECK(as);
    present(&f);
    close_host(&f);
}

static void an_image_that_cannot_be_read_says_why(void) {
    fixture f;
    if (!open_host(&f, 320, 180)) {
        return;
    }
    char path[512];
    (void)snprintf(path, sizeof path, "%s/not-a.png", files);
    LUDO_CHECK(ludo_platform_load_image(f.platform, path) == LUDO_HANDLE_NONE);
    LUDO_CHECK(ludo_platform_error()[0] != '\0');
    LUDO_CHECK(SDL_SaveFile(path, "text", 4));
    LUDO_CHECK(ludo_platform_load_image(f.platform, path) == LUDO_HANDLE_NONE);
    close_host(&f);
}

static bool save_square(const char *path, int size, ludo_color color) {
    SDL_Surface *s = SDL_CreateSurface(size, size, SDL_PIXELFORMAT_RGBA32);
    const bool saved =
        s != NULL &&
        SDL_FillSurfaceRect(s, NULL, SDL_MapSurfaceRGBA(s, color.r, color.g, color.b, 255)) &&
        SDL_SavePNG(s, path);
    SDL_DestroySurface(s);
    return saved;
}

/* A frame with the image twice: its own colours, and its shape in white. */
static bool draws_as(fixture *f, ludo_image_id image, ludo_color color) {
    begin(f);
    sprite(f, sprite_of(image, 200, 200, 80, 80));
    ludo_sprite_desc shape = sprite_of(image, 600, 200, 80, 80);
    shape.paint = solid(WHITE);
    sprite(f, shape);
    read_frame(f);
    const bool as = shows(f, 165, 165, color) && shows(f, 235, 235, color) &&
                    shows(f, 200, 200, color) && shows(f, 155, 200, BLACK) &&
                    shows(f, 635, 235, WHITE);
    present(f);
    return as;
}

static bool is_square(const fixture *f, ludo_image_id image, float side) {
    const ludo_vec2 size = f->host.image_size(f->host.context, image);
    return size.x == side && size.y == side;
}

/* A picture of these pixels, 0xAARRGGBB each, in a file. */
static bool save_pixels(const char *path, int width, int height, const uint32_t *pixels) {
    SDL_Surface *s = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    bool made = s != NULL;
    for (int i = 0; made && i < width * height; i++) {
        const uint32_t it = pixels[i];
        made = SDL_WriteSurfacePixel(s, i % width, i / width, (uint8_t)(it >> 16),
                                     (uint8_t)(it >> 8), (uint8_t)it, (uint8_t)(it >> 24));
    }
    made = made && SDL_SavePNG(s, path);
    SDL_DestroySurface(s);
    return made;
}

/* The image has these pixels, and no more. */
static bool has_pixels(const fixture *f, ludo_image_id image, const uint32_t *pixels,
                       size_t count) {
    uint32_t found[64] = {0};
    const ludo_vec2 size = f->host.image_size(f->host.context, image);
    return (size_t)(size.x * size.y) == count && count <= SDL_arraysize(found) &&
           f->host.read_pixels(f->host.context, image, found) &&
           memcmp(found, pixels, count * sizeof *pixels) == 0;
}

/* ch6 4.9.13, 4.9.14. What nothing shows of is read as the file has it. */
static void the_pixels_of_an_image_are_read(void) {
    static const uint32_t first[] = {0xFFFF0000, 0x00123456, 0x801D2B53, /**/
                                     0xFF00FF00, 0x01FFFFFF, 0xFF0000FF};
    static const uint32_t corner[] = {0x801D2B53, 0xFF0000FF};
    static const uint32_t second[] = {0xFF111111, 0xFF222222};
    static const uint32_t gone[] = {0, 0};
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    char path[512];
    (void)snprintf(path, sizeof path, "%s/pixels.png", files);
    LUDO_CHECK(save_pixels(path, 3, 2, first));
    const ludo_image_id image = ludo_platform_load_image(f.platform, path);
    const ludo_image_id part = slice(&f, image, 2, 0, 1, 2);
    LUDO_CHECK(has_pixels(&f, image, first, 6) && has_pixels(&f, part, corner, 2));
    LUDO_CHECK(has_pixels(&f, slice(&f, image, 3, 0, 0, 2), gone, 0));
    LUDO_CHECK(f.host.image_version(f.host.context, image) == 1);

    begin(&f);
    ludo_sprite_desc tinted = sprite_of(image, 100, 100, 30, 20);
    tinted.paint = solid(WHITE);
    sprite(&f, tinted);
    LUDO_CHECK(has_pixels(&f, image, first, 6)); /* in a frame, and after it was tinted */
    present(&f);

    LUDO_CHECK(SDL_SaveFile(path, "text", 4) &&
               !ludo_platform_reload_image(f.platform, image, path));
    LUDO_CHECK(has_pixels(&f, image, first, 6) && f.host.image_version(f.host.context, part) == 1);
    LUDO_CHECK(save_pixels(path, 2, 1, second) &&
               ludo_platform_reload_image(f.platform, image, path));
    LUDO_CHECK(has_pixels(&f, image, second, 2) && has_pixels(&f, part, gone, 2));
    LUDO_CHECK(f.host.image_version(f.host.context, image) == 2 &&
               f.host.image_version(f.host.context, part) == 2);

    uint32_t magenta[256];
    LUDO_CHECK(f.host.read_pixels(f.host.context, f.constants.debug_image, magenta));
    LUDO_CHECK(magenta[0] == 0xFFFF00FF && magenta[8] == 0xFF000000 && magenta[255] == 0xFFFF00FF);

    const ludo_image_id small = f.host.create_target_image(f.host.context, 8, 8);
    LUDO_CHECK(!f.host.read_pixels(f.host.context, small, magenta));
    LUDO_CHECK(!f.host.read_pixels(f.host.context, slice(&f, small, 0, 0, 2, 2), magenta));
    close_host(&f);
}

/* ch5 8.6, 8.7: the picture behind a handle, of another size too, or the one before. */
static void an_image_is_read_again_behind_its_handle(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    char path[512];
    (void)snprintf(path, sizeof path, "%s/square.png", files);
    LUDO_CHECK(save_square(path, 2, RED));
    const ludo_image_id id = ludo_platform_load_image(f.platform, path);
    const ludo_image_id other = load_quarters(&f);
    LUDO_CHECK(id != LUDO_HANDLE_NONE && draws_as(&f, id, RED));
    LUDO_CHECK(save_square(path, 300, GREEN));
    LUDO_CHECK(ludo_platform_reload_image(f.platform, id, path) && draws_as(&f, id, GREEN));
    LUDO_CHECK(is_square(&f, id, 300));

    /* Half of the file, then none of it, then something else. */
    size_t size = 0;
    void *whole = SDL_LoadFile(path, &size);
    LUDO_CHECK(whole != NULL && size > 60);
    const struct {
        const void *bytes;
        size_t size;
    } broken[] = {{whole, size / 2}, {whole, size - 30}, {whole, 0}, {"text", 4}};
    for (size_t i = 0; i < SDL_arraysize(broken); i++) {
        LUDO_CHECK(SDL_SaveFile(path, broken[i].bytes, broken[i].size));
        const bool read = ludo_platform_reload_image(f.platform, id, path);
        LUDO_CHECK(!read && ludo_platform_error()[0] != '\0');
        if (read) {
            (void)fprintf(stderr, "broken file %zu was read\n", i);
        }
        LUDO_CHECK(draws_as(&f, id, GREEN) && is_square(&f, id, 300));
    }
    SDL_free(whole);
    LUDO_CHECK(SDL_RemovePath(path) && !ludo_platform_reload_image(f.platform, id, path));
    LUDO_CHECK(draws_as(&f, id, GREEN));
    LUDO_CHECK(save_square(path, 1, BLUE));
    LUDO_CHECK(ludo_platform_reload_image(f.platform, id, path) && draws_as(&f, id, BLUE));

    /* Its slices are of the new picture, and draw nothing while it has no such part. */
    LUDO_CHECK(save_square(path, 300, GREEN) && ludo_platform_reload_image(f.platform, id, path));
    const ludo_image_id part = slice(&f, id, 8, 8, 4, 4);
    LUDO_CHECK(draws_as(&f, part, GREEN));
    LUDO_CHECK(save_square(path, 12, RED) && ludo_platform_reload_image(f.platform, id, path) &&
               draws_as(&f, part, RED));
    LUDO_CHECK(save_square(path, 11, BLUE) && ludo_platform_reload_image(f.platform, id, path) &&
               draws_as(&f, id, BLUE));
    LUDO_CHECK(is_square(&f, id, 11) && is_square(&f, part, 4));
    begin(&f);
    sprite(&f, sprite_of(part, 200, 200, 80, 80));
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 0, 0}, BLACK, BLACK));
    present(&f);

    begin(&f); /* the other image is as it was */
    sprite(&f, sprite_of(other, 100, 100, 40, 40));
    read_frame(&f);
    LUDO_CHECK(shows(&f, 81, 81, RED) && shows(&f, 118, 81, GREEN));
    present(&f);
    close_host(&f);
}

/* ---- Text ------------------------------------------------------------------------ */

typedef struct sha256 {
    uint32_t state[8];
    uint8_t block[64];
} sha256;

static uint32_t rotated(uint32_t x, unsigned by) { return (x >> by) | (x << (32u - by)); }

/* The first 32 bits of the fractional part of a prime's root, which is where
   FIPS 180-4 gets its constants. */
static uint32_t root_bits(unsigned prime, bool cube) {
    long double root = cube ? cbrtl((long double)prime) : sqrtl((long double)prime);
    return (uint32_t)((root - floorl(root)) * 4294967296.0L);
}

static void sha256_block(sha256 *h) {
    uint32_t w[64];
    uint32_t s[8];
    for (size_t i = 0; i < 16; i++) {
        const uint8_t *b = &h->block[i * 4];
        w[i] = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    }
    for (size_t i = 16; i < 64; i++) {
        uint32_t a = rotated(w[i - 15], 7) ^ rotated(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t b = rotated(w[i - 2], 17) ^ rotated(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + a + w[i - 7] + b;
    }
    memcpy(s, h->state, sizeof s);
    unsigned prime = 1;
    for (size_t i = 0; i < 64; i++) {
        bool found = false;
        while (!found) {
            prime++;
            found = true;
            for (unsigned d = 2; d * d <= prime; d++) {
                found = found && prime % d != 0;
            }
        }
        uint32_t t1 = s[7] + (rotated(s[4], 6) ^ rotated(s[4], 11) ^ rotated(s[4], 25)) +
                      ((s[4] & s[5]) ^ (~s[4] & s[6])) + root_bits(prime, true) + w[i];
        uint32_t t2 = (rotated(s[0], 2) ^ rotated(s[0], 13) ^ rotated(s[0], 22)) +
                      ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        memmove(&s[1], &s[0], 7 * sizeof s[0]);
        s[4] += t1;
        s[0] = t1 + t2;
    }
    for (size_t i = 0; i < 8; i++) {
        h->state[i] += s[i];
    }
}

static void sha256_hex(const uint8_t *bytes, size_t length, char out[65]) {
    static const unsigned primes[8] = {2, 3, 5, 7, 11, 13, 17, 19};
    sha256 h;
    for (size_t i = 0; i < 8; i++) {
        h.state[i] = root_bits(primes[i], false);
    }
    size_t padded = (length + 9 + 63) / 64 * 64;
    for (size_t i = 0; i < padded; i++) {
        uint8_t byte = 0;
        if (i < length) {
            byte = bytes[i];
        } else if (i == length) {
            byte = 0x80;
        } else if (i >= padded - 8) {
            byte = (uint8_t)((uint64_t)length * 8 >> (padded - 1 - i) * 8);
        }
        h.block[i % 64] = byte;
        if (i % 64 == 63) {
            sha256_block(&h);
        }
    }
    for (size_t i = 0; i < 8; i++) {
        (void)snprintf(out + i * 8, 9, "%08x", h.state[i]);
    }
}

/* ch6 4.8.6.1 names the font by this digest. */
static void the_font_is_monogram_version_1(void) {
    char digest[65];
    sha256_hex((const uint8_t *)"abc", 3, digest); /* FIPS 180-4's own example */
    LUDO_CHECK(strcmp(digest, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") ==
               0);
    sha256_hex(&ludo_font_glyphs[0][0], sizeof ludo_font_glyphs, digest);
    LUDO_CHECK(strcmp(digest, "94f05b76c5722df386117b230415fcedede4ebbdd9af49e4a58f58503b766afd") ==
               0);
}

/* Whether the glyph has a pixel there. Column 0 is the character's first. */
static bool glyph_has(int glyph, int column, int row) {
    return glyph != LUDO_FONT_BLANK && column >= -1 && column < 7 &&
           (ludo_font_glyphs[glyph][row] >> (column + 1) & 1) != 0;
}

/* Whether the glyph is at (x, y), each of its pixels `size` by `size`, and nothing else is in its
   room. */
static bool shows_glyph(const fixture *f, int x, int y, int size, int glyph) {
    for (int i = 0; i < 6 * 12 * size * size; i++) {
        const int across = i % (6 * size);
        const int down = i / (6 * size);
        const bool set = glyph_has(glyph, across / size, down / size);
        if (!near_to(pixel_at(f, x + across, y + down), set ? WHITE : BLACK, 1)) {
            return false;
        }
    }
    return true;
}

/* Drawn by hand from the letters that nekomata shows. */
static void text_at_twelve_is_monogram_pixel_for_pixel(void) {
    static const char *const picture[12] = {
        "............", "............", "............", ".###........",
        "#...#.......", "#...#..####.", "#...#.#...#.", "#####.#...#.",
        "#...#.#...#.", "#...#..####.", "..........#.", ".......###..",
    };
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    begin(&f);
    const ludo_text_desc text = text_of("Ag", 12, 100, 50);
    f.host.fill_text(f.host.context, f.constants.screen, &text);
    read_frame(&f);
    for (int i = 0; i < 12 * 12; i++) {
        LUDO_CHECK(
            shows(&f, 100 + i % 12, 50 + i / 12, picture[i / 12][i % 12] == '#' ? WHITE : BLACK));
    }
    present(&f);
    close_host(&f);
}

static void every_character_has_a_glyph(void) {
    const int box = LUDO_FONT_GLYPH_COUNT - 1;
    for (uint32_t c = 0x21; c <= 0xFF; c++) {
        const int glyph = ludo_font_glyph(c);
        if (c >= 0x7F && c <= 0xA0) {
            LUDO_CHECK(glyph == (c == 0xA0 ? LUDO_FONT_BLANK : box));
            continue;
        }
        int pixels = 0;
        for (int i = 0; i < 8 * 12; i++) {
            pixels += glyph_has(glyph, i % 8 - 1, i / 8) ? 1 : 0;
        }
        LUDO_CHECK(glyph != box && pixels > 0);
    }
    /* U+00AD, which monogram does not have. */
    LUDO_CHECK(memcmp(ludo_font_glyphs[ludo_font_glyph(0xAD)],
                      ludo_font_glyphs[ludo_font_glyph('-')], LUDO_FONT_LINE) == 0);
}

static void text_is_drawn_where_it_is_measured(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    begin(&f);
    /* A, a space, e acute, then three with no glyph: a euro sign, a byte that is
       not UTF-8, and a newline. */
    ludo_text_desc text = text_of("A \xC3\xA9\xE2\x82\xAC\xFF\n", 12, 100, 50);
    f.host.fill_text(f.host.context, f.constants.screen, &text);
    ludo_text_metrics metrics = f.host.measure_text(f.host.context, &text);
    LUDO_CHECK(metrics.advance == 36.0f);
    read_frame(&f);
    LUDO_CHECK(shows_glyph(&f, 100, 50, 1, 'A' - 0x21));
    LUDO_CHECK(shows_glyph(&f, 106, 50, 1, LUDO_FONT_BLANK));
    LUDO_CHECK(shows_glyph(&f, 112, 50, 1, ludo_font_glyph(0xE9)));
    for (int i = 3; i < 6; i++) {
        LUDO_CHECK(shows_glyph(&f, 100 + 6 * i, 50, 1, LUDO_FONT_GLYPH_COUNT - 1));
    }
    LUDO_CHECK(shows_glyph(&f, 136, 50, 1, LUDO_FONT_BLANK));
    present(&f);

    text = text_of("0123456789", 12, 7, 9);
    metrics = f.host.measure_text(f.host.context, &text);
    LUDO_CHECK(metrics.advance == 60.0f && metrics.bounds.size.x == 60.0f);
    LUDO_CHECK(metrics.bounds.size.y == 12.0f);

    /* Every drawn pixel is in the bounds, wherever the anchor puts them. */
    begin(&f);
    text = text_of("[]", 48, 640, 360);
    text.anchor = (ludo_vec2){1.0f, 0.5f};
    metrics = f.host.measure_text(f.host.context, &text);
    LUDO_CHECK(metrics.advance == 48.0f);
    LUDO_CHECK(metrics.bounds.position.x == 592.0f && metrics.bounds.position.y == 336.0f);
    LUDO_CHECK(metrics.bounds.size.x == 48.0f && metrics.bounds.size.y == 48.0f);
    f.host.fill_text(f.host.context, f.constants.screen, &text);
    fill(&f, metrics.bounds.position.x, metrics.bounds.position.y, metrics.bounds.size.x,
         metrics.bounds.size.y, RED);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){592, 336, 48, 48}, RED, BLACK));
    present(&f);

    text = text_of("", 8, 0, 0);
    LUDO_CHECK(f.host.measure_text(f.host.context, &text).advance == 0.0f);
    /* A zero byte is a character like any other: it does not end the text. */
    text = (ludo_text_desc){.text = (const uint8_t *)"a\0b", .text_len = 3, .font_size = 10};
    LUDO_CHECK(f.host.measure_text(f.host.context, &text).advance == 15.0f);
    close_host(&f);
}

/* The brightest pixel of a row of the window, or of a column. */
static int brightest(const fixture *f, SDL_Rect in) {
    int best = 0;
    for (int y = in.y; y < in.y + in.h; y++) {
        for (int x = in.x; x < in.x + in.w; x++) {
            best = SDL_max(best, pixel_at(f, x, y).g);
        }
    }
    return best;
}

/* The glyph, at this place or beside it: which way half a pixel is rounded is not the test's to
   say. */
static bool shows_glyph_near(const fixture *f, float x, float y, int size, int glyph) {
    for (int place = 0; place < 9; place++) {
        if (shows_glyph(f, (int)roundf(x) + place % 3 - 1, (int)roundf(y) + place / 3 - 1, size,
                        glyph)) {
            return true;
        }
    }
    return false;
}

/* Two letters that have no pixel in their last column, so the test can look at each alone. In a
   room of `width` by `height`, the first's at (left, top). */
static bool shows_letters(const fixture *f, const char *two, float left, float top, float width,
                          float height, int size) {
    const float before = SDL_max(width - 6.0f * (float)size, 0.0f) / 2.0f;
    const float above = (height - 12.0f * (float)size) / 2.0f;
    for (int i = 0; i < 2; i++) {
        if (!shows_glyph_near(f, left + (float)i * width + before, top + above, size,
                              ludo_font_glyph((unsigned char)two[i]))) {
            return false;
        }
    }
    return true;
}

/* Where the canvas is in what is read: the picture that was drawn into, which below a render scale
   of 1 has no bars. */
typedef struct canvas_place {
    float k;
    float bar_x;
    float bar_y;
} canvas_place;

static canvas_place place_of_canvas(int width, int height, float render_scale) {
    const float across = (float)width / (float)LUDO_CANVAS_WIDTH;
    const float down = (float)height / (float)LUDO_CANVAS_HEIGHT;
    const float k = SDL_min(across, down) * render_scale;
    if (render_scale < 1.0f) {
        return (canvas_place){.k = k};
    }
    return (canvas_place){.k = k,
                          .bar_x = ((float)width - (float)LUDO_CANVAS_WIDTH * k) / 2.0f,
                          .bar_y = ((float)height - (float)LUDO_CANVAS_HEIGHT * k) / 2.0f};
}

/* #404: in each window, every pixel of the font is as many of the window's as the table says, with
   none in between, where the text is measured to be. */
static void text_is_whole_in_every_window(void) {
    static const struct {
        int width;
        int height;
        float render_scale;
        float font_size;
        int size;
    } rows[] = {
        {1100, 734, 1, 12, 1},    {1100, 734, 1, 16, 1},     {1100, 734, 1, 24, 1},
        {1100, 734, 1, 36, 2},    {1100, 734, 1, 40, 3}, /* letters never touch */
        {1280, 720, 1, 12, 1},    {1280, 720, 1, 16, 1},     {1280, 720, 1, 24, 2},
        {1906, 1072, 1, 12, 1},   {1906, 1072, 1, 16, 2},    {1906, 1072, 1, 24, 3},
        {1920, 1080, 1, 12, 1},   {1920, 1080, 1, 16, 2},    {1920, 1080, 1, 24, 3},
        {1280, 720, 1, 36, 3},    {1280, 720, 1, 60, 5},     {1280, 720, 1, 80, 7},
        {1280, 1000, 1, 32, 2},   {1700, 720, 1, 48, 4}, /* bars */
        {1280, 720, 0.5f, 48, 2}, {1280, 720, 0.75f, 48, 3}, {1920, 1080, 0.5f, 40, 2},
    };
    for (size_t i = 0; i < SDL_arraysize(rows); i++) {
        fixture f;
        if (!open_host(&f, rows[i].width, rows[i].height)) {
            return;
        }
        f.host.set_render_scale(f.host.context, rows[i].render_scale);
        const canvas_place canvas =
            place_of_canvas(rows[i].width, rows[i].height, rows[i].render_scale);
        const float k = canvas.k;
        for (int step = 0; step < 6; step++) {
            const float at = 200.0f + (float)step * 0.37f;
            const float line = rows[i].font_size;
            begin(&f);
            ludo_text_desc text = text_of("i:", line, at, at);
            f.host.fill_text(f.host.context, f.constants.screen, &text);
            text = text_of("i:", line, at + 400.0f, at + 200.0f);
            text.anchor = (ludo_vec2){1.0f, 1.0f};
            f.host.fill_text(f.host.context, f.constants.screen, &text);
            read_frame(&f);
            present(&f);
            const float width = line / 2.0f * k;
            const float left = canvas.bar_x + at * k;
            const float top = canvas.bar_y + at * k;
            const bool whole =
                shows_letters(&f, "i:", left, top, width, line * k, rows[i].size) &&
                shows_letters(&f, "i:", left + 400.0f * k - 2.0f * width, top + (200.0f - line) * k,
                              width, line * k, rows[i].size);
            LUDO_CHECK(whole);
            if (!whole) {
                (void)fprintf(stderr, "text at %g in %dx%d, at %g\n", (double)line, rows[i].width,
                              rows[i].height, (double)at);
            }
        }
        close_host(&f);
    }
}

/* #257: at any window and render scale, small text has every pixel of its glyphs and none in
   between, and each side of a thin frame shows, wherever they are. */
static void small_text_and_thin_strokes_are_whole(void) {
    static const struct {
        int width;
        int height;
        float render_scale;
    } windows[] = {{550, 309, 1.0f},  {1100, 648, 0.5f}, {960, 540, 1.0f},
                   {640, 500, 1.0f},  {900, 360, 1.0f}, /* bars above and below, and at the sides */
                   {1280, 720, 0.5f}, {1280, 720, 0.25f}};
    for (size_t w = 0; w < SDL_arraysize(windows); w++) {
        fixture f;
        if (!open_host(&f, windows[w].width, windows[w].height)) {
            return;
        }
        f.host.set_render_scale(f.host.context, windows[w].render_scale);
        const canvas_place canvas =
            place_of_canvas(windows[w].width, windows[w].height, windows[w].render_scale);
        const float k = canvas.k;
        for (int step = 0; step < 16; step++) {
            const float at = 200.0f + (float)step * 0.37f;
            /* From two pixels to a character to nearly nine. */
            const float wanted = 2.0f + (float)step * 0.43f;
            const float font_size = 2.0f * wanted / k;
            const float size = SDL_max(wanted, 5.0f);
            begin(&f);
            ludo_text_desc text = text_of("i:", font_size, at, at);
            f.host.fill_text(f.host.context, f.constants.screen, &text);
            text = text_of("i:", font_size, at + 100.0f, at + 180.0f);
            text.anchor = (ludo_vec2){1.0f, 1.0f};
            f.host.fill_text(f.host.context, f.constants.screen, &text);
            const ludo_rect_stroke_desc frame = {.position = {at + 200.0f, at},
                                                 .size = {100.0f, 100.0f},
                                                 .thickness = 1.0f,
                                                 .paint = solid(WHITE)};
            f.host.stroke_rect(f.host.context, f.constants.screen, &frame);
            line(&f, (ludo_vec2){at, at + 200.0f}, (ludo_vec2){at + 100.0f, at + 200.0f}, 0.5f,
                 WHITE);
            line(&f, (ludo_vec2){at + 200.0f, at + 200.0f}, (ludo_vec2){at + 200.0f, at + 300.0f},
                 0.5f, WHITE);
            read_frame(&f);
            present(&f);
            const int x = (int)(canvas.bar_x + at * k);
            const int y = (int)(canvas.bar_y + at * k);
            const int hundred = (int)(100.0f * k);
            const float left = canvas.bar_x + at * k;
            const float top = canvas.bar_y + at * k;
            /* Each letter is where it is measured to be, and grows only under five pixels. */
            LUDO_CHECK(shows_letters(&f, "i:", left, top, size, 2.0f * size, 1));
            LUDO_CHECK(shows_letters(&f, "i:", left + 100.0f * k - 2.0f * size,
                                     top + 180.0f * k - 2.0f * size, size, 2.0f * size, 1));
            const int near = 4;
            const SDL_Rect sides[] = {
                {x + hundred * 5 / 2, y - near, 1, 2 * near}, /* the frame's top */
                {x + hundred * 5 / 2, y + hundred - near, 1, 2 * near + 1},
                {x + 2 * hundred - near, y + hundred / 2, 2 * near + 2, 1},
                {x + 3 * hundred - near, y + hundred / 2, 2 * near + 3, 1},
                {x + hundred / 2, y + 2 * hundred - near, 1, 2 * near + 2},
                {x + 2 * hundred - near, y + hundred * 5 / 2, 2 * near + 2, 1},
            };
            for (size_t i = 0; i < SDL_arraysize(sides); i++) {
                const bool whole = brightest(&f, sides[i]) == 255;
                LUDO_CHECK(whole);
                if (!whole) {
                    (void)fprintf(stderr, "window %zu, at %g, side %zu\n", w, (double)at, i);
                }
            }
        }
        close_host(&f);
    }
}

/* ---- The camera (ch6 4.2.9) ------------------------------------------------------ */

static void look(fixture *f, ludo_camera camera) {
    f->host.set_camera(f->host.context, f->constants.screen, &camera);
}

typedef struct seen_through {
    ludo_vec2 origin; /* the canvas in the picture, as in shows_line */
    ludo_vec2 scale;
    ludo_camera camera;
} seen_through;

/* The world point that ch6 4.2.9.1 draws at a pixel's centre. */
static ludo_vec2 seen_at(const seen_through *by, int x, int y) {
    const float across = ((float)x + 0.5f - by->origin.x) / by->scale.x - 640.0f;
    const float down = ((float)y + 0.5f - by->origin.y) / by->scale.y - 360.0f;
    const float c = cosf(by->camera.angle);
    const float s = sinf(by->camera.angle);
    return (ludo_vec2){by->camera.position.x + (across * c - down * s) / by->camera.zoom,
                       by->camera.position.y + (across * s + down * c) / by->camera.zoom};
}

/* How far inside a shape a point is, and negative outside. */
static float inside_box(ludo_vec2 at, SDL_FRect box) {
    const float x = SDL_min(at.x - box.x, box.x + box.w - at.x);
    const float y = SDL_min(at.y - box.y, box.y + box.h - at.y);
    return SDL_min(x, y);
}

static float inside_ellipse(ludo_vec2 at, SDL_FRect box) {
    const float x = (at.x - box.x) / box.w * 2.0f - 1.0f;
    const float y = (at.y - box.y) / box.h * 2.0f - 1.0f;
    return (1.0f - hypotf(x, y)) * SDL_min(box.w, box.h) / 2.0f;
}

static float inside_line(ludo_vec2 at, ludo_vec2 a, ludo_vec2 b, float half) {
    const ludo_vec2 along = {b.x - a.x, b.y - a.y};
    const ludo_vec2 from = {at.x - a.x, at.y - a.y};
    const float t = (from.x * along.x + from.y * along.y) / (along.x * along.x + along.y * along.y);
    const float on = SDL_clamp(t, 0.0f, 1.0f);
    return half - hypotf(from.x - on * along.x, from.y - on * along.y);
}

/* The least a point is inside the three sides, whichever way they go round. */
static float inside_triangle(ludo_vec2 at, const ludo_vec2 corners[3]) {
    float least = INFINITY;
    for (int i = 0; i < 3; i++) {
        const ludo_vec2 a = corners[i];
        const ludo_vec2 b = corners[(i + 1) % 3];
        const ludo_vec2 other = corners[(i + 2) % 3];
        const float x = (b.x - a.x) / hypotf(b.x - a.x, b.y - a.y);
        const float y = (b.y - a.y) / hypotf(b.x - a.x, b.y - a.y);
        const float away = (at.x - a.x) * y - (at.y - a.y) * x;
        const float inside = (other.x - a.x) * y - (other.y - a.y) * x;
        least = SDL_min(least, inside > 0 ? away : -away);
    }
    return least;
}

/* What has an outline: a part of a larger image, with a hole, a gap, pixels that touch at a corner,
   and solid ones at its edges. Beside it, the image is solid. */
enum { MASK_WIDTH = 8, MASK_HEIGHT = 5 };
static const char *const mask[MASK_HEIGHT] = {"##..####", "#..#...#", "####.#.#", ".#.#.###",
                                              "..###..#"};

static bool is_masked(int x, int y) {
    return x >= 0 && y >= 0 && x < MASK_WIDTH && y < MASK_HEIGHT && mask[y][x] == '#';
}

/* A solid pixel is red with an alpha of 128, and one that is not has 127 (ch6 4.7.8). */
static ludo_image_id load_mask(fixture *f) {
    char path[512];
    (void)snprintf(path, sizeof path, "%s/mask.png", files);
    SDL_Surface *s = SDL_CreateSurface(MASK_WIDTH + 2, MASK_HEIGHT + 2, SDL_PIXELFORMAT_RGBA32);
    LUDO_CHECK(s != NULL && SDL_FillSurfaceRect(s, NULL, SDL_MapSurfaceRGBA(s, 0, 0, 255, 255)));
    for (int i = 0; i < MASK_WIDTH * MASK_HEIGHT; i++) {
        const int x = i % MASK_WIDTH;
        const int y = i / MASK_WIDTH;
        LUDO_CHECK(SDL_WriteSurfacePixel(s, x + 1, y + 1, 255, 0, 0, is_masked(x, y) ? 128 : 127));
    }
    LUDO_CHECK(SDL_SavePNG(s, path));
    SDL_DestroySurface(s);
    const ludo_image_id whole = ludo_platform_load_image(f->platform, path);
    LUDO_CHECK(whole != LUDO_HANDLE_NONE);
    return slice(f, whole, 1, 1, MASK_WIDTH, MASK_HEIGHT);
}

/* How far inside the outline of the mask a point is, drawn over a box from its left. */
static float inside_outline(ludo_vec2 at, SDL_FRect box, float half) {
    const float w = box.w / (float)MASK_WIDTH;
    const float h = box.h / (float)MASK_HEIGHT;
    float most = -INFINITY;
    if (inside_box(at, box) < -half) {
        return inside_box(at, box) + half;
    }
    for (int y = 0; y <= MASK_HEIGHT; y++) {
        for (int x = 0; x <= MASK_WIDTH; x++) {
            const ludo_vec2 corner = {box.x + (float)x * w, box.y + (float)y * h};
            if (is_masked(x, y) != is_masked(x, y - 1)) {
                const ludo_vec2 end = {corner.x + w, corner.y};
                most = SDL_max(most, inside_line(at, corner, end, half));
            }
            if (is_masked(x, y) != is_masked(x - 1, y)) {
                const ludo_vec2 end = {corner.x, corner.y + h};
                most = SDL_max(most, inside_line(at, corner, end, half));
            }
        }
    }
    return most;
}

enum {
    CAMERA_RECT,
    CAMERA_ELLIPSE,
    CAMERA_STROKE,
    CAMERA_LINE,
    CAMERA_RING,
    CAMERA_TRIANGLE,
    CAMERA_TRIANGLE_STROKE,
    CAMERA_OUTLINE,
    CAMERA_SPRITE,
    CAMERA_TEXT,
    CAMERA_SHAPES
};
static const ludo_vec2 camera_triangle[3] = {{230, 170}, {390, 205}, {270, 260}};
static const SDL_FRect camera_box = {220, 150, 160, 100};
static const ludo_vec2 camera_line[2] = {{220, 150}, {400, 260}};
static const SDL_Rect camera_part = {16, 8, 8, 5};
#define CAMERA_THICKNESS 12.0f
#define CAMERA_SPRITE_ANGLE 0.4f

static void draw_under_camera(fixture *f, int which, ludo_image_id part, ludo_image_id holed) {
    const ludo_paint half = solid((ludo_color){255, 255, 255, 128}); /* once each */
    const ludo_vec2 position = {camera_box.x, camera_box.y};
    const ludo_vec2 size = {camera_box.w, camera_box.h};
    if (which == CAMERA_RECT) {
        const ludo_rect_desc it = {.position = position, .size = size, .paint = half};
        f->host.fill_rect(f->host.context, f->constants.screen, &it);
    } else if (which == CAMERA_ELLIPSE) {
        const ludo_ellipse_desc it = {.position = position, .size = size, .paint = half};
        f->host.fill_ellipse(f->host.context, f->constants.screen, &it);
    } else if (which == CAMERA_STROKE) {
        const ludo_rect_stroke_desc it = {
            .position = position, .size = size, .thickness = CAMERA_THICKNESS, .paint = half};
        f->host.stroke_rect(f->host.context, f->constants.screen, &it);
    } else if (which == CAMERA_LINE) {
        line(f, camera_line[0], camera_line[1], CAMERA_THICKNESS, half.color);
    } else if (which == CAMERA_RING) {
        ring(f, camera_box, CAMERA_THICKNESS, half.color);
    } else if (which == CAMERA_TRIANGLE) {
        triangle(f, camera_triangle, half.color);
    } else if (which == CAMERA_TRIANGLE_STROKE) {
        triangle_stroke(f, camera_triangle, CAMERA_THICKNESS, half.color);
    } else if (which == CAMERA_OUTLINE) {
        ludo_sprite_desc it = sprite_of(holed, 300, 200, camera_box.w, camera_box.h);
        it.angle = CAMERA_SPRITE_ANGLE;
        it.flip_horizontal = true;
        it.paint = half;
        outline(f, it, CAMERA_THICKNESS);
    } else if (which == CAMERA_SPRITE) {
        ludo_sprite_desc it = sprite_of(part, 300, 200, camera_box.w, camera_box.h);
        it.angle = CAMERA_SPRITE_ANGLE;
        it.flip_horizontal = true;
        sprite(f, it);
    } else {
        ludo_text_desc it = text_of("Eg", 120, 300, 200);
        it.anchor = (ludo_vec2){0.5f, 0.5f};
        f->host.fill_text(f->host.context, f->constants.screen, &it);
    }
}

/* A point of the world as the sprite has it before it is turned about (300, 200). */
static ludo_vec2 in_the_sprite(ludo_vec2 at) {
    const float c = cosf(CAMERA_SPRITE_ANGLE);
    const float s = sinf(CAMERA_SPRITE_ANGLE);
    const ludo_vec2 off = {at.x - 300, at.y - 200};
    return (ludo_vec2){300 + off.x * c + off.y * s, 200 - off.x * s + off.y * c};
}

/* The colour of a point of the world, or false within `slack` of an edge, where either side is
   right. */
static bool colour_under_camera(int which, ludo_vec2 at, float pixel, float slack,
                                ludo_color *out) {
    const float half = SDL_max(CAMERA_THICKNESS, pixel * 1.001f) / 2.0f; /* ch6 4.6.1.1 */
    float inside = 0.0f;
    *out = (ludo_color){128, 128, 128, 255};
    if (which == CAMERA_RECT) {
        inside = inside_box(at, camera_box);
    } else if (which == CAMERA_ELLIPSE) {
        inside = inside_ellipse(at, camera_box);
    } else if (which == CAMERA_STROKE) {
        SDL_FRect outer = camera_box;
        outer.x -= half;
        outer.y -= half;
        outer.w += 2 * half;
        outer.h += 2 * half;
        SDL_FRect inner = camera_box;
        inner.x += half;
        inner.y += half;
        inner.w -= 2 * half;
        inner.h -= 2 * half;
        inside = SDL_min(inside_box(at, outer), -inside_box(at, inner));
    } else if (which == CAMERA_LINE) {
        inside = inside_line(at, camera_line[0], camera_line[1], half);
    } else if (which == CAMERA_RING) {
        SDL_FRect outer = camera_box;
        outer.x -= half;
        outer.y -= half;
        outer.w += 2 * half;
        outer.h += 2 * half;
        SDL_FRect inner = camera_box;
        inner.x += half;
        inner.y += half;
        inner.w -= 2 * half;
        inner.h -= 2 * half;
        inside = SDL_min(inside_ellipse(at, outer), -inside_ellipse(at, inner));
    } else if (which == CAMERA_TRIANGLE) {
        inside = inside_triangle(at, camera_triangle);
    } else if (which == CAMERA_TRIANGLE_STROKE) {
        inside = half - fabsf(inside_triangle(at, camera_triangle)); /* the mitres too */
    } else if (which == CAMERA_OUTLINE) {
        ludo_vec2 own = in_the_sprite(at);
        own.x = 600 - own.x; /* flipped */
        inside = inside_outline(own, camera_box, half);
    } else if (which == CAMERA_SPRITE) {
        const ludo_vec2 own = in_the_sprite(at);
        const float texel_w = camera_box.w / (float)camera_part.w;
        const float texel_h = camera_box.h / (float)camera_part.h;
        const float across = (camera_box.x + camera_box.w - own.x) / texel_w; /* flipped */
        const float down = (own.y - camera_box.y) / texel_h;
        const float to_side = fabsf(across - roundf(across)) * texel_w;
        const float to_end = fabsf(down - roundf(down)) * texel_h;
        inside = inside_box(own, camera_box);
        *out = numbered(camera_part.x + (int)across, camera_part.y + (int)down);
        slack += 0.1f; /* a slice is read a little inside its edges */
        if (inside > 0 && SDL_min(to_side, to_end) < slack) {
            return false;
        }
    } else {
        const SDL_FRect words = {240, 140, 120, 120};
        const float across = (at.x - words.x) / 10.0f; /* a glyph's pixel is 10 units */
        const float down = (at.y - words.y) / 10.0f;
        slack += 0.71f * pixel; /* each letter is on a whole pixel of the window */
        inside = inside_box(at, words);
        if (inside > 0) {
            const int column = (int)across;
            const int glyph = ludo_font_glyph(column < 6 ? 'E' : 'g');
            *out = glyph_has(glyph, column % 6, (int)down) ? WHITE : BLACK;
            const float side = SDL_min(fabsf(across - roundf(across)), fabsf(down - roundf(down)));
            if (side * 10.0f < slack) {
                return false;
            }
        }
    }
    if (fabsf(inside) < slack) {
        return false;
    }
    *out = inside > 0 ? *out : BLACK;
    return true;
}

static bool shows_through(const fixture *f, int which, const seen_through *by) {
    const float pixel = 1.0f / (SDL_min(by->scale.x, by->scale.y) * by->camera.zoom);
    int drawn = 0;
    for (int y = 0; f->frame != NULL && y < f->frame->h; y++) {
        for (int x = 0; x < f->frame->w; x++) {
            const SDL_FPoint canvas = {((float)x + 0.5f - by->origin.x) / by->scale.x,
                                       ((float)y + 0.5f - by->origin.y) / by->scale.y};
            ludo_color want = BLACK;
            if (canvas.x > 0 && canvas.x < 1280 && canvas.y > 0 && canvas.y < 720 &&
                !colour_under_camera(which, seen_at(by, x, y), pixel, 0.03f * pixel, &want)) {
                continue;
            }
            drawn += near_to(want, BLACK, 1) ? 0 : 1;
            if (!shows(f, x, y, want)) {
                return false;
            }
        }
    }
    return drawn > 20;
}

/* Each call under each camera, pixel by pixel: position, zoom, angle, and all of them, in windows
   of other sizes, and below a render scale of 1. */
static void every_call_goes_through_the_camera(void) {
    static const ludo_camera cameras[] = {
        {{640, 360}, 1, 0},       {{637, 365}, 1, 0}, /* the identity, and a screen that shakes */
        {{300.4f, 199.7f}, 1, 0}, {{300, 200}, 2.5f, 0},     {{500, 100}, 0.7f, 0},
        {{300, 200}, 1, 0.5f},    {{250, 220}, 1.7f, -2.2f}, {{320, 180}, 1.3f, SDL_PI_F / 2},
        {{390, 260}, 6, 1},       {{-2000, 300}, 0.2f, 3},
    };
    static const struct {
        int width;
        int height;
        float render_scale;
        ludo_vec2 origin;
        ludo_vec2 scale;
    } windows[] = {
        {1280, 720, 1, {0, 0}, {1, 1}},
        {500, 300, 1, {0, 9}, {0.390625f, 0.390625f}},                    /* bars */
        {900, 360, 0.6875f, {0, 0}, {440.0f / 1280.0f, 248.0f / 720.0f}}, /* whole pixels */
    };
    for (size_t w = 0; w < SDL_arraysize(windows); w++) {
        fixture f;
        if (!open_host(&f, windows[w].width, windows[w].height)) {
            return;
        }
        f.host.set_render_scale(f.host.context, windows[w].render_scale);
        const ludo_image_id part =
            slice(&f, load_numbered(&f, 64, 32), (float)camera_part.x, (float)camera_part.y,
                  (float)camera_part.w, (float)camera_part.h);
        const ludo_image_id holed = load_mask(&f);
        for (int i = 0; i < (int)SDL_arraysize(cameras) * CAMERA_SHAPES; i++) {
            const int which = i % CAMERA_SHAPES;
            const seen_through by = {.origin = windows[w].origin,
                                     .scale = windows[w].scale,
                                     .camera = cameras[i / CAMERA_SHAPES]};
            if (by.camera.zoom < 0.5f && w != 0) {
                continue; /* too little of it to look at */
            }
            /* Else its pixels are another size: text_turns_and_grows_with_the_camera. */
            const float letter = 10.0f * by.camera.zoom * by.scale.y;
            if (which == CAMERA_TEXT && (letter < 2.5f || fabsf(letter - roundf(letter)) > 0.01f)) {
                continue;
            }
            begin(&f);
            look(&f, by.camera);
            draw_under_camera(&f, which, part, holed);
            read_frame(&f);
            const bool as = shows_through(&f, which, &by);
            if (!as) {
                (void)fprintf(stderr, "window %zu, camera %d, call %d\n", w, i / CAMERA_SHAPES,
                              which);
            }
            LUDO_CHECK(as);
            present(&f);
        }
        close_host(&f);
    }
}

/* ---- Triangles and outlines ------------------------------------------------------ */

static const ludo_color HALF_WHITE = {255, 255, 255, 128};
static const ludo_color ONCE = {128, 128, 128, 255}; /* that, over black */

static bool same_frame(const SDL_Surface *one, const SDL_Surface *other) {
    if (one == NULL || other == NULL || one->w != other->w || one->h != other->h) {
        return false;
    }
    for (int y = 0; y < one->h; y++) {
        if (memcmp((const uint8_t *)one->pixels + y * one->pitch,
                   (const uint8_t *)other->pixels + y * other->pitch,
                   (size_t)one->w * SDL_BYTESPERPIXEL(one->format)) != 0) {
            return false;
        }
    }
    return true;
}

/* Each order of its points, filled and stroked, under a turned camera too, to the pixel. */
static void a_triangle_is_the_same_both_ways_round(void) {
    static const int orders[][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1},
                                    {2, 1, 0}, {1, 0, 2}, {0, 2, 1}};
    static const ludo_vec2 shapes[][3] = {
        {{100, 100}, {400, 180}, {220, 420}},
        {{100, 100}, {400, 100}, {100, 300}}, /* level, and upright */
        {{100, 300}, {250, 100}, {400, 300}},
        {{100.3f, 100.7f}, {900.1f, 104.2f}, {500.5f, 110.9f}}, /* nearly flat */
    };
    static const ludo_camera cameras[] = {{{640, 360}, 1, 0}, {{300, 200}, 1.7f, 0.6f}};
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    for (size_t i = 0; i < SDL_arraysize(shapes) * SDL_arraysize(cameras) * 2; i++) {
        const ludo_vec2 *of = shapes[i / 2 / SDL_arraysize(cameras)];
        SDL_Surface *first = NULL;
        for (size_t k = 0; k < SDL_arraysize(orders); k++) {
            const ludo_vec2 at[3] = {of[orders[k][0]], of[orders[k][1]], of[orders[k][2]]};
            begin(&f);
            look(&f, cameras[i / 2 % SDL_arraysize(cameras)]);
            if (i % 2 == 0) {
                triangle(&f, at, HALF_WHITE);
            } else {
                triangle_stroke(&f, at, 9, HALF_WHITE);
            }
            read_frame(&f);
            present(&f);
            if (k == 0) {
                LUDO_CHECK(!shows_nothing(&f));
                first = f.frame;
                f.frame = NULL;
            } else {
                LUDO_CHECK(same_frame(first, f.frame));
            }
        }
        SDL_DestroySurface(first);
    }
    close_host(&f);
}

/* A fan round a point, whose sides go every way, some of them through pixel centres. In a
   half-clear paint each pixel of it is drawn once: none is left out along a side, and none is drawn
   twice. */
static void triangles_share_a_side_without_a_seam(void) {
    static const ludo_vec2 rim[] = {{100, 100}, {300.5f, 100}, {500.5f, 100.5f}, {620, 100},
                                    {620, 300}, {620, 500},    {411.7f, 500},    {200, 500},
                                    {100, 500}, {100, 260.5f}};
    static const ludo_vec2 hubs[] = {{300.5f, 260.5f}, {333.3f, 271.9f}, {360, 300}};
    static const struct {
        int width;
        int height;
        ludo_camera camera;
    } views[] = {{1280, 720, {{640, 360}, 1, 0}},
                 {1280, 720, {{360, 300}, 1.3f, 0.7f}},
                 {500, 300, {{360, 300}, 1, -0.4f}}};
    for (size_t v = 0; v < SDL_arraysize(views); v++) {
        fixture f;
        if (!open_host(&f, views[v].width, views[v].height)) {
            return;
        }
        for (size_t i = 0; i < SDL_arraysize(hubs); i++) {
            begin(&f);
            look(&f, views[v].camera);
            for (size_t k = 0; k < SDL_arraysize(rim); k++) {
                const ludo_vec2 next = rim[(k + 1) % SDL_arraysize(rim)];
                const ludo_vec2 at[3] = {hubs[i], k % 2 == 0 ? rim[k] : next,
                                         k % 2 == 0 ? next : rim[k]};
                triangle(&f, at, HALF_WHITE);
            }
            read_frame(&f);
            present(&f);
            int drawn = 0;
            int wrong = 0;
            for (int y = 0; f.frame != NULL && y < f.frame->h; y++) {
                int first = -1; /* it is convex, but for less than a pixel at the top */
                int last = -1;
                int count = 0;
                for (int x = 0; x < f.frame->w; x++) {
                    const ludo_color got = pixel_at(&f, x, y);
                    if (near_to(got, BLACK, 1)) {
                        continue;
                    }
                    wrong += near_to(got, ONCE, 1) ? 0 : 1;
                    first = first < 0 ? x : first;
                    last = x;
                    count++;
                }
                wrong += count == 0 || count == last - first + 1 ? 0 : 1;
                drawn += count;
            }
            LUDO_CHECK(wrong == 0 && drawn > 5000);
            if (wrong != 0) {
                (void)fprintf(stderr, "view %zu, hub %zu: %d wrong\n", v, i, wrong);
            }
        }
        close_host(&f);
    }
}

/* ch6 4.6.2. A little less thick, and there is a hole. */
static void a_stroke_as_thick_as_its_shape_fills_it(void) {
    /* The circle in this triangle is 50 across at (150, 125), and its corners grow by as much. */
    static const ludo_vec2 corners[3] = {{125, 100}, {200, 100}, {125, 200}};
    static const ludo_vec2 grown[3] = {{100, 75}, {250, 75}, {100, 275}};
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    begin(&f);
    triangle_stroke(&f, corners, 50, HALF_WHITE);
    read_frame(&f);
    present(&f);
    SDL_Surface *thick = f.frame;
    f.frame = NULL;
    begin(&f);
    triangle(&f, grown, HALF_WHITE);
    read_frame(&f);
    LUDO_CHECK(same_frame(thick, f.frame));
    LUDO_CHECK(shows(&f, 150, 125, ONCE) && shows(&f, 101, 76, ONCE));
    SDL_DestroySurface(thick);
    present(&f);

    begin(&f);
    triangle_stroke(&f, corners, 40, HALF_WHITE);
    ring(&f, (SDL_FRect){400, 100, 80, 40}, 40, HALF_WHITE);
    ring(&f, (SDL_FRect){600, 100, 80, 40}, 30, HALF_WHITE);
    ring(&f, (SDL_FRect){840, 120, 0, 0}, 40, HALF_WHITE); /* no size: a dot */
    outline(&f, silhouette_of(f.constants.debug_image, 1060, 120, 64, 64), 200);
    read_frame(&f);
    LUDO_CHECK(shows(&f, 150, 125, BLACK) && shows(&f, 140, 125, ONCE));
    LUDO_CHECK(shows(&f, 440, 120, ONCE) && shows(&f, 382, 120, ONCE) && shows(&f, 498, 120, ONCE));
    LUDO_CHECK(shows(&f, 640, 120, BLACK) && shows(&f, 586, 120, ONCE));
    LUDO_CHECK(shows(&f, 840, 120, ONCE) && shows(&f, 822, 120, ONCE) &&
               shows(&f, 818, 120, BLACK));
    LUDO_CHECK(shows(&f, 1060, 120, ONCE) && shows(&f, 1045, 105, ONCE));
    LUDO_CHECK(shows(&f, 1190, 120, ONCE) && shows(&f, 1194, 120, BLACK));
    present(&f);
    close_host(&f);
}

/* ch6 4.6.1.1: each row and column that the shape is in crosses its outline. */
static void thin_outlines_have_no_gap(void) {
    static const ludo_vec2 corners[3] = {{100, 100}, {400, 130}, {180, 400}};
    fixture f;
    if (!open_host(&f, 500, 300)) {
        return;
    }
    for (int which = 0; which < 3; which++) {
        begin(&f);
        if (which == 0) {
            triangle_stroke(&f, corners, 0.1f, RED);
        } else if (which == 1) {
            ring(&f, (SDL_FRect){100, 100, 300, 300}, 0.1f, RED);
        } else {
            ludo_sprite_desc it = silhouette_of(f.constants.debug_image, 250, 250, 300, 300);
            it.paint = solid(RED);
            it.angle = 0.3f;
            outline(&f, it, 0.1f);
        }
        read_frame(&f);
        present(&f);
        int first = -1;
        int last = -1;
        int rows = 0;
        for (int y = 0; f.frame != NULL && y < f.frame->h; y++) {
            bool any = false;
            for (int x = 0; x < f.frame->w; x++) {
                any = any || near_to(pixel_at(&f, x, y), RED, 1);
            }
            first = any && first < 0 ? y : first;
            last = any ? y : last;
            rows += any ? 1 : 0;
        }
        LUDO_CHECK(rows > 100 && rows == last - first + 1);
    }
    close_host(&f);
}

/* How many pixels are reached from the first one that is lit, by a side or a corner, and how many
   are lit in all. */
static bool is_in_one_piece(const fixture *f, ludo_color color, int least) {
    const int width = f->frame != NULL ? f->frame->w : 0;
    const int height = f->frame != NULL ? f->frame->h : 0;
    const size_t area = (size_t)width * (size_t)height;
    int *waiting = SDL_malloc((area + 1) * sizeof *waiting);
    bool *lit = SDL_calloc(area + 1, sizeof *lit);
    int count = 0;
    int reached = 0;
    int ends = 0;
    LUDO_CHECK(waiting != NULL && lit != NULL);
    for (int i = 0; waiting != NULL && lit != NULL && i < (int)area; i++) {
        const ludo_color got = pixel_at(f, i % width, i / width);
        lit[i] = near_to(got, color, 1);
        count += lit[i] ? 1 : 0;
        LUDO_CHECK(lit[i] || near_to(got, BLACK, 1)); /* once each */
        if (lit[i] && ends == 0) {
            waiting[ends++] = i;
        }
    }
    for (int i = 0; i < ends; i++) {
        for (int k = 0; k < 9; k++) {
            const int x = waiting[i] % width + k % 3 - 1;
            const int y = waiting[i] / width + k / 3 - 1;
            if (x >= 0 && y >= 0 && x < width && y < height && lit[y * width + x]) {
                lit[y * width + x] = false;
                waiting[ends++] = y * width + x;
                reached++;
            }
        }
    }
    SDL_free(waiting);
    SDL_free(lit);
    return reached == count && count >= least;
}

/* A flat one's band is under a pixel thick for a part of the way (ch6 4.6.4), and whole. */
static void a_thin_flat_ring_is_in_one_piece(void) {
    static const struct {
        SDL_FRect box;
        float thickness;
        float angle;
    } rings[] = {{{400, 300, 480, 48}, 1, 0},     {{600, 100, 48, 480}, 1, 0},
                 {{400, 300, 480, 5}, 1, 0},      {{600, 100, 5, 480}, 1, 0},
                 {{400, 300, 480, 48}, 0.2f, 1},  {{400, 300, 480, 20}, 1, 0.4f},
                 {{400, 300, 480, 20}, 1, -1.2f}, {{400.3f, 300.7f, 301.1f, 77.7f}, 1.2f, 0}};
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    for (size_t i = 0; i < SDL_arraysize(rings); i++) {
        const SDL_FRect box = rings[i].box;
        begin(&f);
        look(&f, (ludo_camera){
                     {box.x + box.w / 2 + 3.3f, box.y + box.h / 2 + 1.9f}, 1, rings[i].angle});
        ring(&f, box, rings[i].thickness, HALF_WHITE);
        read_frame(&f);
        present(&f);
        const bool as = is_in_one_piece(&f, ONCE, 400);
        LUDO_CHECK(as);
        if (!as) {
            (void)fprintf(stderr, "ring %zu\n", i);
        }
    }
    /* Beside the canvas, over its corner, and all round it. */
    begin(&f);
    ring(&f, (SDL_FRect){-300, 200, 200, 30}, 1, HALF_WHITE);
    ring(&f, (SDL_FRect){1400, 200, 200, 30}, 1, HALF_WHITE);
    ring(&f, (SDL_FRect){-600, -600, 2480, 1920}, 1, HALF_WHITE);
    read_frame(&f);
    LUDO_CHECK(shows_nothing(&f));
    ring(&f, (SDL_FRect){-100, -10, 200, 20}, 1, HALF_WHITE);
    read_frame(&f);
    LUDO_CHECK(is_in_one_piece(&f, ONCE, 90) && shows(&f, 0, 8, BLACK));
    present(&f);
    close_host(&f);
}

static void what_has_no_shape_draws_nothing(void) {
    static const ludo_vec2 none[][3] = {
        {{100, 100}, {200, 200}, {300, 300}},      {{100, 100}, {100, 100}, {300, 200}},
        {{100, 100}, {100, 100}, {100, 100}},      {{100, 100}, {NAN, 200}, {300, 100}},
        {{100, 100}, {200, INFINITY}, {300, 100}}, {{100, -100}, {200, -200}, {300, -100}}};
    static const ludo_vec2 good[3] = {{100, 100}, {400, 130}, {180, 400}};
    static const float no_thickness[] = {0, -9, NAN};
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    const ludo_sprite_desc shape = silhouette_of(f.constants.debug_image, 300, 300, 200, 200);
    begin(&f);
    for (size_t i = 0; i < SDL_arraysize(none); i++) {
        triangle(&f, none[i], RED);
        triangle_stroke(&f, none[i], 20, RED);
    }
    for (size_t i = 0; i < SDL_arraysize(no_thickness); i++) {
        triangle_stroke(&f, good, no_thickness[i], RED);
        ring(&f, (SDL_FRect){100, 100, 200, 200}, no_thickness[i], RED);
        outline(&f, shape, no_thickness[i]);
    }
    ring(&f, (SDL_FRect){100, 100, -5, 200}, 9, RED);
    ring(&f, (SDL_FRect){100, 100, NAN, 200}, 9, RED);
    ring(&f, (SDL_FRect){100, 100, INFINITY, 200}, 9, RED);
    ludo_sprite_desc bad = shape;
    bad.size.x = -200; /* no flip (ch6 4.7.2) */
    outline(&f, bad, 9);
    bad = shape;
    bad.position.x = NAN;
    outline(&f, bad, 9);
    bad.position.x = -3000;
    outline(&f, bad, 9);
    read_frame(&f);
    LUDO_CHECK(shows_nothing(&f));
    /* Far larger than the canvas, which is inside it. */
    const ludo_vec2 huge[3] = {{-3e38f, 3e38f}, {3e38f, 3e38f}, {0, -3e38f}};
    triangle(&f, huge, RED);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 160, 90}, RED, BLACK));
    triangle_stroke(&f, huge, 3e38f, GREEN);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 160, 90}, GREEN, BLACK));
    ludo_sprite_desc plain = shape;
    plain.paint = solid(BLUE);
    outline(&f, plain, 3e38f);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 160, 90}, BLUE, BLACK));
    present(&f);
    close_host(&f);
}

/* ch6 4.7.3, 4.7.9.2: its default paint is its own image, over the box that the outline fills. */
static void a_sprites_own_image_paints_its_outline(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id sheet = load_numbered(&f, 64, 32);
    const ludo_image_id part = slice(&f, sheet, 16, 8, 8, 4);
    for (int flipped = 0; flipped < 2; flipped++) {
        /* 160 by 80, and 40 thick: the image is over 200 by 120, so a pixel is 25 by 30. */
        ludo_sprite_desc it = sprite_of(part, 300, 200, 160, 80);
        it.flip_horizontal = flipped != 0;
        begin(&f);
        outline(&f, it, 40);
        read_frame(&f);
        int wrong = 0;
        for (int y = 145; y < 255; y++) {
            for (int x = 205; x < 395; x++) {
                const int across = (flipped != 0 ? 399 - x : x - 200) / 25;
                const bool hole = x >= 240 && x < 360 && y >= 180 && y < 220;
                const ludo_color want = hole ? BLACK : numbered(16 + across, 8 + (y - 140) / 30);
                const bool corner = (x < 220 || x >= 380) && (y < 160 || y >= 240); /* round */
                wrong += !corner && !near_to(pixel_at(&f, x, y), want, 1) ? 1 : 0;
            }
        }
        LUDO_CHECK(wrong == 0);
        LUDO_CHECK(shows(&f, 201, 141, BLACK) && shows(&f, 199, 200, BLACK));
        present(&f);
    }
    close_host(&f);
}

/* ch5 8.6: its shape is read again with it. */
static void an_outline_follows_an_edited_image(void) {
    fixture f;
    char path[512];
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    (void)snprintf(path, sizeof path, "%s/edited_shape.png", files);
    SDL_Surface *s = SDL_CreateSurface(2, 1, SDL_PIXELFORMAT_RGBA32);
    LUDO_CHECK(s != NULL && SDL_WriteSurfacePixel(s, 0, 0, 0, 0, 0, 255) &&
               SDL_WriteSurfacePixel(s, 1, 0, 0, 0, 0, 0) && SDL_SavePNG(s, path));
    const ludo_image_id image = ludo_platform_load_image(f.platform, path);
    const ludo_sprite_desc it = silhouette_of(image, 200, 200, 200, 100);
    begin(&f);
    outline(&f, it, 10);
    read_frame(&f);
    LUDO_CHECK(shows(&f, 100, 200, ONCE) && shows(&f, 200, 200, ONCE) &&
               shows(&f, 300, 200, BLACK));
    present(&f);
    LUDO_CHECK(s != NULL && SDL_WriteSurfacePixel(s, 1, 0, 0, 0, 0, 255) && SDL_SavePNG(s, path));
    LUDO_CHECK(ludo_platform_reload_image(f.platform, image, path));
    begin(&f);
    outline(&f, it, 10);
    read_frame(&f);
    LUDO_CHECK(shows(&f, 100, 200, ONCE) && shows(&f, 200, 200, BLACK) &&
               shows(&f, 300, 200, ONCE));
    present(&f);
    SDL_DestroySurface(s);
    close_host(&f);
}

/* ch6 4.2.9.2, ch5 3.8. */
static void a_camera_is_replaced_and_ends_with_its_frame(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_camera identity = ludo_camera_identity(f.constants.canvas_size);
    begin(&f);
    look(&f, (ludo_camera){{0, 0}, 2, 1});
    look(&f, (ludo_camera){{640, 460}, 1, 0}); /* and not on top of the first */
    fill(&f, 100, 200, 50, 40, RED);
    look(&f, identity);
    fill(&f, 100, 140, 50, 40, GREEN); /* the score, over the world */
    const ludo_camera other = {{640, 0}, 1, 0};
    f.host.set_camera(f.host.context, f.constants.screen + 1, &other); /* no such target */
    fill(&f, 100, 180, 50, 40, BLUE);
    look(&f, other);
    read_frame(&f);
    LUDO_CHECK(shows(&f, 100, 100, RED) && shows(&f, 149, 139, RED) && shows(&f, 99, 99, BLACK));
    LUDO_CHECK(shows(&f, 100, 140, GREEN) && shows(&f, 149, 179, GREEN));
    LUDO_CHECK(shows(&f, 100, 180, BLUE) && shows(&f, 149, 219, BLUE) &&
               shows(&f, 100, 220, BLACK));
    present(&f);
    begin(&f);
    fill(&f, 100, 200, 50, 40, RED);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){100, 200, 50, 40}, RED, BLACK));
    present(&f);
    close_host(&f);
}

/* ch6 4.8.6.2 under a camera. Turned by a quarter, each pixel of the font is still a whole number
   of the window's; text that would be under five pixels is not; and a zoom is a larger size. */
static void text_turns_and_grows_with_the_camera(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    static const struct {
        float font_size;
        float zoom;
        int size;
        float room; /* what a character advances, in pixels of the window */
    } rows[] = {
        {24, 0.5f, 1, 6}, {24, 1, 2, 12}, {12, 3, 3, 18}, {16, 1.5f, 2, 12}, {4, 0.5f, 1, 5}};
    for (size_t i = 0; i < SDL_arraysize(rows); i++) {
        const int size = rows[i].size;
        begin(&f);
        look(&f, (ludo_camera){{640, 360}, rows[i].zoom, SDL_PI_F / 2}); /* right is up */
        const ludo_text_desc text = text_of("i:", rows[i].font_size, 640, 360);
        f.host.fill_text(f.host.context, f.constants.screen, &text);
        LUDO_CHECK(f.host.measure_text(f.host.context, &text).advance ==
                   rows[i].font_size); /* ch6 4.2.9.5 */
        read_frame(&f);
        present(&f);
        const int above = (int)(2.0f * rows[i].room) - 12 * size; /* twice what it is */
        bool right = true;
        for (int at = 0; at < 2 * 6 * 12 * size * size; at++) {
            const int letter = at / (6 * 12 * size * size);
            const int across = at % (6 * size);
            const int down = at / (6 * size) % (12 * size);
            if (across / size == 5) {
                continue; /* where the next letter may begin */
            }
            const bool set =
                glyph_has(ludo_font_glyph(letter == 0 ? 'i' : ':'), across / size, down / size);
            right = right &&
                    shows(&f, 640 + above / 2 + down,
                          359 - (int)((float)letter * rows[i].room) - across, set ? WHITE : BLACK);
        }
        LUDO_CHECK(right);
        if (!right) {
            (void)fprintf(stderr, "turned text at %g, zoom %g\n", (double)rows[i].font_size,
                          (double)rows[i].zoom);
        }
        begin(&f);
        look(&f, (ludo_camera){{640, 360}, rows[i].zoom, 0});
        f.host.fill_text(f.host.context, f.constants.screen, &text);
        read_frame(&f);
        present(&f);
        LUDO_CHECK(
            shows_letters(&f, "i:", 640, 360, rows[i].room, 2.0f * rows[i].room, rows[i].size));
    }
    close_host(&f);
}

/* No camera draws outside the canvas, or stops the host. */
static void a_camera_keeps_to_the_canvas(void) {
    static const ludo_camera cameras[] = {
        {{640, 360}, 1, 0.3f}, {{1e30f, 3}, 1e20f, 1}, {{0, 0}, 1e-30f, 2}, {{0, 0}, 3e38f, 0}};
    fixture f;
    if (!open_host(&f, 160, 120)) {
        return;
    }
    const float whole = 3e38f;
    for (size_t i = 0; i < SDL_arraysize(cameras); i++) {
        begin(&f);
        look(&f, cameras[i]);
        fill(&f, -5000, -5000, 10000, 10000, RED);
        fill(&f, NAN, 0, 10, INFINITY, RED);
        fill(&f, -whole, -whole, INFINITY, whole, RED);
        for (int call = 0; call < CAMERA_SHAPES; call++) {
            draw_under_camera(&f, call, f.constants.debug_image, f.constants.debug_image);
        }
        line(&f, (ludo_vec2){-whole, 0}, (ludo_vec2){whole, 0}, whole, RED);
        read_frame(&f);
        LUDO_CHECK(black_outside(&f, (SDL_Rect){0, 15, 160, 90}));
        LUDO_CHECK(i != 0 || shows(&f, 1, 16, RED));
        present(&f);
    }
    close_host(&f);
}

/* ---- What the runner says over the picture (#244) -------------------------------- */

/* The frame that the player gets, of a game that is all in one colour. */
static void show_over(fixture *f, ludo_color game, const ludo_overlay *overlay) {
    begin(f);
    fill(f, 0, 0, LUDO_CANVAS_WIDTH, LUDO_CANVAS_HEIGHT, game);
    LUDO_CHECK(ludo_platform_present(f->platform, overlay));
    read_frame(f); /* the pinned gpu renderer keeps what it has shown */
}

/* Around every pixel of the canvas that is not the game's. */
static SDL_Rect panel_of(const fixture *f, SDL_Rect canvas, ludo_color game) {
    int left = canvas.x + canvas.w;
    int top = canvas.y + canvas.h;
    int right = canvas.x;
    int bottom = canvas.y;
    for (int y = canvas.y; y < canvas.y + canvas.h; y++) {
        for (int x = canvas.x; x < canvas.x + canvas.w; x++) {
            if (!near_to(pixel_at(f, x, y), game, 1)) {
                left = SDL_min(left, x);
                top = SDL_min(top, y);
                right = SDL_max(right, x + 1);
                bottom = SDL_max(bottom, y + 1);
            }
        }
    }
    return right > left ? (SDL_Rect){left, top, right - left, bottom - top} : (SDL_Rect){0};
}

/* Whether the letters are at (x, y), each of their pixels `size` large, and stand out: any
   pixel of a letter is far lighter than any beside it. */
static bool reads_at(const fixture *f, const char *text, int x, int y, int size) {
    int darkest_letter = 255 * 3;
    int lightest_ground = 0;
    for (; *text != '\0'; text++, x += 6 * size) {
        const int glyph = ludo_font_glyph((unsigned char)*text);
        for (int i = 0; i < 6 * 12 * size * size; i++) {
            const int across = i % (6 * size);
            const int down = i / (6 * size);
            const ludo_color c = pixel_at(f, x + across, y + down);
            const int light = c.r + c.g + c.b;
            if (glyph_has(glyph, across / size, down / size)) {
                darkest_letter = SDL_min(darkest_letter, light);
            } else {
                lightest_ground = SDL_max(lightest_ground, light);
            }
            if (darkest_letter - lightest_ground < 300) {
                return false;
            }
        }
    }
    return true;
}

static bool reads(const fixture *f, SDL_Rect panel, const char *text, int size) {
    const int width = (int)strlen(text) * 6 * size;
    for (int y = panel.y; y + 12 * size <= panel.y + panel.h; y++) {
        for (int x = panel.x; x + width <= panel.x + panel.w; x++) {
            if (reads_at(f, text, x, y, size)) {
                return true;
            }
        }
    }
    return false;
}

static void an_overlay_is_read_over_a_light_and_a_dark_game(void) {
    static const ludo_overlay_line lines[] = {
        {"main.ludo:12", LUDO_OVERLAY_CUT_START, true},
        {"no name `spede` here", LUDO_OVERLAY_TWO_ROWS, false}};
    static const ludo_overlay overlay = {lines, 2};
    static const struct {
        int width;
        int height;
        SDL_Rect canvas;
        int size;
        float render_scale;
    } windows[] = {
        {320, 180, {0, 0, 320, 180}, 1, 1.0f},
        {320, 180, {0, 0, 320, 180}, 1, 0.25f}, /* the text is not part of the raster */
        {1280, 720, {0, 0, 1280, 720}, 2, 1.0f},
        {320, 400, {0, 110, 320, 180}, 1, 1.0f}, /* the bars stay black (ch5 9.10) */
    };
    for (size_t i = 0; i < SDL_arraysize(windows); i++) {
        fixture f;
        if (!open_host(&f, windows[i].width, windows[i].height)) {
            return;
        }
        f.host.set_render_scale(f.host.context, windows[i].render_scale);
        const ludo_color games[] = {WHITE, BLACK};
        for (size_t game = 0; game < SDL_arraysize(games); game++) {
            show_over(&f, games[game], &overlay);
            const SDL_Rect panel = panel_of(&f, windows[i].canvas, games[game]);
            LUDO_CHECK(black_outside(&f, windows[i].canvas));
            LUDO_CHECK(reads(&f, panel, lines[0].text, windows[i].size));
            LUDO_CHECK(reads(&f, panel, lines[1].text, windows[i].size));
            LUDO_CHECK(panel.w * panel.h * 6 < windows[i].canvas.w * windows[i].canvas.h);
            show_over(&f, games[game], NULL);
            LUDO_CHECK(shows_rect(&f, windows[i].canvas, games[game], BLACK));
        }
        close_host(&f);
    }
}

static void an_overlay_too_long_for_the_window_is_cut(void) {
    fixture f;
    if (!open_host(&f, 320, 180)) {
        return;
    }
    const SDL_Rect canvas = {0, 0, 320, 180};
    const ludo_overlay_line lines[] = {
        {"/home/someone/games/a folder with a long name/and more/main.ludo:1204",
         LUDO_OVERLAY_CUT_START, true},
        {"cannot assign a value of type `[128]Asteroid` to `rocks`, which is",
         LUDO_OVERLAY_TWO_ROWS, false}};
    show_over(&f, WHITE, &(ludo_overlay){lines, 2});
    SDL_Rect panel = panel_of(&f, canvas, WHITE);
    LUDO_CHECK(panel.x > 0 && panel.x + panel.w < 320); /* the game is on both sides */
    LUDO_CHECK(reads(&f, panel, "...", 1));
    LUDO_CHECK(reads(&f, panel, "more/main.ludo:1204", 1));
    LUDO_CHECK(!reads(&f, panel, "/home", 1));
    LUDO_CHECK(reads(&f, panel, "cannot assign a value of type", 1));

    /* Every one of these is two bytes, and it is not cut inside one. */
    char accents[201];
    for (size_t i = 0; i < 100; i++) {
        SDL_memcpy(accents + 2 * i, "\xC3\xA9", 2);
    }
    accents[200] = '\0';
    show_over(&f, WHITE, &(ludo_overlay){&(ludo_overlay_line){.text = accents}, 1});
    LUDO_CHECK(panel_of(&f, canvas, WHITE).w == panel.w);

    /* More lines than there is room for, as a report has over a small window. */
    ludo_overlay_line many[60];
    for (size_t i = 0; i < SDL_arraysize(many); i++) {
        many[i] = (ludo_overlay_line){.text = i == 0 ? "first" : "and so on"};
    }
    show_over(&f, WHITE, &(ludo_overlay){many, SDL_arraysize(many)});
    panel = panel_of(&f, canvas, WHITE);
    LUDO_CHECK(panel.y > 0 && panel.y + panel.h < 180 && reads(&f, panel, "first", 1));
    LUDO_CHECK(reads(&f, panel, "... the rest is in the terminal", 1));
    /* As many as there is room for, and none is left out. */
    show_over(&f, WHITE, &(ludo_overlay){many, 14});
    panel = panel_of(&f, canvas, WHITE);
    LUDO_CHECK(panel.y + panel.h < 180 && !reads(&f, panel, "...", 1));
    close_host(&f);

    /* The player may make the window as small as they like (ch5 9.8). */
    for (int width = 1; width <= 65; width += 16) {
        if (!open_host(&f, width, width)) {
            return;
        }
        show_over(&f, WHITE, &(ludo_overlay){lines, 2});
        close_host(&f);
    }
}

/* A banner's message is most often about a name, and the name is at its end (#260). */
static void a_banner_goes_on_to_a_second_row(void) {
    fixture f;
    if (!open_host(&f, 320, 180)) { /* 51 characters to a row */
        return;
    }
    const SDL_Rect canvas = {0, 0, 320, 180};
    ludo_overlay_line lines[] = {
        {"main.ludo:12", LUDO_OVERLAY_CUT_START, true},
        {"nothing in scope has a name: `speed`", LUDO_OVERLAY_TWO_ROWS, false}};
    show_over(&f, WHITE, &(ludo_overlay){lines, 2});
    const SDL_Rect one_row = panel_of(&f, canvas, WHITE);
    LUDO_CHECK(reads(&f, one_row, lines[1].text, 1));

    lines[1].text = "nothing in scope has this name: `asteroid_speed_at_start`";
    show_over(&f, WHITE, &(ludo_overlay){lines, 2});
    SDL_Rect panel = panel_of(&f, canvas, WHITE);
    LUDO_CHECK(reads(&f, panel, "nothing in scope has this name:", 1));
    LUDO_CHECK(reads(&f, panel, "`asteroid_speed_at_start`", 1) && !reads(&f, panel, "...", 1));
    LUDO_CHECK(panel.h == one_row.h + 12 && panel.h * 3 < canvas.h); /* the game stays in sight */

    lines[1].text = "this message says much more than two rows of the window can hold, and so its "
                    "end is only in the terminal";
    show_over(&f, WHITE, &(ludo_overlay){lines, 2});
    panel = panel_of(&f, canvas, WHITE);
    LUDO_CHECK(reads(&f, panel, "this message says much more than two rows of the", 1));
    LUDO_CHECK(reads(&f, panel, "window can hold, and so its end is only in the t...", 1));
    LUDO_CHECK(panel.h == one_row.h + 12 && panel.x + panel.w < canvas.w);
    close_host(&f);
}

/* A line that wraps is there to its end: at spaces, inside a word that has a row of its own and
   more, and where the text has a newline. */
static void an_overlay_wraps_where_it_is_asked_to(void) {
    fixture f;
    if (!open_host(&f, 320, 180)) { /* 51 characters to a row */
        return;
    }
    const SDL_Rect canvas = {0, 0, 320, 180};
    const ludo_overlay_line lines[] = {
        {"main.ludo:12", LUDO_OVERLAY_WRAP, true},
        {"assert failed: no more than a hundred rocks at a time\nplease", LUDO_OVERLAY_WRAP, false},
        {"", LUDO_OVERLAY_WRAP, false},
        {"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ", LUDO_OVERLAY_WRAP,
         false},
        {"the last", LUDO_OVERLAY_TWO_ROWS, false}};
    show_over(&f, WHITE, &(ludo_overlay){lines, SDL_arraysize(lines)});
    const SDL_Rect panel = panel_of(&f, canvas, WHITE);
    LUDO_CHECK(reads(&f, panel, "assert failed: no more than a hundred rocks at a", 1));
    LUDO_CHECK(reads(&f, panel, "time", 1) && reads(&f, panel, "please", 1));
    LUDO_CHECK(reads(&f, panel, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNO", 1));
    LUDO_CHECK(reads(&f, panel, "PQRSTUVWXYZ", 1) && reads(&f, panel, "the last", 1));
    LUDO_CHECK(panel.x + panel.w < 320 && !reads(&f, panel, "...", 1));
    close_host(&f);
}

/* ---- A paused program (#250) ------------------------------------------------------ */

static bool open_keeping(fixture *f, int width, int height) {
    *f = (fixture){.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(width, height, f->output, f->log);
    config.keeps_picture = true;
    return open_with(f, &config);
}

/* What a frame that faults has drawn is not in the picture, and a paused turn shows it again as
   it was: with bars, at a render scale, and in a window that is another size now. */
static void a_pause_shows_the_last_picture(void) {
    static const struct {
        int width;
        int height;
        SDL_Rect canvas;
        SDL_Rect box;
        float render_scale;
    } windows[] = {
        {1280, 720, {0, 0, 1280, 720}, {400, 200, 400, 200}, 1.0f},
        {1280, 720, {0, 0, 1280, 720}, {400, 200, 400, 200}, 0.5f},
        {500, 300, {0, 9, 500, 281}, {156, 87, 156, 78}, 1.0f},
    };
    for (size_t i = 0; i < SDL_arraysize(windows); i++) {
        fixture f;
        if (!open_keeping(&f, windows[i].width, windows[i].height)) {
            return;
        }
        f.host.set_render_scale(f.host.context, windows[i].render_scale);
        begin(&f); /* before any frame was shown */
        fill(&f, 0, 0, 1280, 720, GREEN);
        LUDO_CHECK(ludo_platform_present_last(f.platform, NULL));
        read_frame(&f);
        LUDO_CHECK(shows_rect(&f, windows[i].canvas, BLACK, BLACK));
        for (int frame = 0; frame < 3; frame++) {
            begin(&f);
            fill(&f, 0, 0, 1280, 720, frame == 2 ? BLUE : WHITE);
            fill(&f, 400, 200, 400, 200, RED);
            present(&f);
        }
        read_frame(&f);
        SDL_Surface *shown = f.frame;
        f.frame = NULL;
        for (int turns = 0; turns < 3; turns++) {
            begin(&f);
            fill(&f, 0, 0, 1280, 720, GREEN);
            LUDO_CHECK(ludo_platform_present_last(f.platform, NULL));
        }
        read_frame(&f);
        LUDO_CHECK(
            shown != NULL && f.frame != NULL && shown->pitch == f.frame->pitch &&
            memcmp(shown->pixels, f.frame->pixels, (size_t)shown->pitch * (size_t)shown->h) == 0);
        SDL_DestroySurface(shown);
        LUDO_CHECK(windows[i].render_scale < 1.0f ||
                   shows_box(&f, windows[i].canvas, windows[i].box, RED, BLUE));
        begin(&f); /* the text is over it, and is not part of it */
        LUDO_CHECK(ludo_platform_present_last(
            f.platform, &(ludo_overlay){&(ludo_overlay_line){.text = "Paused"}, 1}));
        begin(&f);
        LUDO_CHECK(ludo_platform_present_last(f.platform, NULL));
        read_frame(&f);
        LUDO_CHECK(shows(&f, windows[i].canvas.x + 5, windows[i].canvas.y + 5, BLUE));
        ludo_platform_restart(f.platform);
        begin(&f);
        LUDO_CHECK(ludo_platform_present_last(f.platform, NULL));
        read_frame(&f);
        LUDO_CHECK(shows_rect(&f, windows[i].canvas, BLACK, BLACK));
        close_host(&f);
    }
}

static void a_paused_window_can_be_resized(void) {
    fixture f;
    if (!open_keeping(&f, 640, 360)) {
        return;
    }
    LUDO_CHECK(wait_until_exposed());
    begin(&f);
    fill(&f, 0, 0, 1280, 720, BLUE);
    fill(&f, 640, 0, 640, 720, RED);
    present(&f);
    LUDO_CHECK(SDL_SetWindowSize(f.window, 640, 640) && SDL_SyncWindow(f.window));
    const Uint64 until = SDL_GetTicks() + EVENT_TIMEOUT_MS;
    do {
        begin(&f);
        LUDO_CHECK(ludo_platform_present_last(f.platform, NULL));
        read_frame(&f);
    } while (f.frame != NULL && f.frame->h != 640 && SDL_GetTicks() < until);
    begin(&f);
    LUDO_CHECK(ludo_platform_present_last(f.platform, NULL));
    read_frame(&f);
    LUDO_CHECK(shows(&f, 2, 142, BLUE) && shows(&f, 317, 497, BLUE));
    LUDO_CHECK(shows(&f, 322, 142, RED) && shows(&f, 637, 497, RED));
    LUDO_CHECK(shows(&f, 320, 137, BLACK) && shows(&f, 320, 502, BLACK));
    close_host(&f);
}

/* ---- The render scale ------------------------------------------------------------ */

static void the_render_scale_changes_the_pixels_and_not_the_world(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    begin(&f);
    LUDO_CHECK(f.input.render_scale == 1.0f);
    LUDO_CHECK(SDL_GetRenderTarget(f.renderer) == NULL); /* ch6 7.7 */
    f.host.set_render_scale(f.host.context, 0.52f);
    present(&f);

    begin(&f);
    LUDO_CHECK(f.input.render_scale == 0.5f); /* the grid's, not the argument (ch6 7.11) */
    const SDL_Texture *raster = SDL_GetRenderTarget(f.renderer);
    LUDO_CHECK(raster != NULL && raster->w == 640 && raster->h == 360);
    fill(&f, 0, 0, 1280, 720, BLUE);
    fill(&f, 400, 200, 400, 200, RED);
    read_frame(&f); /* the raster, at half size */
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){200, 100, 200, 100}, RED, BLUE));
    present(&f);

    /* SDL promises nothing about a frame it has shown, but the pinned gpu renderer
       keeps it, and that is the one place the upscale can be seen. */
    read_frame(&f);
    LUDO_CHECK(f.frame != NULL && f.frame->w == 1280 && f.frame->h == 720);
    LUDO_CHECK(shows(&f, 402, 202, RED) && shows(&f, 797, 397, RED));
    LUDO_CHECK(shows(&f, 397, 197, BLUE) && shows(&f, 802, 402, BLUE));
    LUDO_CHECK(shows(&f, 0, 0, BLUE) && shows(&f, 1279, 719, BLUE));

    begin(&f);
    f.host.set_render_scale(f.host.context, 7.0f);
    present(&f);
    begin(&f);
    LUDO_CHECK(f.input.render_scale == 1.0f && SDL_GetRenderTarget(f.renderer) == NULL);
    fill(&f, 0, 0, 1280, 720, GREEN);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 1280, 720}, GREEN, BLACK));
    present(&f);
    close_host(&f);

    /* With bars: 500x300 fits the canvas at (0, 9), 281.25 high. */
    if (!open_host(&f, 500, 300)) {
        return;
    }
    f.host.set_render_scale(f.host.context, 0.3125f);
    begin(&f);
    LUDO_CHECK(f.input.render_scale == 0.3125f);
    fill(&f, 0, 0, 1280, 720, GREEN);
    present(&f);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 9, 500, 281}, GREEN, BLACK));
    close_host(&f);
}

/* ---- What is not supported yet --------------------------------------------------- */

enum { FIRST_SPRITE_CALL = 8, DRAWING_CALLS = 10 };

static void refuse_shapes(fixture *f, ludo_paint paint, ludo_blend blend, int call) {
    if (call == 0) {
        ludo_rect_desc desc = {.size = {100, 100}, .paint = paint, .blend = blend};
        f->host.fill_rect(f->host.context, f->constants.screen, &desc);
    } else if (call == 1) {
        ludo_ellipse_desc desc = {.size = {100, 100}, .paint = paint, .blend = blend};
        f->host.fill_ellipse(f->host.context, f->constants.screen, &desc);
    } else if (call == 2) {
        ludo_rect_stroke_desc desc = {
            .size = {100, 100}, .thickness = 9, .paint = paint, .blend = blend};
        f->host.stroke_rect(f->host.context, f->constants.screen, &desc);
    } else if (call == 3) {
        ludo_text_desc desc = text_of("text", 50, 0, 0);
        desc.paint = paint;
        desc.blend = blend;
        f->host.fill_text(f->host.context, f->constants.screen, &desc);
    } else if (call == 4) {
        ludo_line_desc desc = {
            .point_b = {100, 100}, .thickness = 9, .paint = paint, .blend = blend};
        f->host.stroke_line(f->host.context, f->constants.screen, &desc);
    } else if (call == 5) {
        ludo_ellipse_stroke_desc desc = {
            .size = {100, 100}, .thickness = 9, .paint = paint, .blend = blend};
        f->host.stroke_ellipse(f->host.context, f->constants.screen, &desc);
    } else if (call == 6) {
        ludo_triangle_desc desc = {
            .point_b = {100, 100}, .point_c = {0, 100}, .paint = paint, .blend = blend};
        f->host.fill_triangle(f->host.context, f->constants.screen, &desc);
    } else if (call == 7) {
        ludo_triangle_stroke_desc desc = {.point_b = {100, 100},
                                          .point_c = {0, 100},
                                          .thickness = 9,
                                          .paint = paint,
                                          .blend = blend};
        f->host.stroke_triangle(f->host.context, f->constants.screen, &desc);
    } else {
        ludo_sprite_desc desc = sprite_of(f->constants.debug_image, 0, 0, 100, 100);
        desc.paint = paint;
        desc.blend = blend;
        if (call == FIRST_SPRITE_CALL) {
            sprite(f, desc);
        } else {
            outline(f, desc, 9);
        }
    }
}

static void count_refused(void *context) { ++*(int *)context; }

/* Of each frame, and the caller is told while the call is being made. */
static void each_frame_has_a_first_unsupported_request(void) {
    int told = 0;
    fixture f = {.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(160, 90, f.output, f.log);
    config.refused = count_refused;
    config.context = &told;
    if (!open_with(&f, &config)) {
        return;
    }
    for (int frame = 1; frame <= 2; frame++) {
        begin(&f);
        LUDO_CHECK(told == frame - 1 && ludo_platform_unsupported(f.platform) == NULL);
        refuse_shapes(&f, solid(WHITE), LUDO_BLEND_ALPHA, 0);
        LUDO_CHECK(told == frame - 1);
        refuse_shapes(&f, solid(WHITE), LUDO_BLEND_MULTIPLY, 0);
        LUDO_CHECK(told == frame);
        refuse_shapes(&f, solid(WHITE), LUDO_BLEND_MULTIPLY, 1);
        LUDO_CHECK(told == frame && ludo_platform_unsupported(f.platform) != NULL);
        present(&f);
    }
    close_host(&f);
}

/* Read while drawing goes into it. */
static SDL_Surface *copy_of_frame(fixture *f) {
    read_frame(f);
    SDL_Surface *copy = f->frame;
    f->frame = NULL;
    return copy;
}

/* ---- Pixel images (ch6 4.9.3) ------------------------------------------------------ */

static ludo_image_id pixel_image_of(fixture *f, int width, int height) {
    const ludo_image_id made = f->host.create_pixel_image(f->host.context, width, height);
    LUDO_CHECK(made != LUDO_HANDLE_NONE);
    return made;
}

static void write_pixels(fixture *f, ludo_image_id image, const uint32_t *pixels, size_t count) {
    uint32_t *own = f->host.get_pixels(f->host.context, image);
    LUDO_CHECK(own != NULL);
    if (own != NULL) {
        memcpy(own, pixels, count * sizeof *pixels);
    }
}

/* Large and turned, flipped and cut, tinted, and outlined both ways. */
static void draw_every_way(fixture *f, ludo_image_id image) {
    const ludo_image_id part = slice(f, image, 1, 0, 2, 2);
    fill(f, 0, 0, 1280, 720, (ludo_color){40, 60, 80, 255});
    ludo_sprite_desc turned = sprite_of(image, 200, 200, 210, 140);
    turned.angle = 0.4f;
    sprite(f, turned);
    ludo_sprite_desc flipped = sprite_of(part, 600, 200, 140, 140);
    flipped.flip_horizontal = true;
    sprite(f, flipped);
    ludo_sprite_desc tinted = silhouette_of(image, 1000, 200, 210, 140);
    tinted.angle = -0.7f;
    sprite(f, tinted);
    outline(f, tinted, 9);
    outline(f, sprite_of(part, 300, 500, 200, 200), 24);
    ludo_sprite_desc added = sprite_of(image, 800, 500, 300, 200);
    added.blend = LUDO_BLEND_ADDITIVE;
    sprite(f, added);
}

static const uint32_t patterns[2][6] = {
    {0xFFFF0000, 0x00123456, 0x801D2B53, 0xFF00FF00, 0x40FFFFFF, 0xFF0000FF},
    {0x00FFFFFF, 0xFFFFA300, 0xFF29ADFF, 0xC0FF77A8, 0xFF83769C, 0x00000000}};

/* The same pixels from a file are the measure. Then it is changed, and nothing of before shows. */
static void a_pixel_image_is_drawn_as_any_other(bool windowed) {
    fixture f = {.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(1280, 720, f.output, f.log);
    config.windowed = windowed; /* else SDL's own renderer, which cannot blend all that a GPU can */
    if (!open_with(&f, &config)) {
        return;
    }
    const ludo_image_id own = pixel_image_of(&f, 3, 2);
    static const uint32_t nothing[6] = {0};
    LUDO_CHECK(has_pixels(&f, own, nothing, 6));
    begin(&f);
    sprite(&f, sprite_of(own, 640, 360, 640, 360));
    outline(&f, silhouette_of(own, 640, 360, 640, 360), 9);
    read_frame(&f);
    LUDO_CHECK(shows_nothing(&f));
    present(&f);
    for (int turn = 0; turn < 2; turn++) {
        char path[512];
        (void)snprintf(path, sizeof path, "%s/pattern%d.png", files, turn);
        LUDO_CHECK(save_pixels(path, 3, 2, patterns[turn]));
        const ludo_image_id declared = ludo_platform_load_image(f.platform, path);
        begin(&f);
        draw_every_way(&f, declared);
        SDL_Surface *wanted = copy_of_frame(&f);
        present(&f);
        begin(&f);
        write_pixels(&f, own, patterns[turn], 6);
        LUDO_CHECK(has_pixels(&f, own, patterns[turn], 6));
        draw_every_way(&f, own);
        read_frame(&f);
        LUDO_CHECK(same_frame(wanted, f.frame));
        present(&f);
        SDL_DestroySurface(wanted);
    }
    close_host(&f);
}

/* ch6 4.9.5, 4.9.5.1: a frame that takes the view uploads once at most, at its first drawing or at
   its end, and one that does not uploads nothing but what was written too late for that. */
static void a_pixel_image_is_uploaded_once_a_frame(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id own = pixel_image_of(&f, 3, 2);
    static const uint32_t red[6] = {0xFFFF0000, 0xFFFF0000, 0xFFFF0000,
                                    0xFFFF0000, 0xFFFF0000, 0xFFFF0000};
    static const uint32_t green[6] = {0xFF00FF00, 0xFF00FF00, 0xFF00FF00,
                                      0xFF00FF00, 0xFF00FF00, 0xFF00FF00};
    write_pixels(&f, own, green, 6);
    LUDO_CHECK(draws_as(&f, own, GREEN) && f.platform->uploads == 1); /* top level's */
    LUDO_CHECK(draws_as(&f, own, GREEN) && f.platform->uploads == 1);
    begin(&f);
    write_pixels(&f, own, red, 6);
    present(&f); /* written and not drawn */
    LUDO_CHECK(f.platform->uploads == 2);
    LUDO_CHECK(draws_as(&f, own, RED) && f.platform->uploads == 2);

    begin(&f);
    write_pixels(&f, own, green, 6);
    sprite(&f, sprite_of(own, 320, 360, 640, 720));
    write_pixels(&f, own, red, 6); /* too late for this frame */
    sprite(&f, sprite_of(own, 960, 360, 640, 720));
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 1280, 720}, GREEN, BLACK));
    present(&f);
    LUDO_CHECK(f.platform->uploads == 3);
    LUDO_CHECK(draws_as(&f, own, RED) && f.platform->uploads == 4);
    LUDO_CHECK(draws_as(&f, own, RED) && f.platform->uploads == 4);
    LUDO_CHECK(has_pixels(&f, own, red, 6) && f.platform->uploads == 4);

    for (int first = 0; first < 2; first++) { /* through the view that the frame has already */
        begin(&f);
        uint32_t *held = first == 0 ? f.host.get_pixels(f.host.context, own) : NULL;
        sprite(&f, sprite_of(own, 320, 360, 640, 720));
        held = held != NULL ? held : f.host.get_pixels(f.host.context, own);
        memcpy(held, first == 0 ? green : red, sizeof green);
        sprite(&f, sprite_of(own, 960, 360, 640, 720));
        read_frame(&f);
        LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 1280, 720}, first == 0 ? RED : GREEN, BLACK));
        present(&f);
        LUDO_CHECK(draws_as(&f, own, first == 0 ? GREEN : RED));
    }
    LUDO_CHECK(f.platform->uploads == 7); /* the first of the two took what it had */
    close_host(&f);
}

/* ch6 4.9.15. What was lent before is still memory, though nothing shows it. */
static void a_pixel_image_gets_another_size(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_host *host = &f.host;
    static const uint32_t nothing[6] = {0};
    const ludo_image_id own = pixel_image_of(&f, 3, 2);
    const ludo_image_id corner = slice(&f, own, 2, 1, 1, 1);
    write_pixels(&f, own, patterns[1], 6);
    uint32_t *at_top = host->get_pixels(host->context, own);
    begin(&f);
    sprite(&f, sprite_of(own, 640, 360, 640, 360));
    LUDO_CHECK(host->resize_image(host->context, own, 2, 2) == LUDO_RESIZED);
    LUDO_CHECK(has_pixels(&f, own, nothing, 4) && has_pixels(&f, corner, nothing, 1));
    present(&f);
    LUDO_CHECK(at_top[1] == patterns[1][1]);

    begin(&f); /* it is see-through, and so is the slice that no longer fits */
    sprite(&f, sprite_of(own, 640, 360, 640, 360));
    sprite(&f, sprite_of(corner, 640, 360, 640, 360));
    read_frame(&f);
    LUDO_CHECK(shows_nothing(&f));
    present(&f);
    begin(&f);
    uint32_t *before = host->get_pixels(host->context, own);
    before[0] = 0xFFFFFFFF;
    LUDO_CHECK(host->resize_image(host->context, own, 1, 2) == LUDO_RESIZED);
    before[3] = 7; /* the frame has it still */
    static const uint32_t green[2] = {0xFF00FF00, 0xFF00FF00};
    write_pixels(&f, own, green, 2);
    sprite(&f, sprite_of(own, 640, 360, 1280, 720));
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 1280, 720}, GREEN, BLACK));
    present(&f);
    LUDO_CHECK(draws_as(&f, own, GREEN));

    LUDO_CHECK(host->resize_image(host->context, own, 3, 2) ==
               LUDO_RESIZED); /* where the slice fits again */
    write_pixels(&f, own, patterns[0], 6);
    LUDO_CHECK(draws_as(&f, corner, (ludo_color){0, 0, 255, 255}));

    begin(&f);
    write_pixels(&f, own, patterns[1], 6); /* and the frame does not end, as after a fault */
    ludo_platform_restart(f.platform);
    LUDO_CHECK(!draws_as(&f, own, BLACK) && host->get_pixels(host->context, own) == NULL);
    LUDO_CHECK(host->get_pixels(host->context, f.constants.debug_image) == NULL);
    const ludo_image_id next = pixel_image_of(&f, 1, 1);
    const ludo_image_id part = slice(&f, next, 0, 0, 1, 1);
    LUDO_CHECK(host->get_pixels(host->context, part) == NULL);
    LUDO_CHECK(host->resize_image(host->context, part, 1, 1) == LUDO_RESIZED_NO_PIXEL_IMAGE);
    close_host(&f);
}

static ludo_decode_status decoded(const fixture *f, ludo_image_id image, const uint8_t *png,
                                  size_t len) {
    return f->host.decode_image(f->host.context, image, png, len);
}

/* A picture of 200 pixels and few colours, one of them see-through, saved with a palette. */
static bool save_with_palette(const char *path) {
    static const SDL_Color colours[] = {
        {255, 163, 0, 255}, {41, 173, 255, 128}, {18, 52, 86, 0}, {0, 228, 54, 255}};
    SDL_Surface *s = SDL_CreateSurface(20, 10, SDL_PIXELFORMAT_INDEX8);
    SDL_Palette *palette = s != NULL ? SDL_CreateSurfacePalette(s) : NULL;
    bool made = palette != NULL && SDL_SetPaletteColors(palette, colours, 0, 4);
    for (int i = 0; made && i < 200; i++) {
        ((uint8_t *)s->pixels)[i / 20 * s->pitch + i % 20] = (uint8_t)(i % 7 % 4);
    }
    made = made && SDL_SavePNG(s, path);
    SDL_DestroySurface(s);
    return made;
}

/* ch6 4.9.16: the same file, declared, is the measure. */
static void a_decoded_picture_is_the_declared_one(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_host *host = &f.host;
    const ludo_image_id own = pixel_image_of(&f, 1, 1);
    for (int turn = 0; turn < 3; turn++) {
        char path[512];
        (void)snprintf(path, sizeof path, "%s/decoded%d.png", files, turn);
        LUDO_CHECK(turn == 1 ? save_with_palette(path)
                             : save_pixels(path, turn == 0 ? 3 : 2, turn == 0 ? 2 : 3,
                                           patterns[turn / 2]));
        const ludo_image_id declared = ludo_platform_load_image(f.platform, path);
        size_t len = 0;
        uint8_t *png = SDL_LoadFile(path, &len);
        LUDO_CHECK(declared != LUDO_HANDLE_NONE && png != NULL);
        begin(&f);
        draw_every_way(&f, declared);
        SDL_Surface *wanted = copy_of_frame(&f);
        present(&f);

        begin(&f); /* in a frame, and drawn there */
        LUDO_CHECK(decoded(&f, own, png, len) == LUDO_DECODE_OK);
        SDL_free(png);
        uint32_t found[2][200] = {{0}, {0}};
        const ludo_vec2 size = host->image_size(host->context, declared);
        const ludo_vec2 got = host->image_size(host->context, own);
        LUDO_CHECK(size.x == got.x && size.y == got.y);
        LUDO_CHECK(host->read_pixels(host->context, declared, found[0]) &&
                   host->read_pixels(host->context, own, found[1]) &&
                   memcmp(found[0], found[1], sizeof found[0]) == 0);
        const uint64_t before = f.platform->uploads;
        draw_every_way(&f, own);
        read_frame(&f);
        LUDO_CHECK(same_frame(wanted, f.frame));
        present(&f);
        LUDO_CHECK(f.platform->uploads == before + 1);
        SDL_DestroySurface(wanted);
    }

    char path[512];
    (void)snprintf(path, sizeof path, "%s/green.png", files);
    static const uint32_t green[2] = {0xFF00FF00, 0xFF00FF00};
    LUDO_CHECK(save_pixels(path, 2, 1, green));
    size_t len = 0;
    uint8_t *png = SDL_LoadFile(path, &len);
    static const uint32_t red[6] = {0xFFFF0000, 0xFFFF0000, 0xFFFF0000,
                                    0xFFFF0000, 0xFFFF0000, 0xFFFF0000};
    write_pixels(&f, own, red, 6);
    begin(&f); /* after a drawing it shows in the next frame, and nothing until then */
    sprite(&f, sprite_of(own, 320, 360, 640, 720));
    LUDO_CHECK(decoded(&f, own, png, len) == LUDO_DECODE_OK);
    sprite(&f, sprite_of(own, 960, 360, 640, 720));
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 640, 720}, RED, BLACK));
    present(&f);
    LUDO_CHECK(draws_as(&f, own, GREEN));
    SDL_free(png);
    close_host(&f);
}

static void put_number(uint8_t *at, uint32_t number) {
    for (int i = 0; i < 4; i++) {
        at[i] = (uint8_t)(number >> (24 - 8 * i));
    }
}

/* ch6 4.9.16.1, 4.9.16.2: whichever byte is wrong or missing, the image is as it was. */
static void what_is_no_picture_changes_nothing(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_host *host = &f.host;
    const ludo_image_id own = pixel_image_of(&f, 3, 2);
    char path[512];
    (void)snprintf(path, sizeof path, "%s/damaged.png", files);
    LUDO_CHECK(save_pixels(path, 2, 3, patterns[1]));
    size_t len = 0;
    uint8_t *png = SDL_LoadFile(path, &len);
    if (png == NULL) {
        LUDO_CHECK(png != NULL);
        close_host(&f);
        return;
    }
    write_pixels(&f, own, patterns[0], 6);
    uint32_t *held = host->get_pixels(host->context, own);
    size_t wrong = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t *cut = SDL_malloc(i + 1); /* of that length, so that ASan sees a byte too far */
        SDL_memcpy(cut, png, i);
        wrong += decoded(&f, own, cut, i) != LUDO_DECODE_MALFORMED;
        SDL_free(cut);
        png[i] ^= 0x10;
        wrong += decoded(&f, own, png, len) != LUDO_DECODE_MALFORMED;
        png[i] ^= 0x10;
    }
    LUDO_CHECK(wrong == 0);

    enum { HEADER = 12, WIDTH = 16, HEIGHT = 20, HEADER_CHECK = 29 };
    put_number(png + HEIGHT, 4); /* one row more than there is */
    put_number(png + HEADER_CHECK, SDL_crc32(0, png + HEADER, HEADER_CHECK - HEADER));
    LUDO_CHECK(decoded(&f, own, png, len) == LUDO_DECODE_MALFORMED);
    put_number(png + WIDTH, (uint32_t)f.constants.largest_image + 1);
    put_number(png + HEADER_CHECK, SDL_crc32(0, png + HEADER, HEADER_CHECK - HEADER));
    LUDO_CHECK(decoded(&f, own, png, len) == LUDO_DECODE_OVERSIZE);
    SDL_free(png);

    LUDO_CHECK(has_pixels(&f, own, patterns[0], 6));
    LUDO_CHECK(host->get_pixels(host->context, own) == held);
    LUDO_CHECK(decoded(&f, f.constants.debug_image, NULL, 0) == LUDO_DECODE_NO_PIXEL_IMAGE);
    LUDO_CHECK(decoded(&f, slice(&f, own, 0, 0, 1, 1), NULL, 0) == LUDO_DECODE_NO_PIXEL_IMAGE);
    close_host(&f);
}

/* ---- Target images (ch6 4.12) ------------------------------------------------------ */

/* Where the drawing helpers draw from here on. */
static void draw_on(fixture *f, ludo_target_id target) { f->constants.screen = target; }

static ludo_image_id picture_of(fixture *f, int width, int height) {
    const ludo_image_id made = f->host.create_target_image(f->host.context, width, height);
    LUDO_CHECK(made != LUDO_HANDLE_NONE);
    return made;
}

static void draw_on_picture(fixture *f, ludo_image_id picture) {
    const ludo_target_id into = f->host.draw_into(f->host.context, picture);
    LUDO_CHECK(into != LUDO_HANDLE_NONE);
    draw_on(f, into);
}

/* Over the whole canvas, on the screen. */
static void enlarge(fixture *f, ludo_image_id picture) {
    draw_on(f, LUDO_SCREEN);
    sprite(f, sprite_of(picture, 640, 360, 1280, 720));
}

/* Something of each kind, with edges at no whole place, in 320 by 180. */
static void draw_small_scene(fixture *f, ludo_image_id sheet) {
    fill(f, 0, 0, 320, 180, (ludo_color){40, 40, 60, 255});
    fill(f, 10.3f, 20.7f, 30.4f, 9.1f, RED);
    ludo_sprite_desc turned = sprite_of(sheet, 100.4f, 60.2f, 64, 32);
    turned.angle = 0.7f;
    sprite(f, turned);
    line(f, (ludo_vec2){170.2f, 20}, (ludo_vec2){300, 150.5f}, 0.25f, GREEN);
    ring(f, (SDL_FRect){200, 90, 41, 33}, 1, WHITE);
    ludo_text_desc text = text_of("small", 8, 20, 150);
    f->host.fill_text(f->host.context, f->constants.screen, &text);
}

static ludo_color surface_pixel(SDL_Surface *s, int x, int y) {
    ludo_color c = {0};
    LUDO_CHECK(SDL_ReadSurfacePixel(s, x, y, &c.r, &c.g, &c.b, &c.a));
    return c;
}

/* The whole of the ask: each pixel of the small picture is one block of the large one, whatever was
   drawn, and at whatever angle. The second window is no whole multiple of it, so a block there is
   three wide or four, and still of one colour. */
static void a_small_picture_has_even_pixels(void) {
    static const SDL_Point windows[] = {{1280, 720}, {1024, 576}};
    for (size_t i = 0; i < SDL_arraysize(windows); i++) {
        fixture f;
        if (!open_host(&f, windows[i].x, windows[i].y)) {
            return;
        }
        const ludo_image_id sheet = load_numbered(&f, 64, 32);
        const ludo_image_id small = picture_of(&f, 320, 180);
        LUDO_CHECK(f.host.image_size(f.host.context, small).x == 320.0f);
        begin(&f);
        draw_on_picture(&f, small);
        draw_small_scene(&f, sheet);
        SDL_Surface *own = copy_of_frame(&f);
        LUDO_CHECK(own != NULL && own->w == 320 && own->h == 180);
        enlarge(&f, small);
        read_frame(&f);
        const float scale = (float)windows[i].x / 320.0f;
        bool as = own != NULL && f.frame != NULL && f.frame->w == windows[i].x;
        for (int y = 0; as && y < f.frame->h; y++) {
            for (int x = 0; as && x < f.frame->w; x++) {
                as = shows(&f, x, y,
                           surface_pixel(own, (int)(((float)x + 0.5f) / scale),
                                         (int)(((float)y + 0.5f) / scale)));
            }
        }
        LUDO_CHECK(as);
        LUDO_CHECK(near_to(surface_pixel(own, 100, 60), numbered(32, 16), 8));
        SDL_DestroySurface(own);
        present(&f);
        close_host(&f);
    }
}

/* A target image has a pixel for each unit, whatever the window is (#404). */
static void text_is_whole_in_a_target_image(void) {
    static const struct {
        float font_size;
        int size;
    } rows[] = {{12, 1}, {16, 1}, {20, 1}, {24, 2}, {36, 3}};
    fixture f;
    if (!open_host(&f, 1906, 1072)) {
        return;
    }
    const ludo_image_id picture = picture_of(&f, 200, 100);
    for (size_t i = 0; i < SDL_arraysize(rows); i++) {
        begin(&f);
        draw_on_picture(&f, picture);
        const ludo_text_desc text = text_of("i:", rows[i].font_size, 20, 30);
        f.host.fill_text(f.host.context, f.constants.screen, &text);
        read_frame(&f);
        LUDO_CHECK(shows_letters(&f, "i:", 20, 30, rows[i].font_size / 2, rows[i].font_size,
                                 rows[i].size));
        present(&f);
    }
    close_host(&f);
}

static void draw_see_through(fixture *f, ludo_image_id sheet) {
    static const ludo_blend blends[] = {LUDO_BLEND_ALPHA, LUDO_BLEND_ADDITIVE};
    for (int i = 0; i < 2; i++) {
        const float y = 100.0f + 250.0f * (float)i;
        for (int j = 0; j < 3; j++) { /* each partly over the one before */
            const ludo_rect_desc rect = {
                .position = {100.0f + 60.0f * (float)j, y + 20.0f * (float)j},
                .size = {100, 100},
                .paint = solid((ludo_color){(uint8_t)(20 + 40 * j), 60, (uint8_t)(90 - 30 * j),
                                            (uint8_t)(60 + 50 * j)}),
                .blend = blends[i]};
            f->host.fill_rect(f->host.context, f->constants.screen, &rect);
        }
        ludo_sprite_desc tinted = silhouette_of(sheet, 500, y + 50, 128, 64);
        tinted.paint.color = (ludo_color){90, 60, 30, 100};
        tinted.blend = blends[i];
        sprite(f, tinted);
        ludo_text_desc text = text_of("see", 80, 700, y);
        text.paint = solid((ludo_color){80, 90, 100, 128});
        text.blend = blends[i];
        f->host.fill_text(f->host.context, f->constants.screen, &text);
    }
}

/* What is left see-through is as if it had been drawn on the screen: no dark edge, no lost light.
 */
static void a_see_through_picture_shows_as_drawn_directly(void) {
    static const ludo_color UNDER = {60, 40, 80, 255};
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id sheet = load_numbered(&f, 64, 32);
    const ludo_image_id picture = picture_of(&f, 1280, 720);
    begin(&f);
    fill(&f, 0, 0, 1280, 720, UNDER);
    draw_see_through(&f, sheet);
    SDL_Surface *directly = copy_of_frame(&f);
    present(&f);
    begin(&f);
    fill(&f, 0, 0, 1280, 720, UNDER);
    draw_on_picture(&f, picture);
    draw_see_through(&f, sheet);
    enlarge(&f, picture);
    read_frame(&f);
    int changed = 0;
    int furthest = 0;
    for (int y = 0; directly != NULL && f.frame != NULL && y < 720; y++) {
        for (int x = 0; x < 1280; x++) {
            const ludo_color want = surface_pixel(directly, x, y);
            const ludo_color got = pixel_at(&f, x, y);
            changed += near_to(want, UNDER, 1) ? 0 : 1;
            for (int slack = furthest; !near_to(got, want, slack); slack++) {
                furthest = slack + 1;
            }
        }
    }
    LUDO_CHECK(changed > 50000);
    LUDO_CHECK(furthest <= 2); /* the rounding of two steps for one */
    SDL_DestroySurface(directly);
    present(&f);
    close_host(&f);
}

/* An image like any other: a part of it, its shape in a colour, and the outline of that. */
static void a_target_image_is_drawn_every_way(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id picture = picture_of(&f, 16, 8);
    const ludo_image_id half = slice(&f, picture, 8, 0, 8, 8);
    for (int turn = 0; turn < 2; turn++) {
        const float left = turn == 0 ? 8.0f : 12.0f; /* the shape is of what it shows now */
        begin(&f);
        draw_on_picture(&f, picture);
        fill(&f, 0, 0, 8, 8, RED);
        fill(&f, left, 0, 4, 8, GREEN);
        draw_on(&f, LUDO_SCREEN);
        const float at = turn == 0 ? 120.0f : 160.0f;
        sprite(&f, sprite_of(half, 140, 140, 80, 80));
        ludo_sprite_desc shape = sprite_of(half, 340, 140, 80, 80);
        shape.paint = solid(WHITE);
        sprite(&f, shape);
        ludo_sprite_desc edge = sprite_of(half, 540, 140, 80, 80);
        edge.paint = solid(BLUE);
        outline(&f, edge, 4);
        outline(&f, sprite_of(half, 740, 140, 80, 80), 4);
        read_frame(&f);
        const int here = (int)at;
        const int there = turn == 0 ? 160 : 120;
        LUDO_CHECK(shows(&f, here, 140, GREEN) && shows(&f, there, 140, BLACK));
        LUDO_CHECK(shows(&f, here + 200, 140, WHITE) && shows(&f, there + 200, 140, BLACK));
        LUDO_CHECK(shows(&f, 540, 140, BLUE) && shows(&f, here + 400, 140, BLACK));
        LUDO_CHECK(shows(&f, here + 400, 101, BLUE) && shows(&f, there + 400, 101, BLACK));
        LUDO_CHECK(shows(&f, here + 600, 101, GREEN));
        present(&f);
    }
    close_host(&f);
}

/* Each has its own pixels and its own camera, in whatever order they are drawn on. */
static void targets_do_not_disturb_each_other(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id one = picture_of(&f, 100, 100);
    const ludo_image_id other = picture_of(&f, 100, 100);
    begin(&f);
    fill(&f, 0, 0, 1280, 720, BLUE);
    draw_on_picture(&f, one);
    fill(&f, 0, 0, 200, 200, RED); /* past its edges, which cut it off */
    look(&f, (ludo_camera){.position = {0, 0}, .zoom = 2});
    draw_on_picture(&f, other);
    fill(&f, 0, 0, 10, 10, WHITE);
    draw_on(&f, LUDO_SCREEN);
    look(&f, (ludo_camera){.position = {0, 0}, .zoom = 1});
    draw_on_picture(&f, one); /* it goes on */
    fill(&f, 0, 0, 10, 10, GREEN);
    draw_on(&f, LUDO_SCREEN);
    fill(&f, 0, 0, 10, 10, WHITE);
    look(&f, ludo_camera_identity((ludo_vec2){1280, 720}));
    sprite(&f, sprite_of(one, 150, 150, 100, 100));
    sprite(&f, sprite_of(other, 350, 150, 100, 100));
    read_frame(&f);
    LUDO_CHECK(shows(&f, 101, 101, RED) && shows(&f, 198, 198, RED) && shows(&f, 201, 150, BLUE));
    LUDO_CHECK(shows(&f, 149, 149, RED) && shows(&f, 151, 151, GREEN) &&
               shows(&f, 169, 169, GREEN) && shows(&f, 171, 171, RED));
    LUDO_CHECK(shows(&f, 305, 105, WHITE) && shows(&f, 311, 111, BLUE));
    LUDO_CHECK(shows(&f, 645, 365, WHITE) && shows(&f, 651, 371, BLUE));
    present(&f);
    close_host(&f);
}

/* It is empty until it is drawn into, and at the first time in each frame; one that is left alone
   stays, and a restart takes them all. */
static void a_target_image_keeps_its_picture_until_it_is_drawn_into(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id picture = picture_of(&f, 10, 10);
    static const ludo_color shown[] = {
        {0, 0, 255, 255}, {255, 0, 0, 255}, {255, 0, 0, 255}, {0, 0, 255, 255}};
    for (int turn = 0; turn < 4; turn++) {
        begin(&f);
        fill(&f, 0, 0, 1280, 720, BLUE);
        if (turn == 1 || turn == 3) {
            draw_on_picture(&f, picture);
        }
        if (turn == 1) {
            fill(&f, 0, 0, 10, 10, RED);
        }
        enlarge(&f, picture);
        read_frame(&f);
        LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 1280, 720}, shown[turn], BLACK));
        present(&f);
    }
    ludo_platform_restart(f.platform);
    LUDO_CHECK(f.host.draw_into(f.host.context, picture) == LUDO_HANDLE_NONE);
    begin(&f);
    enlarge(&f, picture);
    read_frame(&f);
    LUDO_CHECK(shows_nothing(&f));
    present(&f);
    const ludo_image_id next = picture_of(&f, 10, 10);
    begin(&f);
    draw_on_picture(&f, next);
    fill(&f, 0, 0, 10, 10, RED);
    present(&f); /* with drawing still in the picture: the next frame is on the screen */
    draw_on(&f, LUDO_SCREEN);
    begin(&f);
    fill(&f, 0, 0, 1280, 720, GREEN);
    read_frame(&f);
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 1280, 720}, GREEN, BLACK));
    present(&f);
    close_host(&f);
}

/* ch6 7.18: the render scale is the screen's. */
static void the_render_scale_leaves_a_target_image_alone(void) {
    fixture f;
    if (!open_host(&f, 1280, 720)) {
        return;
    }
    const ludo_image_id picture = picture_of(&f, 320, 180);
    begin(&f);
    f.host.set_render_scale(f.host.context, 0.5f);
    present(&f);
    begin(&f);
    draw_on_picture(&f, picture);
    fill(&f, 3, 3, 1, 1, RED);
    read_frame(&f);
    LUDO_CHECK(f.frame != NULL && f.frame->w == 320 && shows(&f, 3, 3, RED));
    LUDO_CHECK(shows(&f, 4, 3, BLACK) && shows(&f, 3, 4, BLACK));
    enlarge(&f, picture);
    read_frame(&f); /* the raster, at half size */
    LUDO_CHECK(shows_rect(&f, (SDL_Rect){6, 6, 2, 2}, RED, BLACK));
    present(&f);
    close_host(&f);
}

static void the_first_unsupported_request_is_remembered(void) {
    static const char *const names[DRAWING_CALLS] = {
        "fill_rect",      "fill_ellipse",  "stroke_rect",     "fill_text",   "stroke_line",
        "stroke_ellipse", "fill_triangle", "stroke_triangle", "fill_sprite", "stroke_sprite"};
    static const char *const reasons[] = {"a textured paint", "a textured paint",
                                          "the multiply blend"};
    for (int why = 0; why < 3; why++) {
        for (int call = 0; call < DRAWING_CALLS; call++) {
            fixture f;
            char want[96];
            if (!open_host(&f, 160, 90)) {
                return;
            }
            ludo_paint paint = solid(WHITE);
            const char *reason = reasons[why];
            if (why < 2) {
                paint = textured(f.constants.debug_image);
                paint.texture.mapping = why == 0 ? LUDO_MAPPING_STRETCH : LUDO_MAPPING_TILE;
            }
            if (call >= FIRST_SPRITE_CALL &&
                why == 0) { /* a sprite's own image is its default paint */
                paint.texture.image++;
                reason = "another image as its paint";
            } else if (call >= FIRST_SPRITE_CALL && why == 1) {
                reason = "a tiled or shifted paint";
            }
            (void)snprintf(want, sizeof want, "%s with %s", names[call], reason);
            begin(&f);
            LUDO_CHECK(ludo_platform_unsupported(f.platform) == NULL);
            refuse_shapes(&f, paint, why == 2 ? LUDO_BLEND_MULTIPLY : LUDO_BLEND_ALPHA, call);
            refuse_shapes(&f, solid(WHITE), LUDO_BLEND_MULTIPLY, (call + 1) % 5); /* the second */
            read_frame(&f);
            LUDO_CHECK(shows_rect(&f, (SDL_Rect){0, 0, 0, 0}, RED, BLACK));
            const char *got = ludo_platform_unsupported(f.platform);
            LUDO_CHECK(got != NULL && strcmp(got, want) == 0);
            present(&f);
            close_host(&f);
        }
    }

    fixture f;
    if (open_styled(&f, 160, 90, LUDO_STYLE_SMOOTH)) {
        const char *got = ludo_platform_unsupported(f.platform);
        LUDO_CHECK(got != NULL && strcmp(got, "set_canvas with the smooth style") == 0);
        LUDO_CHECK(f.constants.style == LUDO_STYLE_SMOOTH);
        close_host(&f);
    }
}

/* ---- Input ----------------------------------------------------------------------- */

static void press(SDL_Scancode code, bool down) {
    SDL_Event event = {.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP};
    event.key.scancode = code;
    event.key.down = down;
    LUDO_CHECK(SDL_PushEvent(&event));
}

static void print_key(SDL_Scancode code, SDL_Keycode printed, bool down) {
    SDL_Event event = {.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP};
    event.key.scancode = code;
    event.key.key = printed;
    event.key.down = down;
    LUDO_CHECK(SDL_PushEvent(&event));
}

static bool points(ludo_vec2 v, float x, float y) {
    if (fabsf(v.x - x) < 0.001f && fabsf(v.y - y) < 0.001f) {
        return true;
    }
    (void)fprintf(stderr, "(%g, %g), want (%g, %g)\n", (double)v.x, (double)v.y, (double)x,
                  (double)y);
    return false;
}

static void turn(fixture *f) {
    begin(f);
    present(f);
}

static void keys_reach_the_latch(void) {
    static const SDL_Scancode keys[LUDO_BUTTON_COUNT] = {
        SDL_SCANCODE_Z,      SDL_SCANCODE_X,   SDL_SCANCODE_C,      SDL_SCANCODE_V,
        SDL_SCANCODE_Q,      SDL_SCANCODE_E,   SDL_SCANCODE_1,      SDL_SCANCODE_3,
        SDL_SCANCODE_RETURN, SDL_SCANCODE_TAB, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT};
    const float diagonal = sqrtf(0.5f);
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    turn(&f);
    const ludo_player_input *one = &f.input.players[0];
    LUDO_CHECK(one->down == 0 && !one->connected && points(one->direction_left, 0, 0));
    double before = f.input.now_seconds;

    for (int i = 0; i < LUDO_BUTTON_COUNT; i++) { /* ch6 6.7.1's table */
        press(keys[i], true);
        turn(&f);
        LUDO_CHECK(one->down == 1u << i);
        LUDO_CHECK(one->pressed == 0 && one->released == 0); /* driver/'s */
        press(keys[i], false);
        turn(&f);
        LUDO_CHECK(one->down == 0);
    }
    LUDO_CHECK(f.input.now_seconds > before);
    LUDO_CHECK(one->connected && !f.input.players[1].connected); /* it stays */

    press(SDL_SCANCODE_W, true);
    turn(&f);
    LUDO_CHECK(points(one->direction_left, 0, -1)); /* Y is down */
    press(SDL_SCANCODE_RIGHT, true);
    turn(&f);
    LUDO_CHECK(points(one->direction_left, diagonal, -diagonal));
    press(SDL_SCANCODE_A, true);
    turn(&f);
    LUDO_CHECK(points(one->direction_left, 0, -1)); /* left and right cancel */
    press(SDL_SCANCODE_W, false);
    press(SDL_SCANCODE_RIGHT, false);
    press(SDL_SCANCODE_A, false);

    /* one to four again, on their other keys (ch6 6.7.1), and the directions they make
       (ch6 6.3.6). */
    static const struct {
        SDL_Scancode key;
        ludo_button button;
        float x, y;
    } faces[] = {
        {SDL_SCANCODE_SPACE, LUDO_BUTTON_ONE, 0, 1}, {SDL_SCANCODE_K, LUDO_BUTTON_ONE, 0, 1},
        {SDL_SCANCODE_L, LUDO_BUTTON_TWO, 1, 0},     {SDL_SCANCODE_J, LUDO_BUTTON_THREE, -1, 0},
        {SDL_SCANCODE_I, LUDO_BUTTON_FOUR, 0, -1},
    };
    for (size_t i = 0; i < SDL_arraysize(faces); i++) {
        press(faces[i].key, true);
        turn(&f);
        LUDO_CHECK(one->down == 1u << faces[i].button);
        LUDO_CHECK(points(one->direction_right, faces[i].x, faces[i].y));
        press(faces[i].key, false);
        turn(&f);
        LUDO_CHECK(one->down == 0);
    }

    press(SDL_SCANCODE_SPACE, true);
    press(SDL_SCANCODE_Z, true);
    turn(&f);
    press(SDL_SCANCODE_SPACE, false);
    turn(&f);
    LUDO_CHECK(one->down == 1u << LUDO_BUTTON_ONE); /* Z still holds it (ch6 6.7.1.1) */
    press(SDL_SCANCODE_Z, false);
    turn(&f);
    LUDO_CHECK(one->down == 0);

    press(SDL_SCANCODE_X, true); /* east, and so right (ch6 6.3.6) */
    turn(&f);
    LUDO_CHECK(points(one->direction_right, 1, 0) && points(one->direction_left, 0, 0));
    press(SDL_SCANCODE_X, false);

    /* A tap that began and ended between two frames is still one frame's. */
    press(SDL_SCANCODE_Z, true);
    press(SDL_SCANCODE_Z, false);
    turn(&f);
    LUDO_CHECK(one->down == 1u << LUDO_BUTTON_ONE);
    turn(&f);
    LUDO_CHECK(one->down == 0);

    SDL_Event quit = {.type = SDL_EVENT_QUIT};
    LUDO_CHECK(ludo_platform_begin_frame(f.platform, &f.input));
    present(&f);
    LUDO_CHECK(SDL_PushEvent(&quit));
    LUDO_CHECK(!ludo_platform_begin_frame(f.platform, &f.input));
    present(&f);
    close_host(&f);
}

/* ch6 6.5: named by what it prints, or by its place, or dropped. */
static void keys_are_named(void) {
    static const struct {
        SDL_Scancode place;
        SDL_Keycode printed;
        ludo_key want; /* COUNT: dropped */
    } cases[] = {
        {SDL_SCANCODE_A, SDLK_A, LUDO_KEY_A},
        {SDL_SCANCODE_Z, SDLK_Z, LUDO_KEY_Z},
        {SDL_SCANCODE_SEMICOLON, SDLK_M, LUDO_KEY_M}, /* AZERTY's M */
        {SDL_SCANCODE_Q, SDLK_A, LUDO_KEY_A},
        {SDL_SCANCODE_0, SDLK_0, LUDO_KEY_DIGIT_0},
        {SDL_SCANCODE_9, SDLK_9, LUDO_KEY_DIGIT_9},
        {SDL_SCANCODE_EQUALS, SDLK_EQUALS, LUDO_KEY_EQUALS},
        {SDL_SCANCODE_RIGHTBRACKET, SDLK_PLUS, LUDO_KEY_PLUS}, /* a German one */
        {SDL_SCANCODE_KP_PLUS, SDLK_KP_PLUS, LUDO_KEY_KEYPAD_ADD},
        {SDL_SCANCODE_KP_PLUS, SDLK_PLUS, LUDO_KEY_KEYPAD_ADD},
        {SDL_SCANCODE_SPACE, SDLK_SPACE, LUDO_KEY_SPACE},
        {SDL_SCANCODE_SLASH, SDLK_SLASH, LUDO_KEY_SLASH},
        {SDL_SCANCODE_END, SDLK_END, LUDO_KEY_END_KEY},
        {SDL_SCANCODE_RGUI, SDLK_RGUI, LUDO_KEY_RIGHT_SUPER},
        {SDL_SCANCODE_F12, SDLK_F12, LUDO_KEY_F12},
        {SDL_SCANCODE_KP_0, SDLK_KP_0, LUDO_KEY_KEYPAD_0},
        {SDL_SCANCODE_KP_ENTER, SDLK_KP_ENTER, LUDO_KEY_KEYPAD_ENTER},
        {SDL_SCANCODE_NONUSBACKSLASH, SDLK_BACKSLASH, LUDO_KEY_INTL_BACKSLASH},
        {SDL_SCANCODE_INTERNATIONAL3, SDLK_BACKSLASH, LUDO_KEY_INTL_YEN},
        {SDL_SCANCODE_F13, SDLK_F13, LUDO_KEY_COUNT},
        {SDL_SCANCODE_MUTE, SDLK_MUTE, LUDO_KEY_COUNT},
        {SDL_SCANCODE_2, 0xe9, LUDO_KEY_COUNT}, /* e with an acute accent */
    };
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    turn(&f);
    for (size_t i = 0; i < SDL_arraysize(cases); i++) {
        print_key(cases[i].place, cases[i].printed, true);
        turn(&f);
        for (int k = 0; k < LUDO_KEY_COUNT; k++) {
            LUDO_CHECK(f.input.keys.down[k] == (k == (int)cases[i].want));
        }
        /* The layout changed while it was held: what comes up is what went down. */
        print_key(cases[i].place, SDLK_B, false);
        turn(&f);
        for (int k = 0; k < LUDO_KEY_COUNT; k++) {
            LUDO_CHECK(!f.input.keys.down[k]);
        }
    }
    print_key(SDL_SCANCODE_P, SDLK_P, true); /* a tap between two frames */
    print_key(SDL_SCANCODE_P, SDLK_P, false);
    turn(&f);
    LUDO_CHECK(f.input.keys.down[LUDO_KEY_P]);
    turn(&f);
    LUDO_CHECK(!f.input.keys.down[LUDO_KEY_P]);
    close_host(&f);
}

static void type(const char *text) {
    SDL_Event event = {.type = SDL_EVENT_TEXT_INPUT};
    event.text.text = text;
    LUDO_CHECK(SDL_PushEvent(&event));
}

static bool typed(const fixture *f, const char *want) {
    const size_t length = SDL_strlen(want);
    return f->input.text_length == length &&
           (length == 0 || SDL_memcmp(f->input.text, want, length) == 0);
}

/* ch6 6.5.6. */
static void typed_text_reaches_the_latch(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    LUDO_CHECK(!SDL_TextInputActive(f.window));
    ludo_platform_take_text(f.platform, true);
    LUDO_CHECK(SDL_TextInputActive(f.window));
    turn(&f);
    LUDO_CHECK(typed(&f, ""));
    type("+");
    type("\xC3\xA9"); /* e with an acute accent */
    type("a");
    turn(&f);
    LUDO_CHECK(typed(&f, "+\xC3\xA9"
                         "a"));
    turn(&f);
    LUDO_CHECK(typed(&f, ""));
    type("\r");
    type("\t");
    type("\b");
    type("\x7F");
    type("b\nc");
    turn(&f);
    LUDO_CHECK(typed(&f, "bc"));
    static char long_text[1001];
    SDL_memset(long_text, 'x', sizeof long_text - 1);
    type("<");
    type(long_text);
    type(">");
    turn(&f);
    LUDO_CHECK(f.input.text_length == 1002 && f.input.text[0] == '<' && f.input.text[1] == 'x' &&
               f.input.text[1001] == '>');
    ludo_platform_take_text(f.platform, false);
    LUDO_CHECK(!SDL_TextInputActive(f.window));
    close_host(&f);
}

static void point_at(float x, float y) {
    SDL_Event event = {.type = SDL_EVENT_MOUSE_MOTION};
    event.motion.x = x; /* in the window's own units */
    event.motion.y = y;
    event.motion.xrel = 1.0f;
    LUDO_CHECK(SDL_PushEvent(&event));
}

static void click(Uint8 button, bool down) {
    SDL_Event event = {.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP};
    event.button.button = button;
    event.button.down = down;
    LUDO_CHECK(SDL_PushEvent(&event));
}

static void roll(float x, float y) {
    SDL_Event event = {.type = SDL_EVENT_MOUSE_WHEEL};
    event.wheel.x = x;
    event.wheel.y = y;
    LUDO_CHECK(SDL_PushEvent(&event));
}

static void happens(SDL_EventType type) {
    SDL_Event event = {.type = type};
    LUDO_CHECK(SDL_PushEvent(&event));
}

/* The machine's own pointer may be where the window opens, and SDL says so. That is over before a
   test makes up where it is. */
static void meet_the_pointer(fixture *f) {
    (void)SDL_SyncWindow(f->window);
    turn(f);
}

/* The machine's own pointer, moved by the window system: the numbers are SDL's and not made up. */
static void the_real_pointer_is_read(void) {
    fixture f;
    if (!open_host(&f, 160, 120)) {
        return;
    }
    meet_the_pointer(&f);
    SDL_WarpMouseInWindow(f.window, 80.0f, 60.0f);
    for (int i = 0; i < 400 && !f.input.pointer.over; i++) {
        SDL_Delay(5);
        turn(&f);
    }
    SDL_WarpMouseInWindow(f.window, 40.0f, 5.0f);
    for (int i = 0; i < 400 && f.input.pointer.over; i++) {
        SDL_Delay(5);
        turn(&f);
    }
    LUDO_CHECK(points(f.input.pointer.position, 320, -80) && !f.input.pointer.over);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_MOUSE);
    close_host(&f);
}

/* In canvas points at any window size, and what is drawn there is under the pointer (ch6 6.4.9,
   6.4.10). */
static void the_pointer_is_in_canvas_points(void) {
    static const struct {
        int width, height;
        float at_x, at_y; /* in the window */
        float x, y;       /* on the canvas */
        bool over;
    } cases[] = {
        {160, 90, 80, 45, 640, 360, true},           {160, 90, 0, 0, 0, 0, true},
        {160, 120, 80, 60, 640, 360, true},          {160, 120, 40, 5, 320, -80, false},
        {160, 120, 80, 110, 640, 760, false},        {200, 90, 100, 45, 640, 360, true},
        {200, 90, 10, 45, -80, 360, false},          {200, 90, 185, 45, 1320, 360, false},
        {640, 360, 639.5f, 359.5f, 1279, 719, true}, {320, 180, 80, 45, 320, 180, true},
    };
    for (size_t i = 0; i < SDL_arraysize(cases); i++) {
        fixture f;
        if (!open_host(&f, cases[i].width, cases[i].height)) {
            return;
        }
        meet_the_pointer(&f);
        f.host.set_render_scale(f.host.context, 0.5f); /* which moves nothing (ch6 7.4) */
        point_at(3, 3);
        point_at(cases[i].at_x, cases[i].at_y);
        turn(&f);
        begin(&f);
        const ludo_pointer_input *pointer = &f.input.pointer;
        LUDO_CHECK(points(pointer->position, cases[i].x, cases[i].y)); /* it stays */
        LUDO_CHECK(pointer->over == cases[i].over);
        f.host.set_render_scale(f.host.context, 1.0f);
        present(&f);
        begin(&f);
        fill(&f, pointer->position.x - 8, pointer->position.y - 8, 16, 16, WHITE);
        read_frame(&f);
        LUDO_CHECK(!cases[i].over || shows(&f, (int)cases[i].at_x, (int)cases[i].at_y, WHITE));
        /* ch6 4.2.9.3: under a camera, what it points at is the world point drawn there. */
        const ludo_camera camera = {{200, 900}, 1.5f, 0.6f};
        const ludo_vec2 aim =
            ludo_camera_to_world(&camera, f.constants.canvas_size, pointer->position);
        look(&f, camera);
        fill(&f, aim.x - 8, aim.y - 8, 16, 16, GREEN);
        read_frame(&f);
        LUDO_CHECK(!cases[i].over || shows(&f, (int)cases[i].at_x, (int)cases[i].at_y, GREEN));
        close_host(&f);
    }
}

static void the_pointer_reaches_the_latch(void) {
    static const struct {
        Uint8 button;
        uint8_t down;
    } buttons[] = {{SDL_BUTTON_LEFT, 1u << LUDO_POINTER_LEFT},
                   {SDL_BUTTON_MIDDLE, 1u << LUDO_POINTER_MIDDLE},
                   {SDL_BUTTON_RIGHT, 1u << LUDO_POINTER_RIGHT},
                   {SDL_BUTTON_X1, 0}}; /* no PointerButton */
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    meet_the_pointer(&f);
    const ludo_pointer_input *pointer = &f.input.pointer;
    for (size_t i = 0; i < SDL_arraysize(buttons); i++) {
        click(buttons[i].button, true);
        turn(&f);
        LUDO_CHECK(pointer->down == buttons[i].down);
        LUDO_CHECK(pointer->pressed == 0 && pointer->released == 0); /* driver/'s */
        turn(&f);
        LUDO_CHECK(pointer->down == buttons[i].down);
        click(buttons[i].button, false);
        turn(&f);
        LUDO_CHECK(pointer->down == 0);
        click(buttons[i].button, true); /* a click between two frames is still one frame's */
        click(buttons[i].button, false);
        turn(&f);
        LUDO_CHECK(pointer->down == buttons[i].down);
        turn(&f);
        LUDO_CHECK(pointer->down == 0);
    }

    roll(0.5f, 1.0f); /* SDL's y is up, and the canvas's down */
    roll(1.0f, 1.0f);
    turn(&f);
    LUDO_CHECK(points(pointer->scroll, 1.5f, -2.0f));
    turn(&f);
    LUDO_CHECK(points(pointer->scroll, 0, 0));

    /* Out of the window from the middle of the canvas, with no word of where it went. */
    point_at(80, 45);
    turn(&f);
    LUDO_CHECK(pointer->over);
    happens(SDL_EVENT_WINDOW_MOUSE_LEAVE);
    turn(&f);
    LUDO_CHECK(!pointer->over && points(pointer->position, 640, 360));
    point_at(80, 46);
    turn(&f);
    LUDO_CHECK(pointer->over);

    /* What is let go of in another window is not told to this one. */
    click(SDL_BUTTON_LEFT, true);
    turn(&f);
    happens(SDL_EVENT_WINDOW_FOCUS_LOST);
    turn(&f);
    LUDO_CHECK(pointer->down == 0);
    close_host(&f);
}

/* Moves by so much of the window's units; to is where SDL then has it. */
static void move(float x, float y, SDL_FPoint to) {
    SDL_Event event = {.type = SDL_EVENT_MOUSE_MOTION};
    event.motion.x = to.x;
    event.motion.y = to.y;
    event.motion.xrel = x;
    event.motion.yrel = y;
    LUDO_CHECK(SDL_PushEvent(&event));
}

/* ch6 6.4.11.1: in canvas points at any window size, summed over a frame, and the same whatever the
   render scale is. */
static void the_motion_is_in_canvas_points(void) {
    static const struct {
        int width, height;
        float scale; /* canvas points to one of the window's units */
    } cases[] = {{160, 90, 8}, {160, 120, 8}, {200, 90, 8}, {320, 180, 4}};
    for (size_t i = 0; i < SDL_arraysize(cases); i++) {
        fixture f;
        if (!open_host(&f, cases[i].width, cases[i].height)) {
            return;
        }
        meet_the_pointer(&f);
        const ludo_vec2 *motion = &f.input.pointer.motion;
        f.host.set_render_scale(f.host.context, 0.5f);
        move(0, 0, (SDL_FPoint){50, 50}); /* it is seen */
        turn(&f);
        move(3, -1, (SDL_FPoint){53, 49});
        move(2, 5, (SDL_FPoint){55, 54});
        turn(&f);
        LUDO_CHECK(points(*motion, 5 * cases[i].scale, 4 * cases[i].scale));
        turn(&f);
        LUDO_CHECK(points(*motion, 0, 0));
        close_host(&f);
    }
}

/* The window gets the keyboard, as it does on a desktop: a lock is for the window that has it. */
static bool take_the_keyboard(fixture *f) {
    (void)SDL_RaiseWindow(f->window);
    for (int i = 0; i < 400 && SDL_GetKeyboardFocus() != f->window; i++) {
        SDL_Delay(5);
        turn(f);
    }
    LUDO_CHECK(SDL_GetKeyboardFocus() == f->window);
    return SDL_GetKeyboardFocus() == f->window;
}

/* ch6 6.4.11 to 6.4.11.2, with the window system's own lock. */
static void a_lock_keeps_the_pointer_and_reports_its_motion(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    meet_the_pointer(&f);
    const ludo_pointer_input *pointer = &f.input.pointer;
    if (take_the_keyboard(&f)) {
        point_at(80, 45);
        turn(&f);
        f.host.request_pointer_lock(f.host.context);
        LUDO_CHECK(!pointer->locked); /* it is the next latch's */
        turn(&f);
        LUDO_CHECK(pointer->locked && SDL_GetWindowRelativeMouseMode(f.window));
        /* Further than the window is wide: it stays where it was, and what it moved by is told. */
        move(300, -7, (SDL_FPoint){159, 38});
        turn(&f);
        LUDO_CHECK(points(pointer->motion, 2400, -56));
        LUDO_CHECK(points(pointer->position, 640, 360) && pointer->over);
        LUDO_CHECK(f.input.source == LUDO_SOURCE_MOUSE);
        f.host.request_pointer_lock(f.host.context); /* which changes nothing */
        turn(&f);
        LUDO_CHECK(pointer->locked);

        f.host.release_pointer_lock(f.host.context);
        turn(&f);
        LUDO_CHECK(!pointer->locked && !SDL_GetWindowRelativeMouseMode(f.window));
        for (int i = 0; i < 40; i++) { /* the window system puts it back, which is no motion */
            SDL_Delay(5);
            turn(&f);
            LUDO_CHECK(points(pointer->motion, 0, 0) && points(pointer->position, 640, 360));
        }
        float x = 0.0f;
        float y = 0.0f;
        (void)SDL_GetMouseState(&x, &y);
        LUDO_CHECK(x == 80.0f && y == 45.0f);
        f.host.release_pointer_lock(f.host.context); /* there is none */
        turn(&f);
        LUDO_CHECK(!pointer->locked);
    }
    close_host(&f);
}

/* ch6 6.4.11.4: each gives the pointer back, and nothing takes it again but a request. */
static void what_ends_a_lock(void) {
    enum { FOCUS, FAULT, RESTART, WAYS };
    for (int way = 0; way < WAYS; way++) {
        fixture f;
        if (!open_host(&f, 160, 90)) {
            return;
        }
        meet_the_pointer(&f);
        if (take_the_keyboard(&f)) {
            f.host.set_cursor_visible(f.host.context, false);
            f.host.request_pointer_lock(f.host.context);
            turn(&f);
            LUDO_CHECK(f.input.pointer.locked && f.input.pointer.cursor_hidden);
            LUDO_CHECK(!SDL_CursorVisible());
            if (way == FOCUS) {
                happens(SDL_EVENT_WINDOW_FOCUS_LOST);
            } else if (way == FAULT) {
                ludo_platform_free_pointer(f.platform);
            } else {
                ludo_platform_restart(f.platform);
            }
            LUDO_CHECK(SDL_CursorVisible() == (way != FOCUS));
            begin(&f);
            LUDO_CHECK(!f.input.pointer.locked && !SDL_GetWindowRelativeMouseMode(f.window));
            /* A program that goes on finds its cursor as it set it; one that starts again does not.
             */
            present(&f);
            LUDO_CHECK(SDL_CursorVisible() == (way == RESTART));
            LUDO_CHECK(f.input.pointer.cursor_hidden == (way != RESTART));
            f.host.request_pointer_lock(f.host.context);
            turn(&f);
            LUDO_CHECK(f.input.pointer.locked);
        }
        close_host(&f);
    }
}

/* ch6 6.4.11: with no window there is nothing to lock to, and nobody is told but by the latch. */
static void a_lock_that_is_refused_does_no_harm(void) {
    fixture f = {.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(160, 90, f.output, f.log);
    char log[64];
    config.windowed = false;
    if (!open_with(&f, &config)) {
        return;
    }
    turn(&f);
    f.host.request_pointer_lock(f.host.context);
    turn(&f);
    LUDO_CHECK(!f.input.pointer.locked);
    f.host.release_pointer_lock(f.host.context);
    turn(&f);
    LUDO_CHECK(!f.input.pointer.locked);
    LUDO_CHECK(written_to(f.log, log, sizeof log)[0] == '\0');
    close_host(&f);
}

static void the_cursor_is_hidden_and_shown(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    turn(&f);
    LUDO_CHECK(!f.input.pointer.cursor_hidden && SDL_CursorVisible());
    f.host.set_cursor_visible(f.host.context, false);
    LUDO_CHECK(!f.input.pointer.cursor_hidden);
    present(&f);
    LUDO_CHECK(!SDL_CursorVisible());
    turn(&f);
    LUDO_CHECK(f.input.pointer.cursor_hidden);
    f.host.set_cursor_visible(f.host.context, true);
    turn(&f);
    LUDO_CHECK(!f.input.pointer.cursor_hidden && SDL_CursorVisible());
    close_host(&f);
}

static SDL_JoystickID plug_in(int sticks) {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.name = sticks == 2 ? "two sticks" : "one stick"; /* SDL keeps mappings by name */
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1;
    desc.button_mask = (1u << desc.nbuttons) - 1u;
    desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_LEFTX) | (1u << SDL_GAMEPAD_AXIS_LEFTY) |
                     (1u << SDL_GAMEPAD_AXIS_LEFT_TRIGGER) | (1u << SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    if (sticks == 2) {
        desc.axis_mask |= (1u << SDL_GAMEPAD_AXIS_RIGHTX) | (1u << SDL_GAMEPAD_AXIS_RIGHTY);
    } else {
        desc.naxes = 4; /* the triggers follow the one stick */
    }
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    LUDO_CHECK(id != 0);
    return id;
}

static void axis(SDL_Joystick *pad, int which, float value) {
    LUDO_CHECK(SDL_SetJoystickVirtualAxis(pad, which, (Sint16)(value * 32767.0f)));
}

/* ch6 6.6.3. */
static void the_last_source_is_what_was_used_last(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    meet_the_pointer(&f);
    const SDL_JoystickID id = plug_in(2);
    turn(&f);
    SDL_Joystick *pad = SDL_OpenJoystick(id);
    LUDO_CHECK(pad != NULL && f.input.source == LUDO_SOURCE_KEYBOARD); /* plugged in, not used */
    click(SDL_BUTTON_LEFT, true);
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_MOUSE);
    axis(pad, SDL_GAMEPAD_AXIS_LEFTX, 0.2f);
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_MOUSE); /* in the dead zone it is at rest */
    axis(pad, SDL_GAMEPAD_AXIS_LEFTX, 0.5f);
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_GAMEPAD);
    print_key(SDL_SCANCODE_A, SDLK_A, true);
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_KEYBOARD);
    LUDO_CHECK(SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, true));
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_GAMEPAD);
    print_key(SDL_SCANCODE_A, SDLK_A, false); /* letting go is not using */
    click(SDL_BUTTON_LEFT, false);
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_GAMEPAD);
    roll(0, 1);
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_MOUSE);
    axis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1.0f);
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_GAMEPAD);
    point_at(10, 10);
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_MOUSE);
    print_key(SDL_SCANCODE_MUTE, SDLK_MUTE, true); /* a key no program sees (ch6 6.5.2) */
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_MOUSE);
    print_key(SDL_SCANCODE_F1, SDLK_F1, true);
    turn(&f);
    SDL_Event still = {.type = SDL_EVENT_MOUSE_MOTION}; /* the window came to be under it */
    LUDO_CHECK(SDL_PushEvent(&still));
    turn(&f);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_KEYBOARD);
    SDL_CloseJoystick(pad);
    close_host(&f);
}

/* ch6 6.6.5, 6.4.1.1: what a gamepad alone holds, the d-pad and a short pull of a trigger with it.
 */
static void what_a_gamepad_holds_reaches_the_latch(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    const SDL_JoystickID first = plug_in(2);
    turn(&f);
    const SDL_JoystickID second = plug_in(2);
    turn(&f);
    SDL_Joystick *pad = SDL_OpenJoystick(second);
    LUDO_CHECK(first != 0 && pad != NULL);
    const ludo_player_input *one = &f.input.players[0];
    const ludo_player_input *two = &f.input.players[1];

    static const struct {
        SDL_GamepadButton button;
        unsigned bit;
    } ways[] = {{SDL_GAMEPAD_BUTTON_DPAD_LEFT, LUDO_PAD_LEFT},
                {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, LUDO_PAD_RIGHT},
                {SDL_GAMEPAD_BUTTON_DPAD_UP, LUDO_PAD_UP},
                {SDL_GAMEPAD_BUTTON_DPAD_DOWN, LUDO_PAD_DOWN}};
    for (size_t i = 0; i < SDL_arraysize(ways); i++) {
        LUDO_CHECK(SDL_SetJoystickVirtualButton(pad, ways[i].button, true));
        turn(&f);
        LUDO_CHECK(two->pad_down == ways[i].bit && two->down == 0 && one->pad_down == 0);
        LUDO_CHECK(SDL_SetJoystickVirtualButton(pad, ways[i].button, false));
        turn(&f);
        LUDO_CHECK(two->pad_down == 0);
    }
    /* No Button, so no program can ask for it. */
    LUDO_CHECK(SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_GUIDE, true));
    axis(pad, SDL_GAMEPAD_AXIS_LEFTX, 1.0f);
    turn(&f);
    LUDO_CHECK(two->pad_down == 0 && points(two->direction_left, 1, 0));

    static const struct {
        int axis;
        unsigned bit;
    } triggers[] = {{SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1u << LUDO_BUTTON_SEVEN},
                    {SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1u << LUDO_BUTTON_EIGHT}};
    for (size_t i = 0; i < SDL_arraysize(triggers); i++) {
        axis(pad, triggers[i].axis, 1.0f); /* pulled and let go before the frame */
        SDL_UpdateGamepads();
        axis(pad, triggers[i].axis, 0.0f);
        turn(&f);
        LUDO_CHECK(two->pad_down == triggers[i].bit && two->down == triggers[i].bit);
        turn(&f);
        LUDO_CHECK(two->pad_down == 0 && two->down == 0);
        axis(pad, triggers[i].axis, 1.0f);
        turn(&f);
        LUDO_CHECK(two->pad_down == triggers[i].bit);
        axis(pad, triggers[i].axis, 0.6f); /* on its way up it is not pulled again */
        SDL_UpdateGamepads();
        axis(pad, triggers[i].axis, 0.0f);
        turn(&f);
        LUDO_CHECK(two->pad_down == 0);
    }

    /* The keyboard's part of player 0 is none of its gamepad's. */
    print_key(SDL_SCANCODE_SPACE, SDLK_SPACE, true);
    turn(&f);
    LUDO_CHECK(one->down == 1u << LUDO_BUTTON_ONE && one->pad_down == 0);
    SDL_CloseJoystick(pad);
    close_host(&f);
}

/* In the first two slots, and none in the other two. */
static bool gamepads_are(const fixture *f, bool first, bool second) {
    const ludo_player_input *players = f->input.players;
    return players[0].gamepad == first && players[1].gamepad == second && !players[2].gamepad &&
           !players[3].gamepad;
}

static void gamepads_take_slots_and_reach_the_latch(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    SDL_JoystickID first = plug_in(2);
    turn(&f);
    SDL_JoystickID second = plug_in(1);
    turn(&f);
    const ludo_player_input *players = f.input.players;
    LUDO_CHECK(!players[0].connected && !players[1].connected); /* no input yet (ch6 6.4.8) */
    LUDO_CHECK(gamepads_are(&f, true, true));
    SDL_Joystick *a = SDL_OpenJoystick(first);
    SDL_Joystick *b = SDL_OpenJoystick(second);
    LUDO_CHECK(a != NULL && b != NULL);

    axis(a, SDL_GAMEPAD_AXIS_LEFTX, 0.24f);
    turn(&f);
    LUDO_CHECK(points(players[0].direction_left, 0, 0)); /* in the dead zone (ch6 6.3.4) */
    axis(a, SDL_GAMEPAD_AXIS_LEFTX, 0.625f);
    turn(&f);
    LUDO_CHECK(points(players[0].direction_left, 0.5f, 0)); /* rescaled past it */
    axis(a, SDL_GAMEPAD_AXIS_LEFTX, 1.0f);
    axis(a, SDL_GAMEPAD_AXIS_LEFTY, 1.0f);
    turn(&f);
    LUDO_CHECK(points(players[0].direction_left, sqrtf(0.5f), sqrtf(0.5f)));
    LUDO_CHECK(players[0].connected && !players[1].connected);
    axis(a, SDL_GAMEPAD_AXIS_RIGHTY, -1.0f);
    axis(a, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1.0f);
    LUDO_CHECK(SDL_SetJoystickVirtualButton(a, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true));
    LUDO_CHECK(SDL_SetJoystickVirtualButton(a, SDL_GAMEPAD_BUTTON_NORTH, true));
    turn(&f);
    LUDO_CHECK(points(players[0].direction_left, -1, 0)); /* the d-pad over the stick */
    LUDO_CHECK(points(players[0].direction_right, 0, -1));
    LUDO_CHECK(players[0].down == ((1u << LUDO_BUTTON_FOUR) | (1u << LUDO_BUTTON_EIGHT)));

    /* One stick: its face buttons are the right one (ch6 6.3.6). */
    LUDO_CHECK(SDL_SetJoystickVirtualButton(b, SDL_GAMEPAD_BUTTON_SOUTH, true));
    turn(&f);
    LUDO_CHECK(points(players[1].direction_right, 0, 1));
    LUDO_CHECK(players[1].down == 1u << LUDO_BUTTON_ONE && players[1].connected);

    /* The first is unplugged: its slot is idle and the second keeps its own. */
    SDL_CloseJoystick(a);
    LUDO_CHECK(SDL_DetachVirtualJoystick(first));
    turn(&f);
    LUDO_CHECK(players[0].down == 0 && points(players[0].direction_left, 0, 0));
    LUDO_CHECK(players[0].connected);
    LUDO_CHECK(players[1].down == 1u << LUDO_BUTTON_ONE);
    LUDO_CHECK(gamepads_are(&f, false, true)); /* ch6 6.4.6.1 */
    press(SDL_SCANCODE_Z, true);               /* the keyboard is no gamepad */
    turn(&f);
    LUDO_CHECK(players[0].down == 1u << LUDO_BUTTON_ONE && gamepads_are(&f, false, true));
    press(SDL_SCANCODE_Z, false);

    /* The next pad gets the slot that is free. */
    SDL_JoystickID third = plug_in(2);
    turn(&f);
    LUDO_CHECK(gamepads_are(&f, true, true));
    SDL_Joystick *c = SDL_OpenJoystick(third);
    LUDO_CHECK(c != NULL && SDL_SetJoystickVirtualButton(c, SDL_GAMEPAD_BUTTON_EAST, true));
    turn(&f);
    LUDO_CHECK(players[0].down == 1u << LUDO_BUTTON_TWO);

    /* A program that starts anew has had no input, and has the same gamepads. */
    LUDO_CHECK(SDL_SetJoystickVirtualButton(b, SDL_GAMEPAD_BUTTON_SOUTH, false));
    LUDO_CHECK(SDL_SetJoystickVirtualButton(c, SDL_GAMEPAD_BUTTON_EAST, false));
    turn(&f);
    ludo_platform_restart(f.platform);
    turn(&f);
    LUDO_CHECK(!players[0].connected && !players[1].connected && gamepads_are(&f, true, true));
    SDL_CloseJoystick(b);
    SDL_CloseJoystick(c);
    close_host(&f);
}

static void pad_press(SDL_Joystick *pad, int button, bool down) {
    LUDO_CHECK(SDL_SetJoystickVirtualButton(pad, button, down));
}

/* ch6 6.4.7.2: a pad in slot 0 and the keyboard, which is one player with it, nobody's, or another
   player. */
static void the_keyboard_is_whose_the_program_says(void) {
    enum { ONE = 1u << LUDO_BUTTON_ONE, TWO = 1u << LUDO_BUTTON_TWO };
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    const SDL_JoystickID id = plug_in(2);
    turn(&f);
    SDL_Joystick *pad = SDL_OpenJoystick(id);
    LUDO_CHECK(pad != NULL);
    const ludo_player_input *players = f.input.players;
    const bool *keys = f.input.keys.down;
    axis(pad, SDL_GAMEPAD_AXIS_LEFTY, 1.0f);
    pad_press(pad, SDL_GAMEPAD_BUTTON_EAST, true);
    print_key(SDL_SCANCODE_W, SDLK_W, true);
    print_key(SDL_SCANCODE_SPACE, SDLK_SPACE, true);
    turn(&f);
    LUDO_CHECK(points(players[0].direction_left, 0, -1) && players[0].down == (ONE | TWO));
    LUDO_CHECK(points(players[0].direction_right, 0, 1)); /* Space is a face button */

    f.host.set_keyboard_player(f.host.context, LUDO_NO_PLAYER);
    LUDO_CHECK(points(players[0].direction_left, 0, -1)); /* it is the next latch's */
    print_key(SDL_SCANCODE_F1, SDLK_F1, true);
    turn(&f);
    LUDO_CHECK(points(players[0].direction_left, 0, 1) && players[0].down == TWO);
    LUDO_CHECK(points(players[0].direction_right, 0, 0));
    LUDO_CHECK(keys[LUDO_KEY_W] && keys[LUDO_KEY_SPACE]);
    LUDO_CHECK(f.input.source == LUDO_SOURCE_KEYBOARD);
    for (size_t i = 1; i < LUDO_PLAYER_COUNT; i++) {
        LUDO_CHECK(players[i].down == 0 && !players[i].connected);
    }

    f.host.set_keyboard_player(f.host.context, 1);
    turn(&f);
    LUDO_CHECK(points(players[0].direction_left, 0, 1) && players[0].down == TWO);
    LUDO_CHECK(points(players[1].direction_left, 0, -1) && players[1].down == ONE);
    LUDO_CHECK(points(players[1].direction_right, 0, 1) && players[1].connected);
    LUDO_CHECK(!players[2].connected);

    /* Another version of the program finds it as it was, and one that starts again does not. */
    ludo_platform_wire(f.platform, &f.host, &f.constants);
    turn(&f);
    LUDO_CHECK(players[0].down == TWO && players[1].down == ONE);
    ludo_platform_restart(f.platform);
    turn(&f);
    LUDO_CHECK(players[0].down == (ONE | TWO) && players[1].down == 0);
    SDL_CloseJoystick(pad);
    close_host(&f);
}

/* ch6 6.4.7.3: moved is what the runner's edges are found with. */
static void a_key_held_as_the_keyboard_moves_is_told(void) {
    enum { ONE = 1u << LUDO_BUTTON_ONE, TWO = 1u << LUDO_BUTTON_TWO };
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    const SDL_JoystickID id = plug_in(2);
    turn(&f);
    SDL_Joystick *pad = SDL_OpenJoystick(id);
    LUDO_CHECK(pad != NULL);
    const ludo_player_input *players = f.input.players;
    print_key(SDL_SCANCODE_SPACE, SDLK_SPACE, true);
    print_key(SDL_SCANCODE_L, SDLK_L, true);
    pad_press(pad, SDL_GAMEPAD_BUTTON_EAST, true);
    turn(&f);
    LUDO_CHECK(players[0].down == (ONE | TWO) && players[0].moved == 0);
    /* TWO is held on the pad too, so nothing of it changes for player 0. */
    f.host.set_keyboard_player(f.host.context, 1);
    turn(&f);
    LUDO_CHECK(players[0].down == TWO && players[0].moved == ONE);
    LUDO_CHECK(players[1].down == (ONE | TWO) && players[1].moved == (ONE | TWO));
    turn(&f); /* once */
    LUDO_CHECK(players[0].moved == 0 && players[1].moved == 0);
    /* A key that goes down as the keyboard moves is a press of its new player's. */
    print_key(SDL_SCANCODE_SPACE, SDLK_SPACE, false);
    turn(&f);
    print_key(SDL_SCANCODE_SPACE, SDLK_SPACE, true);
    f.host.set_keyboard_player(f.host.context, 2);
    turn(&f);
    LUDO_CHECK(players[1].down == 0 && players[1].moved == TWO);
    LUDO_CHECK(players[2].down == (ONE | TWO) && players[2].moved == TWO);
    /* There and back between two latches is no move. */
    f.host.set_keyboard_player(f.host.context, 0);
    f.host.set_keyboard_player(f.host.context, 2);
    turn(&f);
    LUDO_CHECK(players[0].moved == 0 && players[2].moved == 0);
    SDL_CloseJoystick(pad);
    close_host(&f);
}

/* ---- Sound ----------------------------------------------------------------------- */

/* The tests run on SDL's own dummy and disk drivers: no sound card, real clock. */

/* When the device last took a chunk, told by SDL's device thread. */
typedef struct device_log {
    SDL_Mutex *lock;
    Uint64 at;
} device_log;

static void SDLCALL log_chunk(void *context, const SDL_AudioSpec *spec, float *samples, int bytes) {
    device_log *log = context;
    (void)spec;
    (void)samples;
    (void)bytes;
    SDL_LockMutex(log->lock);
    log->at = SDL_GetTicksNS();
    SDL_UnlockMutex(log->lock);
}

/* The frame being played, counted as the cursor counts: the dummy driver buffers
   nothing, so that is the last chunk it took, as far in as the time since. */
static double frame_heard(const platform_audio *a, device_log *log, double chunk) {
    const double taken = (double)a->written - SDL_GetAudioStreamQueued(a->stream) / 8;
    SDL_LockMutex(log->lock);
    const double since = (double)(SDL_GetTicksNS() - log->at) * a->mixer.rate / SDL_NS_PER_SECOND;
    SDL_UnlockMutex(log->lock);
    return taken - chunk + SDL_min(since, chunk);
}

static int SDLCALL by_size(const void *a, const void *b) {
    const double x = *(const double *)a;
    const double y = *(const double *)b;
    return (x > y) - (x < y);
}

static ludo_voice_desc tone(float amplitude) { /* reference.ludo's */
    return (ludo_voice_desc){.waveform = LUDO_WAVEFORM_SQUARE,
                             .frequency = 440.0f,
                             .amplitude = amplitude,
                             .amplitude_envelope = {.sustain = 1.0f}};
}

static uint64_t cursor(fixture *f) { return f->host.audio_cursor(f->host.context); }

/* The cursor's error, and what it would be if the cursor were only what the device
   has taken. The 95th percentile, because the runner may put either thread to sleep
   between two reads. */
static void the_cursor_follows_the_device(void) {
    enum { SETTLING = 60, TURNS = 240, P95 = TURNS * 95 / 100 };
    static double errors[TURNS];
    static double raw[TURNS];
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    const platform_audio *a = &f.platform->audio;
    SDL_AudioSpec spec;
    int frames = 0;
    LUDO_CHECK(SDL_GetAudioDeviceFormat(a->device, &spec, &frames));
    LUDO_CHECK(f.constants.sample_rate == spec.freq);
    device_log log = {.lock = SDL_CreateMutex()};
    LUDO_CHECK(SDL_SetAudioPostmixCallback(a->device, log_chunk, &log));
    uint64_t before = cursor(&f);
    bool forward = true;
    for (int i = -SETTLING; i < TURNS; i++) {
        turn(&f);
        SDL_DelayNS(SDL_NS_PER_SECOND / 60);
        const uint64_t now = cursor(&f);
        const double heard = frame_heard(a, &log, frames);
        forward = forward && now >= before;
        before = now;
        if (i >= 0) {
            errors[i] = fabs((double)now - heard);
            raw[i] = fabs((double)a->written - SDL_GetAudioStreamQueued(a->stream) / 8 - heard);
        }
    }
    SDL_qsort(errors, TURNS, sizeof errors[0], by_size);
    SDL_qsort(raw, TURNS, sizeof raw[0], by_size);
    const double ms = 1000.0 / spec.freq;
    (void)printf("audio driver: %s, %d Hz, chunks of %d frames (%.1f ms)\n",
                 SDL_GetCurrentAudioDriver(), spec.freq, frames, frames * ms);
    (void)printf("cursor error: median %.1f ms, 95th percentile %.1f ms, largest %.1f ms\n",
                 errors[TURNS / 2] * ms, errors[P95] * ms, errors[TURNS - 1] * ms);
    (void)printf("frames taken alone: median %.1f ms, 95th percentile %.1f ms\n",
                 raw[TURNS / 2] * ms, raw[P95] * ms);
    LUDO_CHECK(forward);
    LUDO_CHECK(errors[P95] < frames); /* the bound of ADR-0057 5 */
    LUDO_CHECK(SDL_SetAudioPostmixCallback(a->device, NULL, NULL));
    close_host(&f);
    SDL_DestroyMutex(log.lock);
}

/* ch6 5.7.2: a late frame is silence, and the cursor goes through it. */
static void the_cursor_goes_through_an_underrun(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    const int rate = f.constants.sample_rate;
    for (int i = 0; i < 10; i++) {
        turn(&f);
        SDL_Delay(16);
    }
    uint64_t before = cursor(&f);
    Uint64 since = SDL_GetTicksNS();
    SDL_Delay(400); /* far more than is queued */
    turn(&f);
    SDL_Delay(5);
    double moved = (double)(cursor(&f) - before);
    double passed = (double)(SDL_GetTicksNS() - since) * rate / SDL_NS_PER_SECOND;
    LUDO_CHECK(fabs(moved - passed) < rate / 20.0); /* 50 ms: two chunks and a bit */
    close_host(&f);
}

/* What the device was given, as SDL's disk driver writes it. */
static void a_tone_reaches_the_device_and_stops(void) {
    char path[512];
    fixture f;
    (void)snprintf(path, sizeof path, "%s/sound.raw", files);
    LUDO_CHECK(SDL_setenv_unsafe("SDL_AUDIO_DRIVER", "disk", 1) == 0);
    LUDO_CHECK(SDL_setenv_unsafe("SDL_AUDIO_DISK_OUTPUT_FILE", path, 1) == 0);
    /* A quarter of the speed, so that a slow CI runner still keeps ahead of it. */
    LUDO_CHECK(SDL_setenv_unsafe("SDL_AUDIO_DISK_TIMESCALE", "4", 1) == 0);
    bool opened = open_host(&f, 160, 90);
    SDL_AudioSpec spec = {0};
    if (opened) {
        LUDO_CHECK(SDL_strcmp(SDL_GetCurrentAudioDriver(), "disk") == 0);
        LUDO_CHECK(SDL_GetAudioDeviceFormat(f.platform->audio.device, &spec, NULL));
        turn(&f);
        const ludo_voice_desc desc = tone(0.5f);
        ludo_voice_id voice = f.host.play(f.host.context, &desc);
        LUDO_CHECK(voice != LUDO_HANDLE_NONE);
        const uint64_t from = f.platform->audio.written;
        while (f.platform->audio.written < from + (uint64_t)spec.freq / 5) {
            turn(&f);
            SDL_Delay(5);
        }
        f.host.stop(f.host.context, voice);
        const uint64_t until = f.platform->audio.written + (uint64_t)spec.freq / 10;
        while (cursor(&f) < until) {
            turn(&f);
            SDL_Delay(5);
        }
        close_host(&f);
    }
    (void)SDL_unsetenv_unsafe("SDL_AUDIO_DISK_TIMESCALE");
    (void)SDL_unsetenv_unsafe("SDL_AUDIO_DISK_OUTPUT_FILE");
    LUDO_CHECK(SDL_setenv_unsafe("SDL_AUDIO_DRIVER", "dummy", 1) == 0);
    if (!opened) {
        return;
    }

    const SDL_AudioSpec left_only = {SDL_AUDIO_F32, 2, spec.freq};
    size_t size = 0;
    int length = 0;
    float *samples = NULL;
    Uint8 *bytes = SDL_LoadFile(path, &size);
    LUDO_CHECK(bytes != NULL && SDL_ConvertAudioSamples(&spec, bytes, (int)size, &left_only,
                                                        (Uint8 **)&samples, &length));
    const int frames = length / 8;
    int first = 0;
    while (first < frames && samples[2 * first] == 0.0f) {
        first++;
    }
    int last = frames - 1;
    while (last > first && samples[2 * last] == 0.0f) {
        last--;
    }
    /* A fifth of a second or a little more, 440 Hz, at 0.5 through the centre's gain,
       and it was over before the file was. */
    int edges = 0;
    for (int i = first + 1; i <= last; i++) {
        edges += samples[2 * i - 2] > 0.0f && samples[2 * i] < 0.0f;
    }
    const double seconds = (double)(last - first) / spec.freq;
    LUDO_CHECK(first < frames && last < frames - 1);
    LUDO_CHECK(seconds > 0.2 && seconds < 0.35);
    LUDO_CHECK(fabs(edges - 440.0 * seconds) < 2.0);
    LUDO_CHECK(first < frames && fabsf(samples[2 * first] - 0.35355339f) < 0.001f);
    LUDO_CHECK(first < frames && samples[2 * first] == samples[2 * first + 1]);
    SDL_free(samples);
    SDL_free(bytes);
}

/* ch6 10.12: after a fault what is queued plays out, and then there is silence. The voice goes on
   with the program, and not with one that starts again. */
static void a_pause_is_silent_once_the_queue_is_empty(void) {
    fixture f;
    if (!open_keeping(&f, 160, 90)) {
        return;
    }
    const platform_audio *a = &f.platform->audio;
    const ludo_voice_desc desc = tone(0.5f);
    turn(&f);
    (void)f.host.play(f.host.context, &desc);
    turn(&f);
    const uint64_t written = a->written;
    LUDO_CHECK(SDL_GetAudioStreamQueued(a->stream) > 0 && a->mixer.count == 1);
    const Uint64 until = SDL_GetTicks() + EVENT_TIMEOUT_MS;
    do {
        begin(&f);
        LUDO_CHECK(ludo_platform_present_last(f.platform, NULL));
        SDL_Delay(5);
    } while (SDL_GetAudioStreamQueued(a->stream) > 0 && SDL_GetTicks() < until);
    LUDO_CHECK(SDL_GetAudioStreamQueued(a->stream) == 0 && a->written == written);
    turn(&f);
    LUDO_CHECK(a->written > written && a->mixer.count == 1);
    ludo_platform_restart(f.platform); /* while it is heard, it fades */
    LUDO_CHECK(a->mixer.count == 1);
    SDL_Delay(300);
    ludo_platform_restart(f.platform); /* in silence there is nothing to fade from */
    LUDO_CHECK(a->mixer.count == 0);
    close_host(&f);
}

/* The host's calls reach the mixer, whose own test says what they do. */
static void a_filter_and_stop_all_reach_the_mixer(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    const ludo_mixer *mixer = &f.platform->audio.mixer;
    float sound[2] = {0};
    ludo_voice_desc desc = tone(0.5f);
    desc.has_filter = true; /* a lowpass, far below the tone */
    desc.cutoff = 20.0f;
    desc.resonance = 0.7f;
    desc.amplitude_envelope.release = 60.0f;
    f.host.stop(f.host.context, f.host.play(f.host.context, &desc));
    ludo_mixer_render(&f.platform->audio.mixer, sound, 1);
    LUDO_CHECK(sound[0] > 0.0f && sound[0] < 0.01f && mixer->count == 1);
    f.host.stop_all(f.host.context); /* in its release, and without a handle */
    for (size_t i = 0; i < ludo_mixer_step(mixer); i++) {
        ludo_mixer_render(&f.platform->audio.mixer, sound, 1);
    }
    LUDO_CHECK(mixer->count == 0);
    close_host(&f);
}

static void a_delay_a_hold_and_get_reach_the_mixer(void) {
    fixture f;
    if (!open_host(&f, 160, 90)) {
        return;
    }
    ludo_mixer *mixer = &f.platform->audio.mixer;
    float sound[2] = {0};
    ludo_voice_desc desc = tone(0.5f);
    desc.delay = 1.0f / (float)mixer->rate;
    desc.has_hold = true;
    desc.hold = desc.delay;
    const ludo_voice_id voice = f.host.play(f.host.context, &desc);
    ludo_mixer_render(mixer, sound, 1);
    LUDO_CHECK(sound[0] == 0.0f && f.host.voice_is_live(f.host.context, voice));
    ludo_mixer_render(mixer, sound, 1);
    LUDO_CHECK(sound[0] > 0.0f && f.host.voice_is_live(f.host.context, voice));
    ludo_mixer_render(mixer, sound, 1);
    LUDO_CHECK(sound[0] > 0.0f && !f.host.voice_is_live(f.host.context, voice));
    close_host(&f);
}

static void without_a_device_the_program_runs_silent(void) {
    fixture f;
    char log[512];
    LUDO_CHECK(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "none", SDL_HINT_OVERRIDE));
    if (open_host(&f, 160, 90)) {
        (void)written_to(f.log, log, sizeof log);
        LUDO_CHECK(strstr(log, "no audio device") != NULL);
        LUDO_CHECK(strchr(log, '\n') == log + strlen(log) - 1);
        LUDO_CHECK(ludo_constants_check(&f.constants) == LUDO_HOST_OK);
        const ludo_voice_desc desc = tone(0.4f);
        LUDO_CHECK(f.host.play(f.host.context, &desc) != LUDO_HANDLE_NONE);
        uint64_t before = cursor(&f);
        turn(&f);
        SDL_Delay(50);
        LUDO_CHECK(cursor(&f) > before);
        close_host(&f);
    }
    (void)SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
}

/* ---- Storage and output ---------------------------------------------------------- */

static bool holds(const fixture *f, ludo_storage_id slot, const uint8_t *want, size_t length) {
    const uint8_t *bytes = NULL;
    size_t got = 0;
    return f->host.storage_read(f->host.context, slot, &bytes, &got) && got == length &&
           (length == 0 || memcmp(bytes, want, length) == 0);
}

static void a_storage_slot_survives_a_restart(void) {
    enum { MIB = 1024 * 1024 };
    static uint8_t big[MIB + 1];
    char path[512];
    fixture f;
    for (size_t i = 0; i < sizeof big; i++) {
        big[i] = (uint8_t)(i * 31 + i / 256);
    }
    (void)snprintf(path, sizeof path, "%s/save1.slot", files);
    (void)SDL_RemovePath(path);
    if (!open_host(&f, 160, 90)) {
        return;
    }
    ludo_storage_id one = ludo_platform_open_slot(f.platform, "save1");
    ludo_storage_id two = ludo_platform_open_slot(f.platform, "save2");
    const uint8_t *bytes = NULL;
    size_t length = 0;
    LUDO_CHECK(one != LUDO_HANDLE_NONE && two != LUDO_HANDLE_NONE && one != two);
    LUDO_CHECK(!f.host.storage_read(f.host.context, one, &bytes, &length)); /* ch6 8.6 */

    LUDO_CHECK(f.host.storage_write(f.host.context, one, (const uint8_t *)"hello", 5) ==
               LUDO_HOST_OK);
    LUDO_CHECK(holds(&f, one, (const uint8_t *)"hello", 5)); /* ch6 8.13 */
    LUDO_CHECK(!SDL_GetPathInfo(path, NULL));                /* the call did not wait */
    turn(&f);
    LUDO_CHECK(SDL_GetPathInfo(path, NULL)); /* the frame's end wrote it */

    /* ch6 8.9 and 8.10: 1 MiB is accepted, more is refused and changes nothing. */
    LUDO_CHECK(f.host.storage_write(f.host.context, one, big, MIB) == LUDO_HOST_OK);
    LUDO_CHECK(f.host.storage_write(f.host.context, one, big, MIB + 1) == LUDO_HOST_ERR_OVERSIZE);
    LUDO_CHECK(f.host.storage_write(f.host.context, two, big, 0) == LUDO_HOST_OK);
    LUDO_CHECK(ludo_platform_storage_failure(f.platform, NULL) == NULL);
    close_host(&f); /* with no frame between */

    if (!open_host(&f, 160, 90)) {
        return;
    }
    two = ludo_platform_open_slot(f.platform, "save2");
    one = ludo_platform_open_slot(f.platform, "save1");
    LUDO_CHECK(holds(&f, one, big, MIB));
    LUDO_CHECK(holds(&f, two, big, 0)); /* written, and empty: not absent */
    LUDO_CHECK(ludo_platform_storage_failure(f.platform, NULL) == NULL);
    close_host(&f);
}

static void a_write_the_disk_refuses_is_reported_and_not_returned(void) {
    char blocked[512];
    fixture f = {.output = tmpfile(), .log = tmpfile()};
    (void)snprintf(blocked, sizeof blocked, "%s/a-file", files);
    LUDO_CHECK(SDL_SaveFile(blocked, "", 0));
    ludo_platform_config config = config_of(160, 90, f.output, f.log);
    config.storage_directory = blocked;
    bool opened = ludo_platform_open(&config, &f.platform);
    LUDO_CHECK(opened);
    if (opened) {
        ludo_platform_wire(f.platform, &f.host, &f.constants);
        ludo_storage_id slot = ludo_platform_open_slot(f.platform, "save1");
        LUDO_CHECK(f.host.storage_write(f.host.context, slot, (const uint8_t *)"x", 1) ==
                   LUDO_HOST_OK);
        turn(&f);
        ludo_storage_id failed = 99;
        const char *failure = ludo_platform_storage_failure(f.platform, &failed);
        LUDO_CHECK(failed == LUDO_HANDLE_NONE); /* the directory, before any slot */
        LUDO_CHECK(failure != NULL && strstr(failure, blocked) != NULL);

        /* The disk recovers, and the bytes it is still owed arrive. */
        char path[600];
        (void)snprintf(path, sizeof path, "%s/save1.slot", blocked);
        LUDO_CHECK(SDL_RemovePath(blocked) && SDL_CreateDirectory(blocked));
        turn(&f);
        LUDO_CHECK(SDL_GetPathInfo(path, NULL));
        LUDO_CHECK(SDL_RemovePath(path) && SDL_RemovePath(blocked));
        close_host(&f);
    }
}

static bool open_remembered(fixture *f, const char *path) {
    *f = (fixture){.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(1, 1, f->output, f->log);
    config.window_file = path;
    bool opened = ludo_platform_open(&config, &f->platform);
    LUDO_CHECK(opened);
    if (opened) {
        ludo_platform_wire(f->platform, &f->host, &f->constants);
        f->window = f->platform->window;
        f->renderer = f->platform->renderer;
    }
    return opened;
}

static bool window_is(const fixture *f, int width, int height) {
    int w = 0;
    int h = 0;
    (void)SDL_GetWindowSize(f->window, &w, &h);
    if (w != width || h != height) {
        (void)fprintf(stderr, "the window is %dx%d; want %dx%d\n", w, h, width, height);
    }
    return w == width && h == height;
}

/* ---- A tool's folder (ch6 8.19 to 8.24) ------------------------------------------- */

static const char *under(const char *name) {
    static char paths[2][512];
    static size_t next;
    char *path = paths[next++ % 2];
    (void)SDL_snprintf(path, sizeof paths[0], "%s/%s", files, name);
    return path;
}

static void keep(const char *name, const char *text) {
    LUDO_CHECK(SDL_SaveFile(under(name), text, SDL_strlen(text)));
}

/* A link in the folder, to what `to` says from where the link is. */
static void link_to(const char *name, const char *to) {
    (void)unlink(under(name));
    LUDO_CHECK(symlink(to, under(name)) == 0);
}

static ludo_file_status read_in(const fixture *f, const char *path, const char *want) {
    const uint8_t *bytes = NULL;
    size_t length = 0;
    const ludo_file_status status =
        f->host.read_file(f->host.context, f->constants.folder, (const uint8_t *)path,
                          SDL_strlen(path), &bytes, &length);
    LUDO_CHECK(status != LUDO_FILE_OK ||
               (length == SDL_strlen(want) && SDL_memcmp(bytes, want, length) == 0));
    return status;
}

/* Whether the listing is these paths, in this order. */
static bool has_listed(const fixture *f, const char *const *want, size_t count) {
    bool same = true;
    for (size_t i = 0; i < count + 1; i++) {
        const uint8_t *path = NULL;
        size_t length = 0;
        const bool counted =
            f->host.listed_file(f->host.context, f->constants.folder, i, &path, &length) == count;
        same = same && counted &&
               (i == count ? path == NULL
                           : path != NULL && length == SDL_strlen(want[i]) &&
                                 SDL_memcmp(path, want[i], length) == 0);
        if (path != NULL && !same) {
            (void)fprintf(stderr, "listed %zu: %.*s\n", i, (int)length, (const char *)path);
        }
    }
    return same;
}

static void a_folder_is_listed_and_read_and_nothing_outside_is(void) {
    static const char *const first[] = {"a-b",       "a/deep/er/x.txt", "a/z",
                                        "alias.txt", "empty",           "name with \xC3\xA9"};
    static const char *const then[] = {"b", "empty"};
    LUDO_CHECK(SDL_CreateDirectory(under("tool/in/a/deep/er")));
    LUDO_CHECK(SDL_CreateDirectory(under("tool/in/.git")) &&
               SDL_CreateDirectory(under("tool/in/bare")) &&
               SDL_CreateDirectory(under("tool/in-too")));
    keep("tool/secret", "outside");
    keep("tool/in-too/secret", "outside"); /* the folder's name begins as ours does */
    keep("tool/in/a-b", "dash");
    keep("tool/in/a/z", "last");
    keep("tool/in/a/deep/er/x.txt", "deep");
    keep("tool/in/a/.hidden", "dot");
    keep("tool/in/.git/config", "dot");
    keep("tool/in/empty", "");
    keep("tool/in/alias.txt", "a file");
    keep("tool/in/name with \xC3\xA9", "e");
    link_to("tool/in/out", "../secret");
    link_to("tool/in/out-folder", "..");
    link_to("tool/in/beside", "../in-too");
    link_to("tool/in/round", ".");
    link_to("tool/in/inside", "a/z");
    link_to("tool/in/nowhere", "gone");
    (void)unlink(under("tool/in/pipe"));
    LUDO_CHECK(mkfifo(under("tool/in/pipe"), 0600) == 0);
    link_to("tool/way-in", "in"); /* the folder itself may be reached by one */

    LUDO_CHECK(ludo_platform_is_folder(under("tool/way-in")));
    LUDO_CHECK(!ludo_platform_is_folder(under("tool/secret")));
    LUDO_CHECK(!ludo_platform_is_folder(under("tool/none")));

    fixture f = {.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(64, 36, f.output, f.log);
    config.folder = under("tool/way-in");
    if (!open_with(&f, &config)) {
        return;
    }
    size_t count = 99;
    LUDO_CHECK(f.constants.folder != LUDO_HANDLE_NONE && has_listed(&f, NULL, 0));
    LUDO_CHECK(f.host.list_files(f.host.context, f.constants.folder, &count) == LUDO_FILE_OK);
    LUDO_CHECK(count == 6 && has_listed(&f, first, 6));

    LUDO_CHECK(read_in(&f, "a/deep/er/x.txt", "deep") == LUDO_FILE_OK);
    LUDO_CHECK(read_in(&f, "empty", "") == LUDO_FILE_OK);
    LUDO_CHECK(read_in(&f, "name with \xC3\xA9", "e") == LUDO_FILE_OK);
    LUDO_CHECK(read_in(&f, "a/.hidden", "dot") == LUDO_FILE_OK);
    LUDO_CHECK(read_in(&f, "inside", "last") == LUDO_FILE_OK);
    LUDO_CHECK(read_in(&f, "round/a/z", "last") == LUDO_FILE_OK);
    static const char *const missing[] = {"none", "a", "bare",  "a/z/x", "nowhere",
                                          "pipe", "",  "round", "a//z",  "C:\\a"};
    for (size_t i = 0; i < sizeof missing / sizeof missing[0]; i++) {
        LUDO_CHECK(read_in(&f, missing[i], "") == LUDO_FILE_MISSING);
    }
    static const char *const outside[] = {"out",
                                          "out-folder/secret",
                                          "beside/secret",
                                          "../secret",
                                          "a/../../secret",
                                          "/etc/hostname",
                                          "round/../secret",
                                          "out-folder/none",
                                          "out-folder/none/x"};
    for (size_t i = 0; i < sizeof outside / sizeof outside[0]; i++) {
        LUDO_CHECK(read_in(&f, outside[i], "") == LUDO_FILE_OUTSIDE);
    }

    /* What another program does shows in the next listing, and in the next read. */
    LUDO_CHECK(SDL_RemovePath(under("tool/in/a/z")) && SDL_RemovePath(under("tool/in/a-b")) &&
               SDL_RemovePath(under("tool/in/a/deep/er/x.txt")) &&
               SDL_RemovePath(under("tool/in/alias.txt")) &&
               SDL_RemovePath(under("tool/in/name with \xC3\xA9")));
    keep("tool/in/b", "new");
    keep("tool/in/empty", "full");
    LUDO_CHECK(has_listed(&f, first, 6) && read_in(&f, "a/z", "") == LUDO_FILE_MISSING);
    LUDO_CHECK(read_in(&f, "empty", "full") == LUDO_FILE_OK);
    LUDO_CHECK(f.host.list_files(f.host.context, f.constants.folder, &count) == LUDO_FILE_OK);
    LUDO_CHECK(count == 2 && has_listed(&f, then, 2));

    /* The folder goes, and the last listing stays. */
    LUDO_CHECK(SDL_RenamePath(under("tool/in"), under("tool/moved")));
    LUDO_CHECK(f.host.list_files(f.host.context, f.constants.folder, &count) == LUDO_FILE_MISSING);
    LUDO_CHECK(has_listed(&f, then, 2) && read_in(&f, "b", "") == LUDO_FILE_MISSING);
    ludo_platform_restart(f.platform);
    LUDO_CHECK(has_listed(&f, NULL, 0));
    close_host(&f);
    LUDO_CHECK(SDL_RenamePath(under("tool/moved"), under("tool/in")) &&
               SDL_RemovePath(under("tool/in/b")));

    /* A program that is no tool has none. */
    if (open_host(&f, 64, 36)) {
        LUDO_CHECK(f.constants.folder == LUDO_HANDLE_NONE);
        close_host(&f);
    }
}

static ludo_file_status write_in(const fixture *f, const char *path, const char *text) {
    return f->host.write_file(f->host.context, f->constants.folder, (const uint8_t *)path,
                              SDL_strlen(path), (const uint8_t *)text, SDL_strlen(text));
}

/* 0 when there is no such file. */
static uint64_t version_in(const fixture *f, const char *path) {
    uint64_t version = 0;
    const ludo_file_status status = f->host.file_version(
        f->host.context, f->constants.folder, (const uint8_t *)path, SDL_strlen(path), &version);
    LUDO_CHECK((status == LUDO_FILE_OK) == (version != 0));
    return version;
}

static bool file_holds(const char *name, const char *want) {
    size_t length = 0;
    char *bytes = SDL_LoadFile(under(name), &length);
    const bool same =
        bytes != NULL && length == SDL_strlen(want) && SDL_memcmp(bytes, want, length) == 0;
    SDL_free(bytes);
    return same;
}

/* With the dot files, which no listing of a tool has. */
static int names_in(const char *folder) {
    int count = 0;
    char **names = SDL_GlobDirectory(under(folder), NULL, 0, &count);
    LUDO_CHECK(names != NULL);
    SDL_free(names);
    return count;
}

static bool open_tool(fixture *f, const char *folder) {
    *f = (fixture){.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(64, 36, f->output, f->log);
    config.folder = under(folder);
    return open_with(f, &config);
}

static void a_tool_writes_in_its_folder_and_nowhere_else(void) {
    fixture f;
    LUDO_CHECK(SDL_CreateDirectory(under("writer/in/art")) &&
               SDL_CreateDirectory(under("writer/away")));
    (void)SDL_RemovePath(under("writer/away/new"));
    keep("writer/secret", "outside");
    keep("writer/in/old", "a longer text");
    keep("writer/in/art/real", "real");
    link_to("writer/in/out", "../secret");
    link_to("writer/in/out-folder", "../away");
    link_to("writer/in/inside", "art/real");
    link_to("writer/in/round", "art");
    link_to("writer/in/nowhere", "gone");
    link_to("writer/in/nowhere-outside", "../away/new");
    LUDO_CHECK(chmod(under("writer/in/old"), 0750) == 0);
    /* What a crash left is in no one's way, and is not written through. */
    link_to("writer/in/.ludo-new-1", "../away/new");
    if (!open_tool(&f, "writer/in")) {
        return;
    }
    LUDO_CHECK(write_in(&f, "old", "new") == LUDO_FILE_OK && file_holds("writer/in/old", "new"));
    struct stat info = {0};
    LUDO_CHECK(stat(under("writer/in/old"), &info) == 0 && (info.st_mode & 0777) == 0750);
    LUDO_CHECK(read_in(&f, "old", "new") == LUDO_FILE_OK);
    LUDO_CHECK(write_in(&f, "made/deep/\xC3\xA9.txt", "") == LUDO_FILE_OK &&
               file_holds("writer/in/made/deep/\xC3\xA9.txt", ""));
    LUDO_CHECK(write_in(&f, "round/made/x", "x") == LUDO_FILE_OK &&
               file_holds("writer/in/art/made/x", "x"));
    /* A link inside stays a link, and what it leads to is written. */
    LUDO_CHECK(write_in(&f, "inside", "through") == LUDO_FILE_OK &&
               file_holds("writer/in/art/real", "through"));
    LUDO_CHECK(lstat(under("writer/in/inside"), &info) == 0 && S_ISLNK(info.st_mode));

    static const char *const outside[] = {"out",       "out-folder/new", "out-folder/new/x",
                                          "../secret", "art/../../x",    "/tmp/ludo-outside"};
    for (size_t i = 0; i < sizeof outside / sizeof outside[0]; i++) {
        LUDO_CHECK(write_in(&f, outside[i], "x") == LUDO_FILE_OUTSIDE);
        LUDO_CHECK(version_in(&f, outside[i]) == 0);
    }
    static const char *const missing[] = {"",        "art//x",    "./x",
                                          "nowhere", "nowhere/x", "nowhere-outside"};
    for (size_t i = 0; i < sizeof missing / sizeof missing[0]; i++) {
        LUDO_CHECK(write_in(&f, missing[i], "x") == LUDO_FILE_MISSING);
    }
    static const char *const failed[] = {"art", "round", "old/x", "old/x/y"};
    for (size_t i = 0; i < sizeof failed / sizeof failed[0]; i++) {
        LUDO_CHECK(write_in(&f, failed[i], "x") == LUDO_FILE_FAILED);
    }
    LUDO_CHECK(file_holds("writer/secret", "outside") && names_in("writer/away") == 0);
    LUDO_CHECK(names_in("writer/in/art") == 3); /* real, made and made/x */

    /* The folder goes, and is not made again. */
    LUDO_CHECK(SDL_RenamePath(under("writer/in"), under("writer/moved")));
    LUDO_CHECK(write_in(&f, "x", "x") == LUDO_FILE_MISSING &&
               !ludo_platform_is_folder(under("writer/in")));
    /* Nor is a link in its place followed. */
    link_to("writer/in", "away");
    LUDO_CHECK(write_in(&f, "x", "x") == LUDO_FILE_OUTSIDE && names_in("writer/away") == 0);
    LUDO_CHECK(SDL_RemovePath(under("writer/in")) &&
               SDL_RenamePath(under("writer/moved"), under("writer/in")));
    close_host(&f);
}

static ludo_file_status delete_in(const fixture *f, const char *path) {
    return f->host.delete_file(f->host.context, f->constants.folder, (const uint8_t *)path,
                               SDL_strlen(path));
}

static ludo_file_status rename_in(const fixture *f, const char *path, const char *to) {
    return f->host.rename_file(f->host.context, f->constants.folder, (const uint8_t *)path,
                               SDL_strlen(path), (const uint8_t *)to, SDL_strlen(to));
}

/* Takes a listing, which is these. */
static bool lists_now(const fixture *f, const char *const *want, size_t count) {
    size_t listed = 0;
    return f->host.list_files(f->host.context, f->constants.folder, &listed) == LUDO_FILE_OK &&
           listed == count && has_listed(f, want, count);
}

static void a_tool_deletes_a_file_in_its_folder_and_nowhere_else(void) {
    fixture f;
    LUDO_CHECK(SDL_CreateDirectory(under("deleter/in/art")) &&
               SDL_CreateDirectory(under("deleter/away")));
    keep("deleter/secret", "outside");
    keep("deleter/away/secret", "outside");
    keep("deleter/in/a", "one");
    keep("deleter/in/art/b", "two");
    keep("deleter/in/art/led", "three");
    keep("deleter/in/art/stays", "four");
    link_to("deleter/in/out", "../secret");
    link_to("deleter/in/out-folder", "../away");
    link_to("deleter/in/inside", "art/led");
    link_to("deleter/in/round", "art");
    link_to("deleter/in/nowhere", "gone");
    if (!open_tool(&f, "deleter/in")) {
        return;
    }
    static const char *const before[] = {"a", "art/b", "art/led", "art/stays"};
    static const char *const after[] = {"art/stays"};
    LUDO_CHECK(lists_now(&f, before, 4));
    static const char *const outside[] = {"out", "out-folder/secret", "out-folder/none",
                                          "../secret", "art/../../secret"};
    for (size_t i = 0; i < sizeof outside / sizeof outside[0]; i++) {
        LUDO_CHECK(delete_in(&f, outside[i]) == LUDO_FILE_OUTSIDE);
    }
    static const char *const missing[] = {"none", "art", "round", "nowhere", "a/x", "", "./a"};
    for (size_t i = 0; i < sizeof missing / sizeof missing[0]; i++) {
        LUDO_CHECK(delete_in(&f, missing[i]) == LUDO_FILE_MISSING);
    }
    LUDO_CHECK(lists_now(&f, before, 4) && names_in("deleter/away") == 1 &&
               file_holds("deleter/secret", "outside"));

    const uint64_t version = version_in(&f, "a");
    LUDO_CHECK(delete_in(&f, "a") == LUDO_FILE_OK && delete_in(&f, "round/b") == LUDO_FILE_OK);
    LUDO_CHECK(read_in(&f, "a", "") == LUDO_FILE_MISSING &&
               delete_in(&f, "a") == LUDO_FILE_MISSING);
    /* Through a link, the file that it leads to is deleted, as it would be written. */
    struct stat info = {0};
    LUDO_CHECK(delete_in(&f, "inside") == LUDO_FILE_OK && version_in(&f, "inside") == 0);
    LUDO_CHECK(lstat(under("deleter/in/inside"), &info) == 0 && S_ISLNK(info.st_mode));
    LUDO_CHECK(lists_now(&f, after, 1));
    /* One that is back is another version, whether the tool asked in between or not. */
    LUDO_CHECK(write_in(&f, "a", "one") == LUDO_FILE_OK && version_in(&f, "a") > version);
    LUDO_CHECK(delete_in(&f, "a") == LUDO_FILE_OK);
    close_host(&f);
}

static void a_tool_renames_a_file_in_its_folder_and_never_over_another(void) {
    fixture f;
    LUDO_CHECK(SDL_CreateDirectory(under("renamer/in/art")) &&
               SDL_CreateDirectory(under("renamer/away")));
    keep("renamer/secret", "outside");
    keep("renamer/in/a", "one");
    keep("renamer/in/art/b", "two");
    keep("renamer/in/art/led", "three");
    link_to("renamer/in/out", "../secret");
    link_to("renamer/in/out-folder", "../away");
    link_to("renamer/in/inside", "art/led");
    link_to("renamer/in/round", "art");
    link_to("renamer/in/nowhere", "gone");
    if (!open_tool(&f, "renamer/in")) {
        return;
    }
    static const char *const before[] = {"a", "art/b", "art/led"};
    LUDO_CHECK(lists_now(&f, before, 3));
    const uint64_t version = version_in(&f, "a");

    static const char *const gone[] = {"none", "art", "nowhere", "", "a/x"};
    for (size_t i = 0; i < sizeof gone / sizeof gone[0]; i++) {
        LUDO_CHECK(rename_in(&f, gone[i], "new") == LUDO_FILE_MISSING);
    }
    LUDO_CHECK(rename_in(&f, "out", "new") == LUDO_FILE_OUTSIDE &&
               rename_in(&f, "../secret", "new") == LUDO_FILE_OUTSIDE);
    static const char *const outside[] = {"out", "out-folder/new", "out-folder/new/x", "../new",
                                          "/tmp/ludo-outside"};
    for (size_t i = 0; i < sizeof outside / sizeof outside[0]; i++) {
        LUDO_CHECK(rename_in(&f, "a", outside[i]) == LUDO_FILE_OUTSIDE);
    }
    static const char *const nowhere[] = {"", "art//x", "./x", "nowhere", "nowhere/x"};
    for (size_t i = 0; i < sizeof nowhere / sizeof nowhere[0]; i++) {
        LUDO_CHECK(rename_in(&f, "a", nowhere[i]) == LUDO_FILE_MISSING);
    }
    static const char *const taken[] = {"art/b", "art", "a", "inside", "round", "a/x", "a/x/y"};
    for (size_t i = 0; i < sizeof taken / sizeof taken[0]; i++) {
        LUDO_CHECK(rename_in(&f, "a", taken[i]) == LUDO_FILE_FAILED);
    }
    LUDO_CHECK(lists_now(&f, before, 3) && names_in("renamer/away") == 0);
    LUDO_CHECK(file_holds("renamer/in/a", "one") && file_holds("renamer/in/art/b", "two") &&
               file_holds("renamer/secret", "outside") && version_in(&f, "a") == version);

    /* To a new name, to folders that it makes, and to another case of its own name. */
    static const char *const after[] = {"Hero", "art/b", "made/deep/led"};
    LUDO_CHECK(rename_in(&f, "a", "hero") == LUDO_FILE_OK && version_in(&f, "a") == 0);
    LUDO_CHECK(rename_in(&f, "hero", "Hero") == LUDO_FILE_OK &&
               file_holds("renamer/in/Hero", "one"));
    /* Through a link, the file that it leads to gets the name. */
    LUDO_CHECK(rename_in(&f, "inside", "made/deep/led") == LUDO_FILE_OK &&
               read_in(&f, "inside", "") == LUDO_FILE_MISSING);
    LUDO_CHECK(lists_now(&f, after, 3) && read_in(&f, "made/deep/led", "three") == LUDO_FILE_OK);

    /* There and back is a change too, though the system says the same of the file. */
    const uint64_t here = version_in(&f, "Hero");
    LUDO_CHECK(rename_in(&f, "Hero", "x") == LUDO_FILE_OK &&
               rename_in(&f, "x", "Hero") == LUDO_FILE_OK && version_in(&f, "Hero") > here);

    LUDO_CHECK(SDL_RemovePath(under("renamer/in/Hero")) &&
               SDL_RemovePath(under("renamer/in/made/deep/led")));
    close_host(&f);
}

/* Where the disk tells two cases of a name apart, the other case is another file, or a link, though
   both lead to one. */
static void a_name_in_another_case_may_be_taken(void) {
    fixture f;
    LUDO_CHECK(SDL_CreateDirectory(under("cases/in")));
    (void)unlink(under("cases/in/A"));
    (void)unlink(under("cases/in/B"));
    keep("cases/in/a", "one");
    keep("cases/in/b", "two");
    if (SDL_GetPathInfo(under("cases/in/A"), NULL) || !open_tool(&f, "cases/in")) {
        return; /* this disk does not */
    }
    link_to("cases/in/A", "a");
    LUDO_CHECK(link(under("cases/in/b"), under("cases/in/B")) == 0);
    LUDO_CHECK(rename_in(&f, "a", "A") == LUDO_FILE_FAILED &&
               rename_in(&f, "b", "B") == LUDO_FILE_FAILED);
    struct stat info = {0};
    LUDO_CHECK(lstat(under("cases/in/A"), &info) == 0 && S_ISLNK(info.st_mode));
    LUDO_CHECK(file_holds("cases/in/a", "one") && names_in("cases/in") == 4);
    close_host(&f);
}

/* Root may change any folder and write any file. */
static void what_the_disk_refuses_to_delete_or_rename_stays(void) {
    fixture f;
    LUDO_CHECK(SDL_CreateDirectory(under("refusing/in/shut")));
    keep("refusing/in/kept", "kept");
    keep("refusing/in/shut/a", "one");
    if (geteuid() == 0 || !open_tool(&f, "refusing/in")) {
        return;
    }
    LUDO_CHECK(chmod(under("refusing/in/kept"), 0444) == 0 &&
               chmod(under("refusing/in/shut"), 0555) == 0);
    LUDO_CHECK(delete_in(&f, "kept") == LUDO_FILE_FAILED &&
               delete_in(&f, "shut/a") == LUDO_FILE_FAILED &&
               rename_in(&f, "shut/a", "a") == LUDO_FILE_FAILED &&
               rename_in(&f, "kept", "shut/kept") == LUDO_FILE_FAILED);
    static const char *const all[] = {"kept", "shut/a"};
    LUDO_CHECK(lists_now(&f, all, 2) && file_holds("refusing/in/shut/a", "one"));
    LUDO_CHECK(chmod(under("refusing/in/shut"), 0755) == 0 &&
               chmod(under("refusing/in/kept"), 0644) == 0);
    close_host(&f);
}

/* A limit on a file's size stops a write in the middle, as a full disk does. */
static void a_write_that_cannot_finish_leaves_the_old_file(void) {
    static char large[64 * 1024];
    SDL_memset(large, 'x', sizeof large - 1);
    fixture f;
    LUDO_CHECK(SDL_CreateDirectory(under("full/in")));
    keep("full/in/old", "whole");
    if (!open_tool(&f, "full/in")) {
        return;
    }
    const uint64_t version = version_in(&f, "old");
    const int names = names_in("full/in");
    struct rlimit before;
    LUDO_CHECK(getrlimit(RLIMIT_FSIZE, &before) == 0);
    struct rlimit small = {.rlim_cur = 1000, .rlim_max = before.rlim_max};
    void (*handler)(int) = signal(SIGXFSZ, SIG_IGN);
    LUDO_CHECK(setrlimit(RLIMIT_FSIZE, &small) == 0);
    const ludo_file_status over = write_in(&f, "old", large);
    const ludo_file_status fresh = write_in(&f, "fresh", large);
    LUDO_CHECK(setrlimit(RLIMIT_FSIZE, &before) == 0);
    (void)signal(SIGXFSZ, handler);
    LUDO_CHECK(over == LUDO_FILE_FAILED && fresh == LUDO_FILE_FAILED);
    LUDO_CHECK(file_holds("full/in/old", "whole") && names_in("full/in") == names);
    LUDO_CHECK(version_in(&f, "old") == version);
    LUDO_CHECK(write_in(&f, "old", large) == LUDO_FILE_OK && file_holds("full/in/old", large));

    /* A file that may not be written is not replaced either. Root may write any. */
    keep("full/in/kept", "kept");
    LUDO_CHECK(chmod(under("full/in/kept"), 0444) == 0);
    if (geteuid() != 0) {
        LUDO_CHECK(write_in(&f, "kept", "x") == LUDO_FILE_FAILED &&
                   file_holds("full/in/kept", "kept"));
    }
    close_host(&f);
}

static void a_file_has_another_version_after_each_change(void) {
    fixture f;
    LUDO_CHECK(SDL_CreateDirectory(under("versions/in")));
    keep("versions/in/a", "one");
    keep("versions/in/b", "bee");
    link_to("versions/in/alias", "a");
    if (!open_tool(&f, "versions/in")) {
        return;
    }
    uint64_t last = version_in(&f, "a");
    const uint64_t other = version_in(&f, "b");
    uint64_t linked = version_in(&f, "alias");
    LUDO_CHECK(last != 0 && version_in(&f, "a") == last && read_in(&f, "a", "one") == 0);
    LUDO_CHECK(version_in(&f, "a") == last && version_in(&f, "none") == 0);
    /* By this program: at once, with as many bytes, and with the same ones. */
    static const char *const texts[] = {"two", "six", "six"};
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        LUDO_CHECK(write_in(&f, "a", texts[i]) == LUDO_FILE_OK);
        const uint64_t now = version_in(&f, "a");
        LUDO_CHECK(now > last && version_in(&f, "a") == now);
        const uint64_t alias = version_in(&f, "alias"); /* which is the same file */
        LUDO_CHECK(alias > linked && version_in(&f, "alias") == alias);
        last = now;
        linked = alias;
    }
    /* By another: in place, and with a file moved there that has the size and time of the old. */
    keep("versions/in/a", "seven");
    LUDO_CHECK(version_in(&f, "a") > last);
    last = version_in(&f, "a");
    const struct timespec then[2] = {{.tv_sec = 1000}, {.tv_sec = 1000}};
    LUDO_CHECK(utimensat(AT_FDCWD, under("versions/in/a"), then, 0) == 0);
    LUDO_CHECK(version_in(&f, "a") > last);
    last = version_in(&f, "a");
    SDL_Delay(20); /* longer than a file system's clock may stand still */
    keep("versions/in/next", "eight");
    LUDO_CHECK(utimensat(AT_FDCWD, under("versions/in/next"), then, 0) == 0);
    LUDO_CHECK(SDL_RenamePath(under("versions/in/next"), under("versions/in/a")));
    LUDO_CHECK(version_in(&f, "a") > last && version_in(&f, "b") == other);
    /* It goes and comes back, and F5 starts the program again. */
    last = version_in(&f, "a");
    LUDO_CHECK(SDL_RemovePath(under("versions/in/a")) && version_in(&f, "a") == 0);
    LUDO_CHECK(write_in(&f, "a", "back") == LUDO_FILE_OK && version_in(&f, "a") > last);
    last = version_in(&f, "a");
    /* A link that leads to another file is a change of what is at its path. */
    const uint64_t alias = version_in(&f, "alias");
    LUDO_CHECK(alias != 0 && version_in(&f, "alias") == alias);
    link_to("versions/in/alias", "b");
    const uint64_t beside = version_in(&f, "alias");
    LUDO_CHECK(beside > alias);
    link_to("versions/in/alias", "a");
    LUDO_CHECK(version_in(&f, "alias") > beside && version_in(&f, "a") == last);
    ludo_platform_restart(f.platform);
    LUDO_CHECK(version_in(&f, "a") == last);
    close_host(&f);
}

/* ch5 11.3, 11.5 and ch6 7.16. The display is whatever the X server has, and has no
   window manager, so no title bar. */
static void the_window_opens_as_it_was_left(void) {
    char path[512];
    fixture f;
    SDL_Rect area = {0};
    (void)snprintf(path, sizeof path, "%s/window", files);
    (void)SDL_RemovePath(path);
    if (!open_remembered(&f, path)) {
        return;
    }
    LUDO_CHECK(SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area));
    int width = SDL_min(area.w, area.h * 16 / 9);
    LUDO_CHECK(window_is(&f, width, width * 9 / 16)); /* the largest 16:9 */
    LUDO_CHECK(f.platform->render_scale == 1.0f);
    LUDO_CHECK(SDL_SetWindowSize(f.window, 300, 400) && SDL_SyncWindow(f.window));
    f.host.set_render_scale(f.host.context, 0.5f);
    turn(&f);
    close_host(&f);

    if (!open_remembered(&f, path)) {
        return;
    }
    LUDO_CHECK(window_is(&f, 300, 400)); /* any aspect (ch5 11.6) */
    begin(&f);
    LUDO_CHECK(f.input.render_scale == 0.5f);
    present(&f);
    close_host(&f);

    /* Larger than the display there is now, on one that is gone: clamped, and that is
       what is remembered (ch5 11.5, 11.8). */
    static const char LARGE[] = "99999 100 16 5000 0 Some Other Display\n";
    LUDO_CHECK(SDL_SaveFile(path, LARGE, sizeof LARGE - 1));
    for (int run = 0; run < 2; run++) {
        if (!open_remembered(&f, path)) {
            return;
        }
        LUDO_CHECK(window_is(&f, area.w, 100));
        close_host(&f);
        size_t length = 0;
        char *kept = SDL_LoadFile(path, &length);
        LUDO_CHECK(kept != NULL && SDL_strstr(kept, "99999") == NULL);
        SDL_free(kept);
    }

    /* A file that is not one is a first launch. */
    static const char *const broken[] = {"", "300", "-3 100 16 0 0 screen", "a b c"};
    for (size_t i = 0; i < SDL_arraysize(broken); i++) {
        LUDO_CHECK(SDL_SaveFile(path, broken[i], SDL_strlen(broken[i])));
        if (!open_remembered(&f, path)) {
            return;
        }
        LUDO_CHECK(window_is(&f, width, width * 9 / 16));
        close_host(&f);
    }
}

/* ch5 2.5: everything but a window, so that a program with no frame runs anywhere. */
static void without_a_window_the_rest_is_there(void) {
    fixture f = {.output = tmpfile(), .log = tmpfile()};
    ludo_platform_config config = config_of(0, 0, f.output, f.log);
    config.windowed = false;
    bool opened = ludo_platform_open(&config, &f.platform);
    LUDO_CHECK(opened);
    if (opened) {
        ludo_platform_wire(f.platform, &f.host, &f.constants);
        LUDO_CHECK(SDL_strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0);
        LUDO_CHECK(ludo_host_check(&f.host) == LUDO_HOST_OK);
        LUDO_CHECK(ludo_constants_check(&f.constants) == LUDO_HOST_OK);
        close_host(&f);
    }
    if (open_host(&f, 160, 90)) { /* and the next has one */
        LUDO_CHECK(SDL_strcmp(SDL_GetCurrentVideoDriver(), "dummy") != 0);
        close_host(&f);
    }
}

static void the_clock_is_waited_for(void) {
    uint64_t begun = ludo_platform_now();
    ludo_platform_wait_until(begun + 20 * SDL_NS_PER_MS);
    LUDO_CHECK(ludo_platform_now() >= begun + 20 * SDL_NS_PER_MS);
    uint64_t late = ludo_platform_now();
    ludo_platform_wait_until(begun); /* past: no wait, and no wrap to centuries */
    LUDO_CHECK(ludo_platform_now() - late < SDL_NS_PER_SECOND);
}

static bool write_text(const char *path, const char *text) {
    return SDL_SaveFile(path, text, SDL_strlen(text));
}

static void a_save_changes_the_stamp_of_a_file(void) {
    char path[512];
    char other[512];
    ludo_file_stamp first;
    ludo_file_stamp second;
    (void)snprintf(path, sizeof path, "%s/saved", files);
    (void)snprintf(other, sizeof other, "%s/saved.new", files);
    (void)SDL_RemovePath(path);
    LUDO_CHECK(!ludo_platform_file_stamp(path, &first));
    LUDO_CHECK(write_text(path, "one") && ludo_platform_file_stamp(path, &first));
    LUDO_CHECK(first.size == 3 && first.age < 10 * SDL_NS_PER_SECOND);
    LUDO_CHECK(ludo_platform_file_stamp(path, &second) && second.modified == first.modified);
    SDL_Delay(20);
    LUDO_CHECK(write_text(path, "two") && ludo_platform_file_stamp(path, &second));
    LUDO_CHECK(second.modified != first.modified && second.size == 3);
    SDL_Delay(20);
    LUDO_CHECK(write_text(other, "six") && SDL_RenamePath(other, path));
    LUDO_CHECK(ludo_platform_file_stamp(path, &first) && first.modified != second.modified);
}

static void print_writes_one_line(void) {
    fixture f;
    char output[64];
    if (!open_host(&f, 160, 90)) {
        return;
    }
    f.host.print(f.host.context, (const uint8_t *)"two words, not three", 9);
    f.host.print(f.host.context, (const uint8_t *)"", 0);
    f.host.print(f.host.context, (const uint8_t *)"\xFF", 1);
    LUDO_CHECK(strcmp(written_to(f.output, output, sizeof output), "two words\n\n\xFF\n") == 0);
    close_host(&f);
}

/* An X server with no client left resets itself, as Xvfb does, and refuses who
   connects meanwhile. The tests close every window they open, so this one client
   stays until the process ends. libX11 is what SDL itself loads. */
static bool stay_connected(void) {
    typedef void *(*open_display)(const char *name);
    SDL_SharedObject *x11 = SDL_LoadObject("libX11.so.6");
    open_display open = x11 != NULL ? (open_display)SDL_LoadFunction(x11, "XOpenDisplay") : NULL;
    return open != NULL && open(NULL) != NULL;
}

int main(int argc, char **argv) {
    if (argc != 2 || !SDL_CreateDirectory(argv[1])) {
        (void)fputs("usage: test_platform DIRECTORY\n", stderr);
        return 2;
    }
    if (!stay_connected()) {
        (void)fputs("test_platform: no X server\n", stderr);
        return 2;
    }
    files = argv[1];
    if (SDL_setenv_unsafe("SDL_AUDIO_DRIVER", "dummy", 1) != 0) {
        return 2;
    }
    the_window_is_real_and_gpu_draws_it();
    a_failed_open_leaves_nothing_open();
    without_gpu_another_renderer_is_named_and_draws();
    the_canvas_is_fitted_and_the_bars_stay_black();
    a_resized_window_is_fitted_again();
    shapes_cover_the_pixels_they_should();
    a_line_is_a_capsule();
    a_line_one_unit_thick_has_no_gap();
    a_flat_line_covers_the_rows_its_rect_does();
    a_line_adds_when_it_is_asked_to();
    a_line_that_is_not_one_draws_nothing();
    alpha_mixes_and_additive_adds();
    every_paint_can_be_see_through();
    sprites_draw_both_ways();
    a_slice_draws_its_region_and_no_more();
    a_slice_never_shows_what_is_beside_it();
    tiles_fill_a_box_and_are_cut_at_its_edges();
    an_image_that_cannot_be_read_says_why();
    an_image_is_read_again_behind_its_handle();
    the_pixels_of_an_image_are_read();
    the_font_is_monogram_version_1();
    every_character_has_a_glyph();
    text_at_twelve_is_monogram_pixel_for_pixel();
    text_is_drawn_where_it_is_measured();
    text_is_whole_in_every_window();
    small_text_and_thin_strokes_are_whole();
    every_call_goes_through_the_camera();
    a_triangle_is_the_same_both_ways_round();
    triangles_share_a_side_without_a_seam();
    a_stroke_as_thick_as_its_shape_fills_it();
    thin_outlines_have_no_gap();
    a_thin_flat_ring_is_in_one_piece();
    what_has_no_shape_draws_nothing();
    a_sprites_own_image_paints_its_outline();
    an_outline_follows_an_edited_image();
    a_camera_is_replaced_and_ends_with_its_frame();
    text_turns_and_grows_with_the_camera();
    a_camera_keeps_to_the_canvas();
    an_overlay_is_read_over_a_light_and_a_dark_game();
    an_overlay_too_long_for_the_window_is_cut();
    a_banner_goes_on_to_a_second_row();
    an_overlay_wraps_where_it_is_asked_to();
    a_pause_shows_the_last_picture();
    a_paused_window_can_be_resized();
    the_render_scale_changes_the_pixels_and_not_the_world();
    a_small_picture_has_even_pixels();
    text_is_whole_in_a_target_image();
    a_see_through_picture_shows_as_drawn_directly();
    a_pixel_image_is_drawn_as_any_other(true);
    a_pixel_image_is_drawn_as_any_other(false);
    a_pixel_image_is_uploaded_once_a_frame();
    a_pixel_image_gets_another_size();
    a_decoded_picture_is_the_declared_one();
    what_is_no_picture_changes_nothing();
    a_target_image_is_drawn_every_way();
    targets_do_not_disturb_each_other();
    a_target_image_keeps_its_picture_until_it_is_drawn_into();
    the_render_scale_leaves_a_target_image_alone();
    the_first_unsupported_request_is_remembered();
    each_frame_has_a_first_unsupported_request();
    keys_reach_the_latch();
    keys_are_named();
    typed_text_reaches_the_latch();
    the_real_pointer_is_read();
    the_pointer_is_in_canvas_points();
    the_pointer_reaches_the_latch();
    the_motion_is_in_canvas_points();
    a_lock_keeps_the_pointer_and_reports_its_motion();
    what_ends_a_lock();
    a_lock_that_is_refused_does_no_harm();
    the_cursor_is_hidden_and_shown();
    the_last_source_is_what_was_used_last();
    what_a_gamepad_holds_reaches_the_latch();
    gamepads_take_slots_and_reach_the_latch();
    the_keyboard_is_whose_the_program_says();
    a_key_held_as_the_keyboard_moves_is_told();
    the_cursor_follows_the_device();
    the_cursor_goes_through_an_underrun();
    a_tone_reaches_the_device_and_stops();
    a_pause_is_silent_once_the_queue_is_empty();
    a_filter_and_stop_all_reach_the_mixer();
    a_delay_a_hold_and_get_reach_the_mixer();
    without_a_device_the_program_runs_silent();
    a_storage_slot_survives_a_restart();
    a_write_the_disk_refuses_is_reported_and_not_returned();
    a_folder_is_listed_and_read_and_nothing_outside_is();
    a_tool_writes_in_its_folder_and_nowhere_else();
    a_tool_deletes_a_file_in_its_folder_and_nowhere_else();
    a_tool_renames_a_file_in_its_folder_and_never_over_another();
    a_name_in_another_case_may_be_taken();
    what_the_disk_refuses_to_delete_or_rename_stays();
    a_write_that_cannot_finish_leaves_the_old_file();
    a_file_has_another_version_after_each_change();
    the_window_opens_as_it_was_left();
    without_a_window_the_rest_is_there();
    the_clock_is_waited_for();
    a_save_changes_the_stamp_of_a_file();
    print_writes_one_line();
    if (ludo_test_failures != 0) {
        (void)fprintf(stderr, "%d check(s) failed\n", ludo_test_failures);
        return 1;
    }
    (void)fputs("ok\n", stdout);
    return 0;
}
