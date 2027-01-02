/* What the SDL3 host's files share. */
#ifndef LUDO_PLATFORM_INTERNAL_H
#define LUDO_PLATFORM_INTERNAL_H

#include "ludo_arena.h"
#include "ludo_platform.h"
#include "mixer.h"

#include <SDL3/SDL.h>

/* The handles that are not minted. Declared images follow the debug image. */
enum { LUDO_SCREEN = 1, LUDO_DEFAULT_FONT = 1, LUDO_DEBUG_IMAGE = 1 };

/* ---- font.c ---------------------------------------------------------------------- */

/* U+0021 to U+007E, U+00A1 to U+00FF, and the box a missing glyph draws as. */
enum { LUDO_FONT_GLYPH_COUNT = 190, LUDO_FONT_BLANK = -1 };

/* In pixels of the font: a line's height, what a character advances, how many columns a glyph is
   stored with, and how many of those are to the left of the character. */
enum { LUDO_FONT_LINE = 12, LUDO_FONT_ADVANCE = 6, LUDO_FONT_COLUMNS = 8, LUDO_FONT_BEFORE = 1 };

extern const uint8_t ludo_font_glyphs[LUDO_FONT_GLYPH_COUNT][LUDO_FONT_LINE];

/* The glyph's index, or LUDO_FONT_BLANK for a space. */
int ludo_font_glyph(uint32_t codepoint);

/* ---- The host's state ------------------------------------------------------------ */

typedef struct platform_slot {
    char *path;
    char *scratch_path; /* written first, then renamed over path */
    uint8_t *bytes;
    size_t length;
    size_t capacity;
    bool written; /* false reads as absent (ch6 8.6) */
    bool dirty;   /* the disk does not have bytes yet */
} platform_slot;

/* Logical to device pixels, and the pixels drawing may touch (ch5 9.11). A target image's are its
   own, one to a unit. */
typedef struct platform_view {
    ludo_vec2 size; /* in units: the canvas, or the target image */
    SDL_FPoint scale;
    SDL_FPoint origin;
    int left;
    int top;
    int right; /* exclusive, as bottom is */
    int bottom;
} platform_view;

/* The world to device pixels, under the camera (ch6 4.2.9): origin + scale * turned(point), where
   turned is by the camera's angle, backwards. In doubles, for a camera far from (0, 0). */
typedef struct platform_world {
    double scale_x;
    double scale_y;
    double origin_x;
    double origin_y;
    double cosine;
    double sine; /* 0 for a camera that is not turned: what is upright stays so */
} platform_world;

typedef struct platform_image {
    SDL_Texture *pixels;     /* NULL for a target image of a run that has ended */
    SDL_Texture *silhouette; /* white, with the image's alpha (ch6 4.7.4) */
    SDL_Surface *shape;      /* the pixels, for this side to read (4.7.8, 4.9.13) */
    /* A pixel image's, for the program to write; NULL for any other (ch6 4.9.3). What it drew last
       is in the three above, which it has none of while it is all see-through. */
    SDL_Surface *own;
    bool stale;       /* the program may have written to it since it was uploaded */
    bool settled;     /* what it shows in this frame (4.9.5.1) */
    bool lent_at_top; /* so its memory is there for the run */
    uint32_t version; /* how many pictures it has had (4.9.14) */

    /* A target image (ch6 4.12). It has no silhouette and no shape until one is asked for, and
       none again once it is drawn into. What is drawn over nothing leaves the colour multiplied by
       its alpha, so that is what these pixels hold. */
    bool is_target;
    bool begun;           /* emptied, in this frame, and drawn into since */
    platform_world world; /* its camera in this frame, while drawing goes elsewhere */
} platform_image;

/* A picture to draw into, and where in its pixels the canvas is. */
typedef struct platform_picture {
    SDL_Texture *pixels; /* NULL: none */
    SDL_FRect canvas;
} platform_picture;

/* What a pixel image had before it got another size, which a view may still be of (ch6 4.9.15). */
typedef struct platform_retired {
    SDL_Surface *pixels;
    bool for_run; /* else until the frame ends */
} platform_retired;

/* What a tool was told of a file. The rest is what was so then: when any of it is not, the file
   was changed. */
typedef struct platform_file_version {
    const char *path; /* the program's */
    const char *real; /* where it led, or NULL when nothing was there */
    uint64_t version;
    uint64_t size;
    SDL_Time modified;
    SDL_Time created; /* on Linux and macOS, when anything about it was changed */
} platform_file_version;

/* A tool's (ch6 8.19). */
typedef struct platform_folder {
    char *root; /* the real path, with no separator at its end; NULL: the program is no tool */
    ludo_arena listing;
    char **listed; /* from the root, with `/`, in the order of their bytes */
    size_t listed_count;
    ludo_arena read;  /* the last file that was */
    uint64_t changes; /* that were seen of all files; the last one is a file's version */
    ludo_arena version_memory;
    platform_file_version *versions; /* of each file that the program asked about */
    size_t version_count;
    size_t version_capacity;
} platform_folder;

typedef struct platform_audio {
    SDL_AudioDeviceID device;
    SDL_AudioStream *stream;
    ludo_mixer mixer;
    uint64_t written; /* frames given to the device, and those it played silence for */
    double position;  /* the frame being heard, as of position_at */
    Uint64 position_at;
} platform_audio;

struct ludo_platform {
    ludo_arena arena; /* holds this struct too */
    ludo_platform_config config;

    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *font;
    int output_width; /* device pixels, as of the last present */
    int output_height;

    /* Between begin_frame and present. The view is the raster's below a render
       scale of 1, and the window's at it (ch6 7.3, 7.7). There is a raster only then,
       or if config.keeps_picture: last is then the one that was shown. */
    bool drawing;
    ludo_target_id aimed_at; /* what drawing goes to now, which the two below are of */
    platform_view view;
    platform_world world; /* onto the view */
    platform_view screen_view;
    platform_world screen_world; /* while drawing goes elsewhere */
    platform_picture raster;
    platform_picture last;
    float render_scale;
    float wanted_scale;

    platform_image *images;
    size_t image_count;
    size_t image_capacity;
    ludo_slices slices; /* of those */
    platform_retired *retired;
    size_t retired_count;
    size_t retired_capacity;
    uint64_t uploads;  /* of pixel images, so far (ch6 4.9.5) */
    int32_t *counters; /* stroke_sprite's, kept for the next one */
    size_t counter_capacity;

    platform_slot *slots;
    size_t slot_count;
    size_t slot_capacity;

    platform_folder folder;

    /* A key or button is down for a frame if it was at the latch, or went down
       and up again since the last one. */
    bool keys[SDL_SCANCODE_COUNT];
    bool tapped_keys[SDL_SCANCODE_COUNT];
    ludo_key named_keys[SDL_SCANCODE_COUNT]; /* as each last went down; COUNT: no Key */
    SDL_Gamepad *pads[LUDO_PLAYER_COUNT];
    bool tapped_buttons[LUDO_PLAYER_COUNT][SDL_GAMEPAD_BUTTON_COUNT];
    int keyboard_player; /* as the program has it, for the next latch; or NO_PLAYER */
    int latched_player;  /* the keyboard's at the last latch */
    uint16_t latched_pads[LUDO_PLAYER_COUNT]; /* the buttons that pads held then, */
    uint16_t latched_keys;                    /* and that keys did */
    /* A trigger is an axis, and SDL tells of no press: left, right. */
    bool held_triggers[LUDO_PLAYER_COUNT][2]; /* as of the last event */
    bool tapped_triggers[LUDO_PLAYER_COUNT][2];
    bool connected[LUDO_PLAYER_COUNT]; /* has produced input (ch6 6.4.8) */
    /* The buttons are 1u << LUDO_POINTER_LEFT and so on, and tapped is as for a key. */
    SDL_FPoint pointer_at; /* in the window's units, as SDL has it; stays while it is locked */
    bool pointer_inside;   /* the window */
    bool pointer_placed;   /* false: the next place is where it is, and no move from the last */
    bool wants_lock;       /* the program does; a browser may grant it later */
    bool pointer_locked;
    bool cursor_hidden; /* by the program, which a pause does not change */
    uint8_t pointer_down;
    uint8_t tapped_pointer;
    ludo_vec2 moved;         /* since the last latch, in the window's units */
    ludo_vec2 scrolled;      /* since the last latch */
    ludo_source last_source; /* ch6 6.6.3 */
    uint8_t *text;           /* typed since the last latch, which leaves the bytes where they are */
    size_t text_length;
    size_t text_capacity;
    bool close_requested;

    platform_audio audio;

    char unsupported[96];      /* empty: none */
    char storage_failure[512]; /* empty: none */
    ludo_storage_id storage_failure_slot;
};

/* One line on the log: what happened, and why. */
void ludo_platform_log(ludo_platform *p, const char *what, const char *why);

/* ---- native.c or web.c: the build has the one for its target -----------------------

   On a desktop, where a path leads is folder_posix.c's or folder_windows.c's. */

/* For a window that is shown. SDL's error says why it did not open. */
bool ludo_target_open_renderer(ludo_platform *p);
/* Whether that renderer needs a window that was made for OpenGL. */
extern const bool ludo_target_needs_opengl_window;
/* A failure to keep a file that no write reported; false if there is none. */
bool ludo_target_storage_failure(char *why, size_t capacity);

/* ludo_platform_picture_time. */
uint64_t ludo_target_picture_time(void);

/* What this system writes between two names of a path, and every character that means something
   there and not only a name's. */
extern const char ludo_target_separator;
extern const char *const ludo_target_path_marks;
/* The one path of what is there, which no link is part of. LUDO_FILE_MISSING when nothing is, or
   nothing that the system lets this process see. */
ludo_file_status ludo_target_real_path(ludo_arena *arena, const char *path, char **real);
/* Whether no new file can have this path: something has it, a link that leads to nothing too, or it
   is no path on this system. */
bool ludo_target_is_taken(ludo_arena *arena, const char *path);
/* Makes the file `spare`, which is not there, with the bytes, and puts it in the place of `path`
   once the disk has them. A failure leaves `path` as it was, and no `spare`. */
ludo_file_status ludo_target_save(ludo_arena *arena, const char *spare, const char *path,
                                  const uint8_t *bytes, size_t len);
/* Deletes the file, unless it may not be written. */
ludo_file_status ludo_target_delete(ludo_arena *arena, const char *path);
/* Gives a file another path, in a folder that is there. LUDO_FILE_FAILED when something has that
   path, which is then as it was; but the file's own, in another case, is no other. */
ludo_file_status ludo_target_rename(ludo_arena *arena, const char *from, const char *to);

/* What the key that went down prints with no modifier held (ch6 6.5.2.3). */
SDL_Keycode ludo_target_printed(const SDL_KeyboardEvent *key);

/* In a browser, for LUDO_EVENT_LOCK to come. */
void ludo_target_follow_lock(ludo_platform *p);
/* Tries for the lock, or ends it. A desktop answers at once, with ludo_input_locked. A browser
   answers later, with LUDO_EVENT_LOCK, whose user.code is 1 for a lock that began and 0 for one
   that ended, the player's own Esc included. It is an event so that it is in order with the
   mouse's: before and after it, SDL counts from different places. */
void ludo_target_lock(ludo_platform *p);
void ludo_target_unlock(ludo_platform *p);
/* Whether the lock is the host's to end when the window loses the keyboard. A browser does that
   itself, and tells the page of less: see web.c. */
extern const bool ludo_target_unlocks_on_blur;
enum { LUDO_EVENT_LOCK = SDL_EVENT_USER };

/* ---- window.c -------------------------------------------------------------------- */

bool ludo_window_open(ludo_platform *p);
void ludo_window_remember(ludo_platform *p);

/* ---- draw.c ---------------------------------------------------------------------- */

bool ludo_draw_open(ludo_platform *p); /* the font and the debug image */
void ludo_draw_close(ludo_platform *p);
void ludo_draw_begin(ludo_platform *p);
/* Where the canvas is in the window, whatever the render scale is (ch5 9.5). */
platform_view ludo_draw_window_view(const ludo_platform *p);
/* overlay may be NULL. */
bool ludo_draw_present(ludo_platform *p, const ludo_overlay *overlay);
bool ludo_draw_present_last(ludo_platform *p, const ludo_overlay *overlay);
void ludo_draw_forget(ludo_platform *p); /* the last picture, and every target image */
int32_t ludo_draw_largest_image(const ludo_platform *p);
/* UTF-8 in the default font. right and down are the sides of a character's room, in the target's
   pixels: {width, 0} and {0, height} for level text. `pixel` is how many of them, each way, one
   of the font's takes. */
void ludo_draw_glyphs(ludo_platform *p, const uint8_t *text, size_t length, SDL_FPoint at,
                      SDL_FPoint right, SDL_FPoint down, int pixel, SDL_Color color,
                      SDL_BlendMode blend);
void ludo_draw_wire(ludo_host *host);
/* Remembers the first request of a frame that the host cannot serve. */
void ludo_draw_refuse(ludo_platform *p, const char *what, const char *with);

/* ---- png.c ----------------------------------------------------------------------- */

/* Whether the bytes are chunks of a PNG, from the first to the last, each with its right check
   value, which SDL's decoder does not look at. And what size the picture has. Whether its pixels
   are all there is for the decoder to say. */
bool ludo_png_chunks_are_good(const uint8_t *bytes, size_t len, uint32_t *width, uint32_t *height);

/* ---- overlay.c ------------------------------------------------------------------- */

/* Onto the window, over a finished picture. view is the window's. */
void ludo_overlay_draw(ludo_platform *p, const platform_view *view, const ludo_overlay *overlay);

/* ---- audio.c --------------------------------------------------------------------- */

bool ludo_audio_open(ludo_platform *p);
void ludo_audio_close(ludo_platform *p);
/* Mixes and queues what the device will play until the next turn. */
void ludo_audio_fill(ludo_platform *p);
/* Ends every voice. */
void ludo_audio_clear(ludo_platform *p);
void ludo_audio_wire(ludo_host *host);

/* ---- input.c --------------------------------------------------------------------- */

void ludo_input_event(ludo_platform *p, const SDL_Event *event);
void ludo_input_latch(ludo_platform *p, ludo_frame_input *input);
void ludo_input_close(ludo_platform *p);
void ludo_input_forget_players(ludo_platform *p);
void ludo_input_wire(ludo_host *host);
/* A lock began or ended. */
void ludo_input_locked(ludo_platform *p, bool locked);
/* Ends the lock, and drops a request that is not answered yet. */
void ludo_input_free_pointer(ludo_platform *p);
/* The cursor as the program set it. */
void ludo_input_show_cursor(const ludo_platform *p);

/* ---- storage.c ------------------------------------------------------------------- */

void ludo_storage_flush(ludo_platform *p);
void ludo_storage_wire(ludo_host *host);

/* ---- folder.c -------------------------------------------------------------------- */

bool ludo_folder_open(ludo_platform *p); /* config.folder, if there is one */
void ludo_folder_close(ludo_platform *p);
void ludo_folder_restart(ludo_platform *p); /* nothing is listed */
void ludo_folder_wire(const ludo_platform *p, ludo_host *host, ludo_host_constants *constants);

#endif
