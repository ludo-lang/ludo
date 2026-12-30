/* Text as bytes: what `format` writes (ch2 17). Private to
   src/interp/ and src/compiler/. Only a builder allocates, from its arena. */
#ifndef LUDO_TEXT_H
#define LUDO_TEXT_H

#include "ludo_arena.h"
#include "ludo_frontend.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Room for any number either function below writes: the longest is a subnormal
   f64, all of whose zeros are written out. */
#define LUDO_TEXT_NUMBER_MAX 352

/* How many of the bytes fit in capacity without splitting a scalar (ch2 17.5). */
size_t ludo_text_fit(const uint8_t *bytes, size_t length, size_t capacity);

/* A number as `format` writes it (ch2 17.5.1). single: the value is an f32,
   so its digits need only tell it from other f32s. Returns the byte count. */
size_t ludo_text_float(double value, bool single, uint8_t *out);
size_t ludo_text_integer(uint64_t bits, bool is_signed, uint8_t *out);

/* Bytes being put together. */
typedef struct ludo_text_builder {
    ludo_arena *arena;
    uint8_t *bytes;
    size_t count;
    size_t capacity;
} ludo_text_builder;

/* Each is false when there is no memory. The first takes the bytes as they are, and the second has
   U+FFFD for what is not UTF-8 (ch2 17.8.1), so that what `format` wrote is. */
bool ludo_text_add(ludo_text_builder *to, const uint8_t *bytes, size_t count);
bool ludo_text_add_text(ludo_text_builder *to, const uint8_t *bytes, size_t count);
/* For a message of the engines' own: a C string, and a count of pixels, as `format` writes it but
   without the `.0` of a whole one. */
bool ludo_text_add_words(ludo_text_builder *to, const char *words);
bool ludo_text_add_pixels(ludo_text_builder *to, float value);
/* A hole's value that is no text (ch2 17.5.1): number is an f32's or an f64's, and bits any
   other's, an integer's extended by its type's sign. */
bool ludo_text_add_value(ludo_text_builder *to, ludo_type_kind kind, uint64_t bits, double number);

#endif
