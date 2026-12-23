#include "session.h"

#include <string.h>

typedef struct json_writer {
    char *buffer;
    size_t length;
} json_writer;

static void put(json_writer *writer, char byte) {
    if (writer->buffer != NULL) {
        writer->buffer[writer->length] = byte;
    }
    writer->length++;
}

static void text(json_writer *writer, const char *value) {
    while (*value != '\0') {
        put(writer, *value++);
    }
}

static void number(json_writer *writer, size_t value) {
    char digits[3 * sizeof(size_t)];
    size_t count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value != 0);
    while (count != 0) {
        put(writer, digits[--count]);
    }
}

uint32_t ludo_utf8_decode(const uint8_t *bytes, size_t length, size_t *at) {
    static const uint32_t replacement = 0xFFFDu;
    uint8_t lead = bytes[(*at)++];
    if (lead < 0x80u) {
        return lead;
    }
    if (lead < 0xC2u || lead > 0xF4u) {
        return replacement;
    }
    unsigned rest = lead < 0xE0u ? 1 : lead < 0xF0u ? 2 : 3;
    uint32_t scalar = lead & (0x3Fu >> rest);
    /* The first continuation byte is narrowed where an overlong form, a
       surrogate or a value past U+10FFFF would start. */
    uint8_t low = lead == 0xE0u ? 0xA0u : lead == 0xF0u ? 0x90u : 0x80u;
    uint8_t high = lead == 0xEDu ? 0x9Fu : lead == 0xF4u ? 0x8Fu : 0xBFu;
    for (unsigned i = 0; i < rest; i++) {
        if (*at >= length || bytes[*at] < low || bytes[*at] > high) {
            return replacement;
        }
        scalar = (scalar << 6u) | (bytes[(*at)++] & 0x3Fu);
        low = 0x80u;
        high = 0xBFu;
    }
    return scalar;
}

/* The source may hold anything, and a message may quote it: JSON is UTF-8. */
static void quoted(json_writer *writer, const char *value) {
    static const char hex[] = "0123456789abcdef";
    put(writer, '"');
    size_t length = strlen(value);
    for (size_t i = 0; i < length;) {
        unsigned char byte = (unsigned char)value[i];
        size_t start = i;
        uint32_t scalar = ludo_utf8_decode((const uint8_t *)value, length, &i);
        if (byte == '"' || byte == '\\') {
            put(writer, '\\');
            put(writer, (char)byte);
        } else if (byte < 0x20) {
            text(writer, "\\u00");
            put(writer, hex[byte >> 4]);
            put(writer, hex[byte & 15]);
        } else {
            /* One replacement for each byte that is no UTF-8; a U+FFFD that the
               source spells is three bytes that are. */
            bool valid = scalar != 0xFFFDu || (byte == 0xEF && i - start == 3);
            for (; start < i; start++) {
                if (valid) {
                    put(writer, value[start]);
                } else {
                    text(writer, "\\ufffd");
                }
            }
        }
    }
    put(writer, '"');
}

/* ch7 6.1. The id is the session's own, so the caller's name goes with it. */
static void location(json_writer *writer, const ludo_session *session, ludo_span span) {
    text(writer, "\"file\":");
    number(writer, span.file);
    for (const parsed_unit *it = session != NULL ? session->files : NULL; it != NULL;
         it = it->next) {
        if (it->file.id == span.file) {
            text(writer, ",\"name\":");
            quoted(writer, it->file.name);
        }
    }
    text(writer, ",\"offset\":");
    number(writer, span.offset);
    text(writer, ",\"length\":");
    number(writer, span.length);
}

static void envelope(json_writer *writer, const ludo_session *session,
                     const ludo_diagnostic *diagnostic) {
    text(writer, "{\"version\":1,\"producer\":\"compile\",\"severity\":\"error\",\"code\":");
    quoted(writer, diagnostic->code);
    text(writer, ",\"primary\":{");
    location(writer, session, diagnostic->primary);
    put(writer, '}');
    for (size_t i = 0; i < diagnostic->secondary_count; i++) { /* ch7 6.2 */
        text(writer, i == 0 ? ",\"secondary\":[{" : ",{");
        location(writer, session, diagnostic->secondary[i].span);
        text(writer, ",\"note\":");
        quoted(writer, diagnostic->secondary[i].note);
        text(writer, i + 1 == diagnostic->secondary_count ? "}]" : "}");
    }
    if (diagnostic->entity != NULL) {
        text(writer, ",\"entity\":");
        quoted(writer, diagnostic->entity);
    }
    text(writer, ",\"message\":");
    quoted(writer, diagnostic->message);
    put(writer, '}');
}

size_t ludo_diagnostic_json(const ludo_session *session, const ludo_diagnostic *diagnostic,
                            char *buffer, size_t capacity) {
    json_writer writer = {0};
    envelope(&writer, session, diagnostic);
    size_t length = writer.length;
    if (buffer != NULL && capacity >= length) {
        writer = (json_writer){.buffer = buffer};
        envelope(&writer, session, diagnostic);
    }
    return length;
}
