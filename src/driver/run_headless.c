#include "run.h"

#include <stdio.h>

int run(const char *path, uint64_t frames, const engine *on) {
    (void)on;
    (void)frames;
    (void)fprintf(
        stderr, "ludo: cannot run %s: built without SDL3; `make play` builds one with it\n", path);
    return 2;
}
