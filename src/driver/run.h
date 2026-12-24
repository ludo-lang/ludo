/* `ludo FILE.ludo`. run.c is the runner, and needs the SDL3 host; run_headless.c
   takes its place in the CLI that is built without SDL3, and says so. */
#ifndef LUDO_DRIVER_RUN_H
#define LUDO_DRIVER_RUN_H

#include <stdint.h>

/* Runs the program until it ends, or its window is closed, or after so many frames
   if that is not 0. The process's status: 0, or 1 when the program has diagnostics or
   stopped on a fault, or 2 on a host failure. */
int run(const char *path, uint64_t frames);

#endif
