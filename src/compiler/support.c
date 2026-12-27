#include "support.h"

const support_row ludo_support[SUPPORT_COUNT] = {
    [SUPPORT_FAULT] = {"fault", ludo_support_fault},
    [SUPPORT_FMOD_32] = {"fmod_32", ludo_support_fmod_32},
    [SUPPORT_FMOD_64] = {"fmod_64", ludo_support_fmod_64},
    [SUPPORT_CAST] = {"cast", ludo_support_cast},
    [SUPPORT_SCREEN] = {"screen", ludo_support_screen},
    [SUPPORT_CANVAS_SIZE] = {"canvas_size", ludo_support_canvas_size},
    [SUPPORT_PRINT] = {"print", ludo_support_print},
    [SUPPORT_FILL_RECT] = {"fill_rect", ludo_support_fill_rect},
    [SUPPORT_TAKE_ROOM] = {"take_room", ludo_support_take_room},
    [SUPPORT_GIVE_ROOM] = {"give_room", ludo_support_give_room},
    [SUPPORT_PERSIST_KEPT] = {"persist_kept", ludo_support_persist_kept},
};
