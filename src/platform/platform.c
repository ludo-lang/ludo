/* The SDL3 host's life: open, wire, one turn of the loop, close. */
#include "platform.h"

/* SDL's 2D API on SDL_GPU, by name: left to choose, SDL takes its older vulkan
   driver first (ADR-0061). */
static bool open_renderer(ludo_platform *p) {
    p->renderer = SDL_CreateRenderer(p->window, "gpu");
    if (p->renderer != NULL) {
        return true;
    }
    char reason[256];
    (void)SDL_strlcpy(reason, SDL_GetError(), sizeof reason);
    p->renderer = SDL_CreateRenderer(p->window, NULL);
    if (p->renderer == NULL) {
        return false;
    }
    (void)fprintf(p->config.log, "ludo: the gpu renderer did not start (%s); using %s\n", reason,
                  SDL_GetRendererName(p->renderer));
    return true;
}

static bool start(ludo_platform *p) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        return false;
    }
    p->window = SDL_CreateWindow(p->config.title, p->config.width, p->config.height,
                                 SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    return p->window != NULL && open_renderer(p) &&
           SDL_GetRenderOutputSize(p->renderer, &p->output_width, &p->output_height) &&
           ludo_draw_open(p);
}

/* Everything SDL gave the host, whether or not all of it arrived. */
static void stop(ludo_platform *p) {
    ludo_input_close(p);
    ludo_draw_close(p);
    SDL_DestroyRenderer(p->renderer);
    SDL_DestroyWindow(p->window);
    SDL_Quit();
    /* The host itself lives in this arena. Do not touch it after release. */
    ludo_arena arena = p->arena;
    ludo_arena_destroy(&arena);
}

bool ludo_platform_open(const ludo_platform_config *config, ludo_platform **out) {
    *out = NULL;
    ludo_arena arena = {0};
    ludo_platform *p = ludo_arena_alloc(&arena, sizeof *p);
    if (p == NULL) {
        return SDL_OutOfMemory();
    }
    *p = (ludo_platform){.arena = arena,
                         .config = *config,
                         .render_scale = LUDO_RENDER_SCALE_MAX,
                         .wanted_scale = LUDO_RENDER_SCALE_MAX};
    if (!start(p)) {
        char reason[256];
        (void)SDL_strlcpy(reason, SDL_GetError(), sizeof reason);
        stop(p);
        return SDL_SetError("%s", reason);
    }
    if (config->style == LUDO_STYLE_SMOOTH) {
        ludo_draw_refuse(p, "set_canvas", "the smooth style");
    }
    *out = p;
    return true;
}

void ludo_platform_close(ludo_platform *platform) {
    ludo_storage_flush(platform);
    stop(platform);
}

const char *ludo_platform_error(void) { return SDL_GetError(); }

const char *ludo_platform_renderer(const ludo_platform *platform) {
    return SDL_GetRendererName(platform->renderer);
}

const char *ludo_platform_unsupported(const ludo_platform *platform) {
    return platform->unsupported[0] != '\0' ? platform->unsupported : NULL;
}

const char *ludo_platform_storage_failure(const ludo_platform *platform) {
    return platform->storage_failure[0] != '\0' ? platform->storage_failure : NULL;
}

/* ---- The entry points that are neither drawing nor storage ----------------------- */

static void host_print(void *context, const uint8_t *bytes, size_t len) {
    ludo_platform *p = context;
    (void)fwrite(bytes, 1, len, p->config.output);
    (void)fputc('\n', p->config.output);
}

/* Silence, so that a program runs before #173 gives it a voice. */
static ludo_voice_id host_play(void *context, const ludo_voice_desc *desc) {
    ludo_platform *p = context;
    (void)desc;
    p->next_voice++;
    if (p->next_voice == LUDO_HANDLE_NONE) {
        p->next_voice++;
    }
    return p->next_voice;
}

static void host_stop(void *context, ludo_voice_id voice) {
    (void)context;
    (void)voice;
}

static void host_set_voice(void *context, ludo_voice_id voice, const ludo_voice_patch *patch) {
    (void)context;
    (void)voice;
    (void)patch;
}

static uint64_t host_audio_cursor(void *context) {
    (void)context;
    return 0;
}

void ludo_platform_wire(ludo_platform *platform, ludo_host *host, ludo_host_constants *constants) {
    *host = (ludo_host){
        .context = platform,
        .play = host_play,
        .stop = host_stop,
        .set_voice = host_set_voice,
        .audio_cursor = host_audio_cursor,
        .print = host_print,
    };
    ludo_draw_wire(host);
    ludo_storage_wire(host);
    *constants = (ludo_host_constants){
        .canvas_size = {LUDO_CANVAS_WIDTH, LUDO_CANVAS_HEIGHT},
        .style = platform->config.style,
        .default_font = LUDO_DEFAULT_FONT,
        .debug_image = LUDO_DEBUG_IMAGE,
        .screen = LUDO_SCREEN,
        .sample_rate = 48000, /* #173: the device's */
    };
}

/* ---- One turn of the loop -------------------------------------------------------- */

bool ludo_platform_begin_frame(ludo_platform *platform, ludo_frame_input *input) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            platform->close_requested = true;
        }
        ludo_input_event(platform, &event);
    }
    *input = (ludo_frame_input){0};
    ludo_input_latch(platform, input);
    ludo_draw_begin(platform);
    input->render_scale = platform->render_scale;
    input->now_seconds = (double)SDL_GetTicksNS() / (double)SDL_NS_PER_SECOND;
    return !platform->close_requested;
}

bool ludo_platform_present(ludo_platform *platform) {
    bool shown = ludo_draw_present(platform);
    ludo_storage_flush(platform);
    return shown;
}
