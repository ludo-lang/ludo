/* The SDL3 host's life: open, wire, one turn of the loop, close. */
#include "platform.h"

void ludo_platform_log(ludo_platform *p, const char *what, const char *why) {
    if (p->config.log != NULL) {
        (void)fprintf(p->config.log, "ludo: %s (%s)\n", what, why);
    }
}

static bool open_renderer(ludo_platform *p) {
    if (p->config.windowed) {
        return ludo_target_open_renderer(p);
    }
    p->renderer = SDL_CreateRenderer(p->window, SDL_SOFTWARE_RENDERER);
    return p->renderer != NULL;
}

/* Without a window, everything behind the vtable is still there, on SDL's own video
   driver for no screen. The player's environment does not override that one. */
static bool start_sdl(const ludo_platform *p) {
    if (p->config.windowed) {
        return SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
    }
    (void)SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
    bool started = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
    (void)SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
    return started;
}

static bool open_window(ludo_platform *p) {
    if (p->config.windowed) {
        return ludo_window_open(p);
    }
    p->window = SDL_CreateWindow(p->config.title, (int)LUDO_CANVAS_WIDTH, (int)LUDO_CANVAS_HEIGHT,
                                 SDL_WINDOW_HIDDEN);
    return p->window != NULL;
}

static bool start(ludo_platform *p) {
    return ludo_folder_open(p) && start_sdl(p) && open_window(p) && open_renderer(p) &&
           SDL_GetRenderOutputSize(p->renderer, &p->output_width, &p->output_height) &&
           ludo_draw_open(p) && ludo_audio_open(p);
}

/* Everything SDL gave the host, whether or not all of it arrived. */
static void stop(ludo_platform *p) {
    ludo_audio_close(p);
    ludo_input_close(p);
    ludo_draw_close(p);
    ludo_folder_close(p);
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
    ludo_target_follow_lock(p);
    *out = p;
    return true;
}

void ludo_platform_close(ludo_platform *platform) {
    ludo_storage_flush(platform);
    if (platform->config.windowed) {
        ludo_window_remember(platform);
    }
    stop(platform);
}

bool ludo_platform_user_directory(const char *name, char *out, size_t capacity) {
    char *path = SDL_GetPrefPath("ludo", name);
    bool fits = path != NULL && SDL_strlcpy(out, path, capacity) < capacity;
    if (path != NULL && !fits) {
        (void)SDL_SetError("the path is too long: %s", path);
    }
    SDL_free(path);
    return fits;
}

uint64_t ludo_platform_now(void) { return SDL_GetTicksNS(); }

uint64_t ludo_platform_picture_time(void) { return ludo_target_picture_time(); }

void ludo_platform_wait_until(uint64_t when) {
    const Uint64 now = SDL_GetTicksNS();
    if (when > now) {
        SDL_DelayPrecise(when - now);
    }
}

bool ludo_platform_file_stamp(const char *path, ludo_file_stamp *out) {
    SDL_PathInfo info;
    SDL_Time now = 0;
    if (!SDL_GetPathInfo(path, &info) || !SDL_GetCurrentTime(&now)) {
        return false;
    }
    *out =
        (ludo_file_stamp){.modified = (uint64_t)info.modify_time,
                          .size = info.size,
                          .age = now > info.modify_time ? (uint64_t)(now - info.modify_time) : 0};
    return true;
}

const char *ludo_platform_error(void) { return SDL_GetError(); }

const char *ludo_platform_renderer(const ludo_platform *platform) {
    return SDL_GetRendererName(platform->renderer);
}

const char *ludo_platform_unsupported(const ludo_platform *platform) {
    return platform->unsupported[0] != '\0' ? platform->unsupported : NULL;
}

void ludo_platform_flush(ludo_platform *platform) { ludo_storage_flush(platform); }

const char *ludo_platform_storage_failure(const ludo_platform *platform, ludo_storage_id *slot) {
    if (slot != NULL) {
        *slot = platform->storage_failure_slot;
    }
    return platform->storage_failure[0] != '\0' ? platform->storage_failure : NULL;
}

/* ---- The entry points that are neither drawing, sound nor storage ---------------- */

static void host_print(void *context, const uint8_t *bytes, size_t len) {
    ludo_platform *p = context;
    (void)fwrite(bytes, 1, len, p->config.output);
    (void)fputc('\n', p->config.output);
}

void ludo_platform_wire(ludo_platform *platform, ludo_host *host, ludo_host_constants *constants) {
    *host = (ludo_host){
        .context = platform,
        .print = host_print,
    };
    ludo_draw_wire(host);
    ludo_audio_wire(host);
    ludo_storage_wire(host);
    ludo_input_wire(host);
    *constants = (ludo_host_constants){
        .canvas_size = {LUDO_CANVAS_WIDTH, LUDO_CANVAS_HEIGHT},
        .style = platform->config.style,
        .default_font = LUDO_DEFAULT_FONT,
        .debug_image = LUDO_DEBUG_IMAGE,
        .screen = LUDO_SCREEN,
        .sample_rate = platform->audio.mixer.rate,
        .largest_target_image = ludo_draw_largest_target_image(platform),
    };
    ludo_folder_wire(platform, host, constants);
}

/* ---- One turn of the loop -------------------------------------------------------- */

void ludo_platform_event(ludo_platform *platform, const SDL_Event *event) {
    if (event->type == SDL_EVENT_QUIT) {
        platform->close_requested = true;
    }
    ludo_input_event(platform, event);
}

bool ludo_platform_begin_frame(ludo_platform *platform, ludo_frame_input *input) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        ludo_platform_event(platform, &event);
    }
    *input = (ludo_frame_input){0};
    platform->unsupported[0] = '\0';
    ludo_input_latch(platform, input);
    ludo_draw_begin(platform);
    input->render_scale = platform->render_scale;
    input->now_seconds = (double)SDL_GetTicksNS() / (double)SDL_NS_PER_SECOND;
    return !platform->close_requested;
}

bool ludo_platform_present(ludo_platform *platform, const ludo_overlay *overlay) {
    ludo_audio_fill(platform); /* first: showing a frame may wait */
    ludo_input_show_cursor(platform);
    bool shown = ludo_draw_present(platform, overlay);
    ludo_storage_flush(platform);
    return shown;
}

bool ludo_platform_present_last(ludo_platform *platform, const ludo_overlay *overlay) {
    return ludo_draw_present_last(platform, overlay);
}

void ludo_platform_free_pointer(ludo_platform *platform) {
    ludo_input_free_pointer(platform);
    (void)SDL_ShowCursor();
}

void ludo_platform_restart(ludo_platform *platform) {
    platform->cursor_hidden = false;
    platform->keyboard_player = 0;
    ludo_input_forget_players(platform);
    ludo_platform_free_pointer(platform);
    ludo_audio_clear(platform);
    ludo_draw_forget(platform);
    ludo_folder_restart(platform);
}
