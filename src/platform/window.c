/* The window's life across runs (ch5 11): how large and where it opens, and what is
   remembered of it. With config.window_file, the file is one line:

       width height render-scale-in-sixteenths display-x display-y display-name

   A file that is not that is a first launch: nothing in it is the player's work. */
#include "platform.h"

typedef struct memory {
    int width;
    int height;
    int scale; /* sixteenths */
    SDL_Point display;
    char name[128]; /* of the display */
} memory;

static bool recall(const char *path, memory *out) {
    size_t length = 0;
    char *text = SDL_LoadFile(path, &length); /* ends in a NUL */
    int read = text != NULL
                   ? SDL_sscanf(text, "%d %d %d %d %d %127[^\n]", &out->width, &out->height,
                                &out->scale, &out->display.x, &out->display.y, out->name)
                   : 0;
    SDL_free(text);
    return read == 6 && out->width > 0 && out->height > 0;
}

/* SDL's ids are this run's alone. Two of one model share a name, so where it is
   decides between them (ch5 11.12). The primary display is ch5 11.8's fallback. */
static SDL_DisplayID find_display(const memory *last) {
    SDL_DisplayID found = 0;
    int count = 0;
    SDL_DisplayID *displays = SDL_GetDisplays(&count);
    for (int i = 0; displays != NULL && last != NULL && i < count; i++) {
        SDL_Rect bounds;
        const char *name = SDL_GetDisplayName(displays[i]);
        if (name == NULL || SDL_strcmp(name, last->name) != 0 ||
            !SDL_GetDisplayBounds(displays[i], &bounds)) {
            continue;
        }
        if (found == 0 || (bounds.x == last->display.x && bounds.y == last->display.y)) {
            found = displays[i];
        }
    }
    SDL_free(displays);
    return found != 0 ? found : SDL_GetPrimaryDisplay();
}

/* The largest of the canvas's aspect in the area (ch5 11.3). */
static SDL_Point largest_fit(int width, int height) {
    const float k = SDL_min((float)width / LUDO_CANVAS_WIDTH, (float)height / LUDO_CANVAS_HEIGHT);
    return (SDL_Point){SDL_max((int)(k * LUDO_CANVAS_WIDTH), 1),
                       SDL_max((int)(k * LUDO_CANVAS_HEIGHT), 1)};
}

static SDL_Point size_in(const memory *last, int width, int height) {
    return last != NULL ? (SDL_Point){SDL_min(last->width, width), SDL_min(last->height, height)}
                        : largest_fit(width, height);
}

/* The browser's renderer needs a window made for OpenGL. Given another, it makes the
   window again, and the page's size for it is lost. */
#ifdef __EMSCRIPTEN__
enum { FOR_OPENGL = true };
#else
enum { FOR_OPENGL = false };
#endif

static bool create(ludo_platform *p, SDL_DisplayID display, SDL_Point size) {
    const int centred = (int)SDL_WINDOWPOS_CENTERED_DISPLAY(display);
    SDL_PropertiesID properties = SDL_CreateProperties();
    bool set =
        SDL_SetStringProperty(properties, SDL_PROP_WINDOW_CREATE_TITLE_STRING, p->config.title) &&
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X_NUMBER, centred) &&
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_Y_NUMBER, centred) &&
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, size.x) &&
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, size.y) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN,
                               true) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, FOR_OPENGL);
    p->window = set ? SDL_CreateWindowWithProperties(properties) : NULL;
    SDL_DestroyProperties(properties);
    return p->window != NULL;
}

bool ludo_window_open(ludo_platform *p) {
    memory last;
    SDL_Rect area;
    const memory *known = NULL;
    if (p->config.window_file == NULL) {
        return create(p, SDL_GetPrimaryDisplay(), (SDL_Point){p->config.width, p->config.height});
    }
    if (recall(p->config.window_file, &last)) {
        known = &last;
        p->render_scale = ludo_quantise_render_scale((float)last.scale / LUDO_RENDER_SCALE_STEPS);
        p->wanted_scale = p->render_scale; /* ch6 7.16 */
    }
    const SDL_DisplayID display = find_display(known);
    if (!SDL_GetDisplayUsableBounds(display, &area) ||
        !create(p, display, size_in(known, area.w, area.h))) {
        return false;
    }
    /* The title bar is the platform's, counts against the area, and has no size until
       the window is up. */
    int top = 0;
    int left = 0;
    int bottom = 0;
    int right = 0;
    (void)SDL_SyncWindow(p->window);
    if (SDL_GetWindowBordersSize(p->window, &top, &left, &bottom, &right) &&
        top + left + bottom + right > 0) {
        const SDL_Point size =
            size_in(known, SDL_max(area.w - left - right, 1), SDL_max(area.h - top - bottom, 1));
        const int x = area.x + left + (area.w - left - right - size.x) / 2;
        const int y = area.y + top + (area.h - top - bottom - size.y) / 2;
        (void)SDL_SetWindowSize(p->window, size.x, size.y);
        (void)SDL_SetWindowPosition(p->window, x, y);
        (void)SDL_SyncWindow(p->window);
    }
    return true;
}

/* A size that cannot be written is only a size that is not remembered. */
void ludo_window_remember(ludo_platform *p) {
    memory now = {0};
    SDL_Rect bounds;
    char line[256];
    const SDL_DisplayID display = SDL_GetDisplayForWindow(p->window);
    const char *name = SDL_GetDisplayName(display);
    if (p->config.window_file == NULL || name == NULL || !SDL_GetDisplayBounds(display, &bounds) ||
        !SDL_GetWindowSize(p->window, &now.width, &now.height)) {
        return;
    }
    (void)SDL_snprintf(line, sizeof line, "%d %d %d %d %d %.127s\n", now.width, now.height,
                       (int)(p->wanted_scale * LUDO_RENDER_SCALE_STEPS), bounds.x, bounds.y, name);
    if (!SDL_SaveFile(p->config.window_file, line, SDL_strlen(line))) {
        ludo_platform_log(p, "cannot remember the window", SDL_GetError());
    }
}
