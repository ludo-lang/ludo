#include "shown.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const char NO_MEMORY[] = "out of memory";

/* What add takes for ludo_overlay_line's heading. */
static const bool PLAIN = false;
static const bool HEADING = true;

ludo_overlay overlay_of(const shown_text *shown) {
    return (ludo_overlay){.lines = shown->lines, .count = shown->count};
}

void show_nothing(shown_text *shown) {
    ludo_arena_destroy(&shown->arena);
    *shown = (shown_text){0};
}

/* text is NULL when there was no memory to make it. */
static void add(shown_text *to, const char *text, ludo_overlay_fit fit, bool heading) {
    if (to->count == SHOWN_LINES) {
        return;
    }
    const char *kept = text != NULL ? ludo_arena_text(&to->arena, text, strlen(text)) : NULL;
    to->lines[to->count++] = (ludo_overlay_line){
        .text = kept != NULL ? kept : NO_MEMORY, .fit = fit, .heading = heading};
}

/* Two texts as one. NULL when there is no memory, or either is NULL. */
static const char *joined(ludo_arena *arena, const char *first, const char *second) {
    if (first == NULL || second == NULL) {
        return NULL;
    }
    const size_t size = strlen(first) + strlen(second) + 1;
    char *text = ludo_arena_alloc(arena, size);
    if (text != NULL) {
        (void)snprintf(text, size, "%s%s", first, second);
    }
    return text;
}

static const char *from_entry(const char *entry, const char *path) {
    const char *slash = strrchr(entry, '/');
    const size_t folder = slash != NULL ? (size_t)(slash - entry) + 1 : 0;
    return strncmp(path, entry, folder) == 0 ? path + folder : path;
}

/* `game.ludo:12`, or NULL when it is in no file or there is no memory. */
static const char *place_of(ludo_arena *arena, shown_source from, ludo_span span) {
    const ludo_parsed_file *file = ludo_session_file(from.session, span.file);
    if (file == NULL) {
        return NULL;
    }
    size_t line = 1;
    for (size_t i = 0; i < span.offset && i < file->length; i++) {
        line += file->source[i] == '\n' ? 1u : 0u;
    }
    char number[24];
    (void)snprintf(number, sizeof number, ":%zu", line);
    return joined(arena, from_entry(from.entry, file->name), number);
}

static void add_lines(shown_text *to, const shown_text *from) {
    for (size_t i = 0; i < from->count; i++) {
        add(to, from->lines[i].text, from->lines[i].fit, from->lines[i].heading);
    }
}

/* ---- A banner (#244) -------------------------------------------------------------------- */

static void banner(shown_text *shown, const char *place, const char *message) {
    if (place != NULL) {
        add(shown, place, LUDO_OVERLAY_CUT_START, HEADING);
    }
    add(shown, message, LUDO_OVERLAY_TWO_ROWS, place == NULL);
}

void show_text(shown_text *shown, const char *entry, const char *path, const char *message) {
    show_nothing(shown);
    banner(shown, path != NULL ? from_entry(entry, path) : NULL, message);
}

void show_refusal(shown_text *shown, shown_source from, const ludo_diagnostic *why) {
    show_nothing(shown);
    banner(shown, place_of(&shown->arena, from, why->primary), why->message);
}

void add_lost(shown_text *shown, shown_source from, const ludo_diagnostic *what) {
    banner(shown, place_of(&shown->arena, from, what->primary), what->message);
}

void add_picture(shown_text *shown, const char *entry, const char *path, const char *problem) {
    banner(shown, from_entry(entry, path),
           joined(&shown->arena, "the last good picture stays: ", problem));
}

void show_banner(shown_text *shown, const shown_wrongs *wrongs) {
    show_nothing(shown);
    add_lines(shown, &wrongs->refusal);
    add_lines(shown, &wrongs->pictures);
    add_lines(shown, &wrongs->lost);
}

/* ---- Why it is paused (#250) -------------------------------------------------------------- */

/* `index = 3, length = 3`: ch5 6.5.1's values, by the names the terminal has them under. */
static void add_values(shown_text *to, const ludo_fault_report *fault) {
    const char *line = "";
    for (size_t i = 0; i < fault->value_count; i++) {
        const ludo_fault_value *value = &fault->values[i];
        char number[32];
        int64_t whole = 0;
        memcpy(&whole, &value->bits, sizeof whole);
        if (value->is_signed) {
            (void)snprintf(number, sizeof number, " = %" PRId64, whole);
        } else {
            (void)snprintf(number, sizeof number, " = %" PRIu64, value->bits);
        }
        line = joined(&to->arena, line, i == 0 ? "" : ", ");
        line = joined(&to->arena, line, value->name);
        line = joined(&to->arena, line, number);
    }
    if (fault->value_count != 0) {
        add(to, line, LUDO_OVERLAY_WRAP, PLAIN);
    }
}

/* An assert's and a panic's own text is whole in the report, and may be cut in the message. */
static const char *message_of(ludo_arena *arena, const ludo_diagnostic *fault) {
    if (fault->fault == NULL || fault->fault->text == NULL) {
        return fault->message;
    }
    return joined(arena, fault->fault->expression != NULL ? "assert failed: " : "panic: ",
                  fault->fault->text);
}

/* How many calls in a row are this one again: a function that calls itself. */
static size_t times_called(const ludo_fault_report *fault, size_t from) {
    const ludo_fault_call *first = &fault->calls[from];
    size_t count = 1;
    for (size_t i = from + 1; i < fault->call_count && fault->calls[i - 1].left_out == 0;
         i++, count++) {
        const ludo_fault_call *call = &fault->calls[i];
        if (call->span.file != first->span.file || call->span.offset != first->span.offset ||
            strcmp(call->callee, first->callee) != 0) {
            break;
        }
    }
    return count;
}

static void add_calls(shown_text *to, shown_source from, const ludo_fault_report *fault) {
    size_t times = 0;
    for (size_t i = 0; i < fault->call_count && to->count < SHOWN_LINES; i += times) {
        char again[40] = "";
        times = times_called(fault, i);
        if (times > 1) {
            (void)snprintf(again, sizeof again, " (%zu times)", times);
        }
        const char *line = joined(&to->arena, fault->calls[i].callee, ", called at ");
        line = joined(&to->arena, line, place_of(&to->arena, from, fault->calls[i].span));
        add(to, joined(&to->arena, line, again), LUDO_OVERLAY_WRAP, PLAIN);
        const size_t left_out = fault->calls[i + times - 1].left_out;
        if (left_out != 0) {
            (void)snprintf(again, sizeof again, "%zu more calls", left_out);
            add(to, joined(&to->arena, again, ""), LUDO_OVERLAY_WRAP, PLAIN);
        }
    }
}

static void add_why(shown_text *to, shown_source from, const ludo_diagnostic *found) {
    const ludo_fault_report *fault = found->fault;
    add(to, place_of(&to->arena, from, found->primary), LUDO_OVERLAY_WRAP, HEADING);
    add(to, message_of(&to->arena, found), LUDO_OVERLAY_WRAP, PLAIN);
    if (fault == NULL) {
        return;
    }
    if (fault->expression != NULL) {
        add(to, fault->expression, LUDO_OVERLAY_WRAP, PLAIN);
    }
    add_values(to, fault);
    add_calls(to, from, fault);
}

static void add_wrapped(shown_text *to, const shown_text *from) {
    for (size_t i = 0; i < from->count; i++) {
        add(to, from->lines[i].text, LUDO_OVERLAY_WRAP, from->lines[i].heading);
    }
}

void show_pause(shown_text *shown, const shown_wrongs *wrongs, shown_source from,
                const ludo_diagnostic *why) {
    show_nothing(shown);
    if (wrongs->refusal.count == 0) {
        add(shown, "Paused: save a fix, or F5 to restart", LUDO_OVERLAY_WRAP, PLAIN);
    } else {
        add(shown, "Paused: the last save does not play", LUDO_OVERLAY_WRAP, PLAIN);
    }
    add_wrapped(shown, &wrongs->refusal);
    add_wrapped(shown, &wrongs->pictures);
    add_wrapped(shown, &wrongs->lost);
    if (wrongs->refusal.count + wrongs->pictures.count + wrongs->lost.count != 0) {
        add(shown, "", LUDO_OVERLAY_WRAP, PLAIN);
    }
    add_why(shown, from, why);
}
