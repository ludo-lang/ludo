#include "turn.h"

void find_edges(levels *down, ludo_frame_input *input) {
    for (size_t i = 0; i < LUDO_PLAYER_COUNT; i++) {
        ludo_player_input *player = &input->players[i];
        player->pressed = (uint16_t)(player->down & ~down->buttons[i]);
        player->released = (uint16_t)(down->buttons[i] & ~player->down);
        down->buttons[i] = player->down;
    }
    ludo_key_input *keys = &input->keys;
    for (size_t i = 0; i < LUDO_KEY_COUNT; i++) {
        keys->pressed[i] = keys->down[i] && !down->keys[i];
        keys->released[i] = down->keys[i] && !keys->down[i];
        down->keys[i] = keys->down[i];
    }
}

enum { TURNS_PER_SECOND = 60, NS_PER_SECOND = 1000000000 };

static uint64_t due(const pace *p, uint64_t turns) {
    /* Whole seconds apart, so that no uptime overflows the product. */
    return p->start + turns / TURNS_PER_SECOND * NS_PER_SECOND +
           turns % TURNS_PER_SECOND * NS_PER_SECOND / TURNS_PER_SECOND;
}

/* How much too early a call may be and still begin the turn: a quarter of a step. A
   60 Hz screen's jitter is less, and a 120 Hz screen's calls, half a step apart, land
   well to either side of it. */
enum { EARLY_NS = NS_PER_SECOND / TURNS_PER_SECOND / 4 };

bool begin_turn(pace *p, uint64_t now) {
    if (now + EARLY_NS < due(p, p->turns)) {
        return false;
    }
    if (now >= due(p, p->turns + 1)) {
        *p = (pace){.start = now};
    }
    p->turns++;
    return true;
}

uint64_t next_turn(const pace *p) { return due(p, p->turns); }
