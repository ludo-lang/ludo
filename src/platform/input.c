/* The virtual controller, the keyboard and the pointer (ch6 6): ch6 6.7.1's binding table, ch6
   6.5's keys and ch6 6.4.9's position, latched once a frame. */
#include "platform.h"

#include <math.h>

/* ch6 6.3.4. */
#define DEAD_ZONE 0.25f

/* A trigger is a boolean (ch6 6.2.6): down from half its travel. */
#define TRIGGER_DOWN 0.5f

typedef struct binding {
    ludo_button button;
    SDL_Scancode keys[3];  /* any of them; UNKNOWN, which is 0, fills the rest */
    SDL_GamepadButton pad; /* INVALID: a trigger, which SDL reports as an axis */
} binding;

/* In ludo_button's order, so a button is its own index. */
static const binding bindings[] = {
    {LUDO_BUTTON_ONE,
     {SDL_SCANCODE_SPACE, SDL_SCANCODE_K, SDL_SCANCODE_Z},
     SDL_GAMEPAD_BUTTON_SOUTH},
    {LUDO_BUTTON_TWO, {SDL_SCANCODE_L, SDL_SCANCODE_X}, SDL_GAMEPAD_BUTTON_EAST},
    {LUDO_BUTTON_THREE, {SDL_SCANCODE_J, SDL_SCANCODE_C}, SDL_GAMEPAD_BUTTON_WEST},
    {LUDO_BUTTON_FOUR, {SDL_SCANCODE_I, SDL_SCANCODE_V}, SDL_GAMEPAD_BUTTON_NORTH},
    {LUDO_BUTTON_FIVE, {SDL_SCANCODE_Q}, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {LUDO_BUTTON_SIX, {SDL_SCANCODE_E}, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {LUDO_BUTTON_SEVEN, {SDL_SCANCODE_1}, SDL_GAMEPAD_BUTTON_INVALID},
    {LUDO_BUTTON_EIGHT, {SDL_SCANCODE_3}, SDL_GAMEPAD_BUTTON_INVALID},
    {LUDO_BUTTON_NINE, {SDL_SCANCODE_RETURN}, SDL_GAMEPAD_BUTTON_START},
    {LUDO_BUTTON_TEN, {SDL_SCANCODE_TAB}, SDL_GAMEPAD_BUTTON_BACK},
    {LUDO_BUTTON_ELEVEN, {SDL_SCANCODE_LSHIFT}, SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {LUDO_BUTTON_TWELVE, {SDL_SCANCODE_RSHIFT}, SDL_GAMEPAD_BUTTON_RIGHT_STICK},
};

/* ---- Naming a key (ch6 6.5.1) ---------------------------------------------------- */

typedef struct placed_key {
    SDL_Scancode code;
    ludo_key key;
} placed_key;

/* Known by where they are: what prints nothing, the number pad, and the keys that
   only some boards have (ch6 6.5.2.2). */
static const placed_key placed_keys[] = {
    {SDL_SCANCODE_ESCAPE, LUDO_KEY_ESCAPE},
    {SDL_SCANCODE_RETURN, LUDO_KEY_ENTER},
    {SDL_SCANCODE_TAB, LUDO_KEY_TAB},
    {SDL_SCANCODE_BACKSPACE, LUDO_KEY_BACKSPACE},
    {SDL_SCANCODE_INSERT, LUDO_KEY_INSERT},
    {SDL_SCANCODE_DELETE, LUDO_KEY_DELETE},
    {SDL_SCANCODE_HOME, LUDO_KEY_HOME},
    {SDL_SCANCODE_END, LUDO_KEY_END_KEY},
    {SDL_SCANCODE_PAGEUP, LUDO_KEY_PAGE_UP},
    {SDL_SCANCODE_PAGEDOWN, LUDO_KEY_PAGE_DOWN},
    {SDL_SCANCODE_UP, LUDO_KEY_UP},
    {SDL_SCANCODE_DOWN, LUDO_KEY_DOWN},
    {SDL_SCANCODE_LEFT, LUDO_KEY_LEFT},
    {SDL_SCANCODE_RIGHT, LUDO_KEY_RIGHT},
    {SDL_SCANCODE_LSHIFT, LUDO_KEY_LEFT_SHIFT},
    {SDL_SCANCODE_RSHIFT, LUDO_KEY_RIGHT_SHIFT},
    {SDL_SCANCODE_LCTRL, LUDO_KEY_LEFT_CONTROL},
    {SDL_SCANCODE_RCTRL, LUDO_KEY_RIGHT_CONTROL},
    {SDL_SCANCODE_LALT, LUDO_KEY_LEFT_ALT},
    {SDL_SCANCODE_RALT, LUDO_KEY_RIGHT_ALT},
    {SDL_SCANCODE_LGUI, LUDO_KEY_LEFT_SUPER},
    {SDL_SCANCODE_RGUI, LUDO_KEY_RIGHT_SUPER},
    {SDL_SCANCODE_CAPSLOCK, LUDO_KEY_CAPS_LOCK},
    {SDL_SCANCODE_NUMLOCKCLEAR, LUDO_KEY_NUM_LOCK},
    {SDL_SCANCODE_SCROLLLOCK, LUDO_KEY_SCROLL_LOCK},
    {SDL_SCANCODE_PRINTSCREEN, LUDO_KEY_PRINT_SCREEN},
    {SDL_SCANCODE_PAUSE, LUDO_KEY_PAUSE},
    {SDL_SCANCODE_APPLICATION, LUDO_KEY_MENU},
    {SDL_SCANCODE_KP_PLUS, LUDO_KEY_KEYPAD_ADD},
    {SDL_SCANCODE_KP_MINUS, LUDO_KEY_KEYPAD_SUBTRACT},
    {SDL_SCANCODE_KP_MULTIPLY, LUDO_KEY_KEYPAD_MULTIPLY},
    {SDL_SCANCODE_KP_DIVIDE, LUDO_KEY_KEYPAD_DIVIDE},
    {SDL_SCANCODE_KP_PERIOD, LUDO_KEY_KEYPAD_DECIMAL},
    {SDL_SCANCODE_KP_ENTER, LUDO_KEY_KEYPAD_ENTER},
    {SDL_SCANCODE_NONUSBACKSLASH, LUDO_KEY_INTL_BACKSLASH},
    {SDL_SCANCODE_INTERNATIONAL1, LUDO_KEY_INTL_RO},
    {SDL_SCANCODE_INTERNATIONAL3, LUDO_KEY_INTL_YEN},
    {SDL_SCANCODE_F1, LUDO_KEY_F1},
    {SDL_SCANCODE_F2, LUDO_KEY_F2},
    {SDL_SCANCODE_F3, LUDO_KEY_F3},
    {SDL_SCANCODE_F4, LUDO_KEY_F4},
    {SDL_SCANCODE_F5, LUDO_KEY_F5},
    {SDL_SCANCODE_F6, LUDO_KEY_F6},
    {SDL_SCANCODE_F7, LUDO_KEY_F7},
    {SDL_SCANCODE_F8, LUDO_KEY_F8},
    {SDL_SCANCODE_F9, LUDO_KEY_F9},
    {SDL_SCANCODE_F10, LUDO_KEY_F10},
    {SDL_SCANCODE_F11, LUDO_KEY_F11},
    {SDL_SCANCODE_F12, LUDO_KEY_F12},
    {SDL_SCANCODE_KP_0, LUDO_KEY_KEYPAD_0},
    {SDL_SCANCODE_KP_1, LUDO_KEY_KEYPAD_1},
    {SDL_SCANCODE_KP_2, LUDO_KEY_KEYPAD_2},
    {SDL_SCANCODE_KP_3, LUDO_KEY_KEYPAD_3},
    {SDL_SCANCODE_KP_4, LUDO_KEY_KEYPAD_4},
    {SDL_SCANCODE_KP_5, LUDO_KEY_KEYPAD_5},
    {SDL_SCANCODE_KP_6, LUDO_KEY_KEYPAD_6},
    {SDL_SCANCODE_KP_7, LUDO_KEY_KEYPAD_7},
    {SDL_SCANCODE_KP_8, LUDO_KEY_KEYPAD_8},
    {SDL_SCANCODE_KP_9, LUDO_KEY_KEYPAD_9},
};

typedef struct printed_key {
    SDL_Keycode code;
    ludo_key key;
} printed_key;

/* Known by what they print, beside the letters and the digits. */
static const printed_key printed_keys[] = {
    {SDLK_SPACE, LUDO_KEY_SPACE},
    {SDLK_MINUS, LUDO_KEY_MINUS},
    {SDLK_EQUALS, LUDO_KEY_EQUALS},
    {SDLK_PLUS, LUDO_KEY_PLUS},
    {SDLK_LEFTBRACKET, LUDO_KEY_LEFT_BRACKET},
    {SDLK_RIGHTBRACKET, LUDO_KEY_RIGHT_BRACKET},
    {SDLK_BACKSLASH, LUDO_KEY_BACKSLASH},
    {SDLK_SEMICOLON, LUDO_KEY_SEMICOLON},
    {SDLK_APOSTROPHE, LUDO_KEY_APOSTROPHE},
    {SDLK_GRAVE, LUDO_KEY_BACKTICK},
    {SDLK_COMMA, LUDO_KEY_COMMA},
    {SDLK_PERIOD, LUDO_KEY_PERIOD},
    {SDLK_SLASH, LUDO_KEY_SLASH},
};

/* LUDO_KEY_COUNT for a key ch6 6.5.2.1 does not name. */
static ludo_key name_key(SDL_Scancode place, SDL_Keycode printed) {
    for (size_t i = 0; i < SDL_arraysize(placed_keys); i++) {
        if (placed_keys[i].code == place) {
            return placed_keys[i].key;
        }
    }
    if (printed >= SDLK_A && printed <= SDLK_Z) {
        return (ludo_key)(LUDO_KEY_A + (int)(printed - SDLK_A));
    }
    if (printed >= SDLK_0 && printed <= SDLK_9) {
        return (ludo_key)(LUDO_KEY_DIGIT_0 + (int)(printed - SDLK_0));
    }
    for (size_t i = 0; i < SDL_arraysize(printed_keys); i++) {
        if (printed_keys[i].code == printed) {
            return printed_keys[i].key;
        }
    }
    return LUDO_KEY_COUNT;
}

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
        SDL_memset(p->held_triggers[slot], 0, sizeof p->held_triggers[slot]);
        SDL_memset(p->tapped_triggers[slot], 0, sizeof p->tapped_triggers[slot]);
    }
}

/* 0 for one that is no PointerButton, such as a thumb's. */
static uint8_t pointer_button(Uint8 button) {
    switch (button) {
    case SDL_BUTTON_LEFT:
        return 1u << LUDO_POINTER_LEFT;
    case SDL_BUTTON_MIDDLE:
        return 1u << LUDO_POINTER_MIDDLE;
    case SDL_BUTTON_RIGHT:
        return 1u << LUDO_POINTER_RIGHT;
    default: /* not-a-tag-enum */
        return 0;
    }
}

/* A locked pointer has no place of its own: SDL's moves on with it, and is not where the cursor
   comes back to. */
void ludo_input_locked(ludo_platform *p, bool locked) {
    p->pointer_placed = false;
    p->pointer_locked = locked;
}

static void pointer_moved(ludo_platform *p, const SDL_MouseMotionEvent *motion) {
    if (p->pointer_locked || p->pointer_placed) {
        p->moved.x += motion->xrel;
        p->moved.y += motion->yrel;
    }
    if (!p->pointer_locked) {
        p->pointer_at = (SDL_FPoint){motion->x, motion->y};
        p->pointer_inside = true;
        p->pointer_placed = true;
    }
}

static void pointer_event(ludo_platform *p, const SDL_Event *event) {
    if (event->type == LUDO_EVENT_LOCK) {
        ludo_input_locked(p, event->user.code != 0);
    } else if (event->type == SDL_EVENT_MOUSE_MOTION) {
        pointer_moved(p, &event->motion);
        /* One that goes nowhere is the window that came to be under it. */
        if (event->motion.xrel != 0.0f || event->motion.yrel != 0.0f) {
            p->last_source = LUDO_SOURCE_MOUSE;
        }
    } else if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        const uint8_t button = pointer_button(event->button.button);
        p->pointer_down |= button;
        p->tapped_pointer |= button;
        p->last_source = button != 0 ? LUDO_SOURCE_MOUSE : p->last_source;
    } else if (event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
        p->pointer_down &= (uint8_t)~pointer_button(event->button.button);
    } else if (event->type == SDL_EVENT_MOUSE_WHEEL) {
        p->scrolled.x += event->wheel.x;
        p->scrolled.y -= event->wheel.y; /* SDL's is up, and the canvas's down */
        p->last_source = LUDO_SOURCE_MOUSE;
    } else if (event->type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
        p->pointer_inside = false;
    } else if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        p->pointer_down = 0; /* it may come up over another window, which nobody tells us */
        if (ludo_target_unlocks_on_blur) {
            ludo_input_free_pointer(p);
        }
    }
}

static bool stick_or_trigger_in_use(const ludo_platform *p, size_t slot);

static float axis_travel(Sint16 value) { return (float)value / (float)SDL_JOYSTICK_AXIS_MAX; }

static void trigger_moved(ludo_platform *p, int slot, const SDL_GamepadAxisEvent *motion) {
    if (motion->axis != SDL_GAMEPAD_AXIS_LEFT_TRIGGER &&
        motion->axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
        return;
    }
    const size_t side = motion->axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ? 1 : 0;
    const bool down = axis_travel(motion->value) >= TRIGGER_DOWN;
    if (down && !p->held_triggers[slot][side]) {
        p->tapped_triggers[slot][side] = true;
    }
    p->held_triggers[slot][side] = down;
}

/* Without the control characters, which not every host sends (ch6 6.5.6.2). */
static void text_typed(ludo_platform *p, const char *text) {
    const size_t length = SDL_strlen(text);
    uint8_t *room = ludo_arena_widen(&p->arena, p->text, p->text_length, length, &p->text_capacity);
    if (room == NULL) {
        ludo_platform_log(p, "typed text is lost", "out of memory");
        return;
    }
    p->text = room;
    for (size_t i = 0; i < length; i++) {
        const uint8_t byte = (uint8_t)text[i];
        if (byte >= 0x20 && byte != 0x7F) {
            p->text[p->text_length++] = byte;
        }
    }
}

void ludo_input_event(ludo_platform *p, const SDL_Event *event) {
    pointer_event(p, event);
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
        /* SDL sends the key ups itself when the window loses the keyboard. */
        SDL_Scancode key = event->key.scancode;
        if (key < SDL_SCANCODE_COUNT) {
            if (event->key.down && !p->keys[key]) { /* held, it stays the key it was */
                p->named_keys[key] = name_key(key, ludo_target_printed(&event->key));
            }
            p->keys[key] = event->key.down;
            p->tapped_keys[key] = p->tapped_keys[key] || (event->key.down && !event->key.repeat);
            /* A key the program cannot see (ch6 6.5.2) is none that was used. */
            if (event->key.down && !event->key.repeat && p->named_keys[key] != LUDO_KEY_COUNT) {
                p->last_source = LUDO_SOURCE_KEYBOARD;
            }
        }
    } else if (event->type == SDL_EVENT_TEXT_INPUT) {
        text_typed(p, event->text.text);
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        int slot = slot_of(p, event->gbutton.which);
        if (slot >= 0 && event->gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            p->tapped_buttons[slot][event->gbutton.button] = true;
            p->last_source = LUDO_SOURCE_GAMEPAD;
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        int slot = slot_of(p, event->gaxis.which);
        if (slot >= 0) {
            trigger_moved(p, slot, &event->gaxis);
        }
        if (slot >= 0 && stick_or_trigger_in_use(p, (size_t)slot)) {
            p->last_source = LUDO_SOURCE_GAMEPAD;
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_ADDED) {
        if (slot_of(p, event->gdevice.which) < 0) {
            add_pad(p, event->gdevice.which);
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_REMOVED) {
        remove_pad(p, event->gdevice.which);
    }
}

/* ---- The lock and the cursor (ch6 6.4.11) ---------------------------------------- */

static void host_request_pointer_lock(void *context) {
    ludo_platform *p = context;
    if (!p->wants_lock || !p->pointer_locked) {
        p->wants_lock = true;
        ludo_target_lock(p);
    }
}

void ludo_input_free_pointer(ludo_platform *p) {
    p->wants_lock = false;
    if (p->pointer_locked) {
        ludo_target_unlock(p);
    }
}

static void host_release_pointer_lock(void *context) { ludo_input_free_pointer(context); }

/* Seen once the frame is: one that faults leaves the player a cursor. */
static void host_set_cursor_visible(void *context, bool visible) {
    ludo_platform *p = context;
    p->cursor_hidden = !visible;
}

void ludo_input_show_cursor(const ludo_platform *p) {
    (void)(p->cursor_hidden ? SDL_HideCursor() : SDL_ShowCursor());
}

static void host_set_keyboard_player(void *context, int player) {
    ludo_platform *p = context;
    p->keyboard_player = player;
}

void ludo_input_wire(ludo_host *host) {
    host->set_keyboard_player = host_set_keyboard_player;
    host->set_cursor_visible = host_set_cursor_visible;
    host->request_pointer_lock = host_request_pointer_lock;
    host->release_pointer_lock = host_release_pointer_lock;
}

/* Asked for once and not at each call of text(), so that no letter is lost before the first call.
   An on-screen keyboard would then be there from the start, and over the game. */
void ludo_platform_take_text(ludo_platform *p, bool takes) {
    if (takes == SDL_TextInputActive(p->window)) {
        return;
    }
    (void)SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    if (!(takes ? SDL_StartTextInput(p->window) : SDL_StopTextInput(p->window))) {
        ludo_platform_log(p, "typed text cannot be read", SDL_GetError());
    }
}

/* A program that starts anew has had no input (ch6 6.4.8). The gamepads stay. */
void ludo_input_forget_players(ludo_platform *p) {
    SDL_memset(p->connected, 0, sizeof p->connected);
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
    return p->pads[slot] != NULL ? axis_travel(SDL_GetGamepadAxis(p->pads[slot], axis)) : 0.0f;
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

static bool stick_or_trigger_in_use(const ludo_platform *p, size_t slot) {
    return !still(from_stick(p, slot, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY)) ||
           !still(from_stick(p, slot, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY)) ||
           pad_axis(p, slot, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >= TRIGGER_DOWN ||
           pad_axis(p, slot, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >= TRIGGER_DOWN;
}

static bool bound_key(const ludo_platform *p, const binding *it) {
    for (size_t i = 0; i < SDL_arraysize(it->keys); i++) {
        if (it->keys[i] != SDL_SCANCODE_UNKNOWN && key(p, it->keys[i])) {
            return true;
        }
    }
    return false;
}

/* ch6 6.4.7.2. */
static bool has_keyboard(const ludo_platform *p, size_t slot) {
    return p->keyboard_player == (int)slot;
}

static uint16_t key_buttons(const ludo_platform *p) {
    unsigned down = 0;
    for (size_t i = 0; i < SDL_arraysize(bindings); i++) {
        if (bound_key(p, &bindings[i])) {
            down |= 1u << (unsigned)bindings[i].button;
        }
    }
    return (uint16_t)down;
}

/* Its Buttons, and the d-pad's four. */
static uint16_t pad_buttons(const ludo_platform *p, size_t slot) {
    static const struct {
        SDL_GamepadButton button;
        unsigned bit;
    } ways[] = {{SDL_GAMEPAD_BUTTON_DPAD_LEFT, LUDO_PAD_LEFT},
                {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, LUDO_PAD_RIGHT},
                {SDL_GAMEPAD_BUTTON_DPAD_UP, LUDO_PAD_UP},
                {SDL_GAMEPAD_BUTTON_DPAD_DOWN, LUDO_PAD_DOWN}};
    unsigned down = 0;
    for (size_t i = 0; i < SDL_arraysize(bindings); i++) {
        if (pad_button(p, slot, bindings[i].pad)) {
            down |= 1u << (unsigned)bindings[i].button;
        }
    }
    for (size_t i = 0; i < SDL_arraysize(ways); i++) {
        if (pad_button(p, slot, ways[i].button)) {
            down |= ways[i].bit;
        }
    }
    if (pad_axis(p, slot, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >= TRIGGER_DOWN ||
        p->tapped_triggers[slot][0]) {
        down |= 1u << LUDO_BUTTON_SEVEN;
    }
    if (pad_axis(p, slot, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >= TRIGGER_DOWN ||
        p->tapped_triggers[slot][1]) {
        down |= 1u << LUDO_BUTTON_EIGHT;
    }
    return (uint16_t)down;
}

/* The union of ch6 6.3.5: a direction that is pressed is already at full length,
   so the stick answers only when none is. */
static ludo_vec2 left_direction(const ludo_platform *p, size_t slot) {
    bool keyboard = has_keyboard(p, slot);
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
static bool face_direction(const ludo_platform *p, size_t slot, ludo_button face) {
    const binding *it = &bindings[face];
    bool pad = p->pads[slot] != NULL && !SDL_GamepadHasAxis(p->pads[slot], SDL_GAMEPAD_AXIS_RIGHTX);
    return (has_keyboard(p, slot) && bound_key(p, it)) || (pad && pad_button(p, slot, it->pad));
}

static ludo_vec2 right_direction(const ludo_platform *p, size_t slot) {
    ludo_vec2 pressed = from_keys(
        face_direction(p, slot, LUDO_BUTTON_THREE), face_direction(p, slot, LUDO_BUTTON_TWO),
        face_direction(p, slot, LUDO_BUTTON_FOUR), face_direction(p, slot, LUDO_BUTTON_ONE));
    return still(pressed) ? from_stick(p, slot, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY)
                          : pressed;
}

/* How far apart two points of the window are on the canvas. */
static ludo_vec2 canvas_step(const ludo_platform *p, ludo_vec2 step, SDL_FPoint scale) {
    SDL_FPoint from = {0.0f, 0.0f};
    SDL_FPoint to = {0.0f, 0.0f};
    (void)SDL_RenderCoordinatesFromWindow(p->renderer, 0.0f, 0.0f, &from.x, &from.y);
    (void)SDL_RenderCoordinatesFromWindow(p->renderer, step.x, step.y, &to.x, &to.y);
    return (ludo_vec2){(to.x - from.x) / scale.x, (to.y - from.y) / scale.y};
}

/* The fit is taken out here and not as the pointer moves: the window can change under it. */
static void latch_pointer(ludo_platform *p, ludo_pointer_input *pointer) {
    const platform_view view = ludo_draw_window_view(p);
    SDL_FPoint pixel = {0.0f, 0.0f};
    (void)SDL_RenderCoordinatesFromWindow(p->renderer, p->pointer_at.x, p->pointer_at.y, &pixel.x,
                                          &pixel.y);
    pointer->position = (ludo_vec2){(pixel.x - view.origin.x) / view.scale.x,
                                    (pixel.y - view.origin.y) / view.scale.y};
    pointer->over = p->pointer_inside && pointer->position.x >= 0.0f &&
                    pointer->position.x < LUDO_CANVAS_WIDTH && pointer->position.y >= 0.0f &&
                    pointer->position.y < LUDO_CANVAS_HEIGHT;
    pointer->down = p->pointer_down | p->tapped_pointer;
    pointer->scroll = p->scrolled;
    pointer->motion = canvas_step(p, p->moved, view.scale);
    pointer->locked = p->pointer_locked;
    pointer->cursor_hidden = p->cursor_hidden;
    p->tapped_pointer = 0;
    p->moved = (ludo_vec2){0.0f, 0.0f};
    p->scrolled = (ludo_vec2){0.0f, 0.0f};
}

/* The buttons of a slot, and how those of the latch before change where the keyboard went to
   another player since: a key that is held meanwhile is no press of one's and no release of the
   other's (ch6 6.4.7.3). */
static void latch_buttons(ludo_platform *p, size_t slot, uint16_t keys, ludo_player_input *player) {
    /* The d-pad is no Button. */
    const uint16_t pads = player->pad_down & (LUDO_PAD_LEFT - 1u);
    const uint16_t pads_before = p->latched_pads[slot];
    const uint16_t with_keys = pads_before | p->latched_keys;
    const uint16_t was = p->latched_player == (int)slot ? with_keys : pads_before;
    const uint16_t would_be = has_keyboard(p, slot) ? with_keys : pads_before;
    player->down = has_keyboard(p, slot) ? pads | keys : pads;
    player->moved = was ^ would_be;
    p->latched_pads[slot] = pads;
}

void ludo_input_latch(ludo_platform *p, ludo_frame_input *input) {
    latch_pointer(p, &input->pointer);
    input->source = p->last_source;
    const uint16_t keys = key_buttons(p);
    for (size_t i = 0; i < LUDO_PLAYER_COUNT; i++) {
        ludo_player_input *player = &input->players[i];
        player->direction_left = left_direction(p, i);
        player->direction_right = right_direction(p, i);
        player->pad_down = pad_buttons(p, i);
        latch_buttons(p, i, keys, player);
        p->connected[i] = p->connected[i] || player->down != 0 || !still(player->direction_left) ||
                          !still(player->direction_right);
        player->connected = p->connected[i];
        player->gamepad = p->pads[i] != NULL;
    }
    p->latched_keys = keys;
    p->latched_player = p->keyboard_player;
    for (int i = 0; i < SDL_SCANCODE_COUNT; i++) {
        if (key(p, (SDL_Scancode)i) && p->named_keys[i] != LUDO_KEY_COUNT) {
            input->keys.down[p->named_keys[i]] = true;
        }
    }
    input->text = p->text;
    input->text_length = p->text_length;
    p->text_length = 0;
    SDL_memset(p->tapped_keys, 0, sizeof p->tapped_keys);
    SDL_memset(p->tapped_buttons, 0, sizeof p->tapped_buttons);
    SDL_memset(p->tapped_triggers, 0, sizeof p->tapped_triggers);
}
