#include "text_out.h"
#include "interp/text.h"

#include <string.h>

void ludo_put_bytes(text_out *out, const char *bytes, size_t length) {
    if (!out->failed && length + 1 > out->capacity - out->length) {
        const size_t capacity = (out->length + length + 64) * 2;
        char *wider = ludo_arena_alloc(out->arena, capacity);
        out->failed = wider == NULL;
        if (wider != NULL) {
            if (out->length != 0) {
                memcpy(wider, out->text, out->length);
            }
            out->text = wider;
            out->capacity = capacity;
        }
    }
    if (out->failed) {
        return;
    }
    if (length != 0) {
        memcpy(out->text + out->length, bytes, length);
    }
    out->length += length;
    out->text[out->length] = '\0';
}

void ludo_put(text_out *out, const char *words) { ludo_put_bytes(out, words, strlen(words)); }

void ludo_put_number(text_out *out, uint64_t number) {
    uint8_t digits[LUDO_TEXT_NUMBER_MAX];
    ludo_put_bytes(out, (const char *)digits, ludo_text_integer(number, false, digits));
}

void ludo_put_hex(text_out *out, uint64_t number, size_t digits) {
    char text[16];
    size_t at = sizeof text;
    while (at != 0 && (number != 0 || sizeof text - at < digits)) {
        text[--at] = "0123456789abcdef"[number & 15u];
        number >>= 4u;
    }
    ludo_put_bytes(out, text + at, sizeof text - at);
}
