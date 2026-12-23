/* Text as bytes: what `format` writes and `chars` reads (ch2 17). Private to
   src/interp/. Nothing here allocates. */
#ifndef LUDO_TEXT_H
#define LUDO_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Room for any number either function below writes: the longest is a subnormal
   f64, all of whose zeros are written out. */
#define LUDO_TEXT_NUMBER_MAX 352

/* The scalar at bytes[*at], which must be in range, stepping *at past it. An
   invalid sequence reads as one U+FFFD per maximal subpart (ch2 17.8.1). */
uint32_t ludo_text_decode(const uint8_t *bytes, size_t length, size_t *at);

/* How many of the bytes fit in capacity without splitting a scalar (ch2 17.5). */
size_t ludo_text_fit(const uint8_t *bytes, size_t length, size_t capacity);

/* A number as `format` writes it (ch2 17.5.1). single: the value is an f32,
   so its digits need only tell it from other f32s. Returns the byte count. */
size_t ludo_text_float(double value, bool single, uint8_t *out);
size_t ludo_text_integer(uint64_t bits, bool is_signed, uint8_t *out);

#endif
