#include "turn.h"

void find_edges(uint16_t down[LUDO_PLAYER_COUNT], ludo_frame_input *input) {
    for (size_t i = 0; i < LUDO_PLAYER_COUNT; i++) {
        ludo_player_input *player = &input->players[i];
        player->pressed = (uint16_t)(player->down & ~down[i]);
        player->released = (uint16_t)(down[i] & ~player->down);
        down[i] = player->down;
    }
}

enum { TURNS_PER_SECOND = 60, NS_PER_SECOND = 1000000000 };

static uint64_t due(const pace *p, uint64_t turns) {
    /* Whole seconds apart, so that no uptime overflows the product. */
    return p->start + turns / TURNS_PER_SECOND * NS_PER_SECOND +
           turns % TURNS_PER_SECOND * NS_PER_SECOND / TURNS_PER_SECOND;
}

uint64_t next_turn(pace *p, uint64_t now) {
    p->turns++;
    if (now >= due(p, p->turns + 1)) {
        *p = (pace){.start = now};
        return now;
    }
    return due(p, p->turns);
}
