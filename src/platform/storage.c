/* $.storage (ch6 8): each slot is one file, read when it is opened and written
   after the frame that changed it. */
#include "platform.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

/* There a file is only in memory, and the browser says later, to web/files.js, whether it
   kept it. False: nothing has failed. */
EM_JS_DEPS(ludo_storage, "$stringToUTF8");
// clang-format off
EM_JS(bool, browser_failure, (char *why, size_t capacity), {
    const failure = Module["storageFailure"];
    if (failure) stringToUTF8(failure, why, capacity);
    return !!failure;
})
// clang-format on
#else
static bool browser_failure(char *why, size_t capacity) {
    (void)why;
    (void)capacity;
    return false;
}
#endif

/* ch6 8.9: a write of this size must be accepted, and a larger one may not be. */
enum { SLOT_LIMIT = 1024 * 1024 };

/* The program never learns of these (ch6 8.11); driver/ reports the first. */
static void fail(ludo_platform *p, ludo_storage_id slot, const char *what, const char *path,
                 const char *why) {
    if (p->storage_failure[0] == '\0') {
        p->storage_failure_slot = slot;
        (void)SDL_snprintf(p->storage_failure, sizeof p->storage_failure, "%s %s: %s", what, path,
                           why);
    }
}

/* Makes the slot hold a copy of the bytes. */
static bool hold(ludo_platform *p, ludo_storage_id id, platform_slot *slot, const uint8_t *bytes,
                 size_t length) {
    if (length > slot->capacity) {
        size_t capacity = SDL_max(length, slot->capacity * 2);
        uint8_t *room = ludo_arena_alloc(&p->arena, capacity);
        if (room == NULL) {
            fail(p, id, "cannot store", slot->path, "out of memory");
            return false;
        }
        slot->bytes = room;
        slot->capacity = capacity;
    }
    if (length != 0) {
        SDL_memcpy(slot->bytes, bytes, length);
    }
    slot->length = length;
    slot->written = true;
    return true;
}

static char *joined(ludo_platform *p, const char *directory, const char *name, const char *end) {
    size_t size = SDL_strlen(directory) + SDL_strlen(name) + SDL_strlen(end) + 2;
    char *path = ludo_arena_alloc(&p->arena, size);
    if (path != NULL) {
        (void)SDL_snprintf(path, size, "%s/%s%s", directory, name, end);
    }
    return path;
}

ludo_storage_id ludo_platform_open_slot(ludo_platform *platform, const char *name) {
    const char *directory = platform->config.storage_directory;
    platform_slot slot = {.path = joined(platform, directory, name, ".slot"),
                          .scratch_path = joined(platform, directory, name, ".slot.new")};
    platform_slot *slots = ludo_arena_grow(&platform->arena, platform->slots, platform->slot_count,
                                           &platform->slot_capacity, sizeof *slots);
    if (slot.path == NULL || slot.scratch_path == NULL || slots == NULL) {
        return LUDO_HANDLE_NONE;
    }
    const ludo_storage_id id = (ludo_storage_id)(platform->slot_count + 1);
    if (!SDL_CreateDirectory(directory)) {
        fail(platform, LUDO_HANDLE_NONE, "cannot create", directory, SDL_GetError());
    }
    if (SDL_GetPathInfo(slot.path, NULL)) {
        size_t length = 0;
        void *bytes = SDL_LoadFile(slot.path, &length);
        if (bytes == NULL) {
            fail(platform, id, "cannot read", slot.path, SDL_GetError());
        } else {
            (void)hold(platform, id, &slot, bytes, length);
        }
        SDL_free(bytes);
    }
    platform->slots = slots;
    slots[platform->slot_count++] = slot;
    return id;
}

static platform_slot *slot_at(const ludo_platform *p, ludo_storage_id id) {
    return id != LUDO_HANDLE_NONE && id <= p->slot_count ? &p->slots[id - 1] : NULL;
}

static bool host_storage_read(void *context, ludo_storage_id slot, const uint8_t **bytes,
                              size_t *len) {
    const platform_slot *it = slot_at(context, slot);
    if (it == NULL || !it->written) {
        return false;
    }
    *bytes = it->bytes;
    *len = it->length;
    return true;
}

/* ch6 8.8: submit and forget. The disk is ludo_storage_flush's. */
static ludo_host_status host_storage_write(void *context, ludo_storage_id slot,
                                           const uint8_t *bytes, size_t len) {
    ludo_platform *p = context;
    platform_slot *it = slot_at(p, slot);
    if (len > SLOT_LIMIT) {
        return LUDO_HOST_ERR_OVERSIZE;
    }
    if (it == NULL || (it->written && it->length == len &&
                       (len == 0 || SDL_memcmp(it->bytes, bytes, len) == 0))) {
        return LUDO_HOST_OK; /* a program may save every frame */
    }
    if (hold(p, slot, it, bytes, len)) {
        it->dirty = true;
    }
    return LUDO_HOST_OK;
}

/* Through a second file, so a run that dies mid-write leaves the old contents. */
void ludo_storage_flush(ludo_platform *p) {
    for (size_t i = 0; i < p->slot_count; i++) {
        platform_slot *it = &p->slots[i];
        if (!it->dirty) {
            continue;
        }
        const void *bytes = it->length != 0 ? it->bytes : (const void *)"";
        if (SDL_SaveFile(it->scratch_path, bytes, it->length) &&
            SDL_RenamePath(it->scratch_path, it->path)) {
            it->dirty = false;
        } else { /* and tried again at the next flush */
            fail(p, (ludo_storage_id)(i + 1), "cannot write", it->path, SDL_GetError());
        }
    }
    char why[256];
    if (p->storage_failure[0] == '\0' && browser_failure(why, sizeof why)) {
        fail(p, LUDO_HANDLE_NONE, "cannot use", "the browser's storage", why);
    }
}

void ludo_storage_wire(ludo_host *host) {
    host->storage_write = host_storage_write;
    host->storage_read = host_storage_read;
}
