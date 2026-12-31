/* The runner's own parts, which run.h's functions are made of. Private to run*.c:

     run.c          opening, the turns and the end
     run_version.c  a version of the program: reading, binding and starting it
     run_reload.c   what a save and F5 do
     run_pause.c    the pause, and what is over the picture
     run_report.c   what is said in the terminal */
#ifndef LUDO_DRIVER_RUNNER_H
#define LUDO_DRIVER_RUNNER_H

#include "images.h"
#include "load.h"
#include "ludo_platform.h"
#include "run.h"
#include "shown.h"
#include "turn.h"
#include "watch.h"

/* What a part of a run comes to, and the process's status once that is over. */
enum { RAN = 0, STOPPED = 1, HOST_FAILED = 2 };

/* The program as one save left it. A reload makes another, and then one of the two goes. */
typedef struct version {
    ludo_arena arena; /* this struct and the bindings */
    loaded_program program;
    const ludo_checked_program *checked;
    ludo_node_id frame;
    ludo_host_constants constants;
} version;

/* A slot that the host has opened for the program, by its name. It stays open for the session, so
   a reload asks for it once only (ch6 8.12). */
typedef struct opened {
    const char *name;
    uint32_t id;
} opened;

typedef struct opened_list {
    opened *items;
    size_t count;
    size_t capacity;
} opened_list;

struct runner {
    ludo_arena arena;   /* this struct, and what the host was given and has opened */
    const char *path;   /* the entry file, as the user wrote it */
    const char *folder; /* a tool's, likewise, or NULL */
    version *now;       /* the one that plays */
    ludo_platform *platform;
    ludo_host host;
    ludo_host_constants constants; /* the host's, without what a version declares */
    image_files images;
    opened_list slots;
    bool storage_reported;
    const engine *engine;
    void *running; /* the engine's, or NULL */
    watch watch;
    uint64_t saved; /* when the last save was that was acted on */
    run_reloads reloads;
    bool reload_unseen; /* no frame since the last one was shown */
    shown_wrongs wrongs;
    shown_text banner;       /* the text of those */
    bool begun;              /* the top level has come to its end, so every `persist` has a value */
    bool paused;             /* on a fault (ch5 6.3.2): no frame is run until a save or F5 */
    ludo_node_id refused_at; /* the call that this frame's first unsupported request is of, or 0 */
    char refused[128];       /* what that was, when it is why the run is paused, or empty (#171) */
    bool f5;                 /* pressed in the last frame: the next turn starts the program again */
    shown_text pause;        /* how that came, and the banner's text (#250) */
    levels down;
    pace pace;
    uint64_t frames; /* 0: no limit */
    uint64_t taken;
    bool over;
    int status; /* once over */
};

/* ---- run_version.c ---------------------------------------------------------------------- */

/* Reads and checks the program as it is on the disk now, and watches the files it came to. RAN, or
   what went wrong, which is then reported. Drop the version either way. */
int read_version(runner *r, version **out);
void drop_version(version *v); /* or NULL */

/* Binds what the version declares to the host's. False when there is no memory. */
bool bind_declared(runner *r, version *v);

/* The binding of an image at this path, or NULL. */
const ludo_image_binding *bound_to(const version *v, const char *path);

/* Call each when r->now is another version, or was bound again. */
void use_images(runner *r);
void use_text(runner *r);

/* Binds r->now and runs its top level. RAN when the run goes on, paused or not. */
int start_program(runner *r);

/* ---- run_reload.c ----------------------------------------------------------------------- */

/* Looks for saves, and does what they ask for. RAN when the run goes on. */
int follow_saves(runner *r);

/* The program from its beginning. RAN when the run goes on. */
int restart(runner *r);

/* Call it when a frame was shown: it may be the first of a reload. */
void time_reload(runner *r);

/* ---- run_pause.c ------------------------------------------------------------------------ */

/* Whether a fault leaves the window open. */
bool pauses(const runner *r);

/* Reports a call of the engine that may have stopped, and pauses on a fault. RAN when the run goes
   on, paused or not. */
int settle(runner *r, ludo_interp_status status);

/* Whether the run is paused now, because of what the frame that has just run asked for and
   the host cannot do, which is NULL when it can do all. */
bool pauses_on(runner *r, const char *unsupported);

/* From now on frames are run again. */
void go_on(runner *r);

shown_source source_of(const runner *r, const version *v);

/* Makes what is over the picture anew: call it when a save was refused or not, when another version
   plays, and when an image was read. */
void show_all(runner *r);

/* ---- run_report.c ----------------------------------------------------------------------- */

/* Each says something in the terminal and gives the status for it. */
int host_failed(const char *what, const char *why); /* why may be NULL */
int exhausted(void);
int print_one(const version *v, const ludo_diagnostic *diagnostic);
int report_stop(runner *r, ludo_interp_status status);

/* What the host was asked for and does not do yet stops the run (#171): a picture with
   something missing is not one to judge the program by. place is the call, or 0 where it is not
   known, and then it is the frame entry. message is the room for the text. */
ludo_diagnostic describe_unsupported(version *v, const char *what, ludo_node_id place,
                                     char *message, size_t size);
int report_unsupported(version *v, const char *what, ludo_node_id place);

/* The first failure of a slot, once. */
void report_storage(runner *r);

/* For a run that is paused or over: writes what was saved, and reports, and gives the pointer back.
 */
void let_go(runner *r);

#endif
