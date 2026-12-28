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

static void number(json_writer *writer, uint64_t value) {
    char digits[20]; /* a uint64_t's */
    size_t count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value != 0);
    while (count != 0) {
        put(writer, digits[--count]);
    }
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

const ludo_parsed_file *ludo_session_file(const ludo_session *session, ludo_source_id id) {
    for (const parsed_unit *it = session != NULL ? session->files : NULL; it != NULL;
         it = it->next) {
        if (it->file.id == id) {
            return &it->file;
        }
    }
    return NULL;
}

/* ch7 6.1. The id is the session's own, so the caller's name goes with it. */
static void location(json_writer *writer, const ludo_session *session, ludo_span span) {
    text(writer, "\"file\":");
    number(writer, span.file);
    const ludo_parsed_file *file = ludo_session_file(session, span.file);
    if (file != NULL) {
        text(writer, ",\"name\":");
        quoted(writer, file->name);
    }
    text(writer, ",\"offset\":");
    number(writer, span.offset);
    text(writer, ",\"length\":");
    number(writer, span.length);
}

static void optional_text(json_writer *writer, const char *key, const char *value) {
    if (value != NULL) {
        text(writer, ",\"");
        text(writer, key);
        text(writer, "\":");
        quoted(writer, value);
    }
}

static void integer(json_writer *writer, const ludo_fault_value *value) {
    uint64_t magnitude = value->bits;
    if (value->is_signed && (value->bits >> 63) != 0) {
        put(writer, '-');
        magnitude = 0 - value->bits;
    }
    number(writer, magnitude);
}

/* ch5 6.5.1. Values are written in full; a reader in a language whose numbers
   are doubles is the one that has to take care with a u64. */
static void fault(json_writer *writer, const ludo_session *session, const ludo_fault_report *it) {
    text(writer, ",\"fault\":{\"kind\":");
    quoted(writer, it->kind);
    text(writer, ",\"frame\":");
    number(writer, it->frame);
    optional_text(writer, "operation", it->operation);
    for (size_t i = 0; i < it->value_count; i++) {
        text(writer, i == 0 ? ",\"values\":{" : ",");
        quoted(writer, it->values[i].name);
        put(writer, ':');
        integer(writer, &it->values[i]);
        text(writer, i + 1 == it->value_count ? "}" : "");
    }
    optional_text(writer, "expression", it->expression);
    optional_text(writer, "text", it->text);
    optional_text(writer, "path", it->path);
    optional_text(writer, "type", it->type);
    optional_text(writer, "callee", it->callee);
    text(writer, ",\"calls\":[");
    for (size_t i = 0; i < it->call_count; i++) {
        text(writer, i == 0 ? "{" : ",{");
        location(writer, session, it->calls[i].span);
        text(writer, ",\"callee\":");
        quoted(writer, it->calls[i].callee);
        if (it->calls[i].left_out != 0) {
            text(writer, ",\"left_out\":");
            number(writer, it->calls[i].left_out);
        }
        put(writer, '}');
    }
    text(writer, "],\"persists\":[");
    for (size_t i = 0; i < it->persist_count; i++) {
        text(writer, i == 0 ? "{\"name\":" : ",{\"name\":");
        quoted(writer, it->persists[i].name);
        text(writer, ",\"type\":");
        quoted(writer, it->persists[i].type);
        put(writer, '}');
    }
    text(writer, "]}");
}

static void envelope(json_writer *writer, const ludo_session *session,
                     const ludo_diagnostic *diagnostic) {
    static const char *const producers[] = {"compile", "fault", "run"};
    text(writer, "{\"version\":1,\"producer\":");
    quoted(writer, producers[diagnostic->producer]);
    text(writer, ",\"severity\":");
    text(writer, diagnostic->severity == LUDO_SEVERITY_WARNING ? "\"warning\"" : "\"error\"");
    text(writer, ",\"code\":");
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
    if (diagnostic->fault != NULL) {
        fault(writer, session, diagnostic->fault);
    }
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
