---
status: accepted
---

> **Absorbed by [spec ch6 §6.7](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# Every face button has a key under each hand

[ADR-0011](0011-the-input-facade-a-virtual-controller-over-ordinal-buttons.md) moves with `WASD` or
the arrow keys, and puts `one` … `four` on `Z`, `X`, `C`, `V`. That suits the arrow keys, which leave
the left hand free. With `WASD` the left hand is already moving: `Z` and `X` lie under the fingers
that hold `A` and `S`, and `C` and `V` take the index finger off `D`. A game that moves and shoots is
awkward to play that way, and playing the invaders (`examples/invaders/`) showed it. The driving dev
chose the rule below on 2026-12-27.

## 1. The rule

| Button | Pad | Beside `WASD` | Beside the arrow keys |
|---|---|---|---|
| `one` | South | `Space`, `K` | `Space`, `Z` |
| `two` | East | `L` | `X` |
| `three` | West | `J` | `C` |
| `four` | North | `I` | `V` |

All the keys work all the time: there is no mode to pick. **A button is down while any of its keys
is**, so letting go of one while another is held is no release.

`I`, `J`, `K` and `L` lie as a pad's face buttons do, so `direction(.right)`, which falls back to the
face buttons (ch6 §6.3.6), is now a second set of direction keys for the right hand. `Space` is
`one`, and so it is also down there.

## 2. What it does not reach

The other eight buttons keep their keys. `Q`, `E`, `1`, `3`, `Tab` and `Left Shift` are a short
reach from `WASD`, and `Enter` and `Right Shift` are the other hand's.

## 3. Rejected

- **`Space` in place of `Z`, and nothing more.** It mends `one` and leaves `two` … `four` as they
  were.
- **`Space` and `IJKL` in place of `ZXCV`.** One set to learn, but the arrow keys and `IJKL` are both
  the right hand's.
- **`Space` in the invaders alone.** The game never names `Z`; it reads `one`. It would have had to
  name a key, which ch6 §6.1.2 says such a game never does, and the next game would meet the same
  keys.

## 4. The cost

A game that reads `I`, `J`, `K`, `L` or `Space` as a raw `Key` beside the virtual controller now
finds that key pressing a button too, as `Z` did.

## 5. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 6. Amendments this ADR makes

- **ADR-0011**, *the normative default binding table*: the keyboard column of `one` … `four`.
