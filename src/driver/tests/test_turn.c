/* The edges and the pacing, over made-up latches and a made-up clock. */
#include "../turn.h"
#include "test.h"

static const uint64_t SECOND = 1000000000u;

static void check_edges(void) {
    enum { ONE = 1u << LUDO_BUTTON_ONE, TWELVE = 1u << LUDO_BUTTON_TWELVE };
    static const struct {
        uint16_t down, pressed, released;
    } turns[] = {
        {0, 0, 0},
        {ONE, ONE, 0},
        {ONE, 0, 0}, /* held: exactly one frame has the edge (ch6 6.4.2) */
        {TWELVE, TWELVE, ONE},
        {0, 0, TWELVE},
        {0, 0, 0},
    };
    levels down = {0};
    for (size_t i = 0; i < sizeof turns / sizeof turns[0]; i++) {
        ludo_frame_input input = {0};
        input.players[2].down = turns[i].down;
        input.keys.down[LUDO_KEY_INTL_YEN] = turns[i].down == ONE;
        find_edges(&down, &input);
        LUDO_CHECK(input.keys.pressed[LUDO_KEY_INTL_YEN] == (turns[i].pressed == ONE));
        LUDO_CHECK(input.keys.released[LUDO_KEY_INTL_YEN] == (turns[i].released == ONE));
        LUDO_CHECK(!input.keys.pressed[LUDO_KEY_A] && !input.keys.released[LUDO_KEY_A]);
        LUDO_CHECK(input.players[2].pressed == turns[i].pressed);
        LUDO_CHECK(input.players[2].released == turns[i].released);
        LUDO_CHECK(input.players[2].down == turns[i].down);
        LUDO_CHECK(input.players[0].pressed == 0 && input.players[0].released == 0);
    }
}

static void check_a_steady_rate(void) {
    pace p = {.start = 5 * SECOND};
    uint64_t now = p.start;
    for (int turn = 0; turn < 60 * 60; turn++) {
        uint64_t next = next_turn(&p, now + SECOND / 200); /* each works 5 ms */
        LUDO_CHECK(next - now >= SECOND / 60 && next - now <= SECOND / 60 + 1);
        now = next;
    }
    LUDO_CHECK(now == 65 * SECOND); /* a minute, to the nanosecond */
}

static void check_late_turns(void) {
    const uint64_t step = SECOND / 60;
    pace p = {.start = 0};
    /* Late by half a step: no wait, and the schedule stands. */
    uint64_t now = step + step / 2;
    LUDO_CHECK(next_turn(&p, now) == step);
    LUDO_CHECK(next_turn(&p, now + 1) == 2 * SECOND / 60);
    /* Late by ten: the next turn is due now, and the one after a whole step on. */
    now = 12 * step;
    LUDO_CHECK(next_turn(&p, now) == now);
    LUDO_CHECK(next_turn(&p, now + 1) == now + step);
}

LUDO_TEST_MAIN({
    check_edges();
    check_a_steady_rate();
    check_late_turns();
})
