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

/* One player's hands for so many frames, the keyboard and the mouse. */
typedef struct held {
    uint64_t frames;
    uint16_t buttons; /* 1u << LUDO_BUTTON_ONE, and so on */
    ludo_vec2 direction;
    ludo_vec2 right; /* the other stick */
    size_t player;   /* 0 is player one */
    unsigned gone;   /* 1u << a slot whose gamepad is unplugged; the others have one */
    const ludo_key *keys;
    size_t key_count;
    ludo_pointer_input pointer; /* but its edges, which are made, and the cursor's visibility */
    ludo_source source;
    const char *text;          /* typed in each of the frames; NULL is none */
    const struct held *beside; /* another player's buttons and sticks meanwhile, or NULL */
} held;

/* What becomes of a tool's folder before a frame, as if another program did it. */
typedef struct file_change {
    uint64_t frame;   /* 0 is before the program starts */
    const char *path; /* NULL when it is about how calls go */
    const char *text; /* what the file then holds; NULL takes it away */
    /* With no path, from then on: */
    ludo_file_status failing;         /* what every call but listed_file answers */
    ludo_file_status failing_writes;  /* what write_file answers, where `failing` is OK */
    ludo_file_status failing_deletes; /* what delete_file answers, likewise */
    ludo_file_status failing_renames; /* and rename_file */
} file_change;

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

    /* In the order of their frames. The folder is empty at first. */
    const file_change *changes;
    size_t change_count;

    /* The declared image that the host does not find, or NULL. */
    const char *missing_image;

    /* Plays the program as often before, on the same host, so that the run finds what that one
       stored. NULL: every slot is as the table has it. */
    const engine *stored_by;

    /* The kind of fault both runs must end in, as the report spells it ("overflow"), or
       NULL when both must play every frame. Without it, two runs that stop before they
       did anything would agree. */
    const char *fault;

    /* What both runs must have done at some point: each is part of a line of the record, such as
       "text='score 1'". For a script that is meant to get somewhere. */
    const char *const *shows;
    size_t show_count;

    /* Records the places and sizes of what is drawn or measured as the camera puts them on the
       canvas, for a game that draws in pixels of its own. Without it they are as the program passed
       them. */
    bool on_canvas;

    /* When not NULL, one for each node of the program: true is written where the interpreter,
       as one of the two, executed the node (ludo_interp_executed). */
    bool *executed;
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
