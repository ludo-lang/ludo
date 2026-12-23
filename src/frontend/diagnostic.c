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

/* The length of the UTF-8 sequence at value, or 0 if it is malformed. A lead
   byte's continuations are checked in order, so the terminator ends the scan. */
static size_t scalar_length(const char *value) {
    const unsigned char *b = (const unsigned char *)value;
    size_t need = b[0] < 0x80                   ? 1
                  : b[0] >= 0xC2 && b[0] < 0xE0 ? 2
                  : b[0] >= 0xE0 && b[0] < 0xF0 ? 3
                  : b[0] >= 0xF0 && b[0] < 0xF5 ? 4
                                                : 0;
    for (size_t i = 1; i < need; i++) {
        if ((b[i] & 0xC0) != 0x80) {
            return 0;
        }
    }
    bool overlong = (b[0] == 0xE0 && b[1] < 0xA0) || (b[0] == 0xF0 && b[1] < 0x90);
    bool outside = (b[0] == 0xED && b[1] > 0x9F) || (b[0] == 0xF4 && b[1] > 0x8F);
    return overlong || outside ? 0 : need;
}

/* The source may hold anything, and a message may quote it: JSON is UTF-8. */
static void quoted(json_writer *writer, const char *value) {
    static const char hex[] = "0123456789abcdef";
    put(writer, '"');
    for (size_t i = 0; value[i] != '\0'; i++) {
        unsigned char byte = (unsigned char)value[i];
        if (byte == '"' || byte == '\\') {
            put(writer, '\\');
            put(writer, (char)byte);
        } else if (byte < 0x20) {
            text(writer, "\\u00");
            put(writer, hex[byte >> 4]);
            put(writer, hex[byte & 15]);
        } else if (byte < 0x80) {
            put(writer, (char)byte);
        } else {
            size_t length = scalar_length(value + i);
            if (length == 0) {
                text(writer, "\\ufffd");
                continue;
            }
            for (size_t k = 0; k < length; k++) {
                put(writer, value[i + k]);
            }
            i += length - 1;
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
