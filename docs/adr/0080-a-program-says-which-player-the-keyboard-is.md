---
status: accepted
---

> **Absorbed by [spec ch6 §6.4](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A program says which player the keyboard is

[#291](https://github.com/ludo-lang/ludo/issues/291).
[ADR-0011](0011-the-input-facade-a-virtual-controller-over-ordinal-buttons.md) makes the keyboard
player 0, and the first gamepad is player 0 too. A lone player may then pick up either. But two
friends with one keyboard and one gamepad cannot be told apart: while one holds W, the other's stick
cannot be read at all. mypong (`examples/mypong/`) guessed which device had made slot 0's input, and
gave one player spare keys that no binding uses.

The driving dev chose a setting that takes the keyboard out of player 0 on 2026-12-28. That it can
also name another slot was added in triage.

## 1. The rule

```ludo
$.input.set_keyboard_player(none)   -- gamepads alone answer for the players
$.input.set_keyboard_player(1)      -- the first gamepad is player 0, and the keyboard player 1
```

The keyboard is player 0 until the program says otherwise. The default bindings count for the player
that the program names, and for nobody with `none`. The raw keys and `last_source()` do not change. A
slot outside 0 to 3 is a bug: a query for such a slot reads as idle, but here it would silence the
keyboard and say nothing.

## 2. When it counts, and for how long

**From the next frame on**, as every setting does that the latch reports. Two queries in one frame
cannot disagree.

**A key that is held meanwhile makes no edge.** A game that swings as a button is let go must not
swing because a menu moved the keyboard. So the edges of that frame are found as if the keyboard had
been its new player's in the frame before as well. The key is down for its new player at once, and
letting go of it is that player's release.

**A reload keeps it, and a new start does not**, as with the cursor's visibility. A reload runs top
level again (ch5 §5.5), so a call there counts again.

## 3. Rejected

- **Queries for a slot's gamepad alone**, such as `pad_down(b, slot)`. Nothing to set, but a second
  set of names for every query.
- **Leave it, and say that the pair is not covered.** It is an ordinary pair for two friends.
- **Ignore a held key until it is pressed again.** It makes no false edge either, but a player who
  holds a direction as a Match starts would stand still and not know why.
- **A query that gives the player back.** The program set it, so it knows.

## 4. The cost

One more name under `$.input`. Two players on one keyboard stay uncovered
([#311](https://github.com/ludo-lang/ludo/issues/311)).

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name: the call is under `$.input`.

## 6. Amendments this ADR makes

- **ADR-0011**, *players are slots*: the keyboard is player 0 until the program says otherwise. The
  runner still never moves it by itself.
