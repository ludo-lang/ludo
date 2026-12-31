/* The SDL3 host (ADR-0057): the window, the renderer, the input devices, the
 * sound and the storage files behind the host interface interp/ declares (#172, #173).
 *
 * driver/ owns the loop, and one turn of it is
 *
 *     ludo_platform_begin_frame, the frame entry, ludo_platform_present
 *
 * What includes this header does not need SDL's.
 */
#ifndef LUDO_PLATFORM_H
#define LUDO_PLATFORM_H

#include "ludo_interp.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct ludo_platform ludo_platform;
union SDL_Event;

typedef struct ludo_platform_config {
    const char *title;

    /* False for a program with no frame, which draws nothing (ch5 2.5, 2.7): it opens
       no window and needs no display. */
    bool windowed;

    /* Where the window's size and display and the render scale are kept from one run to
       the next (ch5 11.5, 11.8; ch6 7.16). Its directory must exist by the time the host
       is closed. The first time, the window is the largest of the canvas's shape that
       the desktop has room for (ch5 11.3). NULL keeps nothing, and opens it at width by
       height. */
    const char *window_file;
    int width;
    int height;
    ludo_style style; /* ludo_program_style's answer */

    /* Whether present_last may be asked for. It costs a copy of every frame. */
    bool keeps_picture;

    /* Where storage slots are kept, one file each. Created when the first slot
       is opened. Which directory a program gets is the caller's decision. */
    const char *storage_directory;

    /* The one that a tool works in, which is there (ludo_platform_is_folder), or NULL. */
    const char *folder;

    /* Is told, while the call that asked for it is still being made, of each frame's first request
       that this host does not support yet (ludo_platform_unsupported). NULL is told nothing. */
    void (*refused)(void *context);
    void *context;

    FILE *output; /* $.print's lines */
    FILE *log;    /* what the host itself has to say; NULL drops it */
} ludo_platform_config;

/* Opens the window and starts the renderer, the input devices and the sound. False
   on failure, with *out NULL, nothing left to close, and the reason in
   ludo_platform_error. Having no audio device is not one: a line on the log says so,
   and the program runs silent. One host at a time. The strings and the streams must
   outlive it. */
bool ludo_platform_open(const ludo_platform_config *config, ludo_platform **out);

/* Writes what storage still owes the disk, remembers the window, and shuts SDL down. */
void ludo_platform_close(ludo_platform *platform);

/* This user's own directory for one program's files, created if it is new; name is one
   path segment. The host's convention decides where: on Linux it is under
   $XDG_DATA_HOME/ludo, or ~/.local/share/ludo. False if it cannot be made or does not
   fit. Needs no open host. */
bool ludo_platform_user_directory(const char *name, char *out, size_t capacity);

/* Whether there is a folder at the path. Needs no open host. */
bool ludo_platform_is_folder(const char *path);

/* A clock that never goes back, in nanoseconds, and a wait for it. */
uint64_t ludo_platform_now(void);
void ludo_platform_wait_until(uint64_t when);

/* When the picture that is drawn now is for, by a clock of its own in nanoseconds, which only its
   own earlier times compare with. On a desktop it is now. A browser calls for each refresh of the
   screen, and says which: the call itself comes late by whatever else the page had to do. */
uint64_t ludo_platform_picture_time(void);

/* What a save changes about a file. Two with the same modified and size are of one save. */
typedef struct ludo_file_stamp {
    uint64_t modified; /* the file system's time: only to compare */
    uint64_t size;
    uint64_t age; /* nanoseconds from then until now; 0 for a time that is still to come */
} ludo_file_stamp;

/* False when nothing is at the path. Needs no open host. */
bool ludo_platform_file_stamp(const char *path, ludo_file_stamp *out);

/* Why the last open or load failed, in SDL's words. SDL owns the text. */
const char *ludo_platform_error(void);

/* SDL's name for the renderer in use: "gpu", unless that could not start, which
   a line on the log then said. In a browser it is "opengles2", which is WebGL. */
const char *ludo_platform_renderer(const ludo_platform *platform);

/* Fills in the vtable and every constant but the bindings, which come from the
   program's declarations (ch5 8.3) and the two calls below. */
void ludo_platform_wire(ludo_platform *platform, ludo_host *host, ludo_host_constants *constants);

/* Decodes a PNG file. LUDO_HANDLE_NONE when it cannot, which ch5 8.4 makes a
   fault. */
ludo_image_id ludo_platform_load_image(ludo_platform *platform, const char *path);

/* Reads the file again into an image that was loaded, whose handle stays good: what is drawn from
   the next call on is the new picture, of whatever size (ch5 8.6). False when it cannot be read;
   the image is then as it was (ch5 8.7). */
bool ludo_platform_reload_image(ludo_platform *platform, ludo_image_id image, const char *path);

/* Resolves a storage slot by its declared name, once per process (ch6 8.12).
   LUDO_HANDLE_NONE only when there is no memory. */
ludo_storage_id ludo_platform_open_slot(ludo_platform *platform, const char *name);

/* Whether the player's typing is taken as text (ch6 6.5.6). It is not at first: while it is, an
   input method may keep a key for itself, which then is no Key's. */
void ludo_platform_take_text(ludo_platform *platform, bool takes);

/* Takes the window's and the devices' events, latches the input and clears the
   canvas to black. Only levels are latched: pressed and released are driver/'s,
   against the frame before (ch6 6.4.2). False once the player has asked to close
   the window; the input is filled in either way. */
bool ludo_platform_begin_frame(ludo_platform *platform, ludo_frame_input *input);

/* One event, for a caller SDL gives them to: with its main callbacks begin_frame finds
   none. The next begin_frame latches what they came to. */
void ludo_platform_event(ludo_platform *platform, const union SDL_Event *event);

/* What the runner itself has to say over the picture: that a save does not compile, or how a
   program came to stop. The program cannot find out that it is there. The text is UTF-8, and
   good for the call only. */
typedef enum ludo_overlay_fit {
    LUDO_OVERLAY_TWO_ROWS,  /* a line too long for the canvas goes on in one more row, and loses
                               what that has no room for, */
    LUDO_OVERLAY_CUT_START, /* or loses its start: for a place, */
    LUDO_OVERLAY_WRAP       /* or goes on in the next row; a newline in it does so too */
} ludo_overlay_fit;

typedef struct ludo_overlay_line {
    const char *text;
    ludo_overlay_fit fit;
    bool heading; /* in the colour that stands out */
} ludo_overlay_line;

typedef struct ludo_overlay {
    const ludo_overlay_line *lines;
    size_t count;
} ludo_overlay;

/* Queues the sound until the next turn, shows the frame, with the overlay over it if that is
   not NULL, then writes changed storage slots to disk. The overlay is a panel at the top left
   of the canvas, in device pixels whatever the render scale is, and as large as its text. If
   there is no room for all of it, its last row says that the rest is in the terminal. False when
   the frame could not be shown, with the reason in ludo_platform_error. Does not wait: the 60 Hz
   of ch5 10.1 is the caller's, and a turn that comes more than two steps after the last one
   leaves a gap in the sound. */
bool ludo_platform_present(ludo_platform *platform, const ludo_overlay *overlay);

/* In present's place, for a program that is paused (ch5 6.3.2): shows the last frame that present
   did, or black before there was one, and drops what was drawn since begin_frame. Needs
   keeps_picture. It queues no sound, so what is queued plays out and then there is silence (ch6
   10.12); the voices go on once a frame is presented again. */
bool ludo_platform_present_last(ludo_platform *platform, const ludo_overlay *overlay);

/* For a program that is about to start again from the beginning: forgets the last picture and
   ends every voice, and frees the pointer and shows the cursor. Declared images, storage slots
   and the render scale stay: they are the process's or the player's. Target images go, as the
   program that made them does. */
void ludo_platform_restart(ludo_platform *platform);

/* The first request since begin_frame, or since the host was opened, that it does not support
   yet, such as "fill_rect with a textured paint", or NULL. The call it was made in drew nothing;
   driver/ stops or pauses the run after that frame (#171). */
const char *ludo_platform_unsupported(const ludo_platform *platform);

/* Writes changed slots now, for a turn that is not presented: a fault does not
   discard what the frame wrote before it (ch6 8.16). */
void ludo_platform_flush(ludo_platform *platform);

/* For a program that is paused or over (ch6 6.4.11.4): the lock ends, and the cursor is shown until
   the next frame that is presented, which has it as the program set it. A lock that was asked for
   and is granted only later ends at once. */
void ludo_platform_free_pointer(ludo_platform *platform);

/* Why a slot could not be read or written, for ch7's diagnostic stream (ch6
   8.11), or NULL. The first failure is the one kept. *slot is the one it was, or
   LUDO_HANDLE_NONE for the directory of them all; NULL does not ask. */
const char *ludo_platform_storage_failure(const ludo_platform *platform, ludo_storage_id *slot);

#endif /* LUDO_PLATFORM_H */
