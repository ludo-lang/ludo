/* The comparison (#240): plays a whole program twice, on one engine and on another, over
   the same made-up host and the same input, and says where the two first differ. What is
   compared is what a run did: every call to the host with all its values, floats to the
   bit, what it printed, and the report of the fault that ended it. */
#ifndef LUDO_COMPARE_H
#define LUDO_COMPARE_H

#include "../engine.h"
#include "../load.h"

/* A program to play. One that does not check has its diagnostics on stderr, and is false.
   Close it either way. */
typedef struct subject {
    const char *name;
    loaded_program loaded;
    const ludo_checked_program *checked;
} subject;

bool subject_open(subject *out, const char *path);
bool subject_from_source(subject *out, const char *name, const char *source);
void subject_close(subject *it);

/* Player one's hands for so many frames. */
typedef struct held {
    uint64_t frames;
    uint16_t buttons; /* 1u << LUDO_BUTTON_ONE, and so on */
    ludo_vec2 direction;
} held;

typedef struct play {
    uint64_t frames; /* 0 for a program that is only top level */

    /* What the host answers; NULL is the quiet table. */
    const ludo_stub_answers *answers;

    /* Input for the table's to give way to, one after the other and then nothing held.
       The edges are made as the runner makes them, and $.time.now goes on by a step a
       frame. NULL keeps the table's input, which is the same in every frame. */
    const held *script;
    size_t script_count;

    /* Which of the program's allocating calls finds no memory, counted from 1; 0 is none
       (ludo_host_constants). */
    size_t failing_allocation;

    /* The kind of fault both runs must end in, as the report spells it ("overflow"), or
       NULL when both must play every frame. Without it, two runs that stop before they
       did anything would agree. */
    const char *fault;
} play;

typedef struct side {
    const engine *engine;
    const subject *program;
} side;

/* False when the runs differ or did not end as play says; why then has the first
   difference. */
bool compare_runs(side first, side second, const play *how, char *why, size_t capacity);

/* One program on two engines, for LUDO_CHECK: says on stderr what is wrong. */
bool plays_the_same(const subject *program, const engine *first, const engine *second,
                    const play *how);

#endif
