---
status: accepted
---

> **Absorbed by [spec ch6 §6.4.6.1](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A program can ask whether a slot has a gamepad

[#298](https://github.com/ludo-lang/ludo/issues/298). An unplugged gamepad is one that nobody touches
(ch6 §6.4.6), and `connected(player)` means *has produced input*
([ADR-0011](0011-the-input-facade-a-virtual-controller-over-ordinal-buttons.md)), so it stays true.
Nothing tells a game that a player lost their gamepad, which is when most games pause or hand the side
to the keyboard. The port of mypong had to guess: three seconds of silence and a key.

The driving dev chose the rule on 2026-12-28.

## 1. The rule

**`$.input.gamepad_present(player: int = 0) -> bool` is whether a gamepad is in that slot at this
frame's latch.** It is false from the frame after the gamepad is unplugged, and true again once one is
back in the slot. The keyboard never counts, so it can be false for player 0 while player 0 plays.

**`connected(player)` keeps its meaning.** "Has this player played?" and "is there a gamepad?" are two
questions, and each has its call. It is false again only when the program starts anew.

A browser shows a page no gamepad before its first press. There it is false until then.

## 2. The admission test

It reads backend state, so [ADR-0028](0028-the-admission-test-for-a-query-that-reads-backend-state.md)
applies (ch8 §8).

- **Limb one, reformulate.** The fact about the machine is *which devices are attached*. The motivating
  case needs less: whether the player in this slot still has the gamepad they play on. `connected` is the
  other fact about a player, and it cannot answer this one.
- **Limb two, the return guard.** The answer is a `bool`: no size, no density, no name and no model.
  Asking all four slots gives a count, of players with a gamepad and not of devices: the slots are the
  specification's own four, and a fifth gamepad is not seen. **Admitted here**, so limb three is not reached.
- **Variance.** The same gamepads give the same answer on every implementation. What a browser hides
  before the first press is the environment, which may differ.

## 3. Rejected

- **Let `connected` turn false when the gamepad is gone.** One call fewer, but it would no longer say who
  has joined, and player 0 on the keyboard would have no right answer.
- **Build `connected` alone.** It leaves the hole open.
- **An event when a gamepad comes or goes.** Polling is the whole input model (ch6 §6.5.7). A program that
  wants the edge keeps last frame's answer.

## 4. The cost

A game that waits for `gamepad_present` before it says "press a button" waits for ever in a browser. The
answer to *who plays* is still input, never presence.

## 5. #24 delta

**Zero for the grammar.** One function under `$.input`, which has 23; ch8 §9.3.1 publishes it. There is no
new root name.

## 6. Amendments this ADR makes

- **[ADR-0011](0011-the-input-facade-a-virtual-controller-over-ordinal-buttons.md)**: the mandated set
  gains `gamepad_present`.
- **[ADR-0028](0028-the-admission-test-for-a-query-that-reads-backend-state.md)** §6: the table gains its
  row.
