/* `ludo FILE.ludo`. run.c and what runner.h lists are the runner, and need the SDL3 host;
   run_headless.c takes its place in the CLI that is built without SDL3, and says so. */
#ifndef LUDO_DRIVER_RUN_H
#define LUDO_DRIVER_RUN_H

#include "engine.h"

#include <stdbool.h>
#include <stdint.h>

/* Runs the program on the engine until it ends, or its window is closed, or after so many frames
   if that is not 0. A fault leaves the window open, on an engine that can reload and without a
   limit: a save that mends it plays on, and F5 starts the program again. The process's status: 0,
   or 1 when the program has diagnostics or stopped on a fault, or 2 on a host failure or a program
   that the engine cannot run. folder is the one that a tool works in, and NULL is none: a program
   that declares one is refused without it, and one that does not is refused with it (ch5 1.8.1). */
int run(const char *path, const char *folder, uint64_t frames, const engine *on);

/* The same run in pieces, for a host that calls the program and cannot be waited in, as
   a browser is. run is these three with a wait between the turns. run_headless.c has
   only run. */
typedef struct runner runner;
struct ludo_platform;

/* What tells one program's own files, its saves, from another's. Most entry files are called
   main.ludo, so the name alone is for a host that already keeps programs apart, as a browser
   does by the page's address (web/files.js). Its paths change with what is packaged. */
typedef enum run_files { RUN_FILES_BY_PATH, RUN_FILES_BY_NAME } run_files;

/* Runs the top level. Whatever goes wrong is reported here, and gives a run that is
   already over; NULL, when there is no memory, is one too. */
runner *run_open(const char *path, const char *folder, uint64_t frames, run_files files,
                 const engine *on);

/* One turn, or nothing at all if the next one is not due: call it as often as the
   screen is drawn. False once the run is over, and from then on. */
bool run_turn(runner *r);

/* run's status so far: 0 for a run that goes on, and for one that ended by itself. A paused run
   goes on too, and gives what closing its window now would: 1. */
int run_status(const runner *r);

/* The reloads so far: a save of any file the program is made of puts its new code into the
   running game, if the engine can and the program compiles. */
typedef struct run_reloads {
    uint64_t count;          /* those whose first frame has been shown */
    uint64_t save_to_screen; /* the last one's time from the save to that, in nanoseconds */
} run_reloads;
run_reloads run_reloaded(const runner *r);

/* The host it plays on, or NULL if it did not come to have one. */
struct ludo_platform *run_platform(const runner *r);

/* Releases everything, whether or not the run is over, and gives run's status. */
int run_close(runner *r);

#endif
