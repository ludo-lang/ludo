/* The files of the images that a program declares, for as long as the runner lives (ch5 8.8): each
   is opened once, keeps its handle, and is watched for a save. Which saves to act on, and how, is
   run_reload.c's. */
#ifndef LUDO_DRIVER_IMAGES_H
#define LUDO_DRIVER_IMAGES_H

#include "ludo_platform.h"
#include "watch.h"

typedef struct image_file {
    const char *path;
    ludo_image_id id;    /* LUDO_HANDLE_NONE until it was read once */
    const char *problem; /* why the last read of it failed, or NULL */
    bool behind;         /* the picture of id is not what the file has now */
    bool saved;          /* and nothing was done about it yet */
    bool in_use;         /* the version that plays declares it */
    bool wanted;         /* the last version that was tried declares it, and it was not to be had */
} image_file;

/* All zero has none. */
typedef struct image_files {
    ludo_arena arena;
    image_file *items;
    size_t count;
    size_t capacity;
    watch watch;
    bool watches; /* set it before the first file, or never */
} image_files;

/* The one at the path, which is new if nothing asked for it before. Good until another is new.
   NULL when there is no memory. */
image_file *image_at(image_files *files, const char *path);

/* Reads the file, into the id that it has if it has one. False if it cannot be: then problem says
   why, and the id has the picture that it had. */
bool image_read(image_files *files, image_file *file, ludo_platform *platform);

/* Marks those that were saved. Call it every turn. */
void images_look(image_files *files, uint64_t now);

void images_end(image_files *files);

#endif
