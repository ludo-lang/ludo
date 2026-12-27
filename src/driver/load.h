/* Finding a program's files (ch4 7, 8): the half of module resolution that
   touches a disk, and so the driver's (#130). */
#ifndef LUDO_DRIVER_LOAD_H
#define LUDO_DRIVER_LOAD_H

#include "ludo_arena.h"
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
    const char *entry_path; /* absolute; entry's name is as the user wrote it */
    const ludo_diagnostic *diagnostics;
    size_t diagnostic_count;
    const char *message;
    const char *path;
} loaded_program;

/* Is told the path of each file just before it is read, and of each folder of libraries just
   before it is listed: `libs/` and those in it. Also of one that is then not there. The path is
   good for the call only. */
typedef struct load_observer {
    void (*reading)(void *context, const char *path);
    void (*listing)(void *context, const char *path);
    void *context;
} load_observer;

/* Reads the entry file and every file its program may reach, and supplies the
   complete mapping before anything is checked. observer may be NULL. Release it whatever
   it says. */
load_status load_program(const char *entry, const load_observer *observer, loaded_program *out);
void unload_program(loaded_program *program);

/* base/rest, with `.` and `..` resolved as text; base "" is no directory at
   all, so a leading `..` then stays. NULL when there is no memory. */
const char *join_path(ludo_arena *arena, const char *base, const char *rest, size_t length);
const char *parent_of(ludo_arena *arena, const char *path);
const char *stem_of(ludo_arena *arena, const char *path);

/* The file an asset's declaration names, from the directory of the file that has the
   declaration (ch5 8.2). NULL when there is no memory. */
const char *asset_path(ludo_arena *arena, const ludo_checked_program *checked, ludo_node_id item);

/* The whole file in one buffer of the arena; NULL if it cannot be read. */
char *read_file(ludo_arena *arena, const char *path, size_t *length);

#endif
