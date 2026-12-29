/* A fault as a ch7 message: ch5 6.5.1's contents, over what the evaluator kept. */
#include "fault.h"
#include "text.h"

#include <string.h>

/* The message is for a person and no reader may key on it (ch7 9.2), so it is cut
   where its room ends. The report's own fields are whole. */
typedef struct sentence {
    char text[256];
    size_t length;
} sentence;

static void say(sentence *out, const char *words) {
    size_t room = sizeof out->text - 1 - out->length;
    size_t count = ludo_text_fit((const uint8_t *)words, strlen(words), room);
    memcpy(out->text + out->length, words, count);
    out->length += count;
    out->text[out->length] = '\0';
}

static void say_value(sentence *out, const ludo_fault_value *value) {
    uint8_t digits[LUDO_TEXT_NUMBER_MAX + 1];
    digits[ludo_text_integer(value->bits, value->is_signed, digits)] = '\0';
    say(out, (const char *)digits);
}

static const char *name_of(const ludo_checked_program *program, ludo_arena *arena,
                           ludo_node_id decl) {
    size_t length = 0;
    const char *text = ludo_program_text(program, decl, &length);
    return ludo_arena_text(arena, text, length);
}

static const char *type_of(const ludo_checked_program *program, ludo_arena *arena,
                           ludo_node_id decl) {
    ludo_type_id type = program->facts[decl].type;
    size_t length = ludo_type_name(program, type, NULL, 0);
    char *made = ludo_arena_alloc(arena, length + 1);
    if (made != NULL) {
        (void)ludo_type_name(program, type, made, length + 1);
    }
    return made;
}

static const char *source_of(const ludo_checked_program *program, ludo_arena *arena,
                             ludo_node_id node) {
    ludo_span span = program->ast.nodes[node].span;
    return ludo_arena_text(arena, ludo_program_module(program, node)->file->source + span.offset,
                           span.length);
}

/* What `format` writes for a `{}` in a room of FAULT_TEXT_MAX bytes (ch6 12.2.9), and then a zero.
 */
static void write_text(char *to, const uint8_t *bytes, size_t count) {
    size_t length = 0;
    for (size_t at = 0; at < count;) {
        uint8_t encoded[4];
        const size_t size = ludo_encode_scalar(ludo_utf8_decode(bytes, count, &at), encoded);
        if (size > FAULT_TEXT_MAX - length) {
            break;
        }
        memcpy(to + length, encoded, size);
        length += size;
    }
    to[length] = '\0';
}

void ludo_fault_keep_text(fault_state *fault, const uint8_t *bytes, size_t count) {
    fault->has_text = true;
    write_text(fault->text, bytes, count);
}

static const char *literal_of(const ludo_checked_program *program, ludo_arena *arena,
                              ludo_node_id literal) {
    size_t length = 0;
    const char *text = ludo_program_text(program, literal, &length);
    uint8_t *bytes = ludo_arena_alloc(arena, length + 1);
    char *made = ludo_arena_alloc(arena, FAULT_TEXT_MAX + 1);
    if (bytes == NULL || made == NULL) {
        return NULL;
    }
    write_text(made, bytes, ludo_literal_string(text, length, bytes));
    return made;
}

/* What an assert or a panic says, or NULL. */
static const char *text_of(const ludo_checked_program *program, ludo_arena *arena,
                           const fault_state *fault) {
    if (fault->message != 0) {
        return literal_of(program, arena, fault->message);
    }
    return fault->has_text ? ludo_arena_text(arena, fault->text, strlen(fault->text))
                           : fault->reason;
}

/* Where too many calls are the fault, the ones in the middle are left out (ch5 6.5.1.1): there are
   thousands, and the two ends tell which calls go round and what began them. */
static bool list_calls(const ludo_checked_program *program, const fault_state *fault,
                       ludo_arena *arena, ludo_fault_report *report) {
    enum { END = 8 };
    const size_t left_out = fault->kind == LUDO_FAULT_CALL_DEPTH && fault->call_count > 2 * END
                                ? fault->call_count - 2 * END
                                : 0;
    const size_t count = fault->call_count - left_out;
    ludo_fault_call *calls = ludo_arena_alloc(arena, (count + 1) * sizeof *calls);
    for (size_t i = 0; calls != NULL && i < count; i++) {
        const fault_call *from = &fault->calls[i < END ? i : i + left_out];
        calls[i] = (ludo_fault_call){.span = program->ast.nodes[from->node].span,
                                     .callee = name_of(program, arena, from->callee),
                                     .left_out = i == END - 1 ? left_out : 0};
        if (calls[i].callee == NULL) {
            return false;
        }
    }
    report->calls = calls;
    report->call_count = count;
    return calls != NULL;
}

/* The entry file's, in source order; no other file has one (ch5 4.2.1). */
static bool list_persists(const ludo_checked_program *program, ludo_arena *arena,
                          ludo_fault_report *report) {
    const ludo_module *entry = &program->modules[program->module_count - 1];
    const ludo_ast_node *nodes = program->ast.nodes;
    ludo_fault_persist *persists = NULL;
    size_t capacity = 0;
    for (ludo_node_id it = nodes[entry->base + entry->file->ast.root].first_child; it != 0;
         it = nodes[it].next_sibling) {
        if (nodes[it].kind != LUDO_AST_PERSIST) {
            continue;
        }
        persists =
            ludo_arena_grow(arena, persists, report->persist_count, &capacity, sizeof *persists);
        if (persists == NULL) {
            return false;
        }
        ludo_fault_persist made = {.name = name_of(program, arena, it),
                                   .type = type_of(program, arena, it)};
        if (made.name == NULL || made.type == NULL) {
            return false;
        }
        persists[report->persist_count++] = made;
    }
    report->persists = persists;
    return true;
}

static void explain_bounds(const fault_state *fault, sentence *out) {
    const ludo_fault_value *values = fault->values;
    say(out, fault->value_count == 2 ? "the index " : "the slice ");
    say_value(out, &values[0]);
    if (fault->value_count == 3) {
        say(out, "..<");
        say_value(out, &values[1]);
    }
    say(out, " is out of bounds: the length is ");
    say_value(out, &values[fault->value_count - 1]);
}

static void explain_arithmetic(const fault_state *fault, const char *what, sentence *out) {
    const char *operation = ludo_token_kind_name(fault->operation);
    say(out, what);
    if (fault->value_count == 1) {
        say(out, operation);
        say(out, "(");
        say_value(out, &fault->values[0]);
        say(out, ")");
        return;
    }
    say_value(out, &fault->values[0]);
    say(out, " ");
    say(out, operation);
    say(out, " ");
    say_value(out, &fault->values[1]);
}

/* A kind's own fields, its code and its message. */
static bool explain(const ludo_checked_program *program, const ludo_host_constants *constants,
                    const fault_state *fault, ludo_arena *arena, ludo_fault_report *report,
                    ludo_diagnostic *out, sentence *message) {
    switch (fault->kind) {
    case LUDO_FAULT_NONE:
        return false;
    case LUDO_FAULT_OVERFLOW:
        report->kind = "overflow";
        out->code = "bootstrap:fault-overflow";
        report->operation = ludo_token_kind_name(fault->operation);
        explain_arithmetic(fault, "integer overflow: ", message);
        return true;
    case LUDO_FAULT_DIVISION_BY_ZERO:
        report->kind = "divide-by-zero";
        out->code = "bootstrap:fault-divide-by-zero";
        report->operation = ludo_token_kind_name(fault->operation);
        explain_arithmetic(fault, "integer divide by zero: ", message);
        return true;
    case LUDO_FAULT_OUT_OF_BOUNDS:
        report->kind = "out-of-bounds";
        out->code = "bootstrap:fault-out-of-bounds";
        explain_bounds(fault, message);
        return true;
    case LUDO_FAULT_ASSERT:
    case LUDO_FAULT_PANIC: {
        bool assert_failed = fault->kind == LUDO_FAULT_ASSERT;
        report->kind = assert_failed ? "assert" : "panic";
        out->code = assert_failed ? "bootstrap:fault-assert" : "bootstrap:fault-panic";
        report->text = text_of(program, arena, fault);
        report->expression = assert_failed ? source_of(program, arena, fault->node) : NULL;
        say(message, assert_failed ? "assert failed" : "panic");
        if (report->text != NULL) {
            say(message, ": ");
            say(message, report->text);
        }
        return (report->text != NULL || (fault->message == 0 && !fault->has_text)) &&
               (report->expression != NULL || !assert_failed);
    }
    case LUDO_FAULT_MISSING_ASSET: {
        const char *problem = NULL;
        report->kind = "asset-resolution-failure";
        out->code = "bootstrap:fault-asset";
        out->entity = name_of(program, arena, fault->node);
        for (size_t i = 0; i < constants->image_count; i++) {
            if (constants->images[i].decl == fault->node) {
                report->path = constants->images[i].path;
                problem = constants->images[i].problem;
            }
        }
        say(message, "cannot load ");
        say(message, report->path != NULL ? report->path : "a declared asset");
        if (problem != NULL) {
            say(message, ": ");
            say(message, problem);
        }
        return out->entity != NULL;
    }
    case LUDO_FAULT_ALLOCATION:
        report->kind = "allocation-failure";
        out->code = "bootstrap:fault-allocation";
        out->entity = name_of(program, arena, fault->node);
        report->type = type_of(program, arena, fault->node);
        say(message, "no memory for this persist");
        return out->entity != NULL && report->type != NULL;
    case LUDO_FAULT_CALL_DEPTH:
        report->kind = "call-depth";
        out->code = "bootstrap:fault-call-depth";
        report->callee = name_of(program, arena, fault->callee);
        say(message, "no memory is left to call ");
        say(message, report->callee != NULL ? report->callee : "a function");
        say(message, ": ");
        say_value(message, &(ludo_fault_value){.bits = fault->call_count});
        say(message, " calls have not returned");
        return report->callee != NULL;
    }
    return false;
}

bool ludo_fault_diagnose(const ludo_checked_program *program, const ludo_host_constants *constants,
                         const fault_state *fault, uint64_t frame, ludo_arena *arena,
                         ludo_diagnostic *out) {
    ludo_fault_report *report = ludo_arena_alloc(arena, sizeof *report);
    ludo_fault_value *values = ludo_arena_alloc(arena, sizeof fault->values);
    sentence message = {0};
    if (report == NULL || values == NULL) {
        return false;
    }
    memcpy(values, fault->values, sizeof fault->values);
    *report =
        (ludo_fault_report){.frame = frame, .values = values, .value_count = fault->value_count};
    *out = (ludo_diagnostic){.primary = program->ast.nodes[fault->node].span,
                             .producer = LUDO_PRODUCER_FAULT,
                             .fault = report};
    if (!list_calls(program, fault, arena, report) || !list_persists(program, arena, report) ||
        !explain(program, constants, fault, arena, report, out, &message)) {
        return false;
    }
    if (out->entity == NULL) { /* ch7 7.1: what was running */
        out->entity = report->call_count != 0 ? report->calls[0].callee
                      : frame != 0            ? "frame"
                                   : ludo_program_module(program, fault->node)->file->name;
    }
    out->message = ludo_arena_text(arena, message.text, message.length);
    return out->message != NULL;
}

bool ludo_missing_image_report(const ludo_checked_program *program, const ludo_image_binding *image,
                               ludo_arena *arena, ludo_diagnostic *out) {
    const ludo_host_constants constants = {.images = image, .image_count = 1};
    const fault_state fault = {.kind = LUDO_FAULT_MISSING_ASSET, .node = image->decl};
    return ludo_fault_diagnose(program, &constants, &fault, 0, arena, out);
}
