#include "made_up_host.h"

#include <dirent.h>
#include <string.h>

ludo_platform host;

static void asked(const char *what, const void *bytes, size_t length) {
    for (; *what != '\0'; what++) {
        host.asked = (host.asked ^ (unsigned char)*what) * 1099511628211u;
    }
    for (size_t i = 0; i < length; i++) {
        host.asked = (host.asked ^ ((const unsigned char *)bytes)[i]) * 1099511628211u;
    }
}

static void host_print(void *context, const uint8_t *bytes, size_t length) {
    (void)context;
    asked("print", bytes, length);
    const size_t used = strlen(host.printed);
    if (used + length + 1 < sizeof host.printed) {
        memcpy(host.printed + used, bytes, length);
        host.printed[used + length] = ' ';
    } else {
        host.misused++;
    }
}

static void host_fill_rect(void *context, ludo_target_id target, const ludo_rect_desc *desc) {
    (void)context;
    (void)target;
    const float numbers[] = {desc->position.x, desc->position.y, desc->size.x, desc->size.y};
    asked("fill_rect", numbers, sizeof numbers);
    asked("paint", &desc->paint.color, sizeof desc->paint.color);
    if (desc->blend == LUDO_BLEND_MULTIPLY) { /* as the real one: it draws nothing */
        if (host.unsupported == NULL) {
            host.unsupported = "fill_rect with the multiply blend";
            if (host.refused != NULL) {
                host.refused(host.context);
            }
        }
        return;
    }
    host.rect = *desc;
}

static ludo_vec2 (*stub_image_size)(void *context, ludo_image_id image);

/* A picture that says "48x16" is of that size, and any other of the stub's. */
static ludo_vec2 host_image_size(void *context, ludo_image_id image) {
    int width = 0;
    int height = 0;
    const bool declared = image != LUDO_HANDLE_NONE && image <= (ludo_image_id)host.image_count;
    return declared && sscanf(host.images[image - 1], "%dx%d", &width, &height) == 2
               ? (ludo_vec2){(float)width, (float)height}
               : stub_image_size(context, image);
}

static uint32_t host_image_version(void *context, ludo_image_id image) {
    (void)context;
    const ludo_slice *part = ludo_slice_of(&host.stub.slices, image);
    const ludo_image_id whole = part != NULL ? part->image : image;
    return whole != LUDO_HANDLE_NONE && whole <= (ludo_image_id)host.image_count
               ? host.versions[whole - 1]
               : 1;
}

static bool (*stub_read_pixels)(void *context, ludo_image_id image, uint32_t *out);

/* Every pixel of a declared image says which picture it is in, and is opaque. */
static bool host_read_pixels(void *context, ludo_image_id image, uint32_t *out) {
    if (image == LUDO_HANDLE_NONE || image > (ludo_image_id)host.image_count) {
        return stub_read_pixels(context, image, out);
    }
    const ludo_vec2 size = host_image_size(context, image);
    for (size_t i = 0; i < (size_t)size.x * (size_t)size.y; i++) {
        out[i] = 0xff000000u | host_image_version(context, image);
    }
    return true;
}

static ludo_target_id (*stub_draw_into)(void *context, ludo_image_id image);

static void host_fill_sprite(void *context, ludo_target_id target, const ludo_sprite_desc *desc) {
    (void)target;
    asked("fill_sprite", &desc->image, sizeof desc->image);
    asked("at", &desc->position, sizeof desc->position);
    const ludo_slice *part = ludo_slice_of(&host.stub.slices, desc->image);
    const ludo_image_id image = part != NULL ? part->image : desc->image;
    if (stub_draw_into(context, image) != LUDO_HANDLE_NONE) { /* a target image */
        (void)strcpy(host.sprite, "drawn into");
        host.sprite_position = desc->position;
        return;
    }
    if (image == LUDO_HANDLE_NONE || image > (ludo_image_id)host.image_count) {
        host.misused++;
        return;
    }
    (void)strcpy(host.sprite, host.images[image - 1]);
    host.sprite_part = part != NULL ? *part : (ludo_slice){0};
    host.sprite_position = desc->position;
}

static void host_set_keyboard_player(void *context, int player) {
    (void)context;
    host.keyboard_player = player;
}

bool ludo_platform_open(const ludo_platform_config *config, ludo_platform **out) {
    host.misused += config->windowed ? 0 : 1;
    host.keeps_picture = config->keeps_picture;
    host.refused = config->refused;
    host.context = config->context;
    (void)snprintf(host.works_in, sizeof host.works_in, "%s",
                   config->folder != NULL ? config->folder : "");
    host.open++;
    *out = &host;
    return true;
}

void ludo_platform_close(ludo_platform *p) { p->open--; }

bool ludo_platform_user_directory(const char *name, char *out, size_t capacity) {
    return snprintf(out, capacity, "%s", name) < (int)capacity;
}

bool ludo_platform_is_folder(const char *path) { return strcmp(path, MADE_UP_FOLDER) == 0; }

uint64_t ludo_platform_now(void) { return host.now; }
uint64_t ludo_platform_picture_time(void) { return host.now; }

void ludo_platform_wait_until(uint64_t when) { host.now = when > host.now ? when : host.now; }

const char *ludo_platform_error(void) { return "made up"; }

void ludo_platform_wire(ludo_platform *p, ludo_host *vtable, ludo_host_constants *constants) {
    const ludo_stub_state before = p->stub;
    ludo_stub_host(&p->stub, vtable, &ludo_stub_answers_quiet);
    p->stub.memory = before.memory; /* what is stored outlives a version of the program */
    p->stub.slots = before.slots;
    p->stub.slices = before.slices;
    p->stub.target_images = before.target_images;
    p->stub.pixel_images = before.pixel_images;
    p->stub.folder = &p->folder;
    ludo_stub_constants(constants);
    constants->folder = p->works_in[0] != '\0' ? 1u : LUDO_HANDLE_NONE;
    stub_draw_into = vtable->draw_into;
    stub_image_size = vtable->image_size;
    stub_read_pixels = vtable->read_pixels;
    vtable->image_size = host_image_size;
    vtable->image_version = host_image_version;
    vtable->read_pixels = host_read_pixels;
    vtable->print = host_print;
    vtable->fill_rect = host_fill_rect;
    vtable->fill_sprite = host_fill_sprite;
    vtable->set_keyboard_player = host_set_keyboard_player;
}

static bool read_image(ludo_platform *p, const char *path, char *out) {
    char text[sizeof p->images[0]] = "";
    FILE *file = fopen(path, "rb");
    p->images_read++;
    if (file == NULL) {
        return false;
    }
    (void)fread(text, 1, sizeof text - 1, file);
    (void)fclose(file);
    if (strncmp(text, PICTURE, strlen(PICTURE)) != 0) {
        return false;
    }
    (void)strcpy(out, text + strlen(PICTURE));
    return true;
}

ludo_image_id ludo_platform_load_image(ludo_platform *p, const char *path) {
    if (p->image_count == (int)(sizeof p->images / sizeof p->images[0]) ||
        !read_image(p, path, p->images[p->image_count])) {
        return LUDO_HANDLE_NONE;
    }
    p->versions[p->image_count] = 1;
    return (ludo_image_id)++p->image_count;
}

bool ludo_platform_reload_image(ludo_platform *p, ludo_image_id image, const char *path) {
    if (image == LUDO_HANDLE_NONE || image > (ludo_image_id)p->image_count) {
        p->misused++;
        return false;
    }
    const bool read = read_image(p, path, p->images[image - 1]);
    p->versions[image - 1] += read ? 1 : 0;
    return read;
}

ludo_storage_id ludo_platform_open_slot(ludo_platform *p, const char *name) {
    (void)name;
    return p->has_slots ? (ludo_storage_id)++p->slots_opened : LUDO_HANDLE_NONE;
}

void ludo_platform_take_text(ludo_platform *p, bool takes) { p->takes_text = takes; }

bool ludo_platform_begin_frame(ludo_platform *p, ludo_frame_input *input) {
    if (p->entered > 0 && p->now - p->last < p->shortest) {
        p->shortest = p->now - p->last;
    }
    p->entered++;
    p->unsupported = NULL;
    p->last = p->now;
    *input = (ludo_frame_input){.render_scale = LUDO_RENDER_SCALE_MAX};
    input->players[0].down = p->held | p->tapped;
    p->tapped = 0;
    input->keys.down[LUDO_KEY_F5] = p->f5;
    p->now += p->work;
    return !p->close_requested;
}

static void read_overlay(ludo_platform *p, const ludo_overlay *overlay) {
    size_t used = 0;
    p->overlay[0] = '\0';
    for (size_t i = 0; overlay != NULL && i < overlay->count; i++) {
        const int length =
            snprintf(p->overlay + used, sizeof p->overlay - used, "%s\n", overlay->lines[i].text);
        used += (size_t)length;
        if (used >= sizeof p->overlay) {
            p->misused++;
            break;
        }
    }
}

bool ludo_platform_present(ludo_platform *p, const ludo_overlay *overlay) {
    read_overlay(p, overlay);
    p->shown++;
    return !p->screen_fails;
}

bool ludo_platform_present_last(ludo_platform *p, const ludo_overlay *overlay) {
    p->misused += p->keeps_picture ? 0 : 1;
    read_overlay(p, overlay);
    p->shown_again++;
    return !p->screen_fails;
}

void ludo_platform_restart(ludo_platform *p) {
    p->restarted++;
    p->keyboard_player = 0;
    p->folder.listed_count = 0;
}

const char *ludo_platform_unsupported(const ludo_platform *p) { return p->unsupported; }

void ludo_platform_flush(ludo_platform *p) { p->flushed++; }

void ludo_platform_free_pointer(ludo_platform *p) { p->freed++; }

const char *ludo_platform_storage_failure(const ludo_platform *p, ludo_storage_id *slot) {
    (void)p;
    (void)slot;
    return NULL;
}

/* ---- The files ------------------------------------------------------------------------ */

enum { SAVED_MAX = 32 };

static struct {
    char path[256];
    uint64_t at;
    uint64_t save; /* which one it was */
} saved[SAVED_MAX];
static size_t saved_count;
static uint64_t saves;

static size_t saved_at(const char *path) {
    size_t i = 0;
    while (i < saved_count && strcmp(saved[i].path, path) != 0) {
        i++;
    }
    return i;
}

static bool write_file(const char *path, const char *to, const char *text) {
    FILE *file = fopen(to, "wb");
    const size_t i = saved_at(path);
    if (file == NULL || i == SAVED_MAX || strlen(path) >= sizeof saved[i].path) {
        return false;
    }
    (void)strcpy(saved[i].path, path);
    saved[i].at = host.now;
    saved[i].save = ++saves;
    saved_count = i == saved_count ? i + 1 : saved_count;
    const size_t length = strlen(text);
    const bool written = fwrite(text, 1, length, file) == length;
    return fclose(file) == 0 && written;
}

bool save_file(const char *path, const char *text) { return write_file(path, path, text); }

bool replace_file(const char *path, const char *text) {
    char beside[300];
    (void)snprintf(beside, sizeof beside, "%s.new", path);
    return write_file(path, beside, text) && rename(beside, path) == 0;
}

bool remove_file(const char *path) { return remove(path) == 0; }

bool ludo_platform_file_stamp(const char *path, ludo_file_stamp *out) {
    DIR *directory = opendir(path);
    if (directory != NULL) { /* another one when what it holds is */
        *out = (ludo_file_stamp){0};
        while (readdir(directory) != NULL) {
            out->modified++;
        }
        (void)closedir(directory);
        return true;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    (void)fclose(file);
    const size_t i = saved_at(path);
    *out = i < saved_count
               ? (ludo_file_stamp){.modified = saved[i].save, .age = host.now - saved[i].at}
               : (ludo_file_stamp){.age = UINT64_MAX};
    return true;
}
