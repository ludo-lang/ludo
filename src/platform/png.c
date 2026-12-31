/* Whether a PNG was damaged on its way (ch6 4.9.16.2). The PNG specification has its parts, in
   clause 5. */
#include "platform.h"

/* A chunk: how long its data is, its type, the data, and the check value of the last two. All but
   the data has the size of a NUMBER. */
enum { SIGNATURE = 8, NUMBER = 4, BEFORE_DATA = 8, AFTER_DATA = 4, HEADER_DATA = 13 };

static uint32_t number_at(const uint8_t *bytes) {
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 | (uint32_t)bytes[2] << 8 | bytes[3];
}

static bool is_side(uint32_t side) { return side != 0 && side <= INT32_MAX; }

/* What comes after the last chunk is no part of the picture. */
bool ludo_png_chunks_are_good(const uint8_t *bytes, size_t len, uint32_t *width, uint32_t *height) {
    static const uint8_t signature[SIGNATURE] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (len < SIGNATURE || SDL_memcmp(bytes, signature, SIGNATURE) != 0) {
        return false;
    }
    for (size_t at = SIGNATURE; len - at >= BEFORE_DATA + AFTER_DATA;) {
        const uint8_t *chunk = bytes + at;
        const uint8_t *type = chunk + NUMBER;
        const uint32_t data = number_at(chunk);
        if (data > len - at - BEFORE_DATA - AFTER_DATA ||
            SDL_crc32(0, type, NUMBER + (size_t)data) != number_at(chunk + BEFORE_DATA + data)) {
            return false;
        }
        if (at == SIGNATURE) {
            if (SDL_memcmp(type, "IHDR", NUMBER) != 0 || data != HEADER_DATA) {
                return false;
            }
            *width = number_at(chunk + BEFORE_DATA);
            *height = number_at(chunk + BEFORE_DATA + NUMBER);
            if (!is_side(*width) || !is_side(*height)) {
                return false;
            }
        }
        if (SDL_memcmp(type, "IEND", NUMBER) == 0) {
            return true;
        }
        at += BEFORE_DATA + (size_t)data + AFTER_DATA;
    }
    return false;
}
