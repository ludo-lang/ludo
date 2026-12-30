#include "turn.h"

void find_edges(levels *down, ludo_frame_input *input) {
    for (size_t i = 0; i < LUDO_PLAYER_COUNT; i++) {
        ludo_player_input *player = &input->players[i];
        const uint16_t before = (uint16_t)(down->buttons[i] ^ player->moved);
        player->pressed = (uint16_t)(player->down & ~before);
        player->released = (uint16_t)(before & ~player->down);
        down->buttons[i] = player->down;
        player->pad_pressed = (uint16_t)(player->pad_down & ~down->pads[i]);
        down->pads[i] = player->pad_down;
    }
    ludo_key_input *keys = &input->keys;
    for (size_t i = 0; i < LUDO_KEY_COUNT; i++) {
        keys->pressed[i] = keys->down[i] && !down->keys[i];
        keys->released[i] = down->keys[i] && !keys->down[i];
        down->keys[i] = keys->down[i];
    }
    ludo_pointer_input *pointer = &input->pointer;
    pointer->pressed = (uint8_t)(pointer->down & ~down->pointer);
    pointer->released = (uint8_t)(down->pointer & ~pointer->down);
    down->pointer = pointer->down;
}

enum { TURNS_PER_SECOND = 60, NS_PER_SECOND = 1000000000 };

static uint64_t due(const pace *p, uint64_t turns) {
    /* Whole seconds apart, so that no uptime overflows the product. */
    return p->start + turns / TURNS_PER_SECOND * NS_PER_SECOND +
           turns % TURNS_PER_SECOND * NS_PER_SECOND / TURNS_PER_SECOND;
}

enum { STEP_NS = NS_PER_SECOND / TURNS_PER_SECOND };

/* How much too early a call may be and still begin the turn: a little over a quarter of a step.
   A 60 Hz screen's jitter is less, a 120 Hz screen's calls, half a step apart, land well to either
   side of it, and no call of a 240 Hz screen lands just on it. */
enum { EARLY_NS = STEP_NS / 16 * 5 };

/* What steady gives way each turn, so that it follows a screen slower than 60 Hz and
   still forgets a late call: one is late by milliseconds, a 59.94 Hz step by 17 us. */
enum { GIVE_NS = STEP_NS / 16 };

/* A schedule that stood still would slide past the calls of a 119.88 Hz screen, and where it met
   them a picture would stay for one of the screen's or for three. So a call that is nearly on time
   moves the turns after it towards itself, by no more than twice what 59.94 Hz needs. One that is
   further off is a late one, or a screen's whose rate is no multiple, and moves nothing. */
enum { NEAR_NS = STEP_NS / 16, LEAN_NS = STEP_NS / 512 };

static uint64_t leaned(uint64_t start, uint64_t when, uint64_t now) {
    const uint64_t off = now < when ? when - now : now - when;
    const uint64_t lean = off >= NEAR_NS ? 0 : off < LEAN_NS ? off : LEAN_NS;
    return now < when ? start - lean : start + lean;
}

static uint64_t steady_after(uint64_t steady, uint64_t now) {
    const uint64_t next = steady + STEP_NS + GIVE_NS;
    return next < now && now < next + STEP_NS ? next : now;
}

bool begin_turn(pace *p, uint64_t now) {
    const uint64_t when = due(p, p->turns);
    if (now + EARLY_NS + p->late < when) {
        return false;
    }
    const uint64_t steady = steady_after(p->steady, now);
    if (now + EARLY_NS < when) { /* the start was the late one, and this call is not */
        *p = (pace){.start = now};
    } else if (now >= due(p, p->turns + 1)) {
        *p = (pace){.start = now, .late = now - steady};
    } else {
        p->start = leaned(p->start, when, now);
    }
    p->steady = steady;
    p->turns++;
    return true;
}

uint64_t next_turn(const pace *p) { return due(p, p->turns); }
