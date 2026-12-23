/* Finding a program's files (ch4 7, 8): the half of module resolution that
   touches a disk, and so the driver's (#130). */
#ifndef LUDO_DRIVER_LOAD_H
#define LUDO_DRIVER_LOAD_H

#include "frontend/arena.h"
#include "ludo_frontend.h"

typedef enum load_status {
    LOAD_OK,
    LOAD_REJECTED, /* the mapping was refused: diagnostics says why */
    LOAD_FAILED    /* a host failure: message, and the path it is about or NULL */
} load_status;

typedef struct loaded_program {
    ludo_arena arena;
    ludo_session *session;
    const ludo_parsed_file *entry;
    const ludo_diagnostic *diagnostics;
    size_t diagnostic_count;
    const char *message;
    const char *path;
} loaded_program;

/* Reads the entry file and every file its program may reach, and supplies the
   complete mapping before anything is checked. Release it whatever it says. */
load_status load_program(const char *entry, loaded_program *out);
void unload_program(loaded_program *program);

/* The whole file in one buffer of the arena; NULL if it cannot be read. */
char *read_file(ludo_arena *arena, const char *path, size_t *length);

#endif
