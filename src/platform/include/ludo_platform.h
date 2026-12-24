/* The SDL3 host (ADR-0057): the window, the renderer, the input devices, the
 * sound and the storage files behind the host interface interp/ declares (#172, #173).
 *
 * driver/ owns the loop, and one turn of it is
 *
 *     ludo_platform_begin_frame, the frame entry, ludo_platform_present
 *
 * No SDL type is visible here, so what includes this header does not need SDL's.
 */
#ifndef LUDO_PLATFORM_H
#define LUDO_PLATFORM_H

#include "ludo_interp.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct ludo_platform ludo_platform;

typedef struct ludo_platform_config {
    const char *title;
    int width; /* of the window; the canvas is fitted into it (ch5 9.5) */
    int height;
    ludo_style style; /* ludo_program_style's answer */

    /* Where storage slots are kept, one file each. Created when the first slot
       is opened. Which directory a program gets is the caller's decision. */
    const char *storage_directory;

    FILE *output; /* $.print's lines */
    FILE *log;    /* what the host itself has to say */
} ludo_platform_config;

/* Opens the window and starts the renderer, the input devices and the sound. False
   on failure, with *out NULL, nothing left to close, and the reason in
   ludo_platform_error. Having no audio device is not one: a line on the log says so,
   and the program runs silent. One host at a time. The strings and the streams must
   outlive it. */
bool ludo_platform_open(const ludo_platform_config *config, ludo_platform **out);

/* Writes what storage still owes the disk, and shuts SDL down. */
void ludo_platform_close(ludo_platform *platform);

/* Why the last open or load failed, in SDL's words. SDL owns the text. */
const char *ludo_platform_error(void);

/* SDL's name for the renderer in use: "gpu", unless that could not start, which
   a line on the log then said. */
const char *ludo_platform_renderer(const ludo_platform *platform);

/* Fills in the vtable and every constant but the bindings, which come from the
   program's declarations (ch5 8.3) and the two calls below. */
void ludo_platform_wire(ludo_platform *platform, ludo_host *host, ludo_host_constants *constants);

/* Decodes a PNG file. LUDO_HANDLE_NONE when it cannot, which ch5 8.4 makes a
   fault. */
ludo_image_id ludo_platform_load_image(ludo_platform *platform, const char *path);

/* Resolves a storage slot by its declared name, once per process (ch6 8.12).
   LUDO_HANDLE_NONE only when there is no memory. */
ludo_storage_id ludo_platform_open_slot(ludo_platform *platform, const char *name);

/* What the slot holds, a write of this process included (ch6 8.13). False if it
   was never written. The bytes are the host's, until the slot's next write. */
bool ludo_platform_read_slot(const ludo_platform *platform, ludo_storage_id slot,
                             const uint8_t **bytes, size_t *length);

/* Takes the window's and the devices' events, latches the input and clears the
   canvas to black. Only levels are latched: pressed and released are driver/'s,
   against the frame before (ch6 6.4.2). False once the player has asked to close
   the window; the input is filled in either way. */
bool ludo_platform_begin_frame(ludo_platform *platform, ludo_frame_input *input);

/* Queues the sound until the next turn, shows the frame, then writes changed storage
   slots to disk. Does not wait: the 60 Hz of ch5 10.1 is the caller's, and a turn
   that comes more than two steps after the last one leaves a gap in the sound. */
bool ludo_platform_present(ludo_platform *platform);

/* The first request this host does not support yet, such as "fill_rect with a
   textured paint", or NULL. The call it was made in drew nothing; driver/ stops
   the run after that frame (#171). */
const char *ludo_platform_unsupported(const ludo_platform *platform);

/* Why a slot could not be read or written, for ch7's diagnostic stream (ch6
   8.11), or NULL. The first failure is the one kept. */
const char *ludo_platform_storage_failure(const ludo_platform *platform);

#endif /* LUDO_PLATFORM_H */
