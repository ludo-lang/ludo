---
status: accepted
---

> **Absorbed by [spec ch6 §6.5](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# Typed text is taken for a program that reads it, and `+` has a key

[#300](https://github.com/ludo-lang/ludo/issues/300). The port of mypong changes the ball's speed
with `+`. On an Italian, German or Spanish keyboard `+` has a key of its own, which no `Key` member
named, so the program never heard of it (ch6 §6.5.2). `$.input.text()` would have told, and was not
built. The driving dev chose §1 and to build `text()` on 2026-12-28. The rest was decided as it was built.

## 1. `Key.plus`

**`Key` has a member `plus`, the key that prints `+` with no modifier held.** It is one more symbol
under ADR-0011's rule, and no exception to it. On a US keyboard no key does so, and `equals` stays the
key that prints `=`, under Shift too. The number pad's is `keypad_add`, by its place.

No other symbol was added. `+` is the one that a game asked for, and a game that needs a character
wherever it is reads `text()`.

## 2. Enter, Tab and Backspace are no text

**`text()` holds no control characters**: none below U+0020, and not U+007F. Hosts differ in what they
send for these keys, and each is an action and not a letter: a program reads `Key.enter`, `Key.tab` and
`Key.backspace`. One rule for all of them also means that what `text()` gives can be drawn as it is.

## 3. Text is taken only where a program reads it

While a system composes text, **an input method or a dead key may keep a key for itself**. The program
then gets the letter that comes of it and never the key. For a player with a Chinese or Japanese input
method, W, A, S and D would do nothing. So text is composed **only for a program that calls `text()`
somewhere**, and no other game pays for it.

It is known from the source and not from the first call. A host that began at the first call would lose
what was typed before it, and a rebind screen needs the key and its text in one frame (ch6 §6.5.8).

### The cost

A game with both movement keys and a chat box has the input method on while it moves. A pair of
calls that begin and end the typing would mend that, and it is not added until a game needs it. For the
same reason the host asks for no on-screen keyboard: it would cover the game from its first frame.

## 4. Rejected

- **Keys by their place**, the ticket's own first proposal. ADR-0011 rejected it, and `direction` has it
  for movement.
- **`\n`, `\t` and `\b` in the text.** A program would have to sort them out of a name before it could
  show it, and two keys would be told twice, in two ways.
- **Text always on.** See §3.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name. `text` was already among `$.input`'s
functions (ch8 §9.3.1), and a member of an enum is counted nowhere.

## 6. Amendments this ADR makes

- **[ADR-0011](0011-the-input-facade-a-virtual-controller-over-ordinal-buttons.md)**: `Key` has one member
  more, and *`text()` is not an escape hatch* gains what the text leaves out and when it is composed.
