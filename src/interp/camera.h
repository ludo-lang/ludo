/* Which cameras there are (ch6 4.2.9.4): `set_camera` asserts it before the host hears, whichever
   way the program runs. Private to src/interp/ and src/compiler/. */
#ifndef LUDO_CAMERA_H
#define LUDO_CAMERA_H

#include "ludo_interp.h"

/* What the assert says, or NULL for a camera that may be set. */
const char *ludo_camera_problem(const ludo_camera *camera);

#endif
