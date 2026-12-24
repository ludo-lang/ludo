/* The virtual controller (ch6 6): ch6 6.7.1's binding table, latched once a frame. */
#include "platform.h"

#include <math.h>

/* ch6 6.3.4. */
#define DEAD_ZONE 0.25f

/* A trigger is a boolean (ch6 6.2.6): down from half its travel. */
#define TRIGGER_DOWN 0.5f

typedef struct binding {
    ludo_button button;
    SDL_Scancode key;
    SDL_GamepadButton pad; /* INVALID: a trigger, which SDL reports as an axis */
} binding;

static const binding bindings[] = {
    {LUDO_BUTTON_ONE, SDL_SCANCODE_Z, SDL_GAMEPAD_BUTTON_SOUTH},
    {LUDO_BUTTON_TWO, SDL_SCANCODE_X, SDL_GAMEPAD_BUTTON_EAST},
    {LUDO_BUTTON_THREE, SDL_SCANCODE_C, SDL_GAMEPAD_BUTTON_WEST},
    {LUDO_BUTTON_FOUR, SDL_SCANCODE_V, SDL_GAMEPAD_BUTTON_NORTH},
    {LUDO_BUTTON_FIVE, SDL_SCANCODE_Q, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {LUDO_BUTTON_SIX, SDL_SCANCODE_E, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {LUDO_BUTTON_SEVEN, SDL_SCANCODE_1, SDL_GAMEPAD_BUTTON_INVALID},
    {LUDO_BUTTON_EIGHT, SDL_SCANCODE_3, SDL_GAMEPAD_BUTTON_INVALID},
    {LUDO_BUTTON_NINE, SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_START},
    {LUDO_BUTTON_TEN, SDL_SCANCODE_TAB, SDL_GAMEPAD_BUTTON_BACK},
    {LUDO_BUTTON_ELEVEN, SDL_SCANCODE_LSHIFT, SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {LUDO_BUTTON_TWELVE, SDL_SCANCODE_RSHIFT, SDL_GAMEPAD_BUTTON_RIGHT_STICK},
};

/* ---- Devices --------------------------------------------------------------------- */

/* A pad takes the lowest free slot and leaves the others where they are (ch6
   6.4.6). SDL reports the pads already attached as added too. A fifth is ignored. */
static void add_pad(ludo_platform *p, SDL_JoystickID id) {
    for (size_t i = 0; i < LUDO_PLAYER_COUNT; i++) {
        if (p->pads[i] == NULL) {
            p->pads[i] = SDL_OpenGamepad(id);
            return;
        }
    }
}

static int slot_of(const ludo_platform *p, SDL_JoystickID id) {
    for (int i = 0; i < LUDO_PLAYER_COUNT; i++) {
        if (p->pads[i] != NULL && SDL_GetGamepadID(p->pads[i]) == id) {
            return i;
        }
    }
    return -1;
}

static void remove_pad(ludo_platform *p, SDL_JoystickID id) {
    int slot = slot_of(p, id);
    if (slot >= 0) {
        SDL_CloseGamepad(p->pads[slot]);
        p->pads[slot] = NULL;
        SDL_memset(p->tapped_buttons[slot], 0, sizeof p->tapped_buttons[slot]);
    }
}

void ludo_input_event(ludo_platform *p, const SDL_Event *event) {
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
        /* SDL sends the key ups itself when the window loses the keyboard. */
        SDL_Scancode key = event->key.scancode;
        if (key < SDL_SCANCODE_COUNT) {
            p->keys[key] = event->key.down;
            p->tapped_keys[key] = p->tapped_keys[key] || (event->key.down && !event->key.repeat);
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        int slot = slot_of(p, event->gbutton.which);
        if (slot >= 0 && event->gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            p->tapped_buttons[slot][event->gbutton.button] = true;
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_ADDED) {
        if (slot_of(p, event->gdevice.which) < 0) {
            add_pad(p, event->gdevice.which);
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_REMOVED) {
        remove_pad(p, event->gdevice.which);
    }
}

void ludo_input_close(ludo_platform *p) {
    for (size_t i = 0; i < LUDO_PLAYER_COUNT; i++) {
        SDL_CloseGamepad(p->pads[i]);
        p->pads[i] = NULL;
    }
}

/* ---- The latch ------------------------------------------------------------------- */

static bool key(const ludo_platform *p, SDL_Scancode code) {
    return p->keys[code] || p->tapped_keys[code];
}

static bool pad_button(const ludo_platform *p, size_t slot, SDL_GamepadButton button) {
    return p->pads[slot] != NULL && button != SDL_GAMEPAD_BUTTON_INVALID &&
           (SDL_GetGamepadButton(p->pads[slot], button) || p->tapped_buttons[slot][button]);
}

/* -1 to 1, and 0 where there is no pad. */
static float pad_axis(const ludo_platform *p, size_t slot, SDL_GamepadAxis axis) {
    return p->pads[slot] != NULL
               ? (float)SDL_GetGamepadAxis(p->pads[slot], axis) / (float)SDL_JOYSTICK_AXIS_MAX
               : 0.0f;
}

/* Unit length on a diagonal too (ch6 6.3.2). */
static ludo_vec2 from_keys(bool left, bool right, bool up, bool down) {
    ludo_vec2 v = {(float)((int)right - (int)left), (float)((int)down - (int)up)};
    if (v.x != 0.0f && v.y != 0.0f) {
        v.x /= sqrtf(2.0f);
        v.y /= sqrtf(2.0f);
    }
    return v;
}

/* ch6 6.3.3 and 6.3.4: zero inside the dead zone, 1.0 at the rim and beyond. */
static ludo_vec2 from_stick(const ludo_platform *p, size_t slot, SDL_GamepadAxis x_axis,
                            SDL_GamepadAxis y_axis) {
    float x = pad_axis(p, slot, x_axis);
    float y = pad_axis(p, slot, y_axis);
    float length = sqrtf(x * x + y * y);
    if (length <= DEAD_ZONE) {
        return (ludo_vec2){0.0f, 0.0f};
    }
    float scale = (SDL_min(length, 1.0f) - DEAD_ZONE) / (1.0f - DEAD_ZONE) / length;
    return (ludo_vec2){x * scale, y * scale};
}

static bool still(ludo_vec2 v) { return v.x == 0.0f && v.y == 0.0f; }

static uint16_t buttons(const ludo_platform *p, size_t slot) {
    unsigned down = 0;
    for (size_t i = 0; i < SDL_arraysize(bindings); i++) {
        const binding *it = &bindings[i];
        if ((slot == 0 && key(p, it->key)) || pad_button(p, slot, it->pad)) {
            down |= 1u << (unsigned)it->button;
        }
    }
    if (pad_axis(p, slot, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >= TRIGGER_DOWN) {
        down |= 1u << LUDO_BUTTON_SEVEN;
    }
    if (pad_axis(p, slot, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >= TRIGGER_DOWN) {
        down |= 1u << LUDO_BUTTON_EIGHT;
    }
    return (uint16_t)down;
}

/* The union of ch6 6.3.5: a direction that is pressed is already at full length,
   so the stick answers only when none is. */
static ludo_vec2 left_direction(const ludo_platform *p, size_t slot) {
    bool keyboard = slot == 0;
    ludo_vec2 pressed =
        from_keys((keyboard && (key(p, SDL_SCANCODE_A) || key(p, SDL_SCANCODE_LEFT))) ||
                      pad_button(p, slot, SDL_GAMEPAD_BUTTON_DPAD_LEFT),
                  (keyboard && (key(p, SDL_SCANCODE_D) || key(p, SDL_SCANCODE_RIGHT))) ||
                      pad_button(p, slot, SDL_GAMEPAD_BUTTON_DPAD_RIGHT),
                  (keyboard && (key(p, SDL_SCANCODE_W) || key(p, SDL_SCANCODE_UP))) ||
                      pad_button(p, slot, SDL_GAMEPAD_BUTTON_DPAD_UP),
                  (keyboard && (key(p, SDL_SCANCODE_S) || key(p, SDL_SCANCODE_DOWN))) ||
                      pad_button(p, slot, SDL_GAMEPAD_BUTTON_DPAD_DOWN));
    return still(pressed) ? from_stick(p, slot, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY)
                          : pressed;
}

/* ch6 6.3.6: the face buttons stand in where there is no right stick, which the
   keyboard never has. */
static ludo_vec2 right_direction(const ludo_platform *p, size_t slot) {
    bool keyboard = slot == 0;
    bool pad = p->pads[slot] != NULL && !SDL_GamepadHasAxis(p->pads[slot], SDL_GAMEPAD_AXIS_RIGHTX);
    ludo_vec2 pressed = from_keys((keyboard && key(p, SDL_SCANCODE_C)) ||
                                      (pad && pad_button(p, slot, SDL_GAMEPAD_BUTTON_WEST)),
                                  (keyboard && key(p, SDL_SCANCODE_X)) ||
                                      (pad && pad_button(p, slot, SDL_GAMEPAD_BUTTON_EAST)),
                                  (keyboard && key(p, SDL_SCANCODE_V)) ||
                                      (pad && pad_button(p, slot, SDL_GAMEPAD_BUTTON_NORTH)),
                                  (keyboard && key(p, SDL_SCANCODE_Z)) ||
                                      (pad && pad_button(p, slot, SDL_GAMEPAD_BUTTON_SOUTH)));
    return still(pressed) ? from_stick(p, slot, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY)
                          : pressed;
}

void ludo_input_latch(ludo_platform *p, ludo_frame_input *input) {
    for (size_t i = 0; i < LUDO_PLAYER_COUNT; i++) {
        ludo_player_input *player = &input->players[i];
        player->direction_left = left_direction(p, i);
        player->direction_right = right_direction(p, i);
        player->down = buttons(p, i);
        p->connected[i] = p->connected[i] || player->down != 0 || !still(player->direction_left) ||
                          !still(player->direction_right);
        player->connected = p->connected[i];
    }
    SDL_memset(p->tapped_keys, 0, sizeof p->tapped_keys);
    SDL_memset(p->tapped_buttons, 0, sizeof p->tapped_buttons);
}
