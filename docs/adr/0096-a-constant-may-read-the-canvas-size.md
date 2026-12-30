---
status: accepted
---

> **Absorbed by [spec ch4 §12.2](../spec/04-modules.md):** the chapter is normative; this ADR
> keeps the argument.

# A constant may read the canvas's size

[#342](https://github.com/ludo-lang/ludo/issues/342).
[ADR-0032](0032-the-canvas-is-fixed-at-1280x720.md) §6 made `$.graphics.canvas_size` a constant and not
a call, and said that *ADR-0021's const-eval floor folds it at compile time*. ADR-0021 §1 lists what the
floor folds and does not name it, so an implementation that followed the list refused it:

```ludo
const HEIGHT: f32 = $.graphics.canvas_size.y
```

The first stage of nekomata, [#314](https://github.com/ludo-lang/ludo/issues/314), met this. What could
have been constants there and in mypong are functions that work the same number out at each call.

The driving dev chose the rule below on 2026-12-30.

## 1. The canvas's size is constant, and so is what is computed from it

```ludo
const CANVAS: $.vec2 = $.graphics.canvas_size
const RIGHT:  f32 = $.graphics.canvas_size.x - 40.0
const MIDDLE: $.vec2 = CANVAS * 0.5

rows: [CANVAS.y as usize / 16]u8 = { [_] = 0 }
```

The value, its `x` and its `y` fold, in the entry file and in a module. **The operators that ch2 §16.1
gives a `$.vec2` fold on it too**: ADR-0021 §1 has arithmetic already, and a rule that let a constant
hold a size and not half of it would be one more thing to remember. Each component is an `f32`, with the
bits that the same expression gives at run time (ch4 §12.10).

It is one name and no opening for others. `$.graphics.default_font` and `$.graphics.debug_image` are
constants of the library as well, and each is a handle that the host gives when the program starts, so
there is nothing to fold.

## 2. No call is let in

`$.vec2(1.0, 2.0)` stays out of a constant, also beside `canvas_size` in one expression. That is
[ADR-0065](0065-a-constant-may-hold-an-array-or-a-struct-literal.md) §1 and
[ADR-0082](0082-a-constant-may-hold-a-variant-none-and-a-rounded-float.md) §3, and both stay whole: this
reads a number that is written in the spec, and runs nothing.

## 3. Rejected

- **A literal `{ x = 480.0, y = 270.0 }` where a `$.vec2` is expected.** It is no call either, and it
  would let a constant hold any size or place. It is a second way to write what `$.vec2(480.0, 270.0)`
  writes.
- **Keep refusing it, and say so in ch5 §9.2.** A name that the spec calls a constant and that no `const`
  can read is a rule to learn with no reason behind it.

## 4. #24 delta

**Zero.** There is no new token, keyword, production or root name.

## 5. Amendments this ADR makes

- **[ADR-0021](0021-const-eval-folds-an-expression-and-never-runs-a-program.md)** §1: the subset gains
  `$.graphics.canvas_size` and its components.
