#include "images.h"

#include <string.h>

static const char *kept(ludo_arena *arena, const char *text) {
    const size_t size = strlen(text) + 1;
    char *made = ludo_arena_alloc(arena, size);
    if (made != NULL) {
        memcpy(made, text, size);
    }
    return made;
}

image_file *image_at(image_files *files, const char *path) {
    for (size_t i = 0; i < files->count; i++) {
        if (strcmp(files->items[i].path, path) == 0) {
            return &files->items[i];
        }
    }
    image_file *items =
        ludo_arena_grow(&files->arena, files->items, files->count, &files->capacity, sizeof *items);
    const char *name = kept(&files->arena, path);
    if (items == NULL || name == NULL) {
        return NULL;
    }
    files->items = items;
    if (files->watches) {
        watch_file(&files->watch, path); /* before anyone reads it */
    }
    items[files->count] = (image_file){.path = name};
    return &items[files->count++];
}

bool image_read(image_files *files, image_file *file, ludo_platform *platform) {
    bool read = false;
    if (file->id != LUDO_HANDLE_NONE) {
        read = ludo_platform_reload_image(platform, file->id, file->path);
    } else {
        file->id = ludo_platform_load_image(platform, file->path);
        read = file->id != LUDO_HANDLE_NONE;
    }
    file->saved = false;
    file->behind = !read;
    file->problem = NULL;
    if (!read) {
        file->problem = kept(&files->arena, ludo_platform_error());
        file->problem = file->problem != NULL ? file->problem : "out of memory";
    }
    return read;
}

void images_look(image_files *files, uint64_t now) {
    if (!watch_look(&files->watch, now)) {
        return;
    }
    for (size_t i = 0; i < files->count; i++) {
        files->items[i].saved |= watch_took(&files->watch, files->items[i].path);
    }
}

void images_end(image_files *files) {
    watch_end(&files->watch);
    ludo_arena_destroy(&files->arena);
}
