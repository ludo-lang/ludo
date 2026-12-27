/* The assets and slots a program declares, bound to what a host has for them (ch5 8.3). */
#ifndef LUDO_DRIVER_BINDINGS_H
#define LUDO_DRIVER_BINDINGS_H

#include "ludo_interp.h"

/* How a host gives a binding its id. The binding comes with its name and its declaration. Each is
   false when there is no memory. */
typedef struct binder {
    bool (*image)(void *context, ludo_image_binding *binding);
    bool (*slot)(void *context, ludo_storage_binding *binding);
    void *context;
} binder;

/* Adds a binding to constants for each image and slot of every module (ch5 8.2), in the order of
   the declarations. A font or a shader gets none, and the evaluator refuses to load one: the
   reference program declares neither. False when there is no memory in the arena, which owns what
   is bound, or when the binder says so. */
bool bind_externs(const ludo_checked_program *checked, ludo_arena *arena, const binder *with,
                  ludo_host_constants *constants);

/* The same for a run over the stub host. It draws and decodes nothing, so no file is opened: to
   resolve a name is to mint it an id, from 1. */
bool bind_stubbed(const ludo_checked_program *checked, ludo_arena *arena,
                  ludo_host_constants *constants);

#endif
