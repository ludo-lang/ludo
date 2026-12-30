---
status: accepted
---

> **Absorbed by [spec ch6 §4.3](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.

# A colour's channels can be read

[#341](https://github.com/ludo-lang/ludo/issues/341). `$.rgb8` and `$.rgba8` make a `Color` and nothing
took one apart, so a function that was given a colour could not make it fainter, darker or mix it. The
`nekomata` library found this: its flash fades, so it asked for three `u8` in place of a colour, and
Rooftops wrote its red twice. The driving dev chose the rule below on 2026-12-30.

## 1. The rule

```ludo
fn faint(c: $.Color, alpha: u8) -> $.Color
  $.rgba8(c.r, c.g, c.b, alpha)
end
```

A `Color` has four fields, `r`, `g`, `b` and `a`, each a `u8`. They are the numbers that `$.rgba8`
takes, and `$.rgb8` gives an `a` of 255. A colour from `$.rgbf` gives the bytes that are drawn.

**They are only read.** A changed colour is made anew, and the error for `c!.a = 128` says so.

## 2. Why

One rule covers fading, darkening and mixing, and the four names are the ones that everybody expects.

[ADR-0004](0004-a-mandated-drawing-facade-over-a-delegated-renderer.md) gave a `Color` no exposed
representation, so that nobody could take a channel from 0 to 1 for one from 0 to 255. That stays
impossible to miss: a channel is a `u8`, going in and coming out, and it is no `f32` without a cast.

A `Color` is a value that a constructor makes whole. With no write there is one way to make a colour, and
a host may keep it in whatever form it likes.

## 3. Rejected

- **`$.with_alpha(color, alpha)` alone.** It covers the flash and a dimmed menu, and no mixing. A game
  that wants it writes the three lines above.
- **Channels that can be written.** It saves a few characters, and gives a colour a second way to be made.
- **Keep it.** Each game then carries its own struct of three bytes beside the `Color`, as mypong does.

## 4. The cost

A colour from `$.rgbf` reads back rounded to a byte, so what comes out is not always what went in.

## 5. #24 delta

None. No root name, token, keyword or production is added: a field of a type is not a root name (ch8
§9.3.1).

## 6. Amendments this ADR makes

- **[ADR-0004](0004-a-mandated-drawing-facade-over-a-delegated-renderer.md)**, *consequences*: a
  `Color`'s representation is exposed for reading, as four bytes.
