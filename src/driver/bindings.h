/* The assets and slots a program declares, for a run over the stub host (ch5 8.3). */
#ifndef LUDO_DRIVER_BINDINGS_H
#define LUDO_DRIVER_BINDINGS_H

#include "ludo_interp.h"

/* Adds a binding to constants for each image and slot of every module (ch5 8.2). The stub
   draws and decodes nothing, so no file is opened: to resolve a name is to mint it an id,
   from 1 in the order of the declarations. False when there is no memory in the arena,
   which owns what is bound. */
bool bind_stubbed(const ludo_checked_program *checked, ludo_arena *arena,
                  ludo_host_constants *constants);

#endif
