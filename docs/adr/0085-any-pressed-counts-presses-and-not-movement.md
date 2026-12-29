---
status: accepted
---

> **Absorbed by [spec ch6 §6.6.5](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# `any_pressed` counts presses and not movement

[#299](https://github.com/ludo-lang/ludo/issues/299). *Press any key* had no query. `last_source()`
says which device was used last, and not whether it was used in this frame, and a program cannot go
over an enum's variants. The port of mypong listed all 107 keys and asked for each in every frame, so
a `Key` added later would have been missed without an error. The driving dev chose the rule below on
2026-12-28.

## 1. The rule

**`$.input.any_pressed()` is true in a frame where something is pressed, on any device**: a key that
has a `Key` member, a pointer button, or a gamepad's button in any slot, triggers included. It is an
edge, as every `_pressed` is.

**Movement is no press**: not the pointer's, the wheel's or a stick's. A nudged desk or a stick that
drifts must not pass *press any key*. So it is narrower than what `last_source()` counts as used (ch6
§6.6.3.1), and the two are not to be merged.

## 2. The d-pad counts

The d-pad is a direction and no `Button` (ch6 §6.3.5), so no `button_pressed` tells of it. But it is
pressed with a thumb and cannot drift, and the arrow keys, which give the same direction, count as
keys. A player who presses it at *press any key* expects it to work.

A button that ludo has no name for, such as a gamepad's Guide button, does not count, as a key without
a `Key` member does not. The system often keeps it for itself.

## 3. Rejected

- **All that `last_source()` counts**, which was the ticket's own first proposal. The mouse's movement
  would start the game before anyone meant to.
- **A `for` over an enum's variants.** It may be useful elsewhere, but it is a much larger change, and
  it would reach neither the pointer's buttons nor the gamepads' in one question.

## 4. The cost

It does not say what was pressed. A game that must tell a key from a gamepad's button, as mypong had
to while the two shared player 0 (ADR-0080), still asks for each key.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name: the call is under `$.input`, whose
count goes up by one function (ch8 §9.3.1).

## 6. Amendments this ADR makes

- **[ADR-0011](0011-the-input-facade-a-virtual-controller-over-ordinal-buttons.md)**, *the mandated
  set*: it has one function more.
